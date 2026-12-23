/*
 * An app's life as main/app/fmrb_app_task.c has it, for the machine code of the
 * files it requires: the P4's libmruby with the gems this needs, no FreeRTOS.
 *
 *   app.exe MAIN.rb NATIVE [movable]       NATIVE: what .app.toml says, or "-"
 *
 * For Ruby, T: say(text), read(path), file?(path), attach (FmrbApp#_init),
 * psram(n) (the n-th allocation from now on fails), pool (no room in the VM
 * for the next code), stop(n) (the stop flag goes up at the n-th allocation).
 */
#include "stub.h"
#include <mruby/compile.h>
#include <mruby/irep.h>
#include <mruby/proc.h>
#include <mruby/string.h>
#include <mruby/variable.h>
#include <stdarg.h>
#include <stdlib.h>
#include "fmrb_app_native.h"
#include "mruby_compiler.h"
#include "task.h"

void mrc_resolve_intern(mrc_ccontext *cc, mrc_irep *irep);

static fmrb_app_task_context_t app = { .app_id = 1, .gen = 7, .app_name = "app" };
static const char *setting;
static long live, calls, fail_at = -1, stop_at = -1;   /* the PSRAM heap */
static long vm_calls;
static bool no_pool, pool_full;

fmrb_app_task_context_t *fmrb_current(void) { return &app; }
void *fmrb_current_compile_mrb(void) { return app.mrb; }
const char *fmrb_toml_get_string(const void *t, const char *k, const char *none)
{
    (void)t;
    return !strcmp(k, "native") && setting ? setting : none;
}

void log_out(const char *tag, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    char line[400];
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    printf("LOG %s: %s\n", tag, line);
    if (no_pool && strstr(line, " made ")) pool_full = true;
    if (strstr(line, "is not used")) no_pool = pool_full = false;
}

uint32_t esp_rom_crc32_le(uint32_t crc, const uint8_t *p, uint32_t n)
{
    crc = ~crc;
    while (n--) {
        crc ^= *p++;
        for (int i = 0; i < 8; i++) crc = crc >> 1 ^ (crc & 1 ? 0xedb88320u : 0);
    }
    return ~crc;
}

void *heap_caps_realloc(void *p, size_t n, int caps)
{
    (void)caps;
    if (++calls == fail_at) return NULL;
    if (calls == stop_at) app.should_exit = true;
    void *q = realloc(p, n);
    if (q && !p) live++;
    return q;
}

void heap_caps_free(void *p)
{
    if (p) live--;
    free(p);
}

static long sys3(long n, long a, long b, long c)
{
    register long a7 __asm__("a7") = n, a0 __asm__("a0") = a, a1 __asm__("a1") = b, a2 __asm__("a2") = c;
    __asm__ volatile("ecall" : "+r"(a0) : "r"(a7), "r"(a1), "r"(a2) : "memory");
    return a0;
}

/* The code may run from here on */
esp_err_t esp_cache_msync(void *p, size_t n, int flags)
{
    (void)flags;
    uintptr_t from = (uintptr_t)p & ~(uintptr_t)4095, to = ((uintptr_t)p + n + 4095) & ~(uintptr_t)4095;
    if ((uintptr_t)p % 4096 || n % 128 || sys3(226, (long)from, (long)(to - from), 7)) return -1;
    __asm__ volatile("fence.i");
    return ESP_OK;
}

/* The compile stack: nothing may take it twice, and what runs there for machine
 * code takes nothing from the VM's pool */
void mrc_run_on_compile_stack(void (*fn)(void *), void *arg)
{
    static bool taken;
    if (taken) puts("BAD the compile stack is taken twice");
    taken = true;
    const long psram = calls, vm = vm_calls;
    fn(arg);
    if (calls != psram && vm_calls != vm) puts("BAD the VM's memory was used while making machine code");
    taken = false;
}

void *mrb_basic_alloc_func(void *p, size_t n)
{
    vm_calls++;
    if (!n) {
        free(p);
        return NULL;
    }
    return pool_full && n > 4096 ? NULL : realloc(p, n);
}

/* ---- T ------------------------------------------------------------------- */

static mrb_value t_say(mrb_state *mrb, mrb_value self)
{
    const char *s;
    mrb_get_args(mrb, "z", &s);
    puts(s);
    return self;
}

static mrb_value t_read(mrb_state *mrb, mrb_value self)
{
    (void)self;
    static char b[1 << 17];
    const char *path;
    mrb_get_args(mrb, "z", &path);
    FILE *f = fopen(path, "rb");
    if (!f) return mrb_nil_value();
    size_t n = fread(b, 1, sizeof b, f);
    fclose(f);
    return mrb_str_new(mrb, b, (mrb_int)n);
}

static mrb_value t_file_p(mrb_state *mrb, mrb_value self)
{
    (void)self;
    const char *path;
    mrb_get_args(mrb, "z", &path);
    FILE *f = fopen(path, "rb");
    char one;
    bool is = f && fread(&one, 1, 1, f) == 1;
    if (f) fclose(f);
    return mrb_bool_value(is);
}

static mrb_value t_attach(mrb_state *mrb, mrb_value self)
{
    fmrb_app_native_attach(&app, mrb);
    return self;
}

static mrb_value t_psram(mrb_state *mrb, mrb_value self)
{
    mrb_int n;
    mrb_get_args(mrb, "i", &n);
    fail_at = n ? calls + (long)n : -1;
    return self;
}

static mrb_value t_stop(mrb_state *mrb, mrb_value self)
{
    mrb_int n;
    mrb_get_args(mrb, "i", &n);
    stop_at = calls + (long)n;
    app.should_exit = false;
    return self;
}

static mrb_value t_pool(mrb_state *mrb, mrb_value self)
{
    (void)mrb;
    no_pool = true;
    return self;
}

/* ---- the VM -------------------------------------------------------------- */

#define GEMS(X) X(mruby_task) X(mruby_error) X(mruby_string_ext) X(mruby_array_ext) X(mruby_kernel_ext) X(mruby_metaprog) \
    X(picoruby_sandbox) X(picoruby_require)
#define DECLARE(g) void GENERATED_TMP_mrb_##g##_gem_init(mrb_state *);
#define INIT(g) GENERATED_TMP_mrb_##g##_gem_init(mrb);
GEMS(DECLARE)
void mrb_init_mrbgems(mrb_state *mrb) { GEMS(INIT) }
void mrb_final_mrbgems(mrb_state *mrb) { (void)mrb; }
const char *const prebuilt_gems[] = { NULL };
mrb_bool mrb_ro_data_p(const char *p) { extern char etext[], edata[]; return p > etext && p < edata; }
void Platform_name(char *b, size_t n) { snprintf(b, n, "test"); }
/* one task, no ticks */
void mrb_task_disable_irq(void) {}
void mrb_task_enable_irq(void) {}
uint32_t mrb_hal_task_take_pending_ticks(mrb_state *mrb) { (void)mrb; return 0; }
void mrb_hal_task_init(mrb_state *mrb) { (void)mrb; }
void mrb_hal_task_idle_cpu(mrb_state *mrb) { (void)mrb; }
void mrb_hal_task_sleep_us(mrb_state *mrb, mrb_int us) { (void)mrb; (void)us; }

static void run(const char *name, const char *src, size_t len)
{
    mrb_state *mrb = app.mrb;
    mrc_ccontext *cc = mrc_ccontext_new(mrb);
    mrc_ccontext_filename(cc, name);
    const uint8_t *s = (const uint8_t *)src;
    mrc_irep *irep = mrc_load_string_cxt(cc, &s, len);
    if (!irep) {
        printf("BAD %s does not compile\n", name);
        exit(1);
    }
    mrc_resolve_intern(cc, irep);
    mrc_ccontext_free(cc);
    struct RProc *proc = mrb_proc_new(mrb, (const mrb_irep *)irep);
    proc->c = NULL;
    mrb_value task = mrb_create_task(mrb, proc, mrb_str_new_cstr(mrb, name), mrb_nil_value(), mrb_obj_value(mrb->top_self));
    mrb_task_run(mrb);
    mrb_value r = mrb_task_value(mrb, task);
    if (mrb_obj_is_kind_of(mrb, r, mrb->eException_class)) {
        printf("BAD %s ended by an exception: %s\n", name, RSTRING_CSTR(mrb, mrb_funcall(mrb, r, "inspect", 0)));
        exit(1);
    }
}

static char *text(const char *path, size_t *len)
{
    static char b[2][1 << 17];
    static int i;
    char *t = b[i++ & 1];
    FILE *f = fopen(path, "rb");
    if (!f) exit(2);
    *len = fread(t, 1, sizeof b[0] - 1, f);
    fclose(f);
    return t;
}

int main(int argc, char **argv)
{
    /* the compiler's variables of each thread; all start as 0 */
    static char tls[1024] __attribute__((aligned(16)));
    __asm__ volatile("mv tp, %0" : : "r"(tls));
    if (argc < 4) return 2;
    setvbuf(stdout, NULL, _IOLBF, 0);
    setting = strcmp(argv[3], "-") ? argv[3] : NULL;
    app.movable = argc > 4;
    snprintf(app.filepath, sizeof app.filepath, "%s", argv[2]);
    mrb_state *mrb = app.mrb = mrb_open();
    if (!mrb || mrb->exc) return 3;
    struct RClass *t = mrb_define_module(mrb, "T");
    mrb_define_module_function(mrb, t, "say", t_say, MRB_ARGS_REQ(1));
    mrb_define_module_function(mrb, t, "read", t_read, MRB_ARGS_REQ(1));
    mrb_define_module_function(mrb, t, "file?", t_file_p, MRB_ARGS_REQ(1));
    mrb_define_module_function(mrb, t, "attach", t_attach, MRB_ARGS_NONE());
    mrb_define_module_function(mrb, t, "psram", t_psram, MRB_ARGS_REQ(1));
    mrb_define_module_function(mrb, t, "stop", t_stop, MRB_ARGS_REQ(1));
    mrb_define_module_function(mrb, t, "pool", t_pool, MRB_ARGS_NONE());
    size_t len;
    char *src = text(argv[1], &len);
    run(argv[1], src, len);
    src = text(argv[2], &len);
    fmrb_app_native_make(&app, src, len);
    run(argv[2], src, len);
    fmrb_app_native_hold(&app);
    fmrb_app_native_release(&app);
    printf("LEFT %ld\n", live);
    fflush(stdout);
    return 0;
}
