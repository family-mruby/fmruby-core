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

#include <string.h>

#include "esp_cache.h"
#include "esp_heap_caps.h"
#include "esp_memory_utils.h"
#include "esp_rom_crc.h"
#include <mruby.h>
#include <mruby/error.h>

#include "fmrb_app_native.h"
#include "fmrb_app_meta.h"
#include "fmrb_attr.h"
#include "fmrb_hal.h"
#include "fmrb_hal_file.h"
#include "fmrb_hal_time.h"
#include "fmrb_log.h"
#include "fmrb_mem.h"
#include "fmrb_rtos.h"
#include "fmrb_toml.h"
#include "paot_bind.h"
#include "paot_make.h"

// 1: machine code made here only. 2: for working on it, <name>.paot files too.
#define FROM_FILES (FMRB_PICO_AOT == 2)

static const char *TAG = "native";

// A line of the P4's L2 cache at most; the L1 lines are shorter.
#define CODE_LINE 128
#define MAX_PAOT_SIZE (256 * 1024)
// For one compile. Ordinary code takes 14 times its text, and a file may be
// 64 KB (MAX_SCRIPT_FILE_SIZE).
#define COMPILE_LIMIT (4 * 1024 * 1024)

// The hook of the Prism in the firmware: this task's allocations go to fn
// (lib/upstream/patch/compiler). The prototype is declared by its callers.
extern void fmrb_prism_set_scratch_allocator(void *(*fn)(void *p, size_t size));
// fmrb_compile_stack.c
extern void mrc_run_on_compile_stack(void (*fn)(void *), void *arg);

// One app's code between its script and its first instance
typedef struct {
    paot_pool pool;             // holds made.head, or nothing
    paot_made made;
    uint32_t gen;               // of the app that prepared it
    bool verify, count;         // .app.toml native
#if FROM_FILES
    uint64_t hash;              // of the .rb
    uint32_t size;
#endif
} native_t;
FMRB_EXT_RAM_BSS_ATTR static native_t s_native[FMRB_MAX_APPS];

// Write the code back to PSRAM, then drop what the instruction side holds.
static bool code_ready(void *code, size_t size)
{
    return esp_cache_msync(code, size, ESP_CACHE_MSYNC_FLAG_DIR_C2M) == ESP_OK &&
           esp_cache_msync(code, size, ESP_CACHE_MSYNC_FLAG_DIR_M2C | ESP_CACHE_MSYNC_FLAG_TYPE_INST) == ESP_OK;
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
    fmrb_app_meta_t meta;
    fmrb_app_meta_load(filepath, &meta);
    const char *v = fmrb_toml_get_string(fmrb_app_meta_table(&meta, "native"), "native", NULL);
    const bool on = !v || strcmp(v, "off") != 0;
    n->verify = v && strcmp(v, "verify") == 0;
    n->count = v && strcmp(v, "count") == 0;
    n->pool.limit = COMPILE_LIMIT;
#if FROM_FILES
    // For trying what happens when there is no memory
    const int64_t kb = fmrb_toml_get_int(fmrb_app_meta_table(&meta, "native_limit_kb"), "native_limit_kb", 0);
    if (kb > 0) n->pool.limit = (size_t)kb * 1024;
#endif
    fmrb_app_meta_free(&meta);
    return on;
}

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
    return paot_pool_realloc(&s_native[fmrb_current()->app_id].pool, p, n);
}

typedef struct {
    fmrb_app_task_context_t *ctx;
    native_t *n;
    const uint8_t *src;
    size_t len;
    paot_make_status status;
    int stack_used;
} job_t;

static void log_note(void *ud, const paot_note *t)
{
    const fmrb_app_task_context_t *ctx = ((job_t *)ud)->ctx;
    FMRB_LOGW(TAG, "[%s] line %d: %s%sstays Ruby: %s", ctx->app_name, (int)t->line,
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
    j->status = paot_make(&j->n->pool, j->src, j->len, now_us, log_note, j, &j->n->made);
    fmrb_prism_set_scratch_allocator(NULL);
    if (measure) {
        const uint8_t *q = low;
        while (q < here && *q == 0xa5) q++;
        j->stack_used = (int)(here - q) + 256;
    }
}

void fmrb_app_native_make(fmrb_app_task_context_t *ctx, const char *src, size_t len)
{
    native_t *n = &s_native[ctx->app_id];
    fmrb_app_native_release(ctx);       // nothing is left from the last app; to be sure
    n->gen = ctx->gen;
#if FROM_FILES
    n->hash = paot_hash(PAOT_HASH_INIT, src, len);
    n->size = (uint32_t)len;
    char path[FMRB_MAX_PATH_LEN];
    fmrb_file_t f = NULL;
    if (native_path(ctx->filepath, path, sizeof(path)) &&
        fmrb_hal_file_open(path, FMRB_O_RDONLY, &f) == FMRB_OK) {
        fmrb_hal_file_close(f);
        return;                         // fmrb_app_native_attach reads it
    }
#endif
    const int64_t t0 = now_us();
    const bool any = paot_any_mark((const uint8_t *)src, len);
    const int64_t searched = now_us() - t0;
    if (!any) {
        FMRB_LOGI(TAG, "[%s] no marked methods (%d us)", ctx->app_name, (int)searched);
        return;
    }
    if (ctx->movable) {
        // An image of the VM would carry addresses of code that is not in it.
        FMRB_LOGW(TAG, "[%s] marked methods stay Ruby: the app is movable", ctx->app_name);
        return;
    }
    if (!read_setting(ctx->filepath, n)) {
        FMRB_LOGI(TAG, "[%s] marked methods stay Ruby: native = \"off\"", ctx->app_name);
        return;
    }
    n->pool.fn = psram_realloc;
    n->pool.wait = wait_a_tick;
    // A flag of one byte, set by fmrb_app_kill and by a stop command
    _Static_assert(sizeof(ctx->should_exit) == 1, "the stop flag");
    n->pool.stop = (const volatile uint8_t *)&ctx->should_exit;
    n->pool.now = n->pool.peak = 0;
    n->pool.calls = 0;
    job_t j = { .ctx = ctx, .n = n, .src = (const uint8_t *)src, .len = len };
    const int64_t t1 = now_us();
    mrc_run_on_compile_stack(make_job, &j);
    const int all = (int)(now_us() - t1);
    const paot_made *m = &n->made;
    const unsigned peak = (unsigned)((n->pool.peak + 1023) / 1024);
    switch (j.status) {
    case PAOT_M_OK:
        FMRB_LOGI(TAG, "[%s] made %d methods, %d stay Ruby: search %d, prism %d, compile %d, generate %d, all %d us",
                  ctx->app_name, (int)m->methods, (int)m->refused, (int)searched, (int)m->parse_us,
                  (int)m->compile_us, (int)m->generate_us, all);
        FMRB_LOGI(TAG, "[%s] %u bytes crc %08x; memory: peak %u KB, %u allocations, %u bytes left; stack %d",
                  ctx->app_name, (unsigned)m->size, m->head ? (unsigned)esp_rom_crc32_le(0, (const uint8_t *)m->head, m->size) : 0u,
                  peak, (unsigned)n->pool.calls, (unsigned)n->pool.now, j.stack_used);
        break;
    case PAOT_M_SYNTAX:
        FMRB_LOGI(TAG, "[%s] not Ruby (%d us, peak %u KB)", ctx->app_name, all, peak);
        break;
    case PAOT_M_NOMEM:
        FMRB_LOGW(TAG, "[%s] marked methods stay Ruby: no memory to compile them (peak %u KB, limit %u KB, %u bytes left)",
                  ctx->app_name, peak, (unsigned)(n->pool.limit / 1024), (unsigned)n->pool.now);
        break;
    case PAOT_M_STOPPED:
        FMRB_LOGI(TAG, "[%s] stopped while compiling (%d us, %u bytes left)", ctx->app_name, all, (unsigned)n->pool.now);
        break;
    }
}

// ---- putting it in ---------------------------------------------------------

typedef struct {
    const uint32_t *head;       // made here
#if FROM_FILES
    const uint8_t *blob;        // or a file
    uint32_t size;
    const native_t *n;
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
    a->err = paot_load_made(mrb, a->head, &a->port, &a->replaced);
    return mrb_nil_value();
}

static void attach(fmrb_app_task_context_t *ctx, mrb_state *mrb, native_t *n, attach_t *a, const char *what)
{
    a->port = (paot_port){
        .stop = (const volatile uint8_t *)&ctx->should_exit, .log = log_line, .now_us = now_us,
        .code_align = CODE_LINE, .code_ready = code_ready, .verify = n->verify, .count = n->count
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
    }
    fmrb_sys_free((void *)a.blob);
}
#endif

void fmrb_app_native_attach(fmrb_app_task_context_t *ctx, mrb_state *mrb)
{
    native_t *n = &s_native[ctx->app_id];
    if (ctx->load_mode != FMRB_LOAD_MODE_FILE || n->gen != ctx->gen) return;
    if (n->made.head) {
        attach_t a = { .head = n->made.head };
        attach(ctx, mrb, n, &a, "the machine code");
        fmrb_app_native_release(ctx);
        return;
    }
#if FROM_FILES
    attach_file(ctx, mrb, n);
#endif
}

// ---- the app ends ----------------------------------------------------------

void fmrb_app_native_release(fmrb_app_task_context_t *ctx)
{
    native_t *n = &s_native[ctx->app_id];
    paot_pool_untake(&n->pool);
    paot_pool_free(&n->pool);
    n->made.head = NULL;
}

void fmrb_app_native_hold(fmrb_app_task_context_t *ctx)
{
    // An allocation is over in no time unless the task is kept from running;
    // then a block may be lost, which is better than a kill that never ends.
    for (int i = 0; i < 100 && !paot_pool_take(&s_native[ctx->app_id].pool); i++) wait_a_tick();
}
