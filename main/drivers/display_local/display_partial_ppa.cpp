/*
 * display_partial_ppa.cpp - see display_partial_ppa.h
 *
 * The SRM scales by blending neighbouring pixels. A block scaled on its own
 * has no neighbours at its rim, so the outermost output pixel all round comes
 * out different from the full frame's (doc/partial_present/report/s1_device.md).
 * So the rectangle is scaled with one framebuffer pixel more on each side into
 * a buffer aside, and only its inside, which is exact, goes on to the panel:
 * the panel never holds a wrong pixel. (At the framebuffer's own edges there
 * is nothing to add, and the full frame has the same rim there.)
 *
 * The other half of the blending: a changed pixel also changes the output of
 * the pixels next to it, so what goes to the panel is one framebuffer pixel
 * wider than what changed.
 */
#include "display_partial_ppa.h"
#include "display_backend.h"

#include "fmrb_attr.h"
#include "esp_cache.h"
#include "esp_heap_caps.h"
#include "esp_private/esp_cache_private.h"
/* The 2D-DMA copy the IDF's DPI panel driver uses for its own frame buffer: a
 * private header of esp_lcd (main/CMakeLists.txt adds its directory), so an IDF
 * update may change it. What to look at then: doc/reference/partial_present.md. */
extern "C" {
#include "esp_async_fbcpy.h"
}
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#define PARTIAL_BUF_BYTES (1024 * 1024)

/* The inside goes to the panel by 2D-DMA, which moves whole rows in long
 * bursts: it was the quickest at every size (doc/partial_present/report/s2.md). */
FMRB_EXT_RAM_BSS_ATTR static uint8_t *s_buf;
FMRB_EXT_RAM_BSS_ATTR static size_t   s_line;
FMRB_EXT_RAM_BSS_ATTR static esp_async_fbcpy_handle_t s_fbcpy;
FMRB_EXT_RAM_BSS_ATTR static SemaphoreHandle_t s_fbcpy_done;

static bool partial_ready(void)
{
    if (s_buf && s_fbcpy && s_fbcpy_done) return true;
    if (!s_buf) {
        s_line = 64;
        esp_cache_get_alignment(MALLOC_CAP_SPIRAM | MALLOC_CAP_DMA, &s_line);
        s_buf = (uint8_t *)heap_caps_aligned_alloc(s_line, PARTIAL_BUF_BYTES, MALLOC_CAP_SPIRAM);
        /* No dirty line of it may be left to evict over the engine's output. */
        if (s_buf) esp_cache_msync(s_buf, PARTIAL_BUF_BYTES, ESP_CACHE_MSYNC_FLAG_DIR_M2C);
    }
    if (!s_fbcpy_done) s_fbcpy_done = xSemaphoreCreateBinary();
    if (!s_fbcpy) {
        esp_async_fbcpy_config_t cfg = {};
        if (esp_async_fbcpy_install(&cfg, &s_fbcpy) != ESP_OK) s_fbcpy = NULL;
    }
    return s_buf && s_fbcpy && s_fbcpy_done;
}

static bool fbcpy_done_cb(esp_async_fbcpy_handle_t, esp_async_fbcpy_event_data_t *, void *)
{
    BaseType_t woken = pdFALSE;
    xSemaphoreGiveFromISR(s_fbcpy_done, &woken);
    return woken == pdTRUE;
}

static int panel_scale(const partial_panel_t *p, int fb_w, int fb_h)
{
    return p->rot90 ? display_scale_for(p->h, p->w, fb_w, fb_h)
                    : display_scale_for(p->w, p->h, fb_w, fb_h);
}

/* Where a block is in the scaled (and turned) output of a pic_w wide picture.
 * SRM ANGLE_90: the picture's height runs along the native width, and its
 * right edge is the native top. */
static partial_rect_t block_out(bool rot90, int pic_w, int x, int y, int w, int h, int scale)
{
    if (rot90) return {y * scale, (pic_w - (x + w)) * scale, h * scale, w * scale};
    return {x * scale, y * scale, w * scale, h * scale};
}

partial_rect_t partial_ppa_map(const partial_panel_t *p, int fb_w, int fb_h,
                               int x, int y, int w, int h)
{
    const int scale = panel_scale(p, fb_w, fb_h);
    const partial_rect_t all = block_out(p->rot90, fb_w, 0, 0, fb_w, fb_h, scale);
    partial_rect_t r = block_out(p->rot90, fb_w, x, y, w, h, scale);
    r.x += (p->w - all.w) / 2;
    r.y += (p->h - all.h) / 2;
    return r;
}

/* Scale the (x, y, w, h) block of the framebuffer to (ox, oy) of out, in the
 * panel's pixels and turned as the panel is. */
static bool srm_scale(const partial_panel_t *p, ppa_client_handle_t srm,
                      const void *fb, int fb_w, int fb_h, int x, int y, int w, int h,
                      void *out, size_t out_size, int out_w, int out_h, int ox, int oy)
{
    const float scale = (float)panel_scale(p, fb_w, fb_h);
    ppa_srm_oper_config_t c = {};
    c.in.buffer = fb;
    c.in.pic_w = (uint32_t)fb_w;
    c.in.pic_h = (uint32_t)fb_h;
    c.in.block_w = (uint32_t)w;
    c.in.block_h = (uint32_t)h;
    c.in.block_offset_x = (uint32_t)x;
    c.in.block_offset_y = (uint32_t)y;
    c.in.srm_cm = PPA_SRM_COLOR_MODE_RGB565;
    c.out.buffer = out;
    c.out.buffer_size = (uint32_t)out_size;
    c.out.pic_w = (uint32_t)out_w;
    c.out.pic_h = (uint32_t)out_h;
    c.out.block_offset_x = (uint32_t)ox;
    c.out.block_offset_y = (uint32_t)oy;
    c.out.srm_cm = p->bpp == 3 ? PPA_SRM_COLOR_MODE_RGB888 : PPA_SRM_COLOR_MODE_RGB565;
    c.rotation_angle = p->rot90 ? PPA_SRM_ROTATION_ANGLE_90 : PPA_SRM_ROTATION_ANGLE_0;
    c.scale_x = scale;
    c.scale_y = scale;
    c.mode = PPA_TRANS_MODE_BLOCKING;
    /* The driver writes the framebuffer rows of the block back first. */
    return ppa_do_scale_rotate_mirror(srm, &c) == ESP_OK;
}

bool partial_ppa_scale(const partial_panel_t *p, ppa_client_handle_t srm,
                       const void *fb, int fb_w, int fb_h, int x, int y, int w, int h)
{
    const partial_rect_t o = partial_ppa_map(p, fb_w, fb_h, x, y, w, h);
    return srm_scale(p, srm, fb, fb_w, fb_h, x, y, w, h, p->fb, p->bytes, p->w, p->h, o.x, o.y);
}

/* The (from.x, from.y) block of the pic_w x pic_h picture aside, onto the
 * panel at `to` (whose size it has). */
static bool copy_to_panel(const partial_panel_t *p, int pic_w, int pic_h,
                          const partial_rect_t &from, const partial_rect_t &to)
{
    /* The CPU has no line of the source (the engine wrote it, nobody read it)
     * and only clean ones of the panel. Those are dropped after the copy: a
     * later CPU write of part of a line (dsi_clear_rect) would otherwise put
     * the old rest of it back. */
    const uintptr_t row = (uintptr_t)p->w * p->bpp;
    const uintptr_t d0 = ((uintptr_t)p->fb + to.y * row) & ~(s_line - 1);
    const uintptr_t d1 = ((uintptr_t)p->fb + (to.y + to.h) * row + s_line - 1) & ~(s_line - 1);
    esp_async_fbcpy_trans_desc_t t = {};
    t.src_buffer = s_buf;
    t.dst_buffer = p->fb;
    t.src_buffer_size_x = (size_t)pic_w;
    t.src_buffer_size_y = (size_t)pic_h;
    t.dst_buffer_size_x = (size_t)p->w;
    t.dst_buffer_size_y = (size_t)p->h;
    t.src_offset_x = (size_t)from.x;
    t.src_offset_y = (size_t)from.y;
    t.dst_offset_x = (size_t)to.x;
    t.dst_offset_y = (size_t)to.y;
    t.copy_size_x = (size_t)to.w;
    t.copy_size_y = (size_t)to.h;
    t.pixel_format_unique_id.color_type_id =
        COLOR_TYPE_ID(COLOR_SPACE_RGB, p->bpp == 3 ? COLOR_PIXEL_RGB888 : COLOR_PIXEL_RGB565);
    if (esp_async_fbcpy(s_fbcpy, &t, fbcpy_done_cb, NULL) != ESP_OK) return false;
    xSemaphoreTake(s_fbcpy_done, portMAX_DELAY);
    esp_cache_msync((void *)d0, d1 - d0, ESP_CACHE_MSYNC_FLAG_DIR_M2C);
    return true;
}

/* The output of exactly the (x, y, w, h) framebuffer pixels, by way of the
 * buffer aside. */
static bool put_exact(const partial_panel_t *p, ppa_client_handle_t srm,
                      const void *fb, int fb_w, int fb_h, int x, int y, int w, int h)
{
    if (!partial_ready()) return false;
    const int scale = panel_scale(p, fb_w, fb_h);
    const int sx0 = x > 0 ? x - 1 : 0, sx1 = x + w < fb_w ? x + w + 1 : fb_w;
    const int sw = sx1 - sx0;
    /* As many rows at a time as the buffer holds. */
    const int max_rows = (int)(PARTIAL_BUF_BYTES / ((size_t)sw * scale * scale * p->bpp)) - 2;
    for (int y0 = y; y0 < y + h; y0 += max_rows) {
        const int y1 = (y + h - y0 > max_rows) ? y0 + max_rows : y + h;
        const int sy0 = y0 > 0 ? y0 - 1 : 0, sy1 = y1 < fb_h ? y1 + 1 : fb_h;
        const partial_rect_t pic = block_out(p->rot90, sw, 0, 0, sw, sy1 - sy0, scale);
        if (!srm_scale(p, srm, fb, fb_w, fb_h, sx0, sy0, sw, sy1 - sy0,
                       s_buf, PARTIAL_BUF_BYTES, pic.w, pic.h, 0, 0)) return false;
        const partial_rect_t from = block_out(p->rot90, sw, x - sx0, y0 - sy0, w, y1 - y0, scale);
        const partial_rect_t to = partial_ppa_map(p, fb_w, fb_h, x, y0, w, y1 - y0);
        if (!copy_to_panel(p, pic.w, pic.h, from, to)) return false;
    }
    return true;
}

bool partial_ppa_put(const partial_panel_t *p, ppa_client_handle_t srm,
                     const void *fb, int fb_w, int fb_h, int x, int y, int w, int h,
                     partial_way_t way)
{
#if FMRB_PARTIAL_PRESENT == 2
    if (way == PARTIAL_DIRECT) return partial_ppa_scale(p, srm, fb, fb_w, fb_h, x, y, w, h);
#endif
    if (x > 0) { x--; w++; }
    if (y > 0) { y--; h++; }
    if (x + w < fb_w) w++;
    if (y + h < fb_h) h++;
#if FMRB_PARTIAL_PRESENT == 2
    if (way == PARTIAL_MENDED) {
        bool ok = partial_ppa_scale(p, srm, fb, fb_w, fb_h, x, y, w, h);
        if (y > 0)        ok = ok && put_exact(p, srm, fb, fb_w, fb_h, x, y, w, 1);
        if (y + h < fb_h) ok = ok && put_exact(p, srm, fb, fb_w, fb_h, x, y + h - 1, w, 1);
        if (x > 0)        ok = ok && put_exact(p, srm, fb, fb_w, fb_h, x, y, 1, h);
        if (x + w < fb_w) ok = ok && put_exact(p, srm, fb, fb_w, fb_h, x + w - 1, y, 1, h);
        return ok;
    }
#else
    (void)way;
#endif
    return put_exact(p, srm, fb, fb_w, fb_h, x, y, w, h);
}
