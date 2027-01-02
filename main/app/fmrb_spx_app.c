/**
 * @file fmrb_spx_app.c
 * @brief Implementation of the Spinel FmrbApp FFI shim (fmrb_spx_app.h).
 *
 * Each function reproduces the body of the matching mruby FmrbApp method
 * (lib/gems/picoruby-fmrb-app/ports/esp32/app.c) minus the mruby plumbing,
 * packing structured results into fixed little-endian :binstr records.
 */
#include "fmrb_spx_app.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include <sys/time.h>
#include "fmrb_app.h"
#include "fmrb_app_layout.h"
#include "fmrb_app_uart.h"
#include "fmrb_gfx.h"
#include "fmrb_app_canvas.h"
#include "fmrb_err.h"
#include "fmrb_log.h"
#include "fmrb_msg.h"
#include "fmrb_msg_payload.h"
#include "fmrb_file_transfer_msg.h"
#include "fmrb_mem.h"
#include "fmrb_spinel_host.h"
#include "fmrb_rtos.h"
#include "fmrb_hal.h"
#include "fmrb_app_meta.h"
#include "fmrb_tmpfs.h"
/* estalloc stats, as declared in main/app/fmrb_app.c. */
extern int mrb_get_estalloc_stats(void *est_ptr, size_t *total, size_t *used,
                                  size_t *free, int32_t *frag);
#include "fmrb_hal_time.h"
#include "fmrb_task_config.h"
#include "fmrb_kernel.h"
#include "host_task.h"
#include "usb_task.h"
#include "status_led.h"
#include "fmrb_platform_sys.h"
#include "fmrb_clipboard.h"
#include "fmrb_remote_guard.h"
#include "fmrb_gen/fmrb_boundary.h"
#include "fmrb_gen/fmrb_spx_records.h"

#ifdef CONFIG_IDF_TARGET_LINUX
#include <sys/sysinfo.h>
#include <unistd.h>
#else
#include "esp_heap_caps.h"
#include "esp_system.h"
#include "hw_proxy.h"
#endif

// Placement for this file's FFI return buffers (records handed back to the
// Spinel program). On ESP32 they go to PSRAM: each is written once and read
// once per call by the calling task, never by an ISR or DMA, so the slower
// memory costs nothing, and internal DRAM is the scarce resource here.
// On the Linux build they are plain BSS. Same shape as FMRB_DBG_BSS_ATTR.
#include "fmrb_attr.h"
#define FMRB_SPX_BSS_ATTR FMRB_EXT_RAM_BSS_ATTR

#include "fmrb_sysinfo.h"
#if !defined(CONFIG_IDF_TARGET_LINUX)
#include "ble_task.h"
#if defined(CONFIG_IDF_TARGET_ESP32P4)
#include "c6_link.h"
#endif
#ifdef FMRB_C6_UPDATER
#include "c6_update.h"
#endif
#endif

static const char *TAG = "spxapp";

/* The current instance's :binstr length (runtime sp_ctx.c; the host C
   cannot include sp_ctx.h, so it is declared here). */
int *sp_ctx_ffi_bin_len(void);

/* Little-endian store helpers. */
static inline void put_u16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)(v & 0xFF); p[1] = (uint8_t)(v >> 8); }

/* Copy a NUL-terminated string into a fixed-width NUL-padded field. */
static void pack_name(uint8_t *dst, int width, const char *src)
{
    memset(dst, 0, (size_t)width);
    if (src) {
        size_t n = strnlen(src, (size_t)width);
        memcpy(dst, src, n);
    }
}

/* ---- instance lifecycle ------------------------------------------------- */

const char *fmrb_spx_app_init(void)
{
    FMRB_SPX_BSS_ATTR static uint8_t buf[FMRB_SPX_APP_INIT_RECORD_SIZE];
    *sp_ctx_ffi_bin_len() = 0;

    fmrb_app_task_context_t *ctx = fmrb_current();
    if (!ctx) {
        FMRB_LOGE(TAG, "_init: no task context");
        return "";
    }
    /* Logged before the first canvas request goes out: on ESP32-P4 the desktop
       stopped being heard from between SystemDesktopApp.new and its first draw,
       and the canvas call blocks on an ACK, so it matters whether we got here
       with sane geometry. */
    FMRB_LOGI(TAG, "_init: app=%s id=%d %dx%d at (%d,%d) fs=%d headless=%d",
              ctx->app_name, (int)ctx->app_id,
              (int)ctx->window_width, (int)ctx->window_height,
              (int)ctx->window_pos_x, (int)ctx->window_pos_y,
              (int)ctx->fullscreen, (int)ctx->headless);

    memset(buf, 0, sizeof(buf));
    pack_name(buf + 0, 32, ctx->app_name);
    buf[32] = ctx->fullscreen ? 1 : 0;
    buf[33] = (!ctx->fullscreen && ctx->rounded_corners) ? 1 : 0;
#ifdef CONFIG_IDF_TARGET_LINUX
    buf[34] = 0;  /* platform: linux */
#else
    buf[34] = 1;  /* platform: esp32 */
#endif
    buf[35] = ctx->headless ? 1 : 0;
    buf[50] = ctx->resizable ? 1 : 0;
    buf[51] = ctx->frameless ? 1 : 0;
    put_u16(buf + 36, ctx->window_width);
    put_u16(buf + 38, ctx->window_height);
    put_u16(buf + 40, ctx->window_pos_x);
    put_u16(buf + 42, ctx->window_pos_y);

    fmrb_canvas_handle_t canvas_id = FMRB_CANVAS_SCREEN;
    fmrb_canvas_handle_t bg_id = FMRB_CANVAS_SCREEN;
    if (fmrb_app_canvas_init(ctx, &canvas_id, &bg_id) != FMRB_OK) {
        return "";
    }
    uint8_t has_canvas = (canvas_id != FMRB_CANVAS_SCREEN) ? 1 : 0;
    uint8_t has_bg = (bg_id != FMRB_CANVAS_SCREEN) ? 1 : 0;
    if (has_canvas) {
        put_u16(buf + 46, (uint16_t)canvas_id);
    }
    if (has_bg) {
        put_u16(buf + 48, (uint16_t)bg_id);
    }
    buf[44] = has_canvas;
    buf[45] = has_bg;

    *sp_ctx_ffi_bin_len() = FMRB_SPX_APP_INIT_RECORD_SIZE;
    return (const char *)buf;
}

const char *fmrb_spx_app_recv_message(int timeout_ms, int *type, int *src_pid)
{
    FMRB_SPX_BSS_ATTR static uint8_t payload[FMRB_MAX_MSG_PAYLOAD_SIZE];
    if (type) *type = -1;
    if (src_pid) *src_pid = -1;
    *sp_ctx_ffi_bin_len() = 0;

    fmrb_app_task_context_t *ctx = fmrb_current();
    if (!ctx) {
        return "";
    }
    /* A full collection asked for from outside (the debug server's "gc"). The
       program is between statements here: the call is the first one of the
       base's _poll_message, with nothing but its frame's rooted locals live. */
    uint32_t gc_seq;
    if (fmrb_app_gc_take(ctx, &gc_seq)) {
        fmrb_spinel_gc_full();
        fmrb_app_gc_finish(ctx, gc_seq);
    }
    fmrb_msg_t msg;
    fmrb_err_t ret = fmrb_msg_receive(ctx->app_id, &msg,
                                      (uint32_t)(timeout_ms < 0 ? 0 : timeout_ms));
    if (ret != FMRB_OK) {
        return "";
    }
    uint32_t n = msg.size;
    if (n > sizeof(payload)) n = sizeof(payload);
    memcpy(payload, msg.data, n);
    if (type) *type = (int)msg.type;
    if (src_pid) *src_pid = (int)msg.src_pid;
    *sp_ctx_ffi_bin_len() = (int)n;
    return (const char *)payload;
}

int fmrb_spx_app_cleanup(void)
{
    fmrb_app_task_context_t *ctx = fmrb_current();
    if (!ctx) {
        return 0;
    }
    FMRB_LOGI(TAG, "_cleanup: app_id=%d, name=%s", ctx->app_id, ctx->app_name);

    fmrb_app_canvas_release_all(ctx);
    fmrb_msg_delete_queue(ctx->app_id);

    fmrb_uart_release_owner((void *)fmrb_task_get_current());
#ifndef CONFIG_IDF_TARGET_LINUX
    hw_proxy_release_resources((hw_proxy_task_handle_t)fmrb_task_get_current());
#endif
    return 0;
}

int fmrb_spx_app_send_message(int dest_pid, int msg_type, const char *data, int len)
{
    if (!data || len < 0 || len > FMRB_MAX_MSG_PAYLOAD_SIZE) {
        return FMRB_SPX_ERR_RANGE;
    }
    if (dest_pid < 0 || dest_pid > 255) {
        return FMRB_SPX_ERR_RANGE;
    }
    fmrb_app_task_context_t *ctx = fmrb_current();
    if (!ctx) {
        return FMRB_SPX_ERR;
    }
    fmrb_msg_t msg = {
        .type = (fmrb_msg_type_t)msg_type,
        .src_pid = ctx->app_id,
        .size = (uint32_t)len,
    };
    memcpy(msg.data, data, (size_t)len);
    return fmrb_msg_send((fmrb_proc_id_t)dest_pid, &msg, 1000) == FMRB_OK ? 1 : 0;
}

/* FmrbApp._set_hit_shape: this app's hit shape (layout in fmrb_app.h), len 0
 * withdraws it. 1 ok, 0 malformed or too long. doc/frameless_window/ W3b. */
int fmrb_spx_app_set_hit_shape(const char *data, int len)
{
    fmrb_app_task_context_t *ctx = fmrb_current();
    if (!ctx || len < 0) return 0;
    return fmrb_app_set_hit_shape((uint8_t)ctx->app_id, (const uint8_t *)data,
                                  (size_t)len) == FMRB_OK ? 1 : 0;
}

int fmrb_spx_app_max_button_draw(void)
{
    fmrb_app_max_button_draw();
    return 0;
}

int fmrb_spx_app_max_button_event(int down, int wx, int wy)
{
    fmrb_app_max_button_event(down != 0, wx, wy);
    return 0;
}

int fmrb_spx_app_max_button_refresh(void)
{
    fmrb_app_max_button_refresh();
    return 0;
}

/* FmrbApp._hit_sprite_place: a hit-marked sprite moved or was shown/hidden.
 * 1 when the shape has an entry for it. */
int fmrb_spx_app_hit_sprite_place(int sprite_id, int x, int y, int visible)
{
    fmrb_app_task_context_t *ctx = fmrb_current();
    if (!ctx || sprite_id <= 0 || sprite_id > 0xFFFF) return 0;
    return fmrb_app_hit_shape_place_sprite((uint8_t)ctx->app_id, (uint16_t)sprite_id,
                                           (int16_t)x, (int16_t)y, visible != 0) ? 1 : 0;
}

int fmrb_spx_app_set_window_param(int which, int value)
{
    fmrb_app_task_context_t *ctx = fmrb_current();
    if (!ctx) {
        return FMRB_SPX_ERR;
    }
    if (which == 0) {
        ctx->window_pos_x = (uint16_t)value;
    } else if (which == 1) {
        ctx->window_pos_y = (uint16_t)value;
    } else {
        return FMRB_SPX_ERR_RANGE;
    }
    fmrb_app_window_moved();
    return 0;
}

int fmrb_spx_app_is_file_app(void)
{
    fmrb_app_task_context_t *ctx = fmrb_current();
    if (!ctx) {
        return 0;
    }
    return ctx->load_mode == FMRB_LOAD_MODE_FILE ? 1 : 0;
}

int fmrb_spx_app_create_canvas(int w, int h, int z_offset, int use_transparent, int transparent_color)
{
    fmrb_app_task_context_t *ctx = fmrb_current();
    if (!ctx) {
        return FMRB_SPX_ERR;
    }
    if (w <= 0 || h <= 0 || w > 4096 || h > 4096) {
        return FMRB_SPX_ERR_RANGE;
    }
    fmrb_canvas_handle_t canvas_id = FMRB_CANVAS_SCREEN;
    if (fmrb_app_canvas_create_extra(ctx, (uint16_t)w, (uint16_t)h,
                                     (int16_t)z_offset, use_transparent != 0,
                                     (uint8_t)transparent_color,
                                     &canvas_id) != FMRB_OK) {
        return FMRB_SPX_ERR;
    }
    return (int)canvas_id;
}

int fmrb_spx_app_delete_canvas(int canvas_id)
{
    fmrb_app_task_context_t *ctx = fmrb_current();
    if (!ctx) {
        return FMRB_SPX_ERR;
    }
    if (fmrb_app_canvas_delete_extra(ctx, (fmrb_canvas_handle_t)canvas_id) != FMRB_OK) {
        return FMRB_SPX_ERR_RANGE;  /* not an extra canvas of this app */
    }
    return 0;
}

int fmrb_spx_app_mark_expected_stop(void)
{
    fmrb_app_task_context_t *ctx = fmrb_current();
    if (ctx) {
        ctx->expected_stop = true;
    }
    return 0;
}

/* ---- class: process / memory info --------------------------------------- */

const char *fmrb_spx_app_ps(void)
{
    FMRB_SPX_BSS_ATTR static fmrb_spx_app_ps_t buf[FMRB_MAX_APPS];
    *sp_ctx_ffi_bin_len() = 0;

    fmrb_app_info_t list[FMRB_MAX_APPS];
    int32_t count = fmrb_app_ps(list, FMRB_MAX_APPS);
    if (count < 0) count = 0;
    if (count > FMRB_MAX_APPS) count = FMRB_MAX_APPS;

    for (int32_t i = 0; i < count; i++) {
        fmrb_spx_app_ps_t *r = &buf[i];
        memset(r, 0, sizeof(*r));
        r->id = (uint8_t)list[i].app_id;
        r->state = (uint8_t)list[i].state;
        r->type = (uint8_t)list[i].type;
        r->vm_type = (uint8_t)list[i].vm_type;
        r->gen = (uint32_t)list[i].gen;
        r->stack_water = (uint32_t)list[i].stack_high_water;
        r->mem_total = (uint32_t)list[i].mem_total;
        r->mem_used = (uint32_t)list[i].mem_used;
        r->mem_free = (uint32_t)list[i].mem_free;
        r->mem_frag = (int32_t)list[i].mem_frag;
        pack_name((uint8_t *)r->name, (int)sizeof(r->name), list[i].app_name);
        r->headless = list[i].headless ? 1 : 0;
    }
    *sp_ctx_ffi_bin_len() = (int)(count * (int32_t)sizeof(buf[0]));
    return (const char *)buf;
}

const char *fmrb_spx_app_heap_info(void)
{
    FMRB_SPX_BSS_ATTR static fmrb_spx_app_heap_info_t buf;
    *sp_ctx_ffi_bin_len() = 0;
    memset(&buf, 0, sizeof(buf));

#ifdef CONFIG_IDF_TARGET_LINUX
    struct sysinfo si;
    if (sysinfo(&si) == 0) {
        uint32_t total_ram = (uint32_t)(si.totalram * si.mem_unit);
        uint32_t free_ram = (uint32_t)(si.freeram * si.mem_unit);
        buf.free = free_ram;
        buf.total = total_ram;
        buf.min_free = free_ram;       /* no Linux equivalent */
        buf.largest_block = free_ram;  /* no Linux equivalent */
        /* iram_free / iram_total stay 0 */
    }
#else
    buf.free = (uint32_t)heap_caps_get_free_size(MALLOC_CAP_DEFAULT);
    buf.total = (uint32_t)heap_caps_get_total_size(MALLOC_CAP_DEFAULT);
    buf.min_free = (uint32_t)heap_caps_get_minimum_free_size(MALLOC_CAP_DEFAULT);
    buf.largest_block = (uint32_t)heap_caps_get_largest_free_block(MALLOC_CAP_DEFAULT);
    buf.iram_free = (uint32_t)heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    buf.iram_total = (uint32_t)heap_caps_get_total_size(MALLOC_CAP_INTERNAL);
#endif
    *sp_ctx_ffi_bin_len() = (int)sizeof(buf);
    return (const char *)&buf;
}

/* Percent of this task's estalloc pool in use, or -1 when unavailable. Same
   number FmrbApp.pool_usage gives the mruby side, so an app that logs it reads
   the same on both engines. */
int fmrb_spx_app_pool_usage(void)
{
    fmrb_app_task_context_t *ctx = fmrb_current();
    if (ctx == NULL || ctx->est == NULL) return -1;
    size_t total = 0, used = 0, free_bytes = 0;
    int32_t frag = 0;
    if (mrb_get_estalloc_stats(ctx->est, &total, &used, &free_bytes, &frag) != 0 || total == 0) {
        return -1;
    }
    return (int)((used * 100) / total);
}

/* Bytes of this task's estalloc pool in use, or -1 when unavailable. The
   percent above is too coarse to attribute a burst of garbage: on the
   desktop's 1536 KB pool one percent is 15 KB. Same as the mruby
   FmrbApp.pool_used, so a log line reads the same on both engines. */
int fmrb_spx_app_pool_used(void)
{
    fmrb_app_task_context_t *ctx = fmrb_current();
    if (ctx == NULL || ctx->est == NULL) return -1;
    size_t total = 0, used = 0, free_bytes = 0;
    int32_t frag = 0;
    if (mrb_get_estalloc_stats(ctx->est, &total, &used, &free_bytes, &frag) != 0) {
        return -1;
    }
    return (int)used;
}

const char *fmrb_spx_app_last_error(void)
{
    FMRB_SPX_BSS_ATTR static fmrb_spx_app_last_error_t buf;
    *sp_ctx_ffi_bin_len() = 0;

    const char *name = fmrb_app_get_last_error_name();
    const char *msg = fmrb_app_get_last_error_msg();
    if (!name || name[0] == '\0') {
        return "";
    }
    memset(&buf, 0, sizeof(buf));
    pack_name((uint8_t *)buf.name, (int)sizeof(buf.name), name);
    pack_name((uint8_t *)buf.error, (int)sizeof(buf.error), msg);
    pack_name((uint8_t *)buf.path, (int)sizeof(buf.path), fmrb_app_get_last_error_path());
    buf.line = (uint32_t)fmrb_app_get_last_error_line();
    *sp_ctx_ffi_bin_len() = (int)sizeof(buf);
    return (const char *)&buf;
}

/* ---- class: configuration / clock --------------------------------------- */

#define SPX_CONFIG_MAX_TABLES 16

const char *fmrb_spx_app_config(const char *section, int len)
{
    /* Worst-case packed size: count byte + per table (count byte +
       per kv (1 + key + 2 + val)). Bounded by table/entry/field maxima.
       That worst case is ~41 KB while real sections pack to a few hundred bytes,
       so it lives in PSRAM rather than holding down internal DRAM for a reserve
       that is never reached. */
    FMRB_SPX_BSS_ATTR static uint8_t buf[1 + SPX_CONFIG_MAX_TABLES *
                       (1 + FMRB_CONFIG_MAX_ENTRIES *
                        (1 + FMRB_CONFIG_KEY_MAX + 2 + FMRB_CONFIG_VAL_MAX))];
    *sp_ctx_ffi_bin_len() = 0;
    if (!section || len < 0 || len >= 64) {
        return "";
    }
    char namebuf[64];
    memcpy(namebuf, section, (size_t)len);
    namebuf[len] = '\0';

    fmrb_config_table_t *tables =
        (fmrb_config_table_t *)fmrb_sys_malloc(sizeof(fmrb_config_table_t) * SPX_CONFIG_MAX_TABLES);
    if (!tables) {
        return "";
    }
    int table_count = fmrb_kernel_get_config_section(namebuf, tables, SPX_CONFIG_MAX_TABLES);
    if (table_count <= 0) {
        fmrb_sys_free(tables);
        return "";
    }
    if (table_count > SPX_CONFIG_MAX_TABLES) {
        table_count = SPX_CONFIG_MAX_TABLES;
    }

    size_t off = 0;
    buf[off++] = (uint8_t)table_count;
    for (int t = 0; t < table_count; t++) {
        int kv_count = tables[t].count;
        if (kv_count < 0) kv_count = 0;
        if (kv_count > FMRB_CONFIG_MAX_ENTRIES) kv_count = FMRB_CONFIG_MAX_ENTRIES;
        buf[off++] = (uint8_t)kv_count;
        for (int k = 0; k < kv_count; k++) {
            size_t klen = strnlen(tables[t].kv[k].key, FMRB_CONFIG_KEY_MAX);
            size_t vlen = strnlen(tables[t].kv[k].value, FMRB_CONFIG_VAL_MAX);
            buf[off++] = (uint8_t)klen;
            memcpy(buf + off, tables[t].kv[k].key, klen); off += klen;
            put_u16(buf + off, (uint16_t)vlen); off += 2;
            memcpy(buf + off, tables[t].kv[k].value, vlen); off += vlen;
        }
    }
    fmrb_sys_free(tables);
    *sp_ctx_ffi_bin_len() = (int)off;
    return (const char *)buf;
}

/* The machine's clipboard (L12a): its text in pieces, as the boundary's
 * Spinel adaptor would cut a 64 KB text at 256 bytes (FmrbApp.clipboard_raw
 * in fmrb_app_base_spinel.rb; set_clipboard and clipboard_gen are the
 * boundary's). */
int fmrb_spx_app_clipboard_length(void)
{
    return (int)fmrb_clipboard_length();
}

const char *fmrb_spx_app_clipboard_chunk(int off, int limit)
{
    /* One reader at a time is the usual case; like the other :binstr
     * buffers here this one is shared, and the caller copies at once. */
    FMRB_SPX_BSS_ATTR static char buf[FMRB_SPX_APP_CLIP_CHUNK + 4];
    *sp_ctx_ffi_bin_len() = 0;
    if (off < 0) return "";
    size_t end = fmrb_clipboard_length();
    bool cut = false;
    if (limit > 0 && (size_t)limit < end) {
        end = (size_t)limit;
        cut = true;
    }
    if ((size_t)off >= end) return "";
    size_t want = end - (size_t)off;
    if (want > FMRB_SPX_APP_CLIP_CHUNK) {
        want = FMRB_SPX_APP_CLIP_CHUNK;
        cut = false;
    }
    /* Three bytes more, to see whether the limit splits a character. */
    size_t got = fmrb_clipboard_read((size_t)off, buf, cut ? want + 3 : want, NULL);
    if (cut && got > want) {
        size_t n = want;
        while (n > 0 && ((unsigned char)buf[n] & 0xC0) == 0x80) n--;
        got = n;
    } else if (got > want) {
        got = want;
    }
    *sp_ctx_ffi_bin_len() = (int)got;
    return buf;
}

/* FmrbFile.read and list_raw in pieces (fmrb_spx_app.h). The pieces of a
 * file are read from where they start; a listing is made whole each time
 * (a directory is short) and the piece copied out of it. */
int fmrb_spx_file_length(int kind, const char *path, int len)
{
    int64_t n = kind == 0 ? fmrb_bnd_file_size(path, len)
                          : fmrb_bnd_file_list_raw(path, len, NULL, 0);
    if (n < 0 || n > INT32_MAX) return -1;
    return (int)n;
}

const char *fmrb_spx_file_chunk(int kind, const char *path, int len, int off)
{
    FMRB_SPX_BSS_ATTR static char buf[FMRB_SPX_APP_CLIP_CHUNK];
    *sp_ctx_ffi_bin_len() = 0;
    if (off < 0 || len <= 0 || len >= FMRB_MAX_PATH_LEN) return "";
    char p[FMRB_MAX_PATH_LEN];
    memcpy(p, path, (size_t)len);
    p[len] = '\0';
    size_t got = 0;
    if (kind == 0) {
        fmrb_file_t f = NULL;
        if (fmrb_hal_file_open(p, FMRB_O_RDONLY, &f) != FMRB_OK) return "";
        if (fmrb_hal_file_seek(f, off, FMRB_SEEK_SET) == FMRB_OK) {
            while (got < sizeof(buf)) {
                size_t n = 0;
                if (fmrb_hal_file_read(f, buf + got, sizeof(buf) - got, &n) != FMRB_OK || n == 0) break;
                got += n;
            }
        }
        fmrb_hal_file_close(f);
    } else {
        int32_t total = fmrb_bnd_file_list_raw(path, len, NULL, 0);
        if (total <= off) return "";
        char *all = (char *)fmrb_sys_malloc((size_t)total);
        if (!all) return "";
        int32_t n = fmrb_bnd_file_list_raw(path, len, all, total);
        if (n > total) n = total;
        if (n > off) {
            got = (size_t)(n - off) < sizeof(buf) ? (size_t)(n - off) : sizeof(buf);
            memcpy(buf, all + off, got);
        }
        fmrb_sys_free(all);
    }
    *sp_ctx_ffi_bin_len() = (int)got;
    return buf;
}

/* What remote desktop video is going out right now: 0 none / 1 MJPEG /
 * 2 H.264. Polled at 1Hz by the desktop's wifi icon. */
#if defined(FMRB_HAS_WIFI) && defined(CONFIG_IDF_TARGET_ESP32P4)
extern int rd_http_stream_state(void);
#endif
int fmrb_spx_app_rd_stream_state(void)
{
#if defined(FMRB_HAS_WIFI) && defined(CONFIG_IDF_TARGET_ESP32P4)
    return rd_http_stream_state();
#else
    return 0;
#endif
}

/* Whether an app has the camera, for the desktop's mark. Polled at 1Hz. */
int fmrb_spx_app_camera_in_use(void)
{
    return fmrb_platform_sys_camera_in_use() ? 1 : 0;
}

/* Set the kana input mode (0 off / 1 hiragana / 2 katakana). Behind the
 * clickable mode indicators; see fmrb_host_set_kana_mode. */
int fmrb_spx_app_set_kana_mode(int mode)
{
    if (mode < 0) {
        return 0;
    }
    fmrb_host_set_kana_mode((uint8_t)mode);
    return 0;
}

/* FmrbApp.app_meta(path): an app's .app.toml, or its "#---fmrb" comment
 * when there is no .app.toml (fmrb_app_meta.h), packed as
 * [count u8] then per key [klen u8][key][vlen u16 LE][value]; "" when the
 * file has neither form. Same reader as the mruby binding and the spawner.
 * The buffer is in PSRAM on the boards; an .app.toml packs to a few hundred
 * bytes, and keys that would not fit are left out. */
#define SPX_APP_META_MAX 2048
const char *fmrb_spx_app_meta(const char *path, int len)
{
    FMRB_SPX_BSS_ATTR static uint8_t buf[SPX_APP_META_MAX];
    *sp_ctx_ffi_bin_len() = 0;
    char vpath[FMRB_MAX_PATH_LEN];
    if (!path || len <= 0 || len >= (int)sizeof(vpath)) {
        return "";
    }
    memcpy(vpath, path, (size_t)len);
    vpath[len] = '\0';
    int n = fmrb_app_meta_pack(vpath, buf, sizeof(buf));
    if (n <= 0) {
        return "";
    }
    *sp_ctx_ffi_bin_len() = n;
    return (const char *)buf;
}

#ifdef FMRB_HAVE_CHECKPOINT
/* fmrb_app_checkpoint.h needs mruby.h; only these are wanted here. */
const char *fmrb_app_checkpoint_move_from_app(int32_t pid, const char *to, int32_t hold_ms, int32_t reply_to);
const char *fmrb_app_checkpoint_ask_from_app(int32_t pid, bool restart, int32_t reply_to);
#endif

/* FmrbApp.checkpoint(pid, restart:): the same call as the mruby binding. ""
 * when asked, else why not. */
const char *fmrb_spx_app_checkpoint(int pid, int restart)
{
    const char *why;
#ifdef FMRB_HAVE_CHECKPOINT
    fmrb_app_task_context_t *ctx = fmrb_current();
    why = fmrb_app_checkpoint_ask_from_app((int32_t)pid, restart != 0, ctx ? (int32_t)ctx->app_id : -1);
    if (!why) why = "";
#else
    (void)pid;
    (void)restart;
    why = "this build cannot write checkpoint images";
#endif
    *sp_ctx_ffi_bin_len() = (int)strlen(why);
    return why;
}

/* FmrbApp.move(pid, to): the same call as the mruby binding (the window
 * menu's Send to, doc/window_menu M2). The kernel answers the caller with
 * "checkpoint_result". "" when asked, else why not (a string that lives on:
 * the app's checkpoint entry, or a constant). */
const char *fmrb_spx_app_move(int pid, const char *to, int len, int hold_ms)
{
    const char *why;
#ifdef FMRB_HAVE_CHECKPOINT
    char node[FMRB_APP_MOVE_TO_MAX + 1];
    if (!to || len <= 0 || len > FMRB_APP_MOVE_TO_MAX) {
        why = "no destination (the Asterism node ID of the other machine)";
    } else {
        memcpy(node, to, (size_t)len);
        node[len] = '\0';
        fmrb_app_task_context_t *ctx = fmrb_current();
        why = fmrb_app_checkpoint_move_from_app((int32_t)pid, node, (int32_t)(hold_ms > 0 ? hold_ms : 0),
                                                ctx ? (int32_t)ctx->app_id : -1);
        if (!why) why = "";
    }
#else
    (void)pid;
    (void)to;
    (void)len;
    (void)hold_ms;
    why = "this build cannot write checkpoint images";
#endif
    *sp_ctx_ffi_bin_len() = (int)strlen(why);
    return why;
}

int fmrb_spx_app_set_audio_mute(int on)
{
    fmrb_host_set_audio_mute(on != 0);
    return 0;
}

int fmrb_spx_app_set_audio_volume(int step)
{
    fmrb_host_set_audio_volume(step);
    return 0;
}

int fmrb_spx_app_preview_audio_volume(int step)
{
    fmrb_host_preview_audio_volume(step);
    return 0;
}

int fmrb_spx_app_audio_conf_saved(void)
{
    fmrb_host_audio_conf_written();
    return 0;
}

// The release build's WiFi remote control (doc/remote_guard G2), for Config.
int fmrb_spx_app_remote_access(void)
{
    return (int)fmrb_rguard_state();
}

int fmrb_spx_app_remote_access_code(void)
{
    return (int)fmrb_rguard_code();
}

int fmrb_spx_app_set_remote_access(int on)
{
    fmrb_rguard_set_open(on != 0);
    return 0;
}

int fmrb_spx_app_set_remote_pairing(int on)
{
    fmrb_rguard_set_pairing(on != 0);
    return 0;
}

int fmrb_spx_app_remote_access_paired(void)
{
    return fmrb_rguard_paired();
}

int fmrb_spx_app_revoke_remote_access(void)
{
    return fmrb_rguard_revoke_all() ? 1 : 0;
}

const char *fmrb_spx_app_set_wallclock(int year, int month, int day,
                                       int hour, int minute, int second)
{
    FMRB_SPX_BSS_ATTR static fmrb_spx_app_set_wallclock_t buf;
    *sp_ctx_ffi_bin_len() = 0;

    struct tm local_tm = {0};
    local_tm.tm_year = year - 1900;
    local_tm.tm_mon = month - 1;
    local_tm.tm_mday = day;
    local_tm.tm_hour = hour;
    local_tm.tm_min = minute;
    local_tm.tm_sec = second;
    local_tm.tm_isdst = -1;

    time_t epoch = mktime(&local_tm);
    if (epoch == (time_t)-1) {
        return "";
    }
    struct timespec ts = { .tv_sec = epoch, .tv_nsec = 0 };
    if (clock_settime(CLOCK_REALTIME, &ts) != 0) {
        return "";
    }
    struct tm utc_tm;
    gmtime_r(&epoch, &utc_tm);
    buf.year = (uint16_t)(utc_tm.tm_year + 1900);
    buf.month = (uint16_t)(utc_tm.tm_mon + 1);
    buf.day = (uint16_t)utc_tm.tm_mday;
    buf.hour = (uint16_t)utc_tm.tm_hour;
    buf.minute = (uint16_t)utc_tm.tm_min;
    buf.second = (uint16_t)utc_tm.tm_sec;
    *sp_ctx_ffi_bin_len() = (int)sizeof(buf);
    return (const char *)&buf;
}

/* ---- class: cursor / power ---------------------------------------------- */

int fmrb_spx_app_enable_cursor(void)
{
    fmrb_host_enable_cursor();
    return 0;
}

int fmrb_spx_app_set_cursor_visible(int visible)
{
    fmrb_app_set_cursor_visible(visible ? true : false);
    return 0;
}

int fmrb_spx_app_reboot(void)
{
    FMRB_LOGI(TAG, "reboot requested");
    fmrb_host_audio_flush_save();  /* a mute / volume change still waiting to be saved */
    fmrb_task_delay_ms(100);
    /* The OS services' reset (fmrb_platform_sys.h), as FmrbSystem.reboot. */
    fmrb_platform_sys_power(FMRB_SYS_POWER_RESET);
    return 0;
}

int fmrb_spx_app_power_actions(void)
{
    return (int)fmrb_platform_sys_power_actions();
}

int fmrb_spx_app_power(int action)
{
    /* The same checks as the mruby FmrbSystem.power (lib/gems/picoruby-fmrb-app):
     * one action, and only one this machine offers. */
    uint32_t bit = (uint32_t)action;
    if (bit == 0 || (bit & (bit - 1)) != 0 || !(fmrb_platform_sys_power_actions() & bit)) {
        FMRB_LOGW(TAG, "power: action 0x%x is not offered here", (unsigned)bit);
        return 0;
    }
    FMRB_LOGI(TAG, "power: action 0x%x requested", (unsigned)bit);
    fmrb_host_audio_flush_save();
    return fmrb_platform_sys_power((fmrb_sys_power_t)bit) == FMRB_OK ? 1 : 0;
}

int fmrb_spx_app_ble_start(void)
{
    /* Manual BLE start (ble_auto_start=false). Retro, and Modern boards on
       esp_hosted 2.x (the driver refuses on 1.4.0). ble_task.h is
       included above, so no stand-in extern here: an int one clashed with the
       header's fmrb_err_t under -Werror=enum-int-mismatch on the S3 build. */
#if !defined(CONFIG_IDF_TARGET_LINUX)
    return ble_service_start() == FMRB_OK ? 1 : 0;
#else
    FMRB_LOGI(TAG, "ble_start: not supported on this target");
    return 0;
#endif
}

int fmrb_spx_app_ble_state(void)
{
    /* Same source as FmrbSystem.ble_state in the mruby binding: the BLE host's
       UI state (0 = off). The Linux sim has no radio. */
#if !defined(CONFIG_IDF_TARGET_LINUX)
    return ble_ui_state();
#else
    return 0;
#endif
}

int fmrb_spx_app_ble_settings_window(int seconds)
{
    /* Same as FmrbSystem.ble_settings_window in the mruby binding: open the BLE
       settings window for that long (0 closes it), return the seconds left. */
#if !defined(CONFIG_IDF_TARGET_LINUX)
    ble_settings_window_set(seconds > 0 ? (uint32_t)seconds : 0);
    return (int)ble_settings_window_left();
#else
    (void)seconds;
    return 0;
#endif
}

int fmrb_spx_app_ble_settings_left(void)
{
#if !defined(CONFIG_IDF_TARGET_LINUX)
    return (int)ble_settings_window_left();
#else
    return 0;
#endif
}

const char *fmrb_spx_app_bt_mac(void)
{
    /* FmrbConst.bt_mac: asked at call time, not frozen at boot, because on the
       Modern board the radio is a separate chip and its address is known only
       once the BLE host has synced. "-" until then, and always on Linux. */
    FMRB_SPX_BSS_ATTR static char buf[18];
    memset(buf, 0, sizeof(buf));
#ifdef CONFIG_IDF_TARGET_LINUX
    snprintf(buf, sizeof(buf), "-");
#else
    fmrb_sysinfo_bt_mac_str(buf, sizeof(buf));
#endif
    *sp_ctx_ffi_bin_len() = (int)strlen(buf);
    return buf;
}

const char *fmrb_spx_app_os_version_label(void)
{
    const char *s = fmrb_sysinfo_os_version_label();
    *sp_ctx_ffi_bin_len() = (int)strlen(s);
    return s;
}

/* ---- class: network / usb ----------------------------------------------- */

const char *fmrb_spx_app_wifi_info(void)
{
    FMRB_SPX_BSS_ATTR static fmrb_spx_app_wifi_info_t buf;
    *sp_ctx_ffi_bin_len() = 0;
    memset(&buf, 0, sizeof(buf));
    fmrb_sys_net_t n;
    if (!fmrb_platform_sys_net_info(&n)) {
        return "";  /* no network on this machine -> Ruby nil */
    }
    buf.connected = n.connected ? 1 : 0;
    pack_name((uint8_t *)buf.ip, (int)sizeof(buf.ip), n.ip);
    pack_name((uint8_t *)buf.ssid, (int)sizeof(buf.ssid), n.ssid);
    pack_name((uint8_t *)buf.hostname, (int)sizeof(buf.hostname), n.hostname);
    *sp_ctx_ffi_bin_len() = (int)sizeof(buf);
    return (const char *)&buf;
}

const char *fmrb_spx_app_wifi_networks(int scan)
{
    /* The desktop asks once, to know whether its Network dialog offers the
       Wi-Fi window (doc/wifi_settings); the same text as the mruby binding. */
    FMRB_SPX_BSS_ATTR static char buf[FMRB_SPX_APP_WIFI_LIST_MAX];
    *sp_ctx_ffi_bin_len() = 0;
    int32_t n = fmrb_platform_sys_wifi_list(scan != 0, buf, sizeof(buf));
    if (n <= 0) {
        return "";
    }
    if ((size_t)n >= sizeof(buf)) {
        n = (int32_t)sizeof(buf) - 1;
        while (n > 0 && buf[n - 1] != '\n') n--;
    }
    *sp_ctx_ffi_bin_len() = (int)n;
    return buf;
}

const char *fmrb_spx_app_clear_cache(const char *path, int len)
{
    FMRB_SPX_BSS_ATTR static fmrb_spx_app_clear_cache_t buf;
    /* Default: not ok, deleted 0, status -1. Every way out answers the record. */
    memset(&buf, 0, sizeof(buf));
    buf.status = -1;
    *sp_ctx_ffi_bin_len() = (int)sizeof(buf);

    if (!path || len <= 0 || len >= 120) {
        return (const char *)&buf;
    }

    file_cmd_t cmd = {0};
    file_cmd_result_t result;
    cmd.cmd_type = FILE_CMD_RMDIR;
    cmd.path_len = (uint16_t)len;
    memcpy(cmd.path, path, (size_t)len);
    if (fmrb_file_cmd_sync(&cmd, &result, 20000) == FMRB_OK) {
        buf.ok = (result.result == 0) ? 1 : 0;
        buf.deleted = (uint32_t)result.data.rmdir.deleted_count;
        buf.status = (int32_t)result.data.rmdir.remote_status;
    }
    return (const char *)&buf;
}

const char *fmrb_spx_app_usb_devices(void)
{
    FMRB_SPX_BSS_ATTR static fmrb_spx_app_usb_device_t buf[USB_TASK_MAX_DEVICES];
    *sp_ctx_ffi_bin_len() = 0;

    fmrb_usb_device_info_t devs[USB_TASK_MAX_DEVICES];
    int count = usb_task_get_device_info(devs, USB_TASK_MAX_DEVICES);
    if (count < 0) count = 0;
    if (count > USB_TASK_MAX_DEVICES) count = USB_TASK_MAX_DEVICES;

    for (int i = 0; i < count; i++) {
        fmrb_spx_app_usb_device_t *r = &buf[i];
        r->type = devs[i].type;               /* fmrb_usb_dev_type_t code */
        r->layout_valid = devs[i].layout_valid ? 1 : 0;
        r->vid = devs[i].vid;
        r->pid = devs[i].pid;
        r->addr = devs[i].dev_addr;
        r->slot = (uint8_t)devs[i].slot;
        r->report_len = devs[i].report_byte_len;
    }
    *sp_ctx_ffi_bin_len() = (int)(count * (int)sizeof(buf[0]));
    return (const char *)buf;
}

int fmrb_spx_app_hid_raw_subscribe(int slot)
{
    fmrb_app_task_context_t *ctx = fmrb_current();
    if (!ctx) {
        return 0;
    }
    return usb_task_subscribe_raw_reports((int8_t)slot, (uint16_t)ctx->app_id) == FMRB_OK ? 1 : 0;
}

int fmrb_spx_app_hid_raw_unsubscribe(int slot)
{
    return usb_task_unsubscribe_raw_reports((int8_t)slot) == FMRB_OK ? 1 : 0;
}

int fmrb_spx_app_hid_config_reload(void)
{
    return usb_task_reload_config() == FMRB_OK ? 1 : 0;
}

int fmrb_spx_app_boot_complete(void)
{
    status_led_set_boot_complete();
    return 0;
}

/* Force a full GC on this task's Spinel heap (SP_CTX()). Used by the launcher to
   reclaim icon-load churn that outruns the allocator's GC threshold. */
extern void sp_gc_collect(void);
int fmrb_spx_app_gc(void)
{
    sp_gc_collect();
    return 0;
}

/* ---- Calls the mruby binding has and the Spinel side lacked (doc/codebase_tidy
 * T5): the same bodies as lib/gems/picoruby-fmrb-app/ports/esp32/app.c. ---- */

/* Copy a (str, len) argument into a NUL-terminated buffer; false when it does
   not fit. */
static bool spx_cstr(char *dst, size_t cap, const char *src, int len)
{
    if (len < 0 || (size_t)len >= cap) return false;
    if (len > 0) memcpy(dst, src, (size_t)len);
    dst[len] = '\0';
    return true;
}

#if defined(FMRB_PLATFORM_WASM)
int64_t fmrb_wasm_storage_free(void);
#endif

/* FmrbApp.linux_* : Linux commands in a terminal (fmrb_platform_sys.h). */
#define SPX_LINUX_READ_CHUNK 4096
FMRB_SPX_BSS_ATTR static char s_linux_why[160];
FMRB_SPX_BSS_ATTR static int s_linux_read_ended;

int fmrb_spx_app_linux_start(int has_cmd, const char *cmd, int clen, const char *cwd, int dlen,
                             int cols, int rows)
{
    FMRB_SPX_BSS_ATTR static char c[1024];
    char d[FMRB_MAX_PATH_LEN];
    s_linux_why[0] = '\0';
    if (!fmrb_platform_sys_proc_available()) {
        snprintf(s_linux_why, sizeof(s_linux_why), "Linux commands are not available on this machine");
        return -1;
    }
    if (!spx_cstr(c, sizeof(c), cmd, clen) || !spx_cstr(d, sizeof(d), cwd, dlen)) {
        snprintf(s_linux_why, sizeof(s_linux_why), "the command or the directory is too long");
        return -1;
    }
    if (cols < 1) cols = 1;
    if (cols > 1000) cols = 1000;
    if (rows < 1) rows = 1;
    if (rows > 1000) rows = 1000;
    fmrb_sys_proc_spec_t spec = {
        .command = has_cmd ? c : NULL,
        .cwd = d,
        .cols = (uint16_t)cols,
        .rows = (uint16_t)rows,
    };
    int32_t id = 0;
    if (fmrb_platform_sys_proc_start(&spec, &id, s_linux_why, sizeof(s_linux_why)) != FMRB_OK) {
        if (!s_linux_why[0]) snprintf(s_linux_why, sizeof(s_linux_why), "cannot start");
        return -1;
    }
    return (int)id;
}

const char *fmrb_spx_app_linux_last_error(void)
{
    *sp_ctx_ffi_bin_len() = (int)strlen(s_linux_why);
    return s_linux_why;
}

/* The output so far; fmrb_spx_app_linux_read_ended says whether the program
   has ended (the mruby binding's nil). */
const char *fmrb_spx_app_linux_read(int id)
{
    FMRB_SPX_BSS_ATTR static char buf[SPX_LINUX_READ_CHUNK];
    *sp_ctx_ffi_bin_len() = 0;
    s_linux_read_ended = 1;
    if (!fmrb_platform_sys_proc_available()) return "";
    int32_t n = fmrb_platform_sys_proc_read((int32_t)id, buf, sizeof(buf));
    if (n < 0) return "";
    s_linux_read_ended = 0;
    *sp_ctx_ffi_bin_len() = (int)n;
    return buf;
}

int fmrb_spx_app_linux_read_ended(void)
{
    return s_linux_read_ended;
}

int fmrb_spx_app_linux_write(int id, const char *str, int len)
{
    if (len < 0) return -1;
    return (int)fmrb_platform_sys_proc_write((int32_t)id, str, (size_t)len);
}

/* sig: 0 int, 1 term, 2 kill, 3 hup (FmrbApp::LINUX_SIGNALS). */
int fmrb_spx_app_linux_signal(int id, int sig)
{
    static const fmrb_sys_signal_t sigs[] = {
        FMRB_SYS_SIG_INT, FMRB_SYS_SIG_TERM, FMRB_SYS_SIG_KILL, FMRB_SYS_SIG_HUP,
    };
    if (sig < 0 || sig >= (int)(sizeof(sigs) / sizeof(sigs[0]))) return 0;
    return fmrb_platform_sys_proc_signal((int32_t)id, sigs[sig]) == FMRB_OK ? 1 : 0;
}

/* The exit code, FMRB_SPX_APP_LINUX_RUNNING while the program runs. */
int fmrb_spx_app_linux_exit_code(int id)
{
    int code = 0;
    if (!fmrb_platform_sys_proc_exited((int32_t)id, &code)) return FMRB_SPX_APP_LINUX_RUNNING;
    return code;
}

int fmrb_spx_app_linux_resize(int id, int cols, int rows)
{
    if (cols < 1 || rows < 1 || cols > 1000 || rows > 1000) return 0;
    return fmrb_platform_sys_proc_resize((int32_t)id, (uint16_t)cols, (uint16_t)rows) == FMRB_OK ? 1 : 0;
}

int fmrb_spx_app_linux_close(int id)
{
    fmrb_platform_sys_proc_close((int32_t)id);
    return 0;
}

/* FmrbSystem.wifi_connect / wifi_disconnect / wifi_forget / bt_power /
   bt_connect: 1 done, 0 not here or failed. */
int fmrb_spx_app_wifi_connect(const char *ssid, int slen, const char *pw, int plen)
{
    char s[64];
    char p[128];
    if (!spx_cstr(s, sizeof(s), ssid, slen) || !spx_cstr(p, sizeof(p), pw, plen)) return 0;
    return fmrb_platform_sys_wifi_connect(s, p) == FMRB_OK ? 1 : 0;
}

int fmrb_spx_app_wifi_disconnect(void)
{
    return fmrb_platform_sys_wifi_disconnect() == FMRB_OK ? 1 : 0;
}

int fmrb_spx_app_wifi_forget(const char *ssid, int len)
{
    char s[64];
    if (!spx_cstr(s, sizeof(s), ssid, len)) return 0;
    return fmrb_platform_sys_wifi_forget(s) == FMRB_OK ? 1 : 0;
}

int fmrb_spx_app_wifi_power_save(void)
{
    return fmrb_kernel_get_config()->wifi_power_save ? 1 : 0;
}

int fmrb_spx_app_set_wifi_power_save(int on)
{
    return fmrb_kernel_set_wifi_power_save(on != 0) == FMRB_OK ? 1 : 0;
}

int fmrb_spx_app_ble_auto_start(void)
{
    return fmrb_kernel_get_config()->ble_auto_start ? 1 : 0;
}

int fmrb_spx_app_set_ble_auto_start(int on)
{
    return fmrb_kernel_set_ble_auto_start(on != 0) == FMRB_OK ? 1 : 0;
}

#if defined(CONFIG_IDF_TARGET_ESP32P4)
int fmrb_spx_app_c6_state(void)
{
    return c6_link_state();
}

const char *fmrb_spx_app_c6_version(void)
{
    FMRB_SPX_BSS_ATTR static char buf[36];
    c6_link_version(buf, sizeof(buf));
    *sp_ctx_ffi_bin_len() = (int)strlen(buf);
    return buf;
}

int fmrb_spx_app_c6_line(void)
{
    return c6_link_line();
}

int fmrb_spx_app_c6_notice(void)
{
    return c6_link_take_notice();
}
#elif defined(CONFIG_IDF_TARGET_LINUX)
int fmrb_spx_app_c6_state(void)
{
    return -1;
}

const char *fmrb_spx_app_c6_version(void)
{
    *sp_ctx_ffi_bin_len() = 0;
    return "";
}

int fmrb_spx_app_c6_line(void)
{
    return 0;
}

int fmrb_spx_app_c6_notice(void)
{
    return 0;
}
#endif

/* Not in a firmware without the updater: its desktop calls none of them. */
#ifdef FMRB_C6_UPDATER
static const char *c6_text(void (*fill)(char *buf, size_t cap))
{
    FMRB_SPX_BSS_ATTR static char buf[36];
    fill(buf, sizeof(buf));
    *sp_ctx_ffi_bin_len() = (int)strlen(buf);
    return buf;
}

const char *fmrb_spx_app_c6_update_file(void)
{
    return c6_text(c6_update_file);
}

int fmrb_spx_app_c6_update_start(const char *version, int len)
{
    char v[33];
    if (!spx_cstr(v, sizeof(v), version, len)) return 0;
    return c6_update_start(v) == FMRB_OK ? 1 : 0;
}

const char *fmrb_spx_app_c6_update_status(void)
{
    return c6_text(c6_update_status_line);
}

const char *fmrb_spx_app_c6_update_done(void)
{
    return c6_text(c6_update_done);
}
#elif defined(CONFIG_IDF_TARGET_LINUX)
const char *fmrb_spx_app_c6_update_file(void)
{
    *sp_ctx_ffi_bin_len() = 0;
    return "";
}

int fmrb_spx_app_c6_update_start(const char *version, int len)
{
    (void)version;
    (void)len;
    return 0;
}

const char *fmrb_spx_app_c6_update_status(void)
{
    *sp_ctx_ffi_bin_len() = 0;
    return "";
}

const char *fmrb_spx_app_c6_update_done(void)
{
    *sp_ctx_ffi_bin_len() = 0;
    return "";
}
#endif

int fmrb_spx_app_bt_power(int on)
{
    return fmrb_platform_sys_bt_power(on != 0) == FMRB_OK ? 1 : 0;
}

int fmrb_spx_app_bt_connect(const char *addr, int len, int on)
{
    char a[64];
    if (!spx_cstr(a, sizeof(a), addr, len)) return 0;
    return fmrb_platform_sys_bt_connect(a, on != 0) == FMRB_OK ? 1 : 0;
}
