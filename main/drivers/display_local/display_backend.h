/*
 * display_backend.h - output side of the Modern (ESP32-P4) display driver
 *
 * display_local_task.cpp keeps everything that decides WHAT the screen should
 * look like: the link receive loop, the gfx command interpretation, the canvas
 * and sprite stores, z-order, the viewport torus split, the sprite clip, the
 * remote-desktop capture, and the cursor. What is behind this interface is only
 * HOW the finished picture gets composited and put on the panel -- the part that
 * is hardware, and therefore the part the wasm target has to replace
 * (doc/wasm/, P3).
 *
 * Two implementations:
 *
 *   display_backend_ppa.cpp   PPA Blend for compositing, PPA SRM for the scale
 *                             (and, on Tab5, the 90-degree rotate) into the
 *                             DSI frame buffer. The device default.
 *   display_backend_cpu.cpp   the same in software, on top of
 *                             display_blend_cpu.c, which is plain C with no
 *                             ESP-IDF in it so wasm can use it as is.
 *
 * Deliberately NOT in the interface:
 *
 *   - Allocating pixel memory. ppa_alloc_buffer() in display_local_task.cpp
 *     allocates cache-line-aligned PSRAM, which is what canvases want too and
 *     is about the cache rather than about the PPA. Both backends use it.
 *   - Deciding what the cursor looks like. The bake/restore pair only touches
 *     the framebuffer sprite, and cursor_patch() composites the cursor over a
 *     framebuffer region itself; only putting that region on the panel without
 *     a full present is backend work (present_patch).
 *   - The panel itself. Every backend drives the board's LGFX device; it is
 *     board hardware, not PPA. Reach it with board_display_lcd() and the
 *     panel's own frame buffer with board_display_panel_framebuffer()
 *     (board/board_display.h).
 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
    /* The LovyanGFX headers come in through M5GFX.h, the same way the
     * boards' devices take them; the M5GFX device objects are not used. */
    #include <M5GFX.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

/*
 * One clipped source block on its way into the framebuffer.
 *
 * The caller has already clipped to framebuffer bounds and resolved the
 * viewport wrap, so w/h are what actually gets written and src/dst are where.
 * Everything here is RGB565 in PPA-native byte order.
 *
 * bg is both the background and the output: compositing is in place.
 *
 * The colour key marks a range rather than one value, because a canvas'
 * transparent colour is stored expanded to RGB888 and RGB565 quantisation
 * turns one 565 value into a band of 888 values. A foreground pixel whose
 * expanded r/g/b all fall inside the band is left alone and the background
 * shows through. Both backends must read the band the same way or transparent
 * edges differ; that equivalence is what the tiles baseline checks.
 */
/* Largest patch present_patch has to handle: the cursor, 16x16. A backend that
 * scales into a temporary sizes it from this, so the temporary stays the 4.6 KB
 * it has always been rather than growing with a guess. */
#define DISPLAY_PATCH_MAX_W 16
#define DISPLAY_PATCH_MAX_H 16

/* The largest scale a present can apply: the 426x240 frame on a 720-line
 * panel. The high-resolution frame (640x360) goes on at 2x. The scale is not
 * a constant any more -- it follows the framebuffer the present is handed
 * (display_scale_for) -- so this only bounds the patch temporaries. */
#define DISPLAY_MAX_SCALE 3

typedef struct {
    const void *fg;              /* source pixels */
    int         fg_pic_w;        /* full source width, for its row stride */
    int         fg_pic_h;        /* full source height, as the PPA is told it */
    int         src_x, src_y;    /* top-left of the block inside the source */
    size_t      fg_size;         /* allocated size of fg, bounds the cache flush */

    void       *bg;              /* framebuffer pixels, read and written */
    int         bg_pic_w;
    int         bg_pic_h;
    size_t      bg_size;         /* aligned allocation size, for the cache flush */
    int         dst_x, dst_y;

    int         w, h;            /* block size, already clipped */

    bool        color_key;
    uint8_t     ck_r_low, ck_g_low, ck_b_low;
    uint8_t     ck_r_high, ck_g_high, ck_b_high;

    /* Only for the PPA backend's error path and its log line. */
    uint16_t    canvas_id;
    bool        is_viewport;
} display_blend_req_t;

/* Where the output backend's time goes, for the frame timing log
 * (doc/modern_resolution/report/r0.md). A backend that has cache maintenance
 * and a hardware engine to wait for (the PPA one) adds the microseconds of
 * each to these; the others leave them at zero. display_local_task.cpp clears
 * them at the start of every render and reads them at its end, so they cover
 * exactly one frame. Display task only. */
typedef struct {
    uint32_t blend_sync_us;   /* cache write-back / invalidate around blends */
    uint32_t blend_hw_us;     /* the blends themselves (PPA Blend) */
    uint32_t out_sync_us;     /* framebuffer write-back before the scale-out */
    uint32_t out_hw_us;       /* the scale-out onto the panel (PPA SRM) */
} display_backend_timing_t;

extern display_backend_timing_t g_display_backend_timing;

/* The software compositing core behind display_backend_cpu.cpp: plain C with
 * no ESP-IDF in it, shared with the wasm target. Defined in
 * display_blend_cpu.c. */
void display_blend_cpu_block(const display_blend_req_t *req);

#ifdef __cplusplus

typedef struct {
    const char *name;

    /* Register accelerators and take hold of the output surface. Called once
     * the panel is up and the framebuffer sprite exists. */
    void (*init)(int fb_w, int fb_h);

    /* Once, before the first composited frame reaches the panel: clear
     * whatever the boot screen left and make the surface safe to hand to DMA. */
    void (*first_frame)(void);

    /* Composite one block. Called several times per canvas for a viewport. */
    void (*blend_block)(const display_blend_req_t *req);

    /* Put the finished framebuffer on the panel, scaled by display_scale_for()
     * of its own size (3x for 426x240, 2x for 640x360) and, on Tab5, rotated
     * to portrait. fb_size is its aligned allocation size, which the cache
     * flush needs.
     *
     * The framebuffer handed in can change size between two presents (the
     * fullscreen high-resolution mode swaps it). When it does, the backend
     * paints the part of the panel the new picture does not cover black, so
     * nothing of the previous mode's picture stays in the border. */
    void (*present)(LGFX_Sprite *fb, size_t fb_size);

    /* Put one small already-composited block on the panel, scaled the same way
     * present() scales, without redrawing anything else.
     *
     * This is the cursor fast path: a move repaints a 16x16 patch (~4.6 KB
     * scaled) instead of re-rendering and pushing the whole 1.8 MB screen. The
     * caller has composited the cursor over the framebuffer content already, so
     * the block is just pixels; (x0,y0) is where they came from in framebuffer
     * coordinates and where they go back. */
    void (*present_patch)(const uint16_t *block, int x0, int y0, int w, int h,
                          int fb_w, int fb_h);

    void (*shutdown)(void);

    /* Optional (NULL when the backend has none): fill the (x, y, w, h) block,
     * already clipped, of an RGB565 pixel buffer of pic_w x pic_h (stride
     * pic_w, cache-line aligned, buf_size its aligned size) with one pixel
     * value, in hardware, returning once it is in memory. False when it did
     * not (too small to be worth it, or the engine refused): the caller then
     * draws it with the CPU. The CPU's view of the block is valid afterwards. */
    bool (*fill_pixels)(void *buf, size_t buf_size, int pic_w, int pic_h,
                        int x, int y, int w, int h, uint16_t px565);

    /* Optional: copy rows [y0, y1) of src into the same rows of dst (both
     * RGB565, pic_w x pic_h, cache-line aligned, buf_size their aligned size),
     * returning once the copy is in memory. Rows outside [y0, y1) of dst are
     * left as they are. False when it did not: the caller copies. */
    bool (*copy_rows)(const void *src, void *dst, size_t buf_size,
                      int pic_w, int pic_h, int y0, int y1);

    /* Optional: the framebuffer changed inside (x, y, w, h) only, since the
     * last thing that was put on the panel. Bring the panel up to date with
     * the same pixels a present() of the whole framebuffer would give, without
     * showing any other value on the way. False when it did not (the caller
     * then presents the whole frame). doc/reference/partial_present.md. */
    bool (*present_rect)(LGFX_Sprite *fb, int x, int y, int w, int h);
} display_backend_t;

/* The one the build selected. */
const display_backend_t *display_backend(void);

/* Cache-line-aligned PSRAM, the allocator canvases and the framebuffer share.
 * Defined in display_local_task.cpp. */
void *display_local_alloc_pixels(size_t length, size_t *out_aligned_size);

/* The whole-number scale that fits an fb_w x fb_h frame onto a panel_w x
 * panel_h landscape surface: 3 for 426x240 and 2 for 640x360 on 1280x720.
 * Never below 1. Defined in display_backend.cpp. */
int display_scale_for(int panel_w, int panel_h, int fb_w, int fb_h);

/* Paint black everything on the panel outside the (x, y, w, h) rectangle,
 * through LovyanGFX. For the backends that reach the panel only through the
 * library (the CPU backend, and the PPA backend's software fallback). */
void display_lcd_clear_outside(LGFX_Device *lcd, int x, int y, int w, int h);

#endif /* __cplusplus */

#ifdef __cplusplus
}
#endif
