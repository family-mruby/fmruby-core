// Machine code for an app's marked methods: made when the app's file is read,
// put in when its class has been defined (fmrb_app_native.h). How is the gem's
// business (lib/gems/mruby-pico-aot); this file has the parts that are this
// OS's: whose memory, which stack, and what a kill in the middle leaves.
//
// The compile's memory comes from the PSRAM heap, not from the app's pool, and
// not from the system pool either: a game of 41 KB takes 560 KB for a moment,
// more than the 500 KB of that one. What was made stays there until the app's
// first instance, and then goes into the app's own pool (PSRAM), so that every
// way an app can end gives it back with the pool.
//
// A file the app requires is made and put in when it has been run, before
// require returns: its classes are there then, and so are the constants of the
// files it required itself. Kernel#require has no place of its own for that,
// but it closes its Sandbox when the file is through, so Sandbox#close is
// wrapped, in the VMs of apps that come from a file.

#include <string.h>

#include "sdkconfig.h"
#include "soc/soc_caps.h"
#include "esp_cache.h"
#include "esp_heap_caps.h"
#include "esp_memory_utils.h"
#include "esp_rom_crc.h"
#include <mruby.h>
#include <mruby/array.h>
#include <mruby/class.h>
#include <mruby/debug.h>
#include <mruby/error.h>
#include <mruby/proc.h>
#include <mruby/string.h>
#include <mruby/variable.h>

#include "fmrb_app_native.h"
#include "fmrb_app_meta.h"
#include "fmrb_attr.h"
#include "fmrb_hal.h"
#include "fmrb_hal_file.h"
#include "fmrb_hal_time.h"
#include "fmrb_log.h"
#include "fmrb_mem.h"
#include "fmrb_printf.h"
#include "fmrb_rtos.h"
#include "fmrb_toml.h"
#include "paot_bind.h"

// The compiler writes code for this CPU. The ESP32-S3 only runs what was made
// on the PC so far (doc/pico_aot/instruction_m4a.md).
#define MAKES_CODE CONFIG_IDF_TARGET_ESP32P4
// 1: machine code made here only. 2: for working on it, <name>.paot files too.
#define FROM_FILES (FMRB_PICO_AOT == 2)

#if MAKES_CODE
#include "paot_make.h"
#endif
#if !SOC_MMU_DI_VADDR_SHARED
#include "hal/mmu_ll.h"
#endif

static const char *TAG = "native";

// A line of the P4's L2 cache at most; the L1 lines are shorter.
#define CODE_LINE 128
#define MAX_PAOT_SIZE (256 * 1024)
// For one compile. Ordinary code takes 14 times its text, and a file may be
// 64 KB (MAX_SCRIPT_FILE_SIZE).
#define COMPILE_LIMIT (4 * 1024 * 1024)

#if MAKES_CODE
// The hook of the Prism in the firmware: this task's allocations go to fn
// (lib/upstream/patch/compiler). The prototype is declared by its callers.
extern void fmrb_prism_set_scratch_allocator(void *(*fn)(void *p, size_t size));
// fmrb_compile_stack.c
extern void mrc_run_on_compile_stack(void (*fn)(void *), void *arg);

typedef struct {
    paot_pool pool;             // holds made.head, or nothing
    paot_made made;
} code_t;
#endif

typedef struct {
#if MAKES_CODE
    code_t app;                 // from the script to the app's first instance
    code_t file;                // a required file, while it is made and put in: one at a time,
                                // as a file is done with the ones it requires before that
    code_t *making;             // where Prism's memory comes from now
    mrb_func_t close;           // Sandbox#close as it was
#endif
    uint32_t gen;               // of the app that prepared it
    size_t limit;
    bool read, on;              // .app.toml native: has it been read
    bool verify, count;
#if FROM_FILES
    uint64_t hash;              // of the .rb
    uint32_t size;
#endif
} native_t;
FMRB_EXT_RAM_BSS_ATTR static native_t s_native[FMRB_MAX_APPS];

// Where the CPU runs what is written at code. The ESP32-S3 has one bus for
// data and another for instructions: the same PSRAM is at an address of each,
// by one MMU table (soc/ext_mem_defs.h). NULL: nowhere.
static void *code_runs_at(void *code, size_t size)
{
#if SOC_MMU_DI_VADDR_SHARED
    (void)size;
    return code;
#else
    if (!esp_ptr_external_ram(code) || !esp_ptr_external_ram((uint8_t *)code + size - 1)) return NULL;
    const uint32_t at = mmu_ll_laddr_to_vaddr(mmu_ll_vaddr_to_laddr((uint32_t)code), MMU_VADDR_INSTRUCTION, MMU_TARGET_PSRAM0);
    return mmu_ll_check_valid_ext_vaddr_region(0, at, size, MMU_VADDR_INSTRUCTION) ? (void *)at : NULL;
#endif
}

// Write the code back to PSRAM, then drop what the instruction side holds.
static bool code_ready(void *code, size_t size)
{
    void *runs = code_runs_at(code, size);
    if (esp_cache_msync(code, size, ESP_CACHE_MSYNC_FLAG_DIR_C2M) != ESP_OK ||
        esp_cache_msync(runs, size, ESP_CACHE_MSYNC_FLAG_DIR_M2C | ESP_CACHE_MSYNC_FLAG_TYPE_INST) != ESP_OK) return false;
#if !SOC_MMU_DI_VADDR_SHARED
    // Is it the same memory? Better to stay Ruby than to jump into something else.
    const volatile uint32_t *a = code, *b = runs;
    const size_t last = size / 4 - 1;
    if (a[0] != b[0] || a[last / 2] != b[last / 2] || a[last] != b[last]) return false;
#endif
    return true;
}

static void log_line(const char *line)
{
    fmrb_app_task_context_t *ctx = fmrb_current();
    FMRB_LOGW(TAG, "[%s] %s", ctx ? ctx->app_name : "?", line);
}

static int64_t now_us(void)
{
    return (int64_t)fmrb_hal_time_get_us();
}

#if FROM_FILES
// x.app.rb and x.rb -> x.paot
static bool native_path(const char *rb, char *out, size_t cap)
{
    size_t n = strlen(rb);
    if (n < 4 || strcmp(rb + n - 3, ".rb") != 0) return false;
    n -= 3;
    if (n > 4 && memcmp(rb + n - 4, ".app", 4) == 0) n -= 4;
    if (n + sizeof(".paot") > cap) return false;
    memcpy(out, rb, n);
    memcpy(out + n, ".paot", sizeof(".paot"));
    return true;
}

// The whole file, or NULL when it is not there or cannot be read
static uint8_t *read_file(const char *path, uint32_t *size)
{
    fmrb_file_t f = NULL;
    if (fmrb_hal_file_open(path, FMRB_O_RDONLY, &f) != FMRB_OK) return NULL;
    uint8_t *b = NULL;
    size_t got = 0;
    if (fmrb_hal_file_size(f, size) == FMRB_OK && *size > 0 && *size <= MAX_PAOT_SIZE) {
        b = fmrb_sys_malloc(*size);
        if (b && (fmrb_hal_file_read(f, b, *size, &got) != FMRB_OK || got != *size)) {
            fmrb_sys_free(b);
            b = NULL;
        }
    }
    fmrb_hal_file_close(f);
    return b;
}
#endif

// .app.toml native = "verify" | "count" | "off" (anything else, or none: on).
// Not inlined: its frame is gone when the compile starts.
static __attribute__((noinline)) bool read_setting(const char *filepath, native_t *n)
{
    if (n->read) return n->on;
    fmrb_app_meta_t meta;
    fmrb_app_meta_load(filepath, &meta);
    const char *v = fmrb_toml_get_string(fmrb_app_meta_table(&meta, "native"), "native", NULL);
    n->read = true;
    n->on = !v || strcmp(v, "off") != 0;
    n->verify = v && strcmp(v, "verify") == 0;
    n->count = v && strcmp(v, "count") == 0;
#if MAKES_CODE
    n->limit = COMPILE_LIMIT;
#endif
#if MAKES_CODE && FROM_FILES
    // For trying what happens when there is no memory
    const int64_t kb = fmrb_toml_get_int(fmrb_app_meta_table(&meta, "native_limit_kb"), "native_limit_kb", 0);
    if (kb > 0) n->limit = (size_t)kb * 1024;
#endif
    fmrb_app_meta_free(&meta);
    return n->on;
}

#if MAKES_CODE
// ---- making it -------------------------------------------------------------

static void *psram_realloc(void *ud, void *p, size_t n)
{
    (void)ud;
    if (n) return heap_caps_realloc(p, n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    heap_caps_free(p);
    return NULL;
}

static void wait_a_tick(void)
{
    fmrb_task_delay(1);
}

static void *prism_realloc(void *p, size_t n)
{
    return paot_pool_realloc(&s_native[fmrb_current()->app_id].making->pool, p, n);
}

typedef struct {
    fmrb_app_task_context_t *ctx;
    code_t *k;
    const char *file;           // "" for the app's own, or "rr_map.rb "
    const uint8_t *src;
    size_t len;
    paot_consts consts;
    paot_make_status status;
    int stack_used;
} job_t;

static void log_note(void *ud, const paot_note *t)
{
    const job_t *j = ud;
    FMRB_LOGW(TAG, "[%s] %sline %d: %s%sstays Ruby: %s", j->ctx->app_name, j->file, (int)t->line,
              t->method ? t->method : "", t->method ? " " : "", t->text);
}

// On the compile stack. Nothing here is reached by a jump: paot_make returns.
static void make_job(void *p)
{
    job_t *j = p;
    // Above the end of the stack, where FreeRTOS has a watchpoint: a write
    // there is a crash (CONFIG_FREERTOS_WATCHPOINT_END_OF_STACK)
    uint8_t *const low = (uint8_t *)pxTaskGetStackStart(NULL) + 128;
    uint8_t *const here = (uint8_t *)__builtin_frame_address(0) - 256;
    // Not on the task's own stack (there was no compile stack)
    const bool measure = esp_ptr_external_ram(low);
    if (measure) memset(low, 0xa5, here - low);
    fmrb_prism_set_scratch_allocator(prism_realloc);
    j->status = paot_make(&j->k->pool, j->src, j->len, &j->consts, now_us, log_note, j, &j->k->made);
    fmrb_prism_set_scratch_allocator(NULL);
    if (measure) {
        const uint8_t *q = low;
        while (q < here && *q == 0xa5) q++;
        j->stack_used = (int)(here - q) + 256;
    }
}

// Machine code for one file into k, when there is a mark in it. file: see job_t
static void make(fmrb_app_task_context_t *ctx, native_t *n, code_t *k, const char *file, const char *src, size_t len)
{
    const int64_t t0 = now_us();
    const bool any = paot_any_mark((const uint8_t *)src, len);
    const int64_t searched = now_us() - t0;
    if (!any) {
        FMRB_LOGI(TAG, "[%s] %sno marked methods (%d us)", ctx->app_name, file, (int)searched);
        return;
    }
    if (ctx->movable) {
        // An image of the VM would carry addresses of code that is not in it.
        FMRB_LOGW(TAG, "[%s] %smarked methods stay Ruby: the app is movable", ctx->app_name, file);
        return;
    }
    if (!read_setting(ctx->filepath, n)) {
        FMRB_LOGI(TAG, "[%s] %smarked methods stay Ruby: native = \"off\"", ctx->app_name, file);
        return;
    }
    k->pool.fn = psram_realloc;
    k->pool.wait = wait_a_tick;
    k->pool.limit = n->limit;
    // A flag of one byte, set by fmrb_app_kill and by a stop command
    _Static_assert(sizeof(ctx->should_exit) == 1, "the stop flag");
    k->pool.stop = (const volatile uint8_t *)&ctx->should_exit;
    k->pool.now = k->pool.peak = 0;
    k->pool.calls = 0;
    job_t j = { .ctx = ctx, .k = k, .file = file, .src = (const uint8_t *)src, .len = len };
    paot_vm_consts(ctx->mrb, k == &n->file, &j.consts);
    n->making = k;
    const int64_t t1 = now_us();
    mrc_run_on_compile_stack(make_job, &j);
    const int all = (int)(now_us() - t1);
    const paot_made *m = &k->made;
    const unsigned peak = (unsigned)((k->pool.peak + 1023) / 1024);
    switch (j.status) {
    case PAOT_M_OK:
        FMRB_LOGI(TAG, "[%s] %smade %d methods, %d stay Ruby: search %d, prism %d, compile %d, generate %d, all %d us",
                  ctx->app_name, file, (int)m->methods, (int)m->refused, (int)searched, (int)m->parse_us,
                  (int)m->compile_us, (int)m->generate_us, all);
        FMRB_LOGI(TAG, "[%s] %s%u bytes crc %08x; memory: peak %u KB, %u allocations, %u bytes left; stack %d",
                  ctx->app_name, file, (unsigned)m->size, m->head ? (unsigned)esp_rom_crc32_le(0, (const uint8_t *)m->head, m->size) : 0u,
                  peak, (unsigned)k->pool.calls, (unsigned)k->pool.now, j.stack_used);
        break;
    case PAOT_M_SYNTAX:
        FMRB_LOGI(TAG, "[%s] %snot Ruby (%d us, peak %u KB)", ctx->app_name, file, all, peak);
        break;
    case PAOT_M_NOMEM:
        FMRB_LOGW(TAG, "[%s] %smarked methods stay Ruby: no memory to compile them (peak %u KB, limit %u KB, %u bytes left)",
                  ctx->app_name, file, peak, (unsigned)(k->pool.limit / 1024), (unsigned)k->pool.now);
        break;
    case PAOT_M_STOPPED:
        FMRB_LOGI(TAG, "[%s] %sstopped while compiling (%d us, %u bytes left)", ctx->app_name, file, all, (unsigned)k->pool.now);
        break;
    }
}

static void watch_requires(fmrb_app_task_context_t *ctx, native_t *n);
#endif

void fmrb_app_native_make(fmrb_app_task_context_t *ctx, const char *src, size_t len)
{
    native_t *n = &s_native[ctx->app_id];
    fmrb_app_native_release(ctx);       // nothing is left from the last app; to be sure
    n->gen = ctx->gen;
    n->read = false;
#if MAKES_CODE
    watch_requires(ctx, n);
#endif
#if FROM_FILES
    n->hash = paot_hash(PAOT_HASH_INIT, src, len);
    n->size = (uint32_t)len;
#endif
#if MAKES_CODE && FROM_FILES
    char path[FMRB_MAX_PATH_LEN];
    fmrb_file_t f = NULL;
    if (native_path(ctx->filepath, path, sizeof(path)) &&
        fmrb_hal_file_open(path, FMRB_O_RDONLY, &f) == FMRB_OK) {
        fmrb_hal_file_close(f);
        return;                         // fmrb_app_native_attach reads it
    }
#endif
#if MAKES_CODE
    make(ctx, n, &n->app, "", src, len);
#endif
}

// ---- putting it in ---------------------------------------------------------

typedef struct {
    const uint32_t *head;       // made here
#if FROM_FILES
    const uint8_t *blob;        // or a file
    uint32_t size;
    const native_t *n;
#endif
#if FMRB_PICO_AOT_FLASH_UNIT
    const paot_unit_desc *unit; // or in the firmware
#endif
    paot_port port;
    paot_blob_error err;
    int replaced;
} attach_t;

static mrb_value attach_body(mrb_state *mrb, void *p)
{
    attach_t *a = p;
#if FROM_FILES
    if (a->blob) {
        a->err = paot_load_blob(mrb, a->blob, a->size, a->n->hash, a->n->size, &a->port, &a->replaced);
        return mrb_nil_value();
    }
#endif
#if FMRB_PICO_AOT_FLASH_UNIT
    if (a->unit) {
        a->replaced = paot_attach(mrb, a->unit, &a->port);
        return mrb_nil_value();
    }
#endif
    a->err = paot_load_made(mrb, a->head, &a->port, &a->replaced);
    return mrb_nil_value();
}

static void attach(fmrb_app_task_context_t *ctx, mrb_state *mrb, native_t *n, attach_t *a, const char *what)
{
    a->port = (paot_port){
        .stop = (const volatile uint8_t *)&ctx->should_exit, .log = log_line, .now_us = now_us,
        .code_align = CODE_LINE, .code_runs_at = code_runs_at, .code_ready = code_ready,
        .verify = n->verify, .count = n->count
    };
    mrb_bool raised = FALSE;
    const int64_t t0 = now_us();
    mrb_protect_error(mrb, attach_body, a, &raised);
    if (raised || a->err != PAOT_B_OK) {
        FMRB_LOGW(TAG, "[%s] %s is not used: %s", ctx->app_name, what,
                  raised ? "no memory in the app's pool" : paot_blob_error_text(a->err));
    } else {
        FMRB_LOGI(TAG, "[%s] %s: %d methods are native%s (attach %d us)", ctx->app_name, what, a->replaced,
                  n->verify ? ", verifying" : n->count ? ", counting" : "", (int)(now_us() - t0));
    }
}

#if FROM_FILES
static void attach_file(fmrb_app_task_context_t *ctx, mrb_state *mrb, native_t *n)
{
    char path[FMRB_MAX_PATH_LEN];
    if (!native_path(ctx->filepath, path, sizeof(path))) return;
    attach_t a = { .n = n };
    a.blob = read_file(path, &a.size);
    if (!a.blob) return;
    if (ctx->movable) {
        FMRB_LOGW(TAG, "[%s] %s is not used: the app is movable", ctx->app_name, path);
    } else if (read_setting(ctx->filepath, n)) {
        attach(ctx, mrb, n, &a, path);
#if FMRB_PICO_AOT_FLASH_UNIT
        // The same code in flash, to compare the two (tools/pico_aot_s3)
        extern const paot_unit_desc paot_unit;
        attach_t f = { .unit = &paot_unit };
        attach(ctx, mrb, n, &f, "the code in flash");
#endif
    }
    fmrb_sys_free((void *)a.blob);
}
#endif

#if MAKES_CODE
// By the app itself: when a kill has just asked for the pool, this waits for it
static void drop(code_t *k)
{
    paot_pool_free(&k->pool);
    k->made.head = NULL;
}

#endif

void fmrb_app_native_attach(fmrb_app_task_context_t *ctx, mrb_state *mrb)
{
    native_t *n = &s_native[ctx->app_id];
    if (ctx->load_mode != FMRB_LOAD_MODE_FILE || n->gen != ctx->gen) return;
#if MAKES_CODE
    if (n->app.made.head) {
        attach_t a = { .head = n->app.made.head };
        attach(ctx, mrb, n, &a, "the machine code");
        drop(&n->app);
        return;
    }
#endif
#if FROM_FILES
    attach_file(ctx, mrb, n);
#endif
}

#if MAKES_CODE
// ---- required files --------------------------------------------------------

// Nothing here may raise: it would come out of require.

static mrb_value get_iv(mrb_state *mrb, mrb_value obj, const char *name)
{
    const mrb_sym s = mrb_intern_check_cstr(mrb, name);
    return s ? mrb_iv_get(mrb, obj, s) : mrb_nil_value();
}

// Is path in the Array of Strings $name
static bool listed(mrb_state *mrb, const char *name, const char *path)
{
    const mrb_sym s = mrb_intern_check_cstr(mrb, name);
    const mrb_value list = s ? mrb_gv_get(mrb, s) : mrb_nil_value();
    if (!mrb_array_p(list)) return false;
    const size_t len = strlen(path);
    for (mrb_int i = RARRAY_LEN(list) - 1; i >= 0; i--) {
        const mrb_value v = RARRAY_PTR(list)[i];
        if (mrb_string_p(v) && (size_t)RSTRING_LEN(v) == len && memcmp(RSTRING_PTR(v), path, len) == 0) return true;
    }
    return false;
}

// The path of the .rb that `require` has just run in this Sandbox, or NULL:
// it raised, or is no such file, or was not run by `require`. What tells is
// what Kernel#require has at that moment: the path is still among those being
// loaded, and already among the loaded ones.
static const char *required_path(mrb_state *mrb, mrb_value sandbox)
{
    const mrb_value proc = get_iv(mrb, sandbox, "__irep_proc__");
    if (mrb_type(proc) != MRB_TT_PROC || MRB_PROC_CFUNC_P(mrb_proc_ptr(proc))) return NULL;
    const char *path = mrb_debug_get_filename(mrb, mrb_proc_ptr(proc)->body.irep, 0);
    return path && listed(mrb, "$__require_loading", path) && listed(mrb, "$LOADED_FEATURES", path) ? path : NULL;
}

static void make_required(fmrb_app_task_context_t *ctx, native_t *n, mrb_value sandbox)
{
    mrb_state *mrb = ctx->mrb;
    const char *path = required_path(mrb, sandbox);
    const mrb_value src = get_iv(mrb, sandbox, "@code");
    if (!path || !mrb_string_p(src) || (RSTRING_LEN(src) >= 4 && memcmp(RSTRING_PTR(src), "RITE", 4) == 0)) return;
    const char *slash = strrchr(path, '/');
    char file[40];
    fmrb_snprintf(file, sizeof(file), "%.38s ", slash ? slash + 1 : path);
    make(ctx, n, &n->file, file, RSTRING_PTR(src), (size_t)RSTRING_LEN(src));
    if (n->file.made.head) {
        attach_t a = { .head = n->file.made.head };
        file[strlen(file) - 1] = '\0';
        attach(ctx, mrb, n, &a, file);
    }
    drop(&n->file);
}

static mrb_value sandbox_close(mrb_state *mrb, mrb_value self)
{
    fmrb_app_task_context_t *ctx = fmrb_current();
    native_t *n = &s_native[ctx->app_id];
    const mrb_value r = n->close(mrb, self);
    if (ctx->mrb == mrb && n->gen == ctx->gen) make_required(ctx, n, self);
    return r;
}

static mrb_value wrap_close(mrb_state *mrb, void *p)
{
    native_t *n = p;
    if (!mrb_class_defined(mrb, "Sandbox")) return mrb_nil_value();
    struct RClass *own = mrb_class_get(mrb, "Sandbox"), *c = own;
    const mrb_method_t m = mrb_method_search_vm(mrb, &c, mrb_intern_lit(mrb, "close"));
    if (MRB_METHOD_UNDEF_P(m) || !MRB_METHOD_CFUNC_P(m)) return mrb_nil_value();
    n->close = MRB_METHOD_CFUNC(m);
    mrb_define_method(mrb, own, "close", sandbox_close, MRB_ARGS_NONE());
    return mrb_true_value();
}

static void watch_requires(fmrb_app_task_context_t *ctx, native_t *n)
{
    mrb_bool raised = FALSE;
    const mrb_value ok = mrb_protect_error(ctx->mrb, wrap_close, n, &raised);
    if (raised || !mrb_true_p(ok)) FMRB_LOGW(TAG, "[%s] marked methods of required files stay Ruby", ctx->app_name);
}

#endif

// ---- the app ends ----------------------------------------------------------

void fmrb_app_native_release(fmrb_app_task_context_t *ctx)
{
#if MAKES_CODE
    native_t *n = &s_native[ctx->app_id];
    paot_pool_untake(&n->app.pool);
    paot_pool_untake(&n->file.pool);
    drop(&n->app);
    drop(&n->file);
#else
    (void)ctx;
#endif
}

void fmrb_app_native_hold(fmrb_app_task_context_t *ctx)
{
#if MAKES_CODE
    // An allocation is over in no time unless the task is kept from running;
    // then a block may be lost, which is better than a kill that never ends.
    native_t *n = &s_native[ctx->app_id];
    for (int i = 0; i < 100 && !(paot_pool_take(&n->app.pool) & paot_pool_take(&n->file.pool)); i++) wait_a_tick();
#else
    (void)ctx;
#endif
}
