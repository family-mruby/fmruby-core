/*
 * NativeLib: calls the functions of a C library that was added later
 * (doc/native_lib/plan.md, sdk/c/fmrb_nlib.h).
 *
 *   lib = NativeLib.open(dir)       the .fnl of this CPU in dir
 *   lib.call(:name, 1, 2.0, "s")
 *   lib.close
 *
 * The code is shared by the apps and is not in this file's hands
 * (components/fmrb_nlib). What the library allocates comes from the calling
 * app's VM heap, is on a list of its NativeLib, and is freed with it: by
 * close, by the collector, or with the whole pool when the app ends. The
 * library's own code is not run for that, so none of it runs while the VM
 * collects or closes.
 *
 * While the library runs, mruby does not: no Ruby object is made, nothing
 * raises, and the collector does not run (the allocator below does not start
 * it), so the bytes of the String arguments stay where they are.
 */
#include <stdint.h>
#include <string.h>

#include <mruby.h>
#include <mruby/class.h>
#include <mruby/data.h>
#include <mruby/error.h>
#include <mruby/string.h>

#include "fmrb_app.h"
#include "fmrb_attr.h"
#include "fmrb_hal_time.h"
#include "fmrb_limits.h"
#include "fmrb_log.h"
#include "fmrb_nlib_loader.h"
#include "fmrb_printf.h"
#include "nlib_exec.h"

static const char *TAG = "nlib";

/* The bigger stack that Ruby compiles on (main/app/fmrb_compile_stack.c);
 * where there is none, this calls fn on the task's own. */
extern void mrc_run_on_compile_stack(void (*fn)(void *), void *arg);

/* Below a function of the library: the allocator with a new page for the
 * pool and its log line, and an interrupt's registers. */
#define STACK_RESERVE (3 * 1024)

#define HANDLES 32

/* In front of what the library gets; 8-byte aligned */
typedef struct block {
    struct block *next, *prev;
    size_t size;
    uintptr_t owner;                /* the NativeLib, to know a wrong free */
} block_t;
_Static_assert(sizeof(block_t) % 8 == 0, "the library's memory is 8-byte aligned");

typedef struct {
    void *p;                        /* NULL: free */
    uint32_t turn;                  /* how often the place was used */
    uint8_t kind;
} handle_t;

typedef struct {
    fmrb_nlib_code_t *code;         /* NULL: closed */
    int app;
    uint32_t serial;                /* of this open */
    block_t *blocks;
    size_t now, peak;
    handle_t handles[HANDLES];
} lib_t;

/* The library that an app is in, for the host's functions */
FMRB_EXT_RAM_BSS_ATTR static lib_t *s_running[FMRB_MAX_APPS];
FMRB_EXT_RAM_BSS_ATTR static uint32_t s_serial;

/* ---- the host's table -------------------------------------------------- */

static lib_t *running(void)
{
    const fmrb_app_task_context_t *ctx = fmrb_current();
    return ctx && ctx->app_id >= 0 && ctx->app_id < FMRB_MAX_APPS ? s_running[ctx->app_id] : NULL;
}

static void *host_alloc(size_t size)
{
    lib_t *l = running();
    if (!l || size > SIZE_MAX / 2) return NULL;
    const size_t whole = sizeof(block_t) + (size ? size : 1);
    /* Not mrb_malloc: that would collect. The first failure of a request is
     * meant for the collector, the second one adds a page to the pool where
     * pools grow (main/app/fmrb_app_grow.c). */
    block_t *b = mrb_basic_alloc_func(NULL, whole);
    if (!b) b = mrb_basic_alloc_func(NULL, whole);
    if (!b) return NULL;
    *b = (block_t){ .next = l->blocks, .size = size, .owner = (uintptr_t)l };
    if (l->blocks) l->blocks->prev = b;
    l->blocks = b;
    l->now += size;
    if (l->now > l->peak) l->peak = l->now;
    return b + 1;
}

static void unlink_block(lib_t *l, block_t *b)
{
    if (b->prev) b->prev->next = b->next;
    else l->blocks = b->next;
    if (b->next) b->next->prev = b->prev;
    l->now -= b->size;
    b->owner = 0;
    mrb_basic_alloc_func(b, 0);
}

static void host_free(void *p)
{
    lib_t *l = running();
    if (!l || !p) return;
    block_t *b = (block_t *)p - 1;
    if (b->owner != (uintptr_t)l) {
        FMRB_LOGE(TAG, "a library freed %p, which is not its memory", p);
        return;
    }
    unlink_block(l, b);
}

static void host_log(const char *text)
{
    const fmrb_app_task_context_t *ctx = fmrb_current();
    FMRB_LOGI(TAG, "[%s] %.160s", ctx ? ctx->app_name : "?", text ? text : "");
}

static int64_t host_now_us(void)
{
    return (int64_t)fmrb_hal_time_get_us();
}

static int host_stop(void)
{
    const fmrb_app_task_context_t *ctx = fmrb_current();
    return ctx && ctx->should_exit;
}

static bool stop_open(void)
{
    return host_stop() != 0;
}

static const fmrb_nlib_host_t s_host = {
    .version = FMRB_NLIB_API,
    .size = sizeof(fmrb_nlib_host_t),
    .alloc = host_alloc,
    .free = host_free,
    .log = host_log,
    .now_us = host_now_us,
    .stop = host_stop,
};

/* ---- open and close ---------------------------------------------------- */

static void close_lib(lib_t *l)
{
    if (!l->code) return;
    if (l->peak) {
        FMRB_LOGI(TAG, "closed: its memory was %u bytes at most, %u left", (unsigned)l->peak, (unsigned)l->now);
    }
    while (l->blocks) unlink_block(l, l->blocks);
    memset(l->handles, 0, sizeof(l->handles));
    fmrb_nlib_close(l->app, l->code);
    l->code = NULL;
}

static void lib_free(mrb_state *mrb, void *p)
{
    if (!p) return;
    close_lib(p);
    mrb_free(mrb, p);
}

static const struct mrb_data_type lib_type = { "NativeLib", lib_free };

static struct RClass *error_class(mrb_state *mrb, const char *name)
{
    return mrb_class_get_under(mrb, mrb_class_get(mrb, "NativeLib"), name);
}

/* The files' names; none for NLIB_CPU_NONE */
static const char *const s_cpu_names[] = {
    [NLIB_CPU_NONE] = NULL, [NLIB_CPU_ESP32P4] = "esp32p4", [NLIB_CPU_ESP32S3] = "esp32s3", [NLIB_CPU_X86_64] = "x86_64"
};

static mrb_value lib_cpu(mrb_state *mrb, mrb_value klass)
{
    (void)klass;
    const char *name = s_cpu_names[nlib_exec_cpu()];
    return name ? mrb_str_new_cstr(mrb, name) : mrb_nil_value();
}

static mrb_value lib_open(mrb_state *mrb, mrb_value klass)
{
    const char *dir;
    mrb_get_args(mrb, "z", &dir);
    const fmrb_app_task_context_t *ctx = fmrb_current();
    struct RClass *load_error = error_class(mrb, "LoadError");
    const uint16_t cpu = nlib_exec_cpu();
    if (cpu == NLIB_CPU_NONE || !ctx) mrb_raise(mrb, load_error, nlib_status_text(NLIB_NO_CPU));
    if (ctx->movable || ctx->load_mode == FMRB_LOAD_MODE_CHECKPOINT) {
        mrb_raise(mrb, load_error, "a movable app cannot have a native library: its image could not hold the code");
    }
    char path[FMRB_MAX_PATH_LEN];
    const int n = fmrb_snprintf(path, sizeof(path), "%s/%s.fnl", dir, s_cpu_names[cpu]);
    if (n < 0 || (size_t)n >= sizeof(path)) mrb_raise(mrb, load_error, "the path is too long");

    /* The object first: from the moment the code is counted, it is in here */
    struct RData *d = mrb_data_object_alloc(mrb, mrb_class_ptr(klass), NULL, &lib_type);
    lib_t *l = mrb_calloc(mrb, 1, sizeof(*l));
    d->data = l;
    l->app = ctx->app_id;
    fmrb_nlib_hold();
    l->serial = ++s_serial & 0xFFFFF;
    fmrb_nlib_release();
    const nlib_status_t s = fmrb_nlib_open(l->app, path, &s_host, stop_open, &l->code);
    if (s != NLIB_OK) mrb_raisef(mrb, load_error, "%s: %s", path, nlib_status_text(s));
    return mrb_obj_value(d);
}

static mrb_value lib_close(mrb_state *mrb, mrb_value self)
{
    lib_t *l = mrb_data_get_ptr(mrb, self, &lib_type);
    if (l) close_lib(l);
    return mrb_nil_value();
}

/* ---- handles ----------------------------------------------------------- */

/* A handle's number: the open library, the turn of the place, the place + 1 */
static mrb_int handle_number(const lib_t *l, int i)
{
    return ((mrb_int)l->serial << 32) | ((mrb_int)(l->handles[i].turn & 0xFFFFFF) << 8) | (i + 1);
}

static handle_t *find_handle(lib_t *l, mrb_int number, uint8_t kind)
{
    const int i = (int)(number & 0xFF) - 1;
    if (number <= 0 || i < 0 || i >= HANDLES) return NULL;
    handle_t *h = &l->handles[i];
    return h->p && h->kind == kind && handle_number(l, i) == number ? h : NULL;
}

/* ---- call -------------------------------------------------------------- */

typedef struct {
    lib_t *l;
    fmrb_nlib_fn fn;
    size_t need;
    fmrb_nlib_value_t arg[FMRB_NLIB_ARGS];
    fmrb_nlib_value_t result;
    const char *error;
    size_t left;                    /* of the stack */
    bool ran;
} call_t;

static void run(void *p)
{
    call_t *c = p;
    c->left = nlib_exec_stack_left();
    if (c->left < c->need) return;
    s_running[c->l->app] = c->l;
    c->ran = true;
    c->error = c->fn(c->arg, &c->result);
    s_running[c->l->app] = NULL;
}

static const fmrb_nlib_func_t *find_func(const lib_t *l, const char *name)
{
    uint32_t n;
    const fmrb_nlib_func_t *f = fmrb_nlib_funcs(l->code, &n);
    for (uint32_t i = 0; i < n; i++) {
        if (strcmp(f[i].name, name) == 0) return &f[i];
    }
    return NULL;
}

static void take_arg(mrb_state *mrb, lib_t *l, char type, uint8_t kind, mrb_value v, int at, fmrb_nlib_value_t *out)
{
    const char *want = NULL;
    switch (type) {
    case 'i':
        if (mrb_integer_p(v)) out->i = mrb_integer(v);
        else want = "Integer";
        break;
    case 'f':
        if (mrb_float_p(v)) out->f = mrb_float(v);
        else if (mrb_integer_p(v)) out->f = (double)mrb_integer(v);
        else want = "Float";
        break;
    case 's':
    case 'S':
        if (mrb_string_p(v)) {
            out->s.p = (const uint8_t *)RSTRING_PTR(v);
            out->s.n = (size_t)RSTRING_LEN(v);
        } else if (type == 's' || !mrb_nil_p(v)) {
            want = type == 's' ? "String" : "String or nil";
        }
        break;
    default: {
        if (!mrb_integer_p(v)) {
            want = "a handle (Integer)";
            break;
        }
        const handle_t *h = find_handle(l, mrb_integer(v), kind);
        if (!h) mrb_raisef(mrb, E_ARGUMENT_ERROR, "argument %d: not a handle of this kind, or it is gone", at);
        out->h = h->p;
        break;
    }
    }
    if (want) mrb_raisef(mrb, E_TYPE_ERROR, "argument %d: %s expected, %T given", at, want, v);
}

typedef struct {
    const uint8_t *p;
    size_t n;
} bytes_t;

static mrb_value make_string(mrb_state *mrb, void *p)
{
    const bytes_t *b = p;
    return mrb_str_new(mrb, (const char *)b->p, (mrb_int)b->n);
}

/* The library's memory -> a String. The memory goes back whatever happens */
static mrb_value take_string(mrb_state *mrb, lib_t *l, const fmrb_nlib_value_t *r)
{
    if (!r->s.p) return mrb_nil_value();
    block_t *b = l->blocks;
    while (b && (const uint8_t *)(b + 1) != r->s.p) b = b->next;
    if (!b || r->s.n > b->size) mrb_raise(mrb, error_class(mrb, "Error"), "the library returned bytes that are not its memory");
    bytes_t bytes = { r->s.p, r->s.n };
    mrb_bool raised = FALSE;
    const mrb_value v = mrb_protect_error(mrb, make_string, &bytes, &raised);
    unlink_block(l, b);
    if (raised) mrb_exc_raise(mrb, v);
    return v;
}

static void raise_library_error(mrb_state *mrb, const lib_t *l, const char *text)
{
    size_t n = 0;
    while (n < 160 && fmrb_nlib_in_image(l->code, text + n, 1) && text[n]) n++;
    mrb_exc_raise(mrb, mrb_exc_new(mrb, error_class(mrb, "Error"), n ? text : "the library failed", n ? n : 18));
}

static mrb_value lib_call(mrb_state *mrb, mrb_value self)
{
    lib_t *l = mrb_data_get_ptr(mrb, self, &lib_type);
    mrb_sym sym;
    const mrb_value *argv;
    mrb_int argc;
    mrb_get_args(mrb, "n*", &sym, &argv, &argc);
    if (!l || !l->code) mrb_raise(mrb, error_class(mrb, "Error"), "the library is closed");
    const fmrb_nlib_func_t *f = find_func(l, mrb_sym_name(mrb, sym));
    if (!f) mrb_raisef(mrb, E_ARGUMENT_ERROR, "the library has no function %n", sym);

    char type[FMRB_NLIB_ARGS + 1];
    uint8_t kind[FMRB_NLIB_ARGS + 1];
    const int n = nlib_types(f->types, type, kind);
    if (argc != n) mrb_raisef(mrb, E_ARGUMENT_ERROR, "%n: wrong number of arguments (given %i, expected %d)", sym, argc, n);
    call_t c = { .l = l, .fn = f->fn, .need = fmrb_nlib_stack(l->code) + STACK_RESERVE };
    for (int i = 0; i < n; i++) take_arg(mrb, l, type[i], kind[i], argv[i], i + 1, &c.arg[i]);
    /* One that is given up in this call is given once: the library would free
     * it and then use it, or free it again */
    for (int i = 0; i < n; i++) {
        for (int j = 0; type[i] == 'x' && j < n; j++) {
            if (j != i && (type[j] == 'x' || type[j] == 'h') && c.arg[j].h == c.arg[i].h) {
                mrb_raisef(mrb, E_ARGUMENT_ERROR, "%n: one handle given twice", sym);
            }
        }
    }
    int place = 0;
    if (type[n] == 'h') {

        while (place < HANDLES && l->handles[place].p) place++;
        if (place == HANDLES) mrb_raise(mrb, error_class(mrb, "Error"), "too many handles");
    }
    /* Nothing raises from here to the end of the call */
    run(&c);
    if (!c.ran) mrc_run_on_compile_stack(run, &c);

    if (!c.ran) {
        mrb_raisef(mrb, error_class(mrb, "Error"), "%n needs %d bytes of stack, and there are %d",
                   sym, (int)c.need, (int)c.left);
    }
    for (int i = 0; i < n; i++) {
        if (type[i] == 'x') find_handle(l, mrb_integer(argv[i]), kind[i])->p = NULL;
    }
    if (c.error) raise_library_error(mrb, l, c.error);
    switch (type[n]) {
    case 'i':
        return mrb_int_value(mrb, (mrb_int)c.result.i);
    case 'f':
        return mrb_float_value(mrb, c.result.f);
    case 's':
        return take_string(mrb, l, &c.result);
    case 'h':
        if (!c.result.h) return mrb_nil_value();
        l->handles[place] = (handle_t){ .p = c.result.h, .turn = l->handles[place].turn + 1, .kind = kind[n] };
        return mrb_int_value(mrb, handle_number(l, place));
    default:
        return mrb_nil_value();
    }
}

void mrb_fmrb_native_lib_init(mrb_state *mrb)
{
    struct RClass *c = mrb_define_class(mrb, "NativeLib", mrb->object_class);
    MRB_SET_INSTANCE_TT(c, MRB_TT_DATA);
    mrb_undef_class_method(mrb, c, "new");
    mrb_define_class_under(mrb, c, "LoadError", E_STANDARD_ERROR);
    mrb_define_class_under(mrb, c, "Error", E_STANDARD_ERROR);
    mrb_define_class_method(mrb, c, "open", lib_open, MRB_ARGS_REQ(1));
    mrb_define_class_method(mrb, c, "cpu", lib_cpu, MRB_ARGS_NONE());
    mrb_define_method(mrb, c, "call", lib_call, MRB_ARGS_ANY());
    mrb_define_method(mrb, c, "close", lib_close, MRB_ARGS_NONE());
}
