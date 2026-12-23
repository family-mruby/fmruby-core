// Machine code for an app's marked methods: finds, reads and attaches the
// .paot of an app (fmrb_app_native.h). What is done with it is the gem's
// (lib/gems/mruby-pico-aot/src); this file has the parts that are this OS's.
//
// The code lives in the app's own memory pool (PSRAM), so every way an app
// can end gives it back with the pool.

#include <string.h>

#include "esp_cache.h"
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
#include "fmrb_toml.h"
#include "paot_bind.h"

static const char *TAG = "native";

// A line of the P4's L2 cache at most; the L1 lines are shorter.
#define CODE_LINE 128
#define MAX_PAOT_SIZE (256 * 1024)

// What each app's file was, noted when it was compiled
typedef struct {
    uint64_t hash;
    uint32_t size;
    uint32_t gen;
} source_t;
FMRB_EXT_RAM_BSS_ATTR static source_t s_source[FMRB_MAX_APPS];

void fmrb_app_native_note_source(fmrb_app_task_context_t *ctx, const char *src, size_t len)
{
    source_t *s = &s_source[ctx->app_id];
    s->hash = paot_hash(PAOT_HASH_INIT, src, len);
    s->size = (uint32_t)len;
    s->gen = ctx->gen;
}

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

typedef struct {
    const uint8_t *blob;
    uint32_t size;
    const source_t *src;
    paot_port port;
    paot_blob_error err;
    int replaced;
} attach_t;

static mrb_value attach_body(mrb_state *mrb, void *p)
{
    attach_t *a = p;
    a->err = paot_load_blob(mrb, a->blob, a->size, a->src->hash, a->src->size, &a->port, &a->replaced);
    return mrb_nil_value();
}

// .app.toml native = "verify" | "count" | "off" (anything else, or none: on).
// Not inlined: its frame is gone when the file is read.
static __attribute__((noinline)) bool read_setting(const char *filepath, paot_port *port)
{
    fmrb_app_meta_t meta;
    fmrb_app_meta_load(filepath, &meta);
    const char *v = fmrb_toml_get_string(fmrb_app_meta_table(&meta, "native"), "native", NULL);
    const bool on = !v || strcmp(v, "off") != 0;
    port->verify = v && strcmp(v, "verify") == 0;
    port->count = v && strcmp(v, "count") == 0;
    fmrb_app_meta_free(&meta);
    return on;
}

void fmrb_app_native_attach(fmrb_app_task_context_t *ctx, mrb_state *mrb)
{
    const source_t *src = &s_source[ctx->app_id];
    if (ctx->load_mode != FMRB_LOAD_MODE_FILE || src->gen != ctx->gen) return;
    char path[FMRB_MAX_PATH_LEN];
    if (!native_path(ctx->filepath, path, sizeof(path))) return;
    attach_t a = { .src = src };
    a.blob = read_file(path, &a.size);
    if (!a.blob) return;
    if (ctx->movable) {
        // An image of the VM would carry addresses of code that is not in it.
        FMRB_LOGW(TAG, "[%s] %s is not used: the app is movable", ctx->app_name, path);
    } else if (read_setting(ctx->filepath, &a.port)) {
        // A flag of one byte, set by fmrb_app_kill and by a stop command
        _Static_assert(sizeof(ctx->should_exit) == 1, "the stop flag");
        a.port.stop = (const volatile uint8_t *)&ctx->should_exit;
        a.port.log = log_line;
        a.port.now_us = now_us;
        a.port.code_align = CODE_LINE;
        a.port.code_ready = code_ready;
        mrb_bool raised = FALSE;
        const int64_t t0 = now_us();
        mrb_protect_error(mrb, attach_body, &a, &raised);
        if (raised || a.err != PAOT_B_OK) {
            FMRB_LOGW(TAG, "[%s] %s is not used: %s", ctx->app_name, path,
                      raised ? "no memory" : paot_blob_error_text(a.err));
        } else {
            FMRB_LOGI(TAG, "[%s] %s: %d methods are native%s (%u bytes, %d us)", ctx->app_name, path, a.replaced,
                      a.port.verify ? ", verifying" : a.port.count ? ", counting" : "",
                      (unsigned)a.size, (int)(now_us() - t0));
        }
    }
    fmrb_sys_free((void *)a.blob);
}
