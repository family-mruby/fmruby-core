// The local display task: the firmware composites and drives its own screen
// (the P4 boards, the AtomS3R, and the browser build), instead of shipping
// draw commands to a child chip as Retro does. What differs per board lives
// behind the board display interface (board/board_display.h).
//
// Receives msgpack-encoded GFX/CONTROL commands from the hal_link_local TX
// buffer, dispatches them, and sends ACK responses via the RX buffer.
//
// All internal buffers use RGB565 (16bpp) for PPA hardware acceleration.
// GFX commands carry RGB332 color values which are converted to RGB565
// at the command dispatch layer.

#include <climits>
#include <cstddef>
#include "display_local_task.h"
#include "fmrb_present_pace.h"
#include "display_backend.h"
#include "display_local_vm.h"
#include "display_local_sprite.h"
#include "display_local_video.h"
#include "flash_flicker_probe.h"
// Composite and scale only what changed (doc/reference/partial_present.md):
// 0 (not defined) whole frames only, 1 built in and on, 2 with its check
// (display_partial_check.h). main/CMakeLists.txt decides by the board.
#if FMRB_PARTIAL_PRESENT
#include "display_damage.h"
#endif
#if FMRB_PARTIAL_PRESENT == 2
#include "display_partial_check.h"
#endif
// The board this build drives: its device, its bring-up and its I2C bus.
#include "board_display.h"
#include "fonts/misaki/lgfx_misaki_fonts.hpp"
#include "fonts/font_ja/font_ja.h"
#include "../audio_p4/audio_p4.h"
#include "audio_commands.h"

#include "fmrb_log.h"
#include "fmrb_debug.h"
#include "fmrb_hal_link.h"
#include "fmrb_hal_file.h"
#include "fmrb_link_protocol.h"
#include "fmrb_link_types.h"
#include "fmrb_tile_copy.h"
#include "fmrb_mem.h"
#include "fmrb.h"
#include "fmrb_task_config.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#ifdef FMRB_HAS_PPA
#include "driver/ppa.h"
#endif
#include "esp_heap_caps.h"
#include "fmrb_hal_time.h"
#include "fmrb_attr.h"

extern "C" {
#include "fmrb_bmp332.h"
#include "fmrb_png332_pngle.h"  // a PNG into a sprite image, the system's transparency rule
#include "rd_encoder_jpeg.h"   // EXPORT_FRAME writes a JPEG with it
#if defined(FMRB_HW_STACKCHAN)
#include "stackchan_picture.h"  // the picture of its POST /image
#endif
#include "host_task.h"         // the input sources follow the screen size
#include "fmrb_app.h"          // which app a canvas belongs to (the screen mode rules)
}
#include "fmrb_png_data.hpp"    // a PNG's bytes for drawPng, safe with a broken file

#include <msgpack.h>
#include <cstring>
#include <cstdlib>  // qsort
#ifndef FMRB_PLATFORM_HOSTED
#include "esp_private/esp_cache_private.h"
#include "esp_cache.h"
#include "esp_app_desc.h"
#include "esp_chip_info.h"
#include "esp_flash.h"
#include "esp_system.h"
#endif

static const char *TAG = "display_local";

// PPA-native RGB565 (non-byte-swapped), matching PPA hardware I/O format.
// LovyanGFX setBuffer(buf, w, h, 16) defaults to rgb565_2Byte (byte-swapped),
// which causes double-swap on PPA Blend output. Override to non-swapped so that
// all buffers use the same pixel format as PPA hardware.
static void set_ppa_native_depth(LGFX_Sprite *sprite) {
    sprite->setColorDepth(lgfx::rgb565_nonswapped);
}

// Allocate cache-aligned buffer for PPA DMA compatibility.
// Uses esp_cache_get_alignment() to query the actual cache line size
// (L2 cache on Tab5 is 128B, not 64B).
// Cache line size of the PSRAM/DMA region (queried once in ppa_alloc_buffer;
// used for partial esp_cache_msync ranges in render_frame).
static size_t g_cache_line_size = 64;

static void* ppa_alloc_buffer(size_t length, size_t *out_aligned_size) {
    size_t cache_line_size = 64;
#ifndef FMRB_PLATFORM_HOSTED
    esp_cache_get_alignment(MALLOC_CAP_SPIRAM | MALLOC_CAP_DMA, &cache_line_size);
#endif
    g_cache_line_size = cache_line_size;
    size_t aligned = (length + cache_line_size - 1) & ~(cache_line_size - 1);
    void *buf = heap_caps_aligned_alloc(cache_line_size, aligned,
                                         MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (buf) memset(buf, 0, aligned);
    if (out_aligned_size) *out_aligned_size = buf ? aligned : 0;
    return buf;
}

// The board's LovyanGFX device (board/board_display.h). Everything in this
// file draws through it the same way on every board; what kind of panel is
// behind it, how it was powered up and which way round it is mounted are the
// board's business. Asked for on every use rather than kept in a variable:
// a pointer here would be 4 bytes of internal RAM for an address that never
// changes.
static inline lgfx::LGFX_Device &lcd(void) { return *board_display_lcd(); }
static volatile bool g_lcd_ready = false;

// Serializes every runtime access to the I2C bus the display side owns
// (Tab5: GT911 touch reads, PI4IO, ES8388, mruby-app transactions). On the
// boards where LovyanGFX drives that controller at register level, all
// runtime traffic must go through lgfx's I2C path AND be mutually excluded;
// this mutex is the single gate (see doc/reference/tab5_i2c_bus_notes.md).
static SemaphoreHandle_t g_i2c_mutex = NULL;

// Receive buffer for local link commands. PSRAM: the link hands messages over
// by memcpy from a FreeRTOS message buffer and only this task parses them.
#define DISPLAY_LOCAL_RECV_BUF_SIZE 4096
FMRB_EXT_RAM_BSS_ATTR static uint8_t g_recv_buf[DISPLAY_LOCAL_RECV_BUF_SIZE];

// ============================================================
// Canvas management
// Each canvas is an RGB565 (non-swapped) LGFX_Sprite allocated in PSRAM.
// ============================================================

// One canvas per windowed app plus the desktop, so this is the real ceiling on
// how many app windows can be on screen at once -- FMRB_MAX_APPS above it means
// nothing. Each canvas costs two RGB565 buffers of PSRAM the size it was
// asked for (a 426x240 one is 200 KB a piece), allocated when it is made; the
// table here is all that is held up front (PSRAM too). Modern devices take
// 10: an app there may make four extra canvases (FMRB_APP_MAX_EXTRA_CANVAS,
// doc/game_tiles_sprites C1), so the desktop's two and such an app's five
// leave three for other windows, as two extra canvases did with 8. The mini boards (one app) stay
// at 8; the web build raises it alongside its app ceiling (hosted/hosted.cmake).
#ifndef DISPLAY_LOCAL_MAX_CANVAS
#if defined(FMRB_HW_FAMILY_MODERN)
#define DISPLAY_LOCAL_MAX_CANVAS    10
#else
#define DISPLAY_LOCAL_MAX_CANVAS    8
#endif
#endif
#define DISPLAY_LOCAL_CANVAS_SCREEN  ((uint16_t)0x0000)
#define DISPLAY_LOCAL_CANVAS_RENDER  ((uint16_t)0xFFF0)
#define DISPLAY_LOCAL_CANVAS_INVALID ((uint16_t)0xFFFF)

typedef struct {
    uint16_t     canvas_id;
    // Two buffers per canvas (commit-on-present, matching graphics-audio on
    // Retro/sim): apps DRAW into `sprite` (working); PRESENT copies it into
    // `render_sprite` (committed); render_frame composites ONLY render_sprite.
    // So a render triggered by any app never composites another app's canvas
    // while it is mid-draw -- the committed copy is always a complete frame
    // (doc/p4_display_flicker/design_committed_canvas.md).
    LGFX_Sprite *sprite;
    LGFX_Sprite *render_sprite;
    int16_t      z_order;
    int16_t      push_x, push_y;
    bool         is_visible;
    // Creation-time transparency (used during render_frame compositing)
    uint8_t      create_transparent_color;     // Original RGB332 value
    // PPA Blend color-key range (RGB888). PPA internally expands RGB565 to
    // RGB888 before comparison; range accounts for quantization ambiguity.
    uint8_t      create_ck_r_low, create_ck_r_high;
    uint8_t      create_ck_g_low, create_ck_g_high;
    uint8_t      create_ck_b_low, create_ck_b_high;
    bool         create_use_transparency;
    // Push-time transparency (used for canvas-to-canvas PUSH_CANVAS only)
    uint8_t      transparent_color;
    bool         use_transparency;
    // The committed buffer holds a frame drawn at the current active size:
    // set by the present (PUSH_CANVAS to the screen), cleared when
    // UPDATE_WINDOW changes the size. A screen-mode switch waits for this on
    // its owner canvas, so the new mode never shows a frame laid out for the
    // old size.
    bool         committed_fresh;
    // Active drawing area: what the app currently draws and what gets
    // composited. The buffer behind it is allocated at the size the canvas
    // was created with (see canvas_alloc); the area moves within it, and
    // UPDATE_WINDOW reallocates (canvas_grow) when it is asked to be larger.
    uint16_t     width, height;
    uint16_t     alloc_width, alloc_height;
    // Composite source viewport (SET_CANVAS_VIEWPORT). view_w == 0 means no
    // viewport: the full canvas is composited (default). When set, only the
    // (view_x, view_y, view_w, view_h) sub-rect is blended at push_x/push_y,
    // turning a large canvas into a hardware-scrolled surface.
    uint16_t     view_x, view_y;
    uint16_t     view_w, view_h;
    // A viewport SET_CANVAS_VIEWPORT asked for, waiting for the next
    // present of a canvas (doc/game_tiles_sprites V1): an app moves its viewport and
    // then draws and presents the rest of the frame (the people over the
    // map), so the move shows in the same composite as the rest. Applied to
    // view_* when view_pending is set.
    uint16_t     pend_x, pend_y, pend_w, pend_h;
    bool         view_pending;
    // Sprite compositing clip (SET_SPRITE_CLIP). clip_w == 0 means no clip:
    // sprites are bounded by the canvas footprint only (default). Sprites are
    // composited above everything the canvas drew, so a windowed app sets this
    // to its user area to keep them off the frame it drew itself. The rect is
    // in sprite coordinate space (canvas-local, viewport-relative when a
    // viewport is set) and is intersected with the footprint at render time.
    uint16_t     clip_x, clip_y;
    uint16_t     clip_w, clip_h;
    // Cache-line-aligned size of the sprite buffer (esp_cache_msync requires
    // both address and size aligned to the cache line, or it fails silently)
    size_t       buf_aligned_size;
    // Where the committed frame of a colour-keyed canvas has anything that
    // is not the key, row by row (doc/modern_resolution/report/r0b.md): one
    // entry per row of the buffer, (end_x << 16) | start_x of the span
    // between the first and the last non-key pixel, 0 for a row that is all
    // key. Worked out from the pixels at the commit, so no drawing path can
    // be missed. render_frame blends only the rows and columns that have
    // something; a key pixel leaves the background alone, so the frame is the
    // same. ink_valid is false whenever the committed buffer was written or
    // reshaped some other way (a resize, a video frame, a new buffer): the
    // whole canvas is blended then, as it always was. nullptr for a canvas
    // without a colour key.
    uint32_t    *ink;
    size_t       ink_aligned_size;
    bool         ink_valid;
    uint16_t     ck565;            // the key as the RGB565 pixel value
    // The rows of the working buffer that may differ from the committed one:
    // up to CANVAS_DIRTY_MAX spans [y0, y1) of buffer rows. Every command
    // that writes the working buffer marks the rows it can touch (with a
    // margin, and the whole buffer when it cannot tell); the commit copies
    // only these and clears them. Outside them the two buffers are the same,
    // so the copy that is left out would not have changed anything.
    uint16_t     dirty_y0[4], dirty_y1[4];
    uint8_t      ndirty;
    // SET_SPRITE_IMAGE_TARGET: while non-zero, this canvas's drawing goes to
    // that SpriteImage. Per canvas, so an app drawing into its picture never
    // takes another app's drawing with it.
    uint16_t     image_target;
#if FMRB_PARTIAL_PRESENT
    // What the commits since the last render may have changed in the
    // committed buffer, canvas coordinates.
    damage_list_t damage;
#endif
} p4_canvas_t;

#define CANVAS_DIRTY_MAX 4

// PSRAM: canvas bookkeeping, touched by the display task and never by an ISR.
FMRB_EXT_RAM_BSS_ATTR static p4_canvas_t g_canvases[DISPLAY_LOCAL_MAX_CANVAS];
static size_t      g_canvas_count = 0;
static uint16_t    g_next_canvas_id = 1;

// ============================================================
// PNG image store (CREATE_IMAGE_FROM_FILE / DRAW_IMAGE / DELETE_IMAGE)
// Separate ID space from SpriteImage. PNG files are decoded into
// LGFX_Sprite objects (8bpp RGB332 in PSRAM).
// ============================================================

#define DISPLAY_LOCAL_MAX_IMAGES 8

typedef struct {
    bool         in_use;
    uint16_t     image_id;
    LGFX_Sprite *sprite;
    uint16_t     width, height;
} p4_image_t;

// PSRAM: a lookup table of sprite pointers, walked by the display task only.
// The pixels live in the sprites' own buffers.
FMRB_EXT_RAM_BSS_ATTR static p4_image_t g_images_store[DISPLAY_LOCAL_MAX_IMAGES];
static uint16_t   g_next_image_store_id = 1;

// Turn a path as an app wrote it into one the VFS answers to. The commands
// carry a length-counted path, so copy it out and hand it to the HAL resolver
// -- the same one File uses, which is what makes "/mnt/sd/movie/demo.mjpg"
// (what the desktop file selector hands back) reach the card, and a bare
// "logo.png" still land under the flash mount. Resolving it here by hand used
// to miss the aliases the HAL knows about.
static void resolve_vfs_path(const char *p, int pl, char *out, size_t out_len) {
    char vpath[256];
    snprintf(vpath, sizeof(vpath), "%.*s", pl > 0 ? pl : 0, p);
    fmrb_hal_file_resolve_path(vpath, out, out_len);
}

extern "C" void display_local_usage(display_local_usage_t *out) {
    if (!out) return;
    out->canvases = (uint16_t)g_canvas_count;
    out->canvases_max = DISPLAY_LOCAL_MAX_CANVAS;
    uint16_t n = 0;
    for (int i = 0; i < DISPLAY_LOCAL_MAX_IMAGES; i++) {
        if (g_images_store[i].in_use) n++;
    }
    out->images = n;
    out->images_max = DISPLAY_LOCAL_MAX_IMAGES;
    display_local_sprite_counts(&out->sprite_images, &out->sprite_instances);
    out->sprite_images_max = DISPLAY_LOCAL_MAX_SPRITE_IMAGES;
    out->sprite_instances_max = DISPLAY_LOCAL_MAX_SPRITE_INSTANCES;
}

// Ids count up in a uint16_t and go round after 65,535 creations. Take the
// next one that is not 0 (the screen / the error value) and not held by a
// live entry, so a long-running app never gets an id that still names
// another one. The tables are far smaller than the id space, so a free id
// comes within a few steps; 0 only if every id were taken.
template <typename Taken>
static uint16_t take_free_id(uint16_t *next, Taken taken) {
    for (uint32_t tries = 0; tries < 0x10000u; tries++) {
        uint16_t id = (*next)++;
        if (id != 0 && !taken(id)) return id;
    }
    return 0;
}

static p4_image_t* image_store_find(uint16_t id) {
    for (int i = 0; i < DISPLAY_LOCAL_MAX_IMAGES; i++) {
        if (g_images_store[i].in_use && g_images_store[i].image_id == id)
            return &g_images_store[i];
    }
    return nullptr;
}

static void image_store_destroy(p4_image_t *img) {
    if (!img || !img->in_use) return;
    if (img->sprite) {
        img->sprite->deleteSprite();
        delete img->sprite;
        img->sprite = nullptr;
    }
    img->in_use = false;
    FMRB_LOGI(TAG, "Image store free: id=%u", img->image_id);
}

// Shared composition framebuffer (RGB565 16bpp). Canvases are composited
// into it, then the output backend scales it onto the panel (PPA SRM).
// g_framebuffer is the CURRENT one: the base framebuffer allocated at
// INIT_DISPLAY, or, in the fullscreen high-resolution mode, the larger one
// (see the screen mode block below). Everything that reads "the screen" --
// render_frame, the capture, EXPORT_FRAME, the cursor -- reads this pointer
// and its own width()/height(), so it follows the mode without knowing it.
static LGFX_Sprite *g_framebuffer = nullptr;
static size_t g_fb_aligned_size = 0;  // cache-line-aligned framebuffer size for msync
static uint16_t g_display_width  = 0;   // the base framebuffer (INIT_DISPLAY)
static uint16_t g_display_height = 0;

// ============================================================
// Screen mode: another screen for one fullscreen app
// (doc/fullscreen_hires/ H1, doc/modern_resolution/ R1b).
//
// Normally every visible canvas is composited into the base framebuffer
// (426x240 or 640x360 on the P4 boards, at 3x or 2x). SET_SCREEN_MODE asks for
// the other screen instead (the "alternate" one): one canvas, the owner (a
// fullscreen app's), is shown alone on a framebuffer of that size at the
// output's scale for it -- 640x360 at 2x on a 426x240 base, for an app laid
// out for 640x360; 426x240 at 3x on a 640x360 base, for an app laid out for
// 426x240. Nothing is mixed with it, because a fullscreen app hides
// everything else anyway -- which is what makes a second resolution possible
// at all (the PPA blend cannot scale).
//
// The switch is not immediate. A request makes it PENDING and the previous
// picture is held (no render) until the owner commits a frame at the new
// size -- in either direction -- so neither the black of a half-set-up screen
// nor a frame laid out for the old size is ever shown. SCREEN_MODE_WAIT_MS
// bounds the wait. While in the high-resolution mode, the display gives the
// screen back by itself when the owner canvas is deleted or hidden (an app
// that died, a park), without waiting for anyone to ask. An owner that was
// only too slow -- the bound ran out before its first frame at the alternate
// size -- gets the screen back when that frame arrives (late_owner).
//
// All of this is state of the display task alone. It lives in PSRAM
// (FMRB_EXT_RAM_BSS_ATTR): it is read a few times per frame at most, and the
// internal RAM budget has no room for new statics. Zero is its initial
// state: base mode, nothing pending.
// ============================================================

// Modern's two screens (FMRB_MODERN_STD_* / _HIGH_* in fmrb_kernel.h). The
// alternate screen is the one of the two the base is not: 640x360 from
// anything smaller, 426x240 from 640x360 (screen_mode_alt_ok).
#define DISPLAY_LOCAL_HIRES_W   640
#define DISPLAY_LOCAL_HIRES_H   360
#define DISPLAY_LOCAL_STD_W     426
#define DISPLAY_LOCAL_STD_H     240
#define SCREEN_MODE_WAIT_MS  500

typedef struct {
    LGFX_Sprite *fb_base;          // INIT_DISPLAY's framebuffer
    size_t       fb_base_size;
    LGFX_Sprite *fb_alt;           // the alternate screen's, on first use
    size_t       fb_alt_size;
    uint16_t     alt_w, alt_h;     // its size (the base never changes, so one)
    bool         alt;              // the alternate framebuffer is current
    bool         pending;          // a switch was asked for and is waiting
    bool         pending_alt;      // ... towards this mode
    bool         force_render;     // the wait timed out: render once regardless
    uint16_t     owner;            // canvas the switch/mode belongs to
    uint32_t     pending_since_ms;
    uint32_t     switches;         // completed switches, for the log
    // The owner was resized (UPDATE_WINDOW) and has not yet shown that it
    // handled the resize. Its presents until then do not count as frames at
    // the new size: an app can present from on_update before it has read the
    // resize message, and that frame is laid out for the old size (report/h1.md
    // 6.4 i). The acknowledgement is the SET_SPRITE_CLIP that FmrbApp sends
    // from its resize handler (both engines), which travels the same ordered
    // queue as the app's presents.
    bool         owner_resize_unacked;
    // In the alternate mode, since when the owner has had nothing that can be
    // shown (hidden, gone, a committed frame not at the alternate size, or
    // none since a resize); 0 while it has. See screen_mode_poll.
    uint32_t     owner_unshowable_since_ms;
    // The owner the screen was taken back from because it had nothing to
    // show in time (screen_mode_poll), not because it left or was asked to.
    // An app that is slow to draw its first frame -- the mahjong table loads
    // its tile sheets on its first start, which can take seconds -- gets the
    // screen back when that frame does arrive at the alternate size. Cleared by any
    // request and when that canvas is hidden or deleted. The Linux
    // simulator's graphics-audio follows the same rule.
    uint16_t     late_owner;
    // Remote-desktop capture: the size of the frame in each slot, since the
    // two slots can hold frames of different modes.
    uint16_t     cap_w[2], cap_h[2];
} screen_mode_state_t;

FMRB_EXT_RAM_BSS_ATTR static screen_mode_state_t g_smode;

// How the composited frame reaches the panel (the scale, the rotation into
// the panel's native portrait orientation, and the DSI framebuffer itself) is
// the output backend's business: display_backend_ppa.cpp.

// The viewports moved since the last present (SET_CANVAS_VIEWPORT keeps
// them in pend_*) take effect, at a canvas's present, in the composite that
// present asks for. Any canvas's present takes them all: the canvases do not
// record their app here, and the moving app is the one presenting.
static void viewports_take_pending(void) {
    for (size_t i = 0; i < g_canvas_count; i++) {
        p4_canvas_t *pc = &g_canvases[i];
        if (!pc->view_pending) continue;
        pc->view_x = pc->pend_x;
        pc->view_y = pc->pend_y;
        pc->view_w = pc->pend_w;
        pc->view_h = pc->pend_h;
        pc->view_pending = false;
    }
}

static p4_canvas_t* canvas_find(uint16_t canvas_id) {
    for (size_t i = 0; i < g_canvas_count; i++) {
        if (g_canvases[i].canvas_id == canvas_id)
            return &g_canvases[i];
    }
    return nullptr;
}

// The ink table (see p4_canvas_t) of a colour-keyed canvas: one entry per row
// of its buffer, in PSRAM next to the pixels. Left out (nullptr) when the
// canvas has no key or the memory is not there; the canvas is then blended
// whole, as before.
static void canvas_ink_free(p4_canvas_t *c) {
    if (c->ink) heap_caps_free(c->ink);
    c->ink = nullptr;
    c->ink_aligned_size = 0;
    c->ink_valid = false;
}

static void canvas_ink_alloc(p4_canvas_t *c) {
    canvas_ink_free(c);
    if (!c->create_use_transparency) return;
    c->ink = (uint32_t *)ppa_alloc_buffer((size_t)c->alloc_height * sizeof(uint32_t),
                                          &c->ink_aligned_size);
}

// The ink of one row: (end << 16) | start of the span from the first to the
// last pixel that is not the key, or 0 when the whole row is the key.
static uint32_t row_ink(const uint16_t *row, int w, uint16_t key) {
    int x0 = 0;
    // Two pixels at a time while the row is word-aligned (canvas rows are
    // whenever the width is even; the buffer itself is cache-line aligned).
    if (((uintptr_t)row & 3) == 0) {
        const uint32_t key2 = ((uint32_t)key << 16) | key;
        const uint32_t *r32 = (const uint32_t *)row;
        const int n2 = w / 2;
        while (x0 / 2 < n2 && r32[x0 / 2] == key2) x0 += 2;
    }
    while (x0 < w && row[x0] == key) x0++;
    if (x0 >= w) return 0;
    int x1 = w;
    while (row[x1 - 1] == key) x1--;
    return ((uint32_t)x1 << 16) | (uint32_t)x0;
}

// Mark rows [y0, y1) of the working buffer as written (see p4_canvas_t).
// One row of margin either side; clamped to the buffer. Past
// CANVAS_DIRTY_MAX spans, the two nearest are joined (which only copies a
// few unchanged rows more).
static void canvas_mark_rows(p4_canvas_t *c, int y0, int y1) {
    y0 -= 1;
    y1 += 1;
    if (y0 < 0) y0 = 0;
    if (y1 > (int)c->alloc_height) y1 = c->alloc_height;
    if (y0 >= y1) return;
    int s0[CANVAS_DIRTY_MAX + 1], s1[CANVAS_DIRTY_MAX + 1];
    int n = 0;
    // Take the new span in, absorbing every span it overlaps or touches.
    for (int i = 0; i < c->ndirty; i++) {
        if (c->dirty_y0[i] <= y1 && c->dirty_y1[i] >= y0) {
            if (c->dirty_y0[i] < y0) y0 = c->dirty_y0[i];
            if (c->dirty_y1[i] > y1) y1 = c->dirty_y1[i];
        } else {
            s0[n] = c->dirty_y0[i];
            s1[n] = c->dirty_y1[i];
            n++;
        }
    }
    s0[n] = y0;
    s1[n] = y1;
    n++;
    if (n > CANVAS_DIRTY_MAX) {
        // Join the two spans nearest each other (disjoint, so the gap > 0).
        int bi = 0, bj = 1, best = INT32_MAX;
        for (int i = 0; i < n; i++) {
            for (int j = 0; j < n; j++) {
                if (i == j || s0[j] < s1[i]) continue;
                if (s0[j] - s1[i] < best) { best = s0[j] - s1[i]; bi = i; bj = j; }
            }
        }
        s1[bi] = s1[bj];
        s0[bj] = s0[n - 1];
        s1[bj] = s1[n - 1];
        n--;
    }
    for (int i = 0; i < n; i++) {
        c->dirty_y0[i] = (uint16_t)s0[i];
        c->dirty_y1[i] = (uint16_t)s1[i];
    }
    c->ndirty = (uint8_t)n;
}

#if FMRB_PARTIAL_PRESENT
// `partial_present = false` (FMRB_LINK_GFX_SET_PARTIAL_PRESENT): the whole
// frame every time. Display task only.
FMRB_EXT_RAM_BSS_ATTR static bool s_partial_off;

static bool partial_on(void) {
    // A backend that cannot show part of a frame stays with the whole one.
    return !s_partial_off && display_backend()->present_rect;
}
#endif

// Every way the committed buffer changes comes through one of these two.
static void canvas_damage(p4_canvas_t *c, int x0, int y0, int x1, int y1) {
#if FMRB_PARTIAL_PRESENT
    damage_add(&c->damage, x0, y0, x1, y1);
#else
    (void)c; (void)x0; (void)y0; (void)x1; (void)y1;
#endif
}

static void canvas_damage_all(p4_canvas_t *c) {
#if FMRB_PARTIAL_PRESENT
    c->damage.n = 1;
    c->damage.r[0] = {0, 0, INT16_MAX, INT16_MAX};
#else
    (void)c;
#endif
}

static void canvas_mark_all(p4_canvas_t *c) {
    c->dirty_y0[0] = 0;
    c->dirty_y1[0] = c->alloc_height;
    c->ndirty = 1;
}

#if FMRB_PARTIAL_PRESENT
// Rows [y0, y1) of a colour-keyed canvas, copied where they really differ: an
// app marks far more than it changes (the editor its whole window for one
// letter). The committed row is read for this, and a row that did not change
// is not written. Changed rows less than 8 apart are one rectangle.
static void commit_changed_rows(p4_canvas_t *c, const uint16_t *sb, uint16_t *rb,
                                int w, int y0, int y1) {
    int by0 = -1, by1 = 0, bx0 = 0, bx1 = 0;
    for (int y = y0; y < y1; y++) {
        const uint16_t *src = sb + (size_t)y * w;
        uint16_t *dst = rb + (size_t)y * w;
        if (memcmp(dst, src, (size_t)w * 2) == 0) continue;
        int x0 = 0, x1 = w;
        while (dst[x0] == src[x0]) x0++;
        while (dst[x1 - 1] == src[x1 - 1]) x1--;
        memcpy(dst + x0, src + x0, (size_t)(x1 - x0) * 2);
        c->ink[y] = row_ink(src, w, c->ck565);
        if (by0 >= 0 && y - by1 < 8) {
            by1 = y + 1;
            if (x0 < bx0) bx0 = x0;
            if (x1 > bx1) bx1 = x1;
        } else {
            if (by0 >= 0) canvas_damage(c, bx0, by0, bx1, by1);
            by0 = y; by1 = y + 1; bx0 = x0; bx1 = x1;
        }
    }
    if (by0 >= 0) canvas_damage(c, bx0, by0, bx1, by1);
}
#endif

// The present's commit: the written rows of the working buffer's active area
// into the committed one (stride == width, so a span of rows is contiguous).
// A colour-keyed canvas has each copied row's ink worked out as it goes, from
// the row just copied while it is still in the cache; when its table is not
// valid, every row is read for it once.
static size_t canvas_commit_rows(p4_canvas_t *c, const uint16_t *sb, uint16_t *rb) {
    const int w = c->width;
    const int h = c->height;
    const bool ink = c->ink && h <= (int)c->alloc_height;
    const bool rescan = ink && !c->ink_valid;
    size_t copied = 0;
    for (int i = 0; i < c->ndirty; i++) {
        int y0 = c->dirty_y0[i];
        int y1 = c->dirty_y1[i];
        if (y1 > h) y1 = h;
        if (y0 >= y1) continue;
        copied += (size_t)(y1 - y0) * w * 2;
#if FMRB_PARTIAL_PRESENT
        if (ink && !rescan && partial_on()) {
            commit_changed_rows(c, sb, rb, w, y0, y1);
            continue;
        }
#endif
        canvas_damage(c, 0, y0, w, y1);
        if (ink && !rescan) {
            // Row by row, so the row is read for its ink while the copy has
            // just brought it into the cache: a span of a few hundred rows
            // copied in one go would have to be read from PSRAM again.
            for (int y = y0; y < y1; y++) {
                const uint16_t *src = sb + (size_t)y * w;
                memcpy(rb + (size_t)y * w, src, (size_t)w * 2);
                c->ink[y] = row_ink(src, w, c->ck565);
            }
        } else {
            const display_backend_t *be = display_backend();
            if (!be->copy_rows ||
                !be->copy_rows(sb, rb, c->buf_aligned_size, w, h, y0, y1)) {
                memcpy(rb + (size_t)y0 * w, sb + (size_t)y0 * w, (size_t)(y1 - y0) * w * 2);
            }
        }
    }
    c->ndirty = 0;
    if (rescan) {
        for (int y = 0; y < h; y++) c->ink[y] = row_ink(rb + (size_t)y * w, w, c->ck565);
    }
    if (c->ink) c->ink_valid = ink;
    return copied;
}

// The drawing target of a command that writes rows [y0, y1) of it: as
// get_sprite, and when that is the canvas's own working buffer (not a
// SpriteImage the commands are redirected to), those rows are marked.
static void mark_sprite_rows(uint16_t canvas_id, LGFX_Sprite *s, int y0, int y1) {
    if (!s) return;
    p4_canvas_t *c = canvas_find(canvas_id);
    if (c && s == c->sprite) canvas_mark_rows(c, y0, y1);
}

static p4_canvas_t* canvas_alloc(uint16_t canvas_id,
                                  uint16_t width, uint16_t height, int16_t z_order,
                                  uint8_t transparent_color, bool use_transparency) {
    if (g_canvas_count >= DISPLAY_LOCAL_MAX_CANVAS) {
        FMRB_LOGE(TAG, "Canvas pool full (max %d)", DISPLAY_LOCAL_MAX_CANVAS);
        return nullptr;
    }

    // Allocate at the requested size, not at the framebuffer's: a small
    // window does not hold a screen's worth of PSRAM twice over
    // (doc/psram_lazy). Every way a canvas gets larger -- the user resizing
    // its window, the runtime fullscreen switch, the high-resolution
    // fullscreen size -- is an UPDATE_WINDOW, which grows the buffer
    // (canvas_grow) and keeps it. Cost: width x height x 2 bytes, twice.
    uint16_t alloc_w = width  ? width  : 1;
    uint16_t alloc_h = height ? height : 1;
    size_t buf_size = (size_t)alloc_w * alloc_h * 2;  // RGB565 = 2 bytes/pixel
    size_t aligned_size = 0;
    void *buf = ppa_alloc_buffer(buf_size, &aligned_size);
    if (!buf) {
        FMRB_LOGE(TAG, "Canvas buffer alloc failed: %dx%d (%u bytes)",
                  (int)alloc_w, (int)alloc_h, (unsigned)buf_size);
        return nullptr;
    }

    auto *sprite = new LGFX_Sprite(&lcd());
    // Depth must be set BEFORE setBuffer: LGFX_Sprite::setColorDepth() on a
    // sprite that already has a buffer deletes it and reallocates internally
    // (leaking the aligned PPA buffer and moving pixels to internal RAM).
    set_ppa_native_depth(sprite);
    sprite->setBuffer(buf, width, height);

    // Committed buffer (render_sprite): same size/format as the working sprite;
    // PRESENT copies working -> committed and render_frame composites this one.
    // Same aligned size as `buf`, so buf_aligned_size covers both.
    size_t raligned = 0;
    void *rbuf = ppa_alloc_buffer(buf_size, &raligned);
    if (!rbuf) {
        FMRB_LOGE(TAG, "Canvas render buffer alloc failed: %dx%d", (int)alloc_w, (int)alloc_h);
        sprite->deleteSprite();
        delete sprite;
        heap_caps_free(buf);
        return nullptr;
    }
    auto *rsprite = new LGFX_Sprite(&lcd());
    set_ppa_native_depth(rsprite);
    rsprite->setBuffer(rbuf, width, height);
    rsprite->clear(0);   // nothing committed until the first present

    p4_canvas_t *c              = &g_canvases[g_canvas_count++];
    c->canvas_id                = canvas_id;
    c->sprite                   = sprite;
    c->render_sprite            = rsprite;
    c->z_order                  = z_order;
    c->push_x                   = 0;
    c->push_y                   = 0;
    c->is_visible               = false;
    c->image_target             = 0;
    c->create_transparent_color     = transparent_color;
    // Convert RGB332 -> RGB565(nonswapped) -> extract R5/G6/B5 -> RGB888 range
    // for PPA Blend color-key. PPA expands RGB565 to RGB888 internally;
    // range covers the quantization ambiguity in the lower bits.
    lgfx::rgb332_t tc; tc.raw = transparent_color;
    lgfx::rgb565_t tc565; tc565 = tc;
    c->create_ck_r_low  = tc565.r5 << 3;
    c->create_ck_r_high = (tc565.r5 << 3) | 0x07;
    c->create_ck_g_low  = tc565.g6 << 2;
    c->create_ck_g_high = (tc565.g6 << 2) | 0x03;
    c->create_ck_b_low  = tc565.b5 << 3;
    c->create_ck_b_high = (tc565.b5 << 3) | 0x07;
    c->create_use_transparency      = use_transparency;
    c->transparent_color            = transparent_color;
    c->use_transparency             = use_transparency;
    c->committed_fresh              = false;
    c->width                    = width;
    c->height                   = height;
    c->alloc_width              = alloc_w;
    c->alloc_height             = alloc_h;
    c->view_x                   = 0;
    c->view_y                   = 0;
    c->view_w                   = 0;   // 0 = no viewport (full composite)
    c->view_h                   = 0;
    c->view_pending             = false;
    c->clip_x                   = 0;
    c->clip_y                   = 0;
    c->clip_w                   = 0;   // 0 = no sprite clip (canvas footprint)
    c->clip_h                   = 0;
    c->buf_aligned_size         = aligned_size;
    c->ink                      = nullptr;
    c->ink_aligned_size         = 0;
    c->ink_valid                = false;
    c->ck565 = (uint16_t)((tc565.r5 << 11) | (tc565.g6 << 5) | tc565.b5);
    canvas_ink_alloc(c);
    canvas_mark_all(c);
    canvas_damage_all(c);

    FMRB_LOGI(TAG, "Canvas alloc: id=%u %dx%d (buffer %dx%d) z=%d transp=%u/%u",
              canvas_id, width, height, alloc_w, alloc_h, z_order,
              transparent_color, (uint8_t)use_transparency);
    return c;
}

// Reallocate a canvas's two buffers so its active area can reach
// need_w x need_h: a window resized larger than it was made, the fullscreen
// switch, the fullscreen high-resolution size (canvas_alloc gives a canvas
// only the size it was made at). Only ever grows (a window that went
// fullscreen once keeps that buffer until it is deleted, so an F11 round trip
// does not reallocate). The pixels are not carried over: the caller is
// resizing the canvas, and the app redraws it on the resize it is told about. On failure the canvas is left as it was.
static bool canvas_grow(p4_canvas_t *c, uint16_t need_w, uint16_t need_h) {
    if (!c->sprite || !c->render_sprite) return false;
    uint16_t aw = (need_w > c->alloc_width)  ? need_w : c->alloc_width;
    uint16_t ah = (need_h > c->alloc_height) ? need_h : c->alloc_height;
    size_t buf_size = (size_t)aw * ah * 2;
    size_t aligned = 0, raligned = 0;
    void *buf  = ppa_alloc_buffer(buf_size, &aligned);
    void *rbuf = ppa_alloc_buffer(buf_size, &raligned);
    if (!buf || !rbuf) {
        if (buf)  heap_caps_free(buf);
        if (rbuf) heap_caps_free(rbuf);
        FMRB_LOGE(TAG, "Canvas grow failed: id=%u to %dx%d (%u bytes x2)",
                  c->canvas_id, (int)aw, (int)ah, (unsigned)buf_size);
        return false;
    }
    void *old  = c->sprite->getBuffer();
    void *rold = c->render_sprite->getBuffer();
    // setBuffer keeps the colour depth set at creation (see canvas_alloc) and
    // does not free a preallocated buffer, so the old ones are ours to free.
    c->sprite->setBuffer(buf, c->width, c->height);
    c->render_sprite->setBuffer(rbuf, c->width, c->height);
    if (old)  heap_caps_free(old);
    if (rold) heap_caps_free(rold);
    c->alloc_width      = aw;
    c->alloc_height     = ah;
    c->buf_aligned_size = aligned;
    c->committed_fresh  = false;
    canvas_ink_alloc(c);   // a row per row of the new buffer; not valid yet
    canvas_mark_all(c);
    canvas_damage_all(c);
    FMRB_LOGI(TAG, "Canvas grow: id=%u buffer %dx%d", c->canvas_id, (int)aw, (int)ah);
    return true;
}

static void canvas_free(p4_canvas_t *c) {
    if (!c) return;
    FMRB_LOGI(TAG, "Canvas free: id=%u", c->canvas_id);

    display_local_vm_delete_progs_by_canvas(c->canvas_id);
    display_local_sprite_delete_all_for_canvas(c->canvas_id);

    if (c->sprite) {
        void *buf = c->sprite->getBuffer();
        c->sprite->deleteSprite();
        delete c->sprite;
        c->sprite = nullptr;
        if (buf) heap_caps_free(buf);
    }
    if (c->render_sprite) {
        void *rbuf = c->render_sprite->getBuffer();
        c->render_sprite->deleteSprite();
        delete c->render_sprite;
        c->render_sprite = nullptr;
        if (rbuf) heap_caps_free(rbuf);
    }
    canvas_ink_free(c);

    size_t idx = (size_t)(c - g_canvases);
    if (idx < g_canvas_count - 1) {
        memmove(&g_canvases[idx], &g_canvases[idx + 1],
                (g_canvas_count - idx - 1) * sizeof(p4_canvas_t));
    }
    g_canvas_count--;
}

static int canvas_cmp_zorder(const void *a, const void *b) {
    return (int)((const p4_canvas_t *)a)->z_order
         - (int)((const p4_canvas_t *)b)->z_order;
}

// Return the drawing target sprite. While the canvas has an image target,
// its drawing commands go to that SpriteImage rather than the canvas sprite;
// other canvases are not affected.
static LGFX_Sprite* get_sprite(uint16_t canvas_id) {
    p4_canvas_t *c = canvas_find(canvas_id);
    if (!c) return nullptr;
    if (c->image_target != 0) {
        LGFX_Sprite *s = display_local_sprite_image_get(c->image_target);
        if (s) return s;
        // Target image gone; back to the canvas
        c->image_target = 0;
    }
    return c->sprite;
}

// ============================================================
// Mouse cursor (16x16 sprite, drawn as a small LCD patch on top of
// the scaled output; never baked into the framebuffer)
// ============================================================

#define CURSOR_W 16
#define CURSOR_H 16

static LGFX_Sprite *g_cursor_sprite  = nullptr;
static bool         g_cursor_visible = false;
static int          g_cursor_x = 0;
static int          g_cursor_y = 0;
// Position of the patch currently drawn on the LCD (for erase on move)
static int          g_cursor_drawn_x = 0;
static int          g_cursor_drawn_y = 0;
static bool         g_cursor_drawn   = false;

// Deferred rendering: PRESENT (and composition changes) set g_needs_render; the
// task loop renders when it is set, paced by render_wait_us() below. This is
// safe against
// multiple concurrent apps because render_frame composites each canvas's
// COMMITTED buffer (render_sprite), filled only at that canvas's own present --
// a render can never catch another app's canvas mid-draw (that lives in the
// working sprite). Cursor moves bypass this via cursor_overlay_update().
//
// Pacing (doc/scroll_lab F1). A render a present asked for follows the
// present: it goes out PRESENT_SETTLE_US after the last present of a burst
// (so the presents of one app frame, several canvases, are shown together),
// but no sooner than PRESENT_MIN_INTERVAL_US after the last render a present
// asked for (at most 40 a second; well under 33 ms, so a 30 fps app's jitter
// never holds its present back into the next frame). The old gate -- 33 ms
// after the last render, checked on the ms tick every 5 ms -- beat against
// an app's own 33 ms and split or merged its frames (S1). A render asked for
// by anything else (a composition change, the capture, video) keeps the old
// spacing, RENDER_MIN_INTERVAL_US after the last render.
#define RENDER_MIN_INTERVAL_US  33000u
#define PRESENT_SETTLE_US        2000u
#define PRESENT_MIN_INTERVAL_US 25000u
#define PRESENT_MAX_WAIT_US     20000u
// After each render the loop reads every command already queued, for up to
// this long, before it may render again (doc/archive/p4_cursor_lag/). Reading one
// command per pass let a ~35 ms render follow every present: commands got a
// tenth of the time, the 8 KB queue stayed full and a cursor move waited
// behind ~3 s of drawing. This is the P4 form of graphics-audio's "always
// leave the command handler 10 ms" -- here the same task reads the commands,
// so it is a reading window rather than a sleep.
#define CMD_DRAIN_BUDGET_MS 30
static bool     g_needs_render   = false;
// PSRAM: the internal RAM budget has no room for new statics; read once a
// loop pass.
struct render_pace_t {
    uint32_t last_render_us;          // any render
    uint32_t last_present_render_us;  // the last render a present asked for
    uint32_t last_present_us;         // the last present (canvas commit)
    uint32_t first_present_us;        // the first present not shown yet
    bool     by_present;              // a present is waiting to be shown
};
FMRB_EXT_RAM_BSS_ATTR static render_pace_t s_pace;

static uint32_t pace_now_us(void) {
    return (uint32_t)fmrb_hal_time_get_us();
}

// A present (a canvas commit to the screen): ask for a render that follows it.
static void note_present(void) {
    g_needs_render = true;
    s_pace.last_present_us = pace_now_us();
    if (!s_pace.by_present) s_pace.first_present_us = s_pace.last_present_us;
    s_pace.by_present = true;
}

// How long the pending render must still wait, in microseconds (0 = now).
static uint32_t render_wait_us(uint32_t now) {
    uint32_t wait = 0;
    if (s_pace.by_present) {
        uint32_t since_present = now - s_pace.last_present_us;
        uint32_t since_last = now - s_pace.last_present_render_us;
        // Commands that come without a gap can end every reading window right
        // behind a present; one waiting this long is shown all the same.
        if (since_present < PRESENT_SETTLE_US &&
            now - s_pace.first_present_us < PRESENT_MAX_WAIT_US) {
            wait = PRESENT_SETTLE_US - since_present;
        }
        if (since_last < PRESENT_MIN_INTERVAL_US &&
            PRESENT_MIN_INTERVAL_US - since_last > wait) {
            wait = PRESENT_MIN_INTERVAL_US - since_last;
        }
    } else {
        uint32_t since = now - s_pace.last_render_us;
        if (since < RENDER_MIN_INTERVAL_US) wait = RENDER_MIN_INTERVAL_US - since;
    }
    return wait;
}

// Account a render that started at now (us) for the pacing.
static void pace_rendered(uint32_t now) {
    s_pace.last_render_us = now;
    if (s_pace.by_present) s_pace.last_present_render_us = now;
    s_pace.by_present = false;
}

// Render throughput stats (logged every 5 s). File-scope; the render happens in
// one place (the task loop's paced render) and note_render() accounts it there.
static uint32_t g_stat_frames = 0;
static uint32_t g_stat_render_ms_total = 0;
static uint32_t g_stat_render_ms_max = 0;
static uint32_t g_stat_last_ms = 0;

// Cursor latency instrumentation (doc/archive/p4_cursor_lag/). The host stamps the
// time just before it sends each CURSOR_SET_POSITION; the commands reach this
// task in order, so the oldest unread stamp belongs to the command being
// processed. Same chip, so the clocks compare directly. PSRAM: the internal
// RAM budget has no room for new statics, and these are touched a few dozen
// times a second.
#define CURSOR_TS_RING 128
FMRB_EXT_RAM_BSS_ATTR static uint32_t s_cur_ts[CURSOR_TS_RING];
FMRB_EXT_RAM_BSS_ATTR static uint32_t s_cur_w;        // written by the host
FMRB_EXT_RAM_BSS_ATTR static uint32_t s_cur_send_max; // host send block, us
FMRB_EXT_RAM_BSS_ATTR static uint32_t s_cur_r;        // display task only
// 5-second window, display task only.
struct cursor_stats_t {
    uint32_t n, lost;
    uint64_t sum_us;
    uint32_t max_us;
    uint32_t pend_sum, pend_max;    // queued bytes when a cursor command is read
    uint32_t qmax;                  // queued bytes, sampled every loop pass
    uint32_t msgs;                  // commands processed
    uint64_t msg_us;                // time spent processing them
    uint32_t msgs_since_render, msgs_per_render_max;
};
FMRB_EXT_RAM_BSS_ATTR static cursor_stats_t s_cst;

// Frame timing (doc/modern_resolution/report/r0.md): where one render_frame
// spends its time, in microseconds, per section, over the same 5-second window
// as the render line. The sections:
//   clear    the framebuffer cleared by the CPU
//   compose  every visible canvas blended in, with its sprites; of that,
//            sync (cache write-back / invalidate) and hw (the PPA Blend) come
//            from the backend (g_display_backend_timing)
//   capture  the copy for the remote desktop (only frames that were copied)
//   out      cursor bake, the scale-out onto the panel and the restore; of
//            that, sync (framebuffer write-back) and hw (the PPA SRM)
//   total    the whole render_frame
// Plus the commit copy a present makes (PUSH_CANVAS to the screen), which runs
// with the commands, not in the render. Reading the clock is the only cost.
// PSRAM: display task only, and the internal RAM budget has no room for new
// statics.
enum {
    FT_TOTAL, FT_CLEAR, FT_COMPOSE, FT_BLEND_SYNC, FT_BLEND_HW,
    FT_CAPTURE, FT_OUT, FT_OUT_SYNC, FT_OUT_HW, FT_COUNT
};
struct frame_timing_t {
    uint32_t frames;
    uint32_t captures;              // frames that were copied for the capture
    uint32_t canvases;              // canvases composited, summed over frames
    uint32_t canvases_max;
    uint32_t blocks;                // blend blocks, summed over frames
    uint64_t sum_us[FT_COUNT];
    uint32_t max_us[FT_COUNT];
    uint32_t commits;
    uint64_t commit_us;
    uint32_t commit_max_us;
    uint64_t commit_bytes;
};
FMRB_EXT_RAM_BSS_ATTR static frame_timing_t s_ft;

// The last window's figures (display_local_stats).
FMRB_EXT_RAM_BSS_ATTR static display_local_stats_t s_last_stats;

extern "C" void display_local_stats(display_local_stats_t *out) {
    if (out) *out = s_last_stats;
}

// Shown frames (doc/scroll_lab S1): when each render went out, and how many
// canvas commits (presents) it took in. Over the 5-second window: the
// intervals between renders (median / p95 / max) and how many renders took
// 1, 2 or 3+ commits -- an app that presents once a frame and has two of its
// frames in one render lost one (a skip); an interval of two app frames is a
// still. Logged as one "shown:" line beside the render line. Reading the
// clock is the only cost. PSRAM, display task only.
#define SHOWN_RING 512
struct shown_stats_t {
    uint64_t last_us;
    uint32_t n;                     // intervals stored (capped at SHOWN_RING)
    uint32_t iv_us[SHOWN_RING];
    uint32_t commits_pending;       // commits since the last render
    uint32_t per_render[4];         // renders with 0, 1, 2, 3+ commits
};
FMRB_EXT_RAM_BSS_ATTR static shown_stats_t s_shown;

static int shown_cmp_u32(const void *a, const void *b) {
    uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return (x > y) - (x < y);
}

static void shown_note_render(void) {
    uint64_t now = fmrb_hal_time_get_us();
    if (s_shown.last_us != 0 && s_shown.n < SHOWN_RING) {
        s_shown.iv_us[s_shown.n++] = (uint32_t)(now - s_shown.last_us);
    }
    s_shown.last_us = now;
    uint32_t c = s_shown.commits_pending;
    s_shown.per_render[c > 3 ? 3 : c]++;
    s_shown.commits_pending = 0;
}

static void shown_log(void) {
    uint32_t n = s_shown.n;
    if (n > 0) {
        qsort(s_shown.iv_us, n, sizeof(uint32_t), shown_cmp_u32);
        uint32_t med = s_shown.iv_us[(n - 1) / 2];
        uint32_t p95 = s_shown.iv_us[(n * 95 + 99) / 100 - 1];
        uint32_t mx = s_shown.iv_us[n - 1];
        s_last_stats.shown_median_us = med;
        s_last_stats.shown_p95_us = p95;
        s_last_stats.shown_max_us = mx;
        if (fmrb_uart_stats_enabled()) {
            FMRB_LOGI(TAG, "shown: n=%lu iv_ms median=%lu.%lu p95=%lu.%lu max=%lu.%lu "
                      "commits/render 0:%lu 1:%lu 2:%lu 3+:%lu",
                      (unsigned long)n,
                      (unsigned long)(med / 1000), (unsigned long)(med % 1000 / 100),
                      (unsigned long)(p95 / 1000), (unsigned long)(p95 % 1000 / 100),
                      (unsigned long)(mx / 1000), (unsigned long)(mx % 1000 / 100),
                      (unsigned long)s_shown.per_render[0], (unsigned long)s_shown.per_render[1],
                      (unsigned long)s_shown.per_render[2], (unsigned long)s_shown.per_render[3]);
        }
    }
    s_shown.n = 0;
    memset(s_shown.per_render, 0, sizeof(s_shown.per_render));
}

static inline void frame_timing_add(int section, uint32_t us) {
    s_ft.sum_us[section] += us;
    if (us > s_ft.max_us[section]) s_ft.max_us[section] = us;
}

static void frame_timing_log(void) {
    if (s_ft.frames == 0) return;
    const uint32_t n = s_ft.frames;
    const uint32_t nc = s_ft.captures;
    s_last_stats.frame_avg_us = (uint32_t)(s_ft.sum_us[FT_TOTAL] / n);
    s_last_stats.frame_max_us = s_ft.max_us[FT_TOTAL];
    if (!fmrb_uart_stats_enabled()) {
        memset(&s_ft, 0, sizeof(s_ft));
        return;
    }
#define FT_AVG(s)  (unsigned long)(s_ft.sum_us[s] / n)
#define FT_MAX(s)  (unsigned long)s_ft.max_us[s]
    FMRB_LOGI(TAG, "frame: n=%lu fb=%dx%d cv=%lu/%lu blk=%lu | us avg/max total=%lu/%lu "
              "clear=%lu/%lu compose=%lu/%lu (sync=%lu/%lu hw=%lu/%lu) "
              "capture=%lu/%lu n=%lu out=%lu/%lu (sync=%lu/%lu hw=%lu/%lu)",
              (unsigned long)n,
              g_framebuffer ? (int)g_framebuffer->width() : 0,
              g_framebuffer ? (int)g_framebuffer->height() : 0,
              (unsigned long)(s_ft.canvases / n), (unsigned long)s_ft.canvases_max,
              (unsigned long)(s_ft.blocks / n),
              FT_AVG(FT_TOTAL), FT_MAX(FT_TOTAL),
              FT_AVG(FT_CLEAR), FT_MAX(FT_CLEAR),
              FT_AVG(FT_COMPOSE), FT_MAX(FT_COMPOSE),
              FT_AVG(FT_BLEND_SYNC), FT_MAX(FT_BLEND_SYNC),
              FT_AVG(FT_BLEND_HW), FT_MAX(FT_BLEND_HW),
              (unsigned long)(nc ? s_ft.sum_us[FT_CAPTURE] / nc : 0), FT_MAX(FT_CAPTURE),
              (unsigned long)nc,
              FT_AVG(FT_OUT), FT_MAX(FT_OUT),
              FT_AVG(FT_OUT_SYNC), FT_MAX(FT_OUT_SYNC),
              FT_AVG(FT_OUT_HW), FT_MAX(FT_OUT_HW));
#undef FT_AVG
#undef FT_MAX
    FMRB_LOGI(TAG, "frame commit: n=%lu avg=%luus max=%luus avg_bytes=%lu",
              (unsigned long)s_ft.commits,
              (unsigned long)(s_ft.commits ? s_ft.commit_us / s_ft.commits : 0),
              (unsigned long)s_ft.commit_max_us,
              (unsigned long)(s_ft.commits ? s_ft.commit_bytes / s_ft.commits : 0));
    memset(&s_ft, 0, sizeof(s_ft));
}

extern "C" void display_local_cursor_stamp(void) {
    uint32_t w = __atomic_load_n(&s_cur_w, __ATOMIC_RELAXED);
    s_cur_ts[w % CURSOR_TS_RING] = (uint32_t)fmrb_hal_time_get_us();
    __atomic_store_n(&s_cur_w, w + 1, __ATOMIC_RELEASE);
}

// The send failed: the command never reaches the queue, so drop its stamp.
// Safe without a lock: the reader only consumes a stamp when it reads a
// command, and this one was never queued.
extern "C" void display_local_cursor_unstamp(void) {
    __atomic_fetch_sub(&s_cur_w, 1, __ATOMIC_RELEASE);
}

extern "C" void display_local_cursor_send_time(uint32_t us) {
    if (us > s_cur_send_max) s_cur_send_max = us;
}

static void cursor_stats_on_command(void) {
    uint32_t w = __atomic_load_n(&s_cur_w, __ATOMIC_ACQUIRE);
    if (w == s_cur_r) return;
    if (w - s_cur_r > CURSOR_TS_RING) {   // fell behind the ring: resync
        s_cst.lost += w - s_cur_r;
        s_cur_r = w;
        return;
    }
    uint32_t lat = (uint32_t)fmrb_hal_time_get_us() - s_cur_ts[s_cur_r % CURSOR_TS_RING];
    s_cur_r++;
    s_cst.n++;
    s_cst.sum_us += lat;
    if (lat > s_cst.max_us) s_cst.max_us = lat;
    uint32_t pend = (uint32_t)fmrb_hal_link_local_cmd_pending(FMRB_LINK_CHANNEL_DEFAULT);
    s_cst.pend_sum += pend;
    if (pend > s_cst.pend_max) s_cst.pend_max = pend;
}

static void cursor_stats_log(void) {
    uint32_t smax = s_cur_send_max;
    s_cur_send_max = 0;
    if (fmrb_uart_stats_enabled()) {
        FMRB_LOGI(TAG, "cursor: n=%lu wait avg=%lums max=%lums lost=%lu q@cur avg=%luB max=%luB "
                  "qmax=%luB | cmds=%lu (%lums) per-render max=%lu | host send max=%lums",
                  (unsigned long)s_cst.n,
                  (unsigned long)(s_cst.n ? s_cst.sum_us / s_cst.n / 1000 : 0),
                  (unsigned long)(s_cst.max_us / 1000),
                  (unsigned long)s_cst.lost,
                  (unsigned long)(s_cst.n ? s_cst.pend_sum / s_cst.n : 0),
                  (unsigned long)s_cst.pend_max,
                  (unsigned long)s_cst.qmax,
                  (unsigned long)s_cst.msgs,
                  (unsigned long)(s_cst.msg_us / 1000),
                  (unsigned long)s_cst.msgs_per_render_max,
                  (unsigned long)(smax / 1000));
    }
    uint32_t keep = s_cst.msgs_since_render;
    memset(&s_cst, 0, sizeof(s_cst));
    s_cst.msgs_since_render = keep;
}

// ============================================================
// Frame capture for the remote desktop stream.
//
// When enabled, render_frame() copies the composited RGB565 framebuffer
// (426x240, or 640x360 in the high-resolution mode) into a double buffer
// (~200-450KB memcpy) and signals the
// semaphore. Single-reader design: while the reader holds the front
// buffer, the writer keeps overwriting the back buffer (frames drop).
// Buffers use ppa_alloc_buffer (cache-line aligned PSRAM), which is
// also valid DMA input for the P4 JPEG/PPA engines downstream.
// ============================================================

static SemaphoreHandle_t g_cap_sem = NULL;          // "new frame" signal
static portMUX_TYPE g_cap_lock = portMUX_INITIALIZER_UNLOCKED;
static uint8_t  *g_cap_buf[2] = { NULL, NULL };
static size_t    g_cap_buf_size = 0;
static int       g_cap_front = -1;                  // index of newest frame
static int       g_cap_locked_idx = -1;             // slot held by the reader
static uint32_t  g_cap_seq = 0;
static volatile bool g_cap_enabled = false;

#define CURSOR_TRANSPARENT 0xFF00FF

static void cursor_init(void) {
    g_cursor_sprite = new LGFX_Sprite(&lcd());
    set_ppa_native_depth(g_cursor_sprite);
    g_cursor_sprite->setPsram(false);
    g_cursor_sprite->createSprite(16, 16);
    g_cursor_sprite->clear((uint32_t)CURSOR_TRANSPARENT);

    static const uint8_t pat[16][16] = {
        {1,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
        {1,2,1,0,0,0,0,0,0,0,0,0,0,0,0,0},
        {1,2,2,1,0,0,0,0,0,0,0,0,0,0,0,0},
        {1,2,2,2,1,0,0,0,0,0,0,0,0,0,0,0},
        {1,2,2,2,2,1,0,0,0,0,0,0,0,0,0,0},
        {1,2,2,2,2,2,1,0,0,0,0,0,0,0,0,0},
        {1,2,2,2,2,2,2,1,0,0,0,0,0,0,0,0},
        {1,2,2,2,2,2,2,2,1,0,0,0,0,0,0,0},
        {1,2,2,2,2,2,2,2,2,1,0,0,0,0,0,0},
        {1,2,2,2,2,2,2,2,2,2,1,0,0,0,0,0},
        {1,2,2,2,2,2,1,1,1,1,1,1,0,0,0,0},
        {1,2,2,1,2,2,1,0,0,0,0,0,0,0,0,0},
        {1,2,1,0,1,2,2,1,0,0,0,0,0,0,0,0},
        {1,1,0,0,1,2,2,1,0,0,0,0,0,0,0,0},
        {0,0,0,0,0,1,2,2,1,0,0,0,0,0,0,0},
        {0,0,0,0,0,1,1,1,0,0,0,0,0,0,0,0},
    };
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            uint32_t color;
            switch (pat[y][x]) {
                case 1:  color = 0xFFFFFF; break;
                case 2:  color = 0x000000; break;
                default: color = CURSOR_TRANSPARENT; break;
            }
            g_cursor_sprite->drawPixel(x, y, color);
        }
    }
}

// ============================================================
// Cursor patch drawing (small-region update, carried over from the
// retro/m5gfx drivers). The cursor is NOT part of the framebuffer;
// it is drawn onto the LCD as a 48x48 (16x16 scaled 3x; 32x32 at 2x in the
// high-resolution mode) patch built
// from the framebuffer content, so cursor moves transfer ~4.6 KB
// instead of re-rendering and pushing the whole 1.8 MB screen.
// ============================================================

// Push the framebuffer region under (fx,fy), optionally with the cursor
// composited on top, to the LCD as a scaled patch.
static void cursor_patch(int fx, int fy, bool with_cursor) {
    if (!g_framebuffer || !g_cursor_sprite) return;
    const int fb_w = g_framebuffer->width();
    const int fb_h = g_framebuffer->height();

    // Clip the 16x16 patch to framebuffer bounds
    int x0 = fx, y0 = fy;
    int w = CURSOR_W, h = CURSOR_H;
    int sx = 0, sy = 0;  // offset inside the cursor sprite after clipping
    if (x0 < 0) { sx = -x0; w += x0; x0 = 0; }
    if (y0 < 0) { sy = -y0; h += y0; y0 = 0; }
    if (x0 + w > fb_w) w = fb_w - x0;
    if (y0 + h > fb_h) h = fb_h - y0;
    if (w <= 0 || h <= 0) return;

    const uint16_t *fb  = (const uint16_t *)g_framebuffer->getBuffer();
    const uint16_t *cur = (const uint16_t *)g_cursor_sprite->getBuffer();
    if (!fb || !cur) return;

    // CURSOR_TRANSPARENT (magenta 0xFF00FF) in RGB565 non-swapped
    const uint16_t key = 0xF81F;

    // Composite the cursor over the framebuffer region into a small block; the
    // backend scales that block onto the panel. with_cursor false means "put
    // the framebuffer back", which erases the cursor from its old place.
    static uint16_t block[CURSOR_W * CURSOR_H];
    for (int y = 0; y < h; y++) {
        const uint16_t *fb_row  = fb  + (size_t)(y0 + y) * fb_w + x0;
        const uint16_t *cur_row = cur + (size_t)(sy + y) * CURSOR_W + sx;
        uint16_t *out = block + (size_t)y * w;
        for (int x = 0; x < w; x++) {
            uint16_t px = fb_row[x];
            if (with_cursor && cur_row[x] != key) px = cur_row[x];
            out[x] = px;
        }
    }

    display_backend()->present_patch(block, x0, y0, w, h, fb_w, fb_h);
}

// Erase the previously drawn patch (restore framebuffer content) and
// draw the cursor at its current position. Display task context only.
static void cursor_overlay_patch(void) {
    if (g_cursor_drawn &&
        (g_cursor_drawn_x != g_cursor_x || g_cursor_drawn_y != g_cursor_y ||
         !g_cursor_visible)) {
        cursor_patch(g_cursor_drawn_x, g_cursor_drawn_y, false);
        g_cursor_drawn = false;
    }
    if (g_cursor_visible && !g_cursor_drawn) {
        cursor_patch(g_cursor_x, g_cursor_y, true);
        g_cursor_drawn_x = g_cursor_x;
        g_cursor_drawn_y = g_cursor_y;
        g_cursor_drawn   = true;
    }
}

// Bake the cursor into the framebuffer so the scale-out (PPA / software push)
// writes it to the DSI buffer atomically with the frame. Drawing the cursor as
// a separate patch after the scale-out (the old render_frame tail) leaves a
// window in which the live-scanned DSI buffer has no cursor; at high render
// rates the scan catches it and the cursor flickers (doc/p4_display_flicker/).
// The saved region is restored right after the push so the framebuffer stays
// cursor-free for the capture, the fast-path cursor_patch on moves, and the
// next composite. Clipping mirrors cursor_patch. Returns the clipped rect via
// out-params (used by framebuffer_restore_cursor); false if nothing to bake.
static bool framebuffer_bake_cursor(int fx, int fy, uint16_t *save,
                                    int *ox0, int *oy0, int *ow, int *oh) {
    if (!g_framebuffer || !g_cursor_sprite) return false;
    const int fb_w = g_framebuffer->width();
    const int fb_h = g_framebuffer->height();
    int x0 = fx, y0 = fy, w = CURSOR_W, h = CURSOR_H, sx = 0, sy = 0;
    if (x0 < 0) { sx = -x0; w += x0; x0 = 0; }
    if (y0 < 0) { sy = -y0; h += y0; y0 = 0; }
    if (x0 + w > fb_w) w = fb_w - x0;
    if (y0 + h > fb_h) h = fb_h - y0;
    if (w <= 0 || h <= 0) return false;

    uint16_t *fb        = (uint16_t *)g_framebuffer->getBuffer();
    const uint16_t *cur = (const uint16_t *)g_cursor_sprite->getBuffer();
    if (!fb || !cur) return false;
    const uint16_t key = 0xF81F;  // CURSOR_TRANSPARENT in RGB565 non-swapped

    for (int y = 0; y < h; y++) {
        uint16_t *fb_row        = fb   + (size_t)(y0 + y) * fb_w + x0;
        const uint16_t *cur_row = cur  + (size_t)(sy + y) * CURSOR_W + sx;
        uint16_t *sv_row        = save + (size_t)y * CURSOR_W;
        for (int x = 0; x < w; x++) {
            sv_row[x] = fb_row[x];                          // save original
            if (cur_row[x] != key) fb_row[x] = cur_row[x];  // draw cursor pixel
        }
    }
    *ox0 = x0; *oy0 = y0; *ow = w; *oh = h;
    return true;
}

static void framebuffer_restore_cursor(const uint16_t *save,
                                       int x0, int y0, int w, int h) {
    if (!g_framebuffer) return;
    uint16_t *fb = (uint16_t *)g_framebuffer->getBuffer();
    if (!fb) return;
    const int fb_w = g_framebuffer->width();
    for (int y = 0; y < h; y++) {
        uint16_t *fb_row       = fb   + (size_t)(y0 + y) * fb_w + x0;
        const uint16_t *sv_row = save + (size_t)y * CURSOR_W;
        for (int x = 0; x < w; x++) fb_row[x] = sv_row[x];
    }
}

// PSRAM: a CPU copy of the pixels under the cursor, like the framebuffer.
FMRB_EXT_RAM_BSS_ATTR static uint16_t s_cursor_save[CURSOR_W * CURSOR_H];

#if FMRB_PARTIAL_PRESENT == 2
void pp_compare_now(pp_compare_t *out) {
    int x = 0, y = 0, w = 0, h = 0;
    const bool baked = g_cursor_drawn &&
        framebuffer_bake_cursor(g_cursor_drawn_x, g_cursor_drawn_y, s_cursor_save, &x, &y, &w, &h);
    pp_ppa_compare(g_framebuffer->getBuffer(), g_framebuffer->width(), g_framebuffer->height(),
                   x, y, w, h, out);
    if (baked) framebuffer_restore_cursor(s_cursor_save, x, y, w, h);
}

void pp_present_now(void) {
    int x = 0, y = 0, w = 0, h = 0;
    const bool baked = g_cursor_visible &&
        framebuffer_bake_cursor(g_cursor_x, g_cursor_y, s_cursor_save, &x, &y, &w, &h);
    display_backend()->present(g_framebuffer, g_fb_aligned_size);
    if (baked) framebuffer_restore_cursor(s_cursor_save, x, y, w, h);
    g_cursor_drawn   = baked;
    g_cursor_drawn_x = g_cursor_x;
    g_cursor_drawn_y = g_cursor_y;
}

void pp_bench_now(void) {
    pp_ppa_bench(g_framebuffer->getBuffer(), g_framebuffer->width(), g_framebuffer->height());
    pp_present_now();
}

static void pp_after(int kind) {
    if (!pp_wants_compare(kind)) return;
    pp_compare_t c;
    pp_compare_now(&c);
    pp_compared(kind, &c);
}
#endif

#if FMRB_PARTIAL_PRESENT
// Add the cursor's 16x16 at (x, y), clipped to the framebuffer.
static void damage_add_cursor(damage_list_t *l, int x, int y) {
    const int fb_w = g_framebuffer->width(), fb_h = g_framebuffer->height();
    const int x1 = x + CURSOR_W, y1 = y + CURSOR_H;
    damage_add(l, x < 0 ? 0 : x, y < 0 ? 0 : y, x1 > fb_w ? fb_w : x1, y1 > fb_h ? fb_h : y1);
}

// Whether the panel shows the cursor somewhere else than it is now (or shows
// it although it is hidden, or the other way round); what that changes.
static bool damage_cursor_moved(damage_list_t *l) {
    const bool same = g_cursor_drawn == g_cursor_visible &&
        (!g_cursor_drawn || (g_cursor_drawn_x == g_cursor_x && g_cursor_drawn_y == g_cursor_y));
    if (same) return false;
    // The new place first, so a cursor that jumps is never on neither.
    if (g_cursor_visible) damage_add_cursor(l, g_cursor_x, g_cursor_y);
    if (g_cursor_drawn) damage_add_cursor(l, g_cursor_drawn_x, g_cursor_drawn_y);
    return true;
}

// Put the rectangles on the panel, with the cursor where it is now. False when
// the backend could not: the whole frame has to be presented.
static bool present_damage(const damage_list_t *l) {
    const display_backend_t *be = display_backend();
    if (!be->present_rect) return false;
    bool ok = true;
    int x = 0, y = 0, w = 0, h = 0;
    const bool baked = g_cursor_visible &&
        framebuffer_bake_cursor(g_cursor_x, g_cursor_y, s_cursor_save, &x, &y, &w, &h);
    for (int i = 0; i < l->n && ok; i++) {
        const damage_rect_t *r = &l->r[i];
        ok = be->present_rect(g_framebuffer, r->x0, r->y0, r->x1 - r->x0, r->y1 - r->y0);
    }
    if (baked) framebuffer_restore_cursor(s_cursor_save, x, y, w, h);
    if (ok) {
        g_cursor_drawn   = g_cursor_visible;
        g_cursor_drawn_x = g_cursor_x;
        g_cursor_drawn_y = g_cursor_y;
    }
    return ok;
}
#endif

// The cursor moved, appeared or went. Display task context only.
static void cursor_overlay_update(void) {
#if FMRB_PARTIAL_PRESENT
#if FMRB_PARTIAL_PRESENT == 2
    const uint64_t t0 = fmrb_hal_time_get_us();
#endif
    if (!g_framebuffer) return;
    if (partial_on()) {
        damage_list_t l;
        l.n = 0;
        if (!damage_cursor_moved(&l)) return;
        if (!present_damage(&l)) cursor_overlay_patch();
    } else {
        cursor_overlay_patch();
    }
#if FMRB_PARTIAL_PRESENT == 2
    const uint32_t us = (uint32_t)(fmrb_hal_time_get_us() - t0);
    pp_note(PP_CURSOR, us, 0, us, 0);
    pp_after(PP_CURSOR);
#endif
#else
    cursor_overlay_patch();
#endif
}

// ============================================================
// Render frame: composite all visible canvases + sprite instances
// into the shared framebuffer, then push to the panel scaled (3x, or 2x in the
// high-resolution mode, where only the owner canvas is composited).
//
// Canvas sprites are NOT modified — sprite instances are composited
// directly into the framebuffer after the canvas, keeping the canvas
// buffer clean for subsequent frames.
// ============================================================

static bool g_first_render = true;

// The part of the framebuffer being composited: all of it, or one changed
// rectangle (FMRB_PARTIAL_PRESENT). Display task only.
struct compose_clip_t { int x0, y0, x1, y1; };
FMRB_EXT_RAM_BSS_ATTR static compose_clip_t s_clip;

// Blend one source block of a canvas into the framebuffer at (dst_x, dst_y),
// clipping to framebuffer bounds. render_frame composites a normal canvas
// with a single block; a viewport canvas (torus addressing) with up to four.
static void blend_canvas_block(p4_canvas_t *c, int sw, int sh,
                               int src_x, int src_y, int bw, int bh,
                               int dst_x, int dst_y, int fb_w, int fb_h) {
    // Clip the on-screen footprint to what is being composited (within the
    // framebuffer bounds)
    int sx0 = 0, sy0 = 0, dx = dst_x, dy = dst_y;
    int cw = bw, ch = bh;
    if (dx < s_clip.x0) { sx0 = s_clip.x0 - dx; cw -= sx0; dx = s_clip.x0; }
    if (dy < s_clip.y0) { sy0 = s_clip.y0 - dy; ch -= sy0; dy = s_clip.y0; }
    if (dx + cw > s_clip.x1) cw = s_clip.x1 - dx;
    if (dy + ch > s_clip.y1) ch = s_clip.y1 - dy;
    if (cw <= 0 || ch <= 0) return;

    display_blend_req_t req = {};
    // Composite the committed buffer, never the working one (commit-on-present).
    req.fg        = c->render_sprite->getBuffer();
    req.fg_pic_w  = sw;
    req.fg_pic_h  = sh;
    req.src_x     = src_x + sx0;
    req.src_y     = src_y + sy0;
    req.fg_size   = c->buf_aligned_size;

    req.bg        = g_framebuffer->getBuffer();
    req.bg_pic_w  = fb_w;
    req.bg_pic_h  = fb_h;
    req.bg_size   = g_fb_aligned_size;
    req.dst_x     = dx;
    req.dst_y     = dy;

    req.w = cw;
    req.h = ch;

    if (c->create_use_transparency) {
        req.color_key = true;
        req.ck_r_low  = c->create_ck_r_low;
        req.ck_g_low  = c->create_ck_g_low;
        req.ck_b_low  = c->create_ck_b_low;
        req.ck_r_high = c->create_ck_r_high;
        req.ck_g_high = c->create_ck_g_high;
        req.ck_b_high = c->create_ck_b_high;
    }

    req.canvas_id   = c->canvas_id;
    req.is_viewport = (c->view_w > 0);

    s_ft.blocks++;
    display_backend()->blend_block(&req);
}

// Bands of a colour-keyed canvas that have ink in them: runs of rows with
// something that is not the key, each with the columns its rows span. Runs
// closer than INK_BAND_GAP rows are one band (each blend has a fixed cost),
// and past INK_BANDS_MAX the two nearest bands are joined. A joined band only
// takes in rows and columns that are key, which the blend leaves alone.
#define INK_BAND_GAP   8
#define INK_BANDS_MAX  8

typedef struct { int y0, y1, x0, x1; } ink_band_t;

static void ink_band_add(ink_band_t *b, int *n, int y0, int y1, int x0, int x1) {
    if (*n > 0 && y0 - b[*n - 1].y1 < INK_BAND_GAP) {
        ink_band_t *l = &b[*n - 1];
        l->y1 = y1;
        if (x0 < l->x0) l->x0 = x0;
        if (x1 > l->x1) l->x1 = x1;
        return;
    }
    if (*n == INK_BANDS_MAX) {
        // Join the pair with the smallest gap to make room.
        int best = 0, best_gap = INT32_MAX;
        for (int i = 0; i + 1 < *n; i++) {
            int gap = b[i + 1].y0 - b[i].y1;
            if (gap < best_gap) { best_gap = gap; best = i; }
        }
        b[best].y1 = b[best + 1].y1;
        if (b[best + 1].x0 < b[best].x0) b[best].x0 = b[best + 1].x0;
        if (b[best + 1].x1 > b[best].x1) b[best].x1 = b[best + 1].x1;
        memmove(&b[best + 1], &b[best + 2], (size_t)(*n - best - 2) * sizeof(ink_band_t));
        (*n)--;
    }
    b[*n].y0 = y0; b[*n].y1 = y1; b[*n].x0 = x0; b[*n].x1 = x1;
    (*n)++;
}

static void blend_canvas_inked(p4_canvas_t *c, int sw, int sh,
                               int pos_x, int pos_y, int fb_w, int fb_h) {
    if (!c->ink || !c->ink_valid || sh > c->alloc_height ||
        sw != c->width || sh != c->height) {
        blend_canvas_block(c, sw, sh, 0, 0, sw, sh, pos_x, pos_y, fb_w, fb_h);
        return;
    }
    ink_band_t bands[INK_BANDS_MAX];
    int n = 0;
    int run_y0 = -1, run_x0 = 0, run_x1 = 0;
    for (int y = 0; y <= sh; y++) {
        const uint32_t e = (y < sh) ? c->ink[y] : 0;
        if (e) {
            const int x0 = (int)(e & 0xFFFF);
            const int x1 = (int)(e >> 16);
            if (run_y0 < 0) { run_y0 = y; run_x0 = x0; run_x1 = x1; }
            else {
                if (x0 < run_x0) run_x0 = x0;
                if (x1 > run_x1) run_x1 = x1;
            }
        } else if (run_y0 >= 0) {
            ink_band_add(bands, &n, run_y0, y, run_x0, run_x1);
            run_y0 = -1;
        }
    }
    for (int i = 0; i < n; i++) {
        const ink_band_t *b = &bands[i];
        blend_canvas_block(c, sw, sh, b->x0, b->y0, b->x1 - b->x0, b->y1 - b->y0,
                           pos_x + b->x0, pos_y + b->y0, fb_w, fb_h);
    }
}

// Whether render_frame leaves this canvas out of the frame altogether.
static bool canvas_left_out(const p4_canvas_t *c, int fb_w, int fb_h) {
    if (!c->is_visible || !c->render_sprite) return true;
    // Alternate mode: the owner's app alone. Whatever else is still
    // visible (a desktop the kernel has not hidden yet) is not composited
    // -- it was laid out for the base framebuffer. The owner's own extra
    // canvases (create_canvas: the RPG demo's scrolling map) are part of its
    // picture and go with it. The system's own overlay (the kanji conversion
    // line) is the other exception: it is laid out for whatever screen is
    // current and has to show over a fullscreen editor as well.
    if (g_smode.alt && c->canvas_id != g_smode.owner &&
        c->z_order < FMRB_GFX_Z_SYSTEM_OVERLAY &&
        !fmrb_app_canvas_extra_of(g_smode.owner, c->canvas_id)) return true;
    // Base mode: a canvas at the high-resolution size is a fullscreen
    // app's that is about to get (or has just left) the high-resolution
    // screen. Laid out for 640x360, it would show as its top-left corner
    // at 3x; leave it out until the switch completes. A viewport canvas
    // is exempt: it is a larger surface on purpose. So is every canvas
    // when the base framebuffer itself is 640x360 (the browser build's
    // 640x360 page): there the desktop and the fullscreen apps are at
    // that size by right, and leaving them out left the screen black.
    // The native compositor's screen wider than that (doc/linux_native
    // L9e) has no high-resolution mode at all: a 640x360 canvas there is
    // a fullscreen app laid out for 640x360, shown as it is.
    if (!g_smode.alt && c->view_w == 0 &&
        (fb_w != DISPLAY_LOCAL_HIRES_W || fb_h != DISPLAY_LOCAL_HIRES_H) &&
#if defined(FMRB_PLATFORM_NATIVE)
        (fb_w < DISPLAY_LOCAL_HIRES_W || fb_h < DISPLAY_LOCAL_HIRES_H) &&
#endif
        c->width == DISPLAY_LOCAL_HIRES_W && c->height == DISPLAY_LOCAL_HIRES_H) return true;
    // The other way round on the 640x360 base (doc/modern_resolution R1b): a
    // fullscreen app's canvas at 426x240 is one laid out for that screen,
    // about to get it or just leaving it; at 2x it would show in the top-left
    // corner. A window can be 426x240 too, so the size alone does not say it:
    // the app context does. Only where the switch goes this way
    // (fmrb_app_high_screen_switches_down: the P4 boards and the native
    // machine's fixed 640x360 form); not the browser's 640x360 page or the
    // native compositor's output, where a plain fullscreen app is 426x240 by
    // right (the compositor's Modern-sized fullscreen).
    if (!g_smode.alt && c->view_w == 0 &&
        fb_w == DISPLAY_LOCAL_HIRES_W && fb_h == DISPLAY_LOCAL_HIRES_H &&
        c->width == DISPLAY_LOCAL_STD_W && c->height == DISPLAY_LOCAL_STD_H &&
        fmrb_app_high_screen_switches_down() &&
        fmrb_app_canvas_fullscreen(c->canvas_id)) return true;
    return false;
}

// Where render_frame puts the canvas. The alternate screen's owner is the whole
// screen by definition, so it goes at (0, 0) whatever position it was given:
// a canvas moved off the origin (a stale window position, a drag that should
// not have happened) must not leave part of the screen to chance.
static void canvas_screen_pos(const p4_canvas_t *c, int *x, int *y) {
    const bool as_owner = g_smode.alt && c->canvas_id == g_smode.owner;
    *x = as_owner ? 0 : c->push_x;
    *y = as_owner ? 0 : c->push_y;
}

// A canvas that writes every framebuffer pixel when it is blended: no colour
// key, and what is shown of its committed frame (the viewport, when it has
// one: up to four blocks that leave no gap) covering the whole framebuffer
// from where it is placed. Nothing composited before it can show,
// so render_frame starts at the topmost such canvas and skips the clear
// (doc/modern_resolution/report/r0b.md).
static bool canvas_covers_frame(const p4_canvas_t *c, int fb_w, int fb_h) {
    if (c->create_use_transparency) return false;
    int w = c->render_sprite->width();
    int h = c->render_sprite->height();
    if (c->view_w != 0) {
        if (c->view_w < w) w = c->view_w;
        if (c->view_h < h) h = c->view_h;
    }
    int x, y;
    canvas_screen_pos(c, &x, &y);
    return x <= 0 && y <= 0 && x + w >= fb_w && y + h >= fb_h;
}

// Composite the canvases from `first` up, with their sprites, into the s_clip
// part of the framebuffer. Returns how many.
static uint32_t compose_canvases(size_t first, int fb_w, int fb_h) {
    uint32_t composited = 0;
    for (size_t i = first; i < g_canvas_count; i++) {
        p4_canvas_t *c = &g_canvases[i];
        if (canvas_left_out(c, fb_w, fb_h)) continue;

        composited++;
        // Composite the committed buffer, never the working one (commit-on-present).
        int sw = c->render_sprite->width();
        int sh = c->render_sprite->height();

        int pos_x, pos_y;
        canvas_screen_pos(c, &pos_x, &pos_y);

        if (c->view_w == 0) {
            // Default path: composite the canvas at its push position -- the
            // whole of it, or, for a colour-keyed one whose ink is known,
            // only the bands that have something in them.
            blend_canvas_inked(c, sw, sh, pos_x, pos_y, fb_w, fb_h);
        } else {
            // Viewport path (SET_CANVAS_VIEWPORT): the canvas is a torus.
            // The source rect may wrap around the canvas edges, so the
            // footprint is composited in up to four blocks. This lets a
            // ring-buffer canvas barely larger than the viewport scroll an
            // arbitrarily large world (the app stamps newly exposed tiles
            // on the hidden side as the viewport moves).
            int vx = c->view_x % sw;
            int vy = c->view_y % sh;
            int vw = (c->view_w < sw) ? c->view_w : sw;
            int vh = (c->view_h < sh) ? c->view_h : sh;
            int w1 = sw - vx; if (w1 > vw) w1 = vw;
            int w2 = vw - w1;
            int h1 = sh - vy; if (h1 > vh) h1 = vh;
            int h2 = vh - h1;

            blend_canvas_block(c, sw, sh, vx, vy, w1, h1,
                               pos_x, pos_y, fb_w, fb_h);
            if (w2 > 0)
                blend_canvas_block(c, sw, sh, 0, vy, w2, h1,
                                   pos_x + w1, pos_y, fb_w, fb_h);
            if (h2 > 0)
                blend_canvas_block(c, sw, sh, vx, 0, w1, h2,
                                   pos_x, pos_y + h1, fb_w, fb_h);
            if (w2 > 0 && h2 > 0)
                blend_canvas_block(c, sw, sh, 0, 0, w2, h2,
                                   pos_x + w1, pos_y + h1, fb_w, fb_h);
        }

        // Sprites use canvas-local coordinates and must not spill outside
        // the canvas footprint on screen (sprite compositing otherwise
        // clips to framebuffer bounds only, leaking sprites onto the
        // desktop and other windows). For viewport canvases the visible
        // footprint is the viewport instead of the full canvas.
        int dx = pos_x, dy = pos_y;
        int cw = sw, ch = sh;
        if (c->view_w > 0) {
            cw = (c->view_w < sw) ? c->view_w : sw;
            ch = (c->view_h < sh) ? c->view_h : sh;
        }
        // SET_SPRITE_CLIP narrows that footprint further: the app confines its
        // sprites to a sub-rect (typically the user area, so they stay off the
        // window frame it drew into the same canvas). The clip shares the
        // sprite coordinate space, i.e. it is relative to the canvas origin on
        // screen, exactly like the composite offset below.
        if (c->clip_w > 0) {
            int sx = pos_x + c->clip_x;
            int sy = pos_y + c->clip_y;
            if (sx > dx) { cw -= (sx - dx); dx = sx; }
            if (sy > dy) { ch -= (sy - dy); dy = sy; }
            if (dx + cw > sx + c->clip_w) cw = sx + c->clip_w - dx;
            if (dy + ch > sy + c->clip_h) ch = sy + c->clip_h - dy;
        }
        if (dx < s_clip.x0) { cw -= s_clip.x0 - dx; dx = s_clip.x0; }
        if (dy < s_clip.y0) { ch -= s_clip.y0 - dy; dy = s_clip.y0; }
        if (dx + cw > s_clip.x1) cw = s_clip.x1 - dx;
        if (dy + ch > s_clip.y1) ch = s_clip.y1 - dy;
        if (cw > 0 && ch > 0) {
            g_framebuffer->setClipRect(dx, dy, cw, ch);
            display_local_sprite_composite(c->canvas_id, g_framebuffer,
                                        pos_x, pos_y);
            g_framebuffer->clearClipRect();
        }
    }
    return composited;
}

#if FMRB_PARTIAL_PRESENT
// ------------------------------------------------------------
// What changed since the last render (doc/reference/partial_present.md)
//
// Worked out right before compositing, by comparing everything that decides
// the picture with what it was at the last render: the canvases composited,
// their order, place, size, viewport, sprite clip and sprites. A command that
// moves or hides something needs no code here. The pixels themselves come from
// the commits (canvas_damage).
//
// THE RULE: whatever decides the picture has to be in shown_canvas_t (or give
// its rectangle to collect_damage, or call canvas_damage). An input added to
// the compositing and forgotten here leaves the old picture on the panel. The
// check of a build with FMRB_PARTIAL_PRESENT=2 finds it.
// ------------------------------------------------------------

// Past this share of the screen the whole frame is as quick or quicker: the
// pixels of a partial one go through the engines twice (measured: about even
// at 45 %, doc/partial_present/report/s2.md).
#define PARTIAL_MAX_PERCENT 35

// What a canvas was composited from; a new input goes in here, before
// `sprites` (compared as bytes up to there).
typedef struct {
    uint16_t id;
    int16_t  x, y;              // on the screen
    uint16_t sw, sh;
    uint16_t view_x, view_y, view_w, view_h;
    uint16_t clip_x, clip_y, clip_w, clip_h;
    damage_rect_t sprites;      // screen coordinates; empty when it has none
} shown_canvas_t;

struct shown_frame_t {
    LGFX_Sprite   *fb;          // nullptr: nothing to compare with
    int            n;
    shown_canvas_t c[DISPLAY_LOCAL_MAX_CANVAS];
};
FMRB_EXT_RAM_BSS_ATTR static shown_frame_t s_shown_frame[2];
FMRB_EXT_RAM_BSS_ATTR static int s_shown_idx;

// From the next frame on, which is a whole one: there is nothing to compare it
// with.
static void partial_set(bool on) {
    if (s_partial_off == !on) return;
    s_partial_off = !on;
    s_shown_frame[s_shown_idx].fb = nullptr;
    g_needs_render = true;
    FMRB_LOGI(TAG, "partial present: %s", on ? "on" : "off (whole frames)");
}

#if FMRB_PARTIAL_PRESENT == 2
bool pp_partial_on(void) { return partial_on(); }
void pp_partial_set(bool on) { partial_set(on); }
#endif

static void damage_add_clipped(damage_list_t *l, int x0, int y0, int x1, int y1, int fb_w, int fb_h) {
    damage_add(l, x0 < 0 ? 0 : x0, y0 < 0 ? 0 : y0, x1 > fb_w ? fb_w : x1, y1 > fb_h ? fb_h : y1);
}

static damage_rect_t shown_footprint(const shown_canvas_t *s) {
    const int w = (s->view_w && s->view_w < s->sw) ? s->view_w : s->sw;
    const int h = (s->view_w && s->view_h < s->sh) ? s->view_h : s->sh;
    return {s->x, s->y, (int16_t)(s->x + w), (int16_t)(s->y + h)};
}

static int shown_find(const shown_frame_t *f, uint16_t id) {
    for (int i = 0; i < f->n; i++) if (f->c[i].id == id) return i;
    return -1;
}

// Fill `out` with what has to be composited and shown again, and take the
// current state as the one to compare with next time. False: all of it.
static bool collect_damage(size_t first, int fb_w, int fb_h, damage_list_t *out) {
    const shown_frame_t *was = &s_shown_frame[s_shown_idx];
    s_shown_idx ^= 1;
    shown_frame_t *now = &s_shown_frame[s_shown_idx];
    now->fb = g_framebuffer;
    now->n = 0;
    out->n = 0;
    const bool same_fb = was->fb == g_framebuffer;
    int last_old = -1;
    bool reordered = false;
    for (size_t i = 0; i < g_canvas_count; i++) {
        p4_canvas_t *c = &g_canvases[i];
        const damage_list_t d = c->damage;
        c->damage.n = 0;
        if (i < first || canvas_left_out(c, fb_w, fb_h)) continue;

        shown_canvas_t *s = &now->c[now->n++];
        memset(s, 0, sizeof(*s));   // compared as bytes
        int px, py;
        canvas_screen_pos(c, &px, &py);
        s->id = c->canvas_id;
        s->x = (int16_t)px;
        s->y = (int16_t)py;
        s->sw = (uint16_t)c->render_sprite->width();
        s->sh = (uint16_t)c->render_sprite->height();
        s->view_x = c->view_x; s->view_y = c->view_y;
        s->view_w = c->view_w; s->view_h = c->view_h;
        s->clip_x = c->clip_x; s->clip_y = c->clip_y;
        s->clip_w = c->clip_w; s->clip_h = c->clip_h;
        const damage_rect_t f = shown_footprint(s);
        int sx0 = 0, sy0 = 0, sx1 = 0, sy1 = 0;
        if (display_local_sprite_bounds(c->canvas_id, &sx0, &sy0, &sx1, &sy1)) {
            sx0 += px; sx1 += px; sy0 += py; sy1 += py;
            if (sx0 < f.x0) sx0 = f.x0;
            if (sy0 < f.y0) sy0 = f.y0;
            if (sx1 > f.x1) sx1 = f.x1;
            if (sy1 > f.y1) sy1 = f.y1;
            if (sx0 < sx1 && sy0 < sy1) {
                s->sprites = {(int16_t)sx0, (int16_t)sy0, (int16_t)sx1, (int16_t)sy1};
            }
        }
        if (!same_fb) continue;

        const int o = shown_find(was, s->id);
        if (o < 0) {
            damage_add_clipped(out, f.x0, f.y0, f.x1, f.y1, fb_w, fb_h);
            continue;
        }
        if (o < last_old) reordered = true;
        else last_old = o;
        const shown_canvas_t *b = &was->c[o];
        // Everything but the sprites' rectangle, which has its own below.
        if (memcmp(b, s, offsetof(shown_canvas_t, sprites)) != 0) {
            const damage_rect_t g = shown_footprint(b);
            damage_add_clipped(out, g.x0, g.y0, g.x1, g.y1, fb_w, fb_h);
            damage_add_clipped(out, f.x0, f.y0, f.x1, f.y1, fb_w, fb_h);
            continue;
        }
        // Sprites move, turn a frame and are drawn into without a word to
        // this code: whatever they cover or covered is taken as changed.
        damage_add_clipped(out, b->sprites.x0, b->sprites.y0, b->sprites.x1, b->sprites.y1, fb_w, fb_h);
        damage_add_clipped(out, s->sprites.x0, s->sprites.y0, s->sprites.x1, s->sprites.y1, fb_w, fb_h);
        for (int k = 0; k < d.n; k++) {
            damage_rect_t r = d.r[k];
            if (s->view_w) { r = f; }   // the viewport wraps: all of what it shows
            else {
                if (r.x1 > s->sw) r.x1 = (int16_t)s->sw;
                if (r.y1 > s->sh) r.y1 = (int16_t)s->sh;
                r.x0 += s->x; r.x1 += s->x; r.y0 += s->y; r.y1 += s->y;
            }
            damage_add_clipped(out, r.x0, r.y0, r.x1, r.y1, fb_w, fb_h);
        }
    }
    if (!same_fb) return false;
    for (int i = 0; i < was->n; i++) {
        if (shown_find(now, was->c[i].id) >= 0) continue;
        const damage_rect_t g = shown_footprint(&was->c[i]);
        damage_add_clipped(out, g.x0, g.y0, g.x1, g.y1, fb_w, fb_h);
    }
    // Two that overlap changed places: every canvas that has another one's
    // old place in the order (rare: a click that raises a window).
    if (reordered) {
        for (int i = 0; i < now->n; i++) {
            for (int j = i + 1; j < now->n; j++) {
                const int oi = shown_find(was, now->c[i].id), oj = shown_find(was, now->c[j].id);
                if (oi < 0 || oj < 0 || oi < oj) continue;
                damage_rect_t a = shown_footprint(&now->c[i]);
                const damage_rect_t b = shown_footprint(&now->c[j]);
                if (b.x0 > a.x0) a.x0 = b.x0;
                if (b.y0 > a.y0) a.y0 = b.y0;
                if (b.x1 < a.x1) a.x1 = b.x1;
                if (b.y1 < a.y1) a.y1 = b.y1;
                damage_add_clipped(out, a.x0, a.y0, a.x1, a.y1, fb_w, fb_h);
            }
        }
    }
    int32_t area = 0;
    for (int i = 0; i < out->n; i++) area += damage_area(&out->r[i]);
    return area * 100 < (int32_t)fb_w * fb_h * PARTIAL_MAX_PERCENT;
}
#endif

static void render_frame(void) {
    if (!g_framebuffer || g_canvas_count == 0) return;

    if (g_first_render) {
        display_backend()->first_frame();
        g_first_render = false;
    }

    // Frame timing (s_ft): the clock is read between the sections.
    memset(&g_display_backend_timing, 0, sizeof(g_display_backend_timing));
    const uint64_t t_start = fmrb_hal_time_get_us();
    uint32_t composited = 0;

    if (g_canvas_count > 1) {
        qsort(g_canvases, g_canvas_count, sizeof(p4_canvas_t), canvas_cmp_zorder);
    }

    int fb_w = g_framebuffer->width();
    int fb_h = g_framebuffer->height();

    // The topmost canvas that covers the whole frame opaquely (the desktop's
    // wallpaper, a fullscreen app): everything under it is hidden, and it
    // overwrites every pixel the clear would have set. Without one, the frame
    // starts black as it always has.
    size_t first = 0;
    bool covered = false;
    for (size_t i = g_canvas_count; i-- > 0;) {
        const p4_canvas_t *c = &g_canvases[i];
        if (canvas_left_out(c, fb_w, fb_h)) continue;
        if (canvas_covers_frame(c, fb_w, fb_h)) {
            first = i;
            covered = true;
            break;
        }
    }
#if FMRB_PARTIAL_PRESENT
    damage_list_t damage;
    const bool partial = partial_on() && collect_damage(first, fb_w, fb_h, &damage);
    if (partial) {
        damage_cursor_moved(&damage);
        for (int i = 0; i < damage.n; i++) {
            const damage_rect_t *r = &damage.r[i];
            s_clip = {r->x0, r->y0, r->x1, r->y1};
            if (!covered) {
                g_framebuffer->fillRect(r->x0, r->y0, r->x1 - r->x0, r->y1 - r->y0, 0);
            }
            const uint32_t n = compose_canvases(first, fb_w, fb_h);
            if (n > composited) composited = n;
        }
    }
#else
    const bool partial = false;
#endif
    if (!partial && !covered) g_framebuffer->clear(0);
    const uint64_t t_cleared = fmrb_hal_time_get_us();
    if (!partial) {
        s_clip = {0, 0, fb_w, fb_h};
        composited = compose_canvases(first, fb_w, fb_h);
    }

    const uint64_t t_composed = fmrb_hal_time_get_us();
    const display_backend_timing_t blend_t = g_display_backend_timing;
    bool captured = false;

    // Remote-desktop capture: grab the composited frame before the SRM
    // scale-out. The writer (this task) never touches the slot locked by
    // the reader; while the reader is slow, frames simply overwrite the
    // other slot and drop.
    // A frame larger than the slots (only possible where they were sized for
    // the base screen, see display_local_capture_enable) is skipped rather than
    // cut short: the reader trusts the size recorded with the slot.
    if (g_cap_enabled && g_cap_buf[0] &&
        (size_t)g_framebuffer->width() * g_framebuffer->height() * 2 <= g_cap_buf_size) {
        void *fb_ptr = g_framebuffer->getBuffer();
        size_t copy_len = (size_t)g_framebuffer->width()
                        * g_framebuffer->height() * 2;

        portENTER_CRITICAL(&g_cap_lock);
        int target;
        if (g_cap_locked_idx >= 0)   target = 1 - g_cap_locked_idx;
        else if (g_cap_front >= 0)   target = 1 - g_cap_front;
        else                         target = 0;
        portEXIT_CRITICAL(&g_cap_lock);

        memcpy(g_cap_buf[target], fb_ptr, copy_len);
        g_smode.cap_w[target] = (uint16_t)g_framebuffer->width();
        g_smode.cap_h[target] = (uint16_t)g_framebuffer->height();

        portENTER_CRITICAL(&g_cap_lock);
        g_cap_front = target;
        g_cap_seq++;
        portEXIT_CRITICAL(&g_cap_lock);
        xSemaphoreGive(g_cap_sem);
        captured = true;
    }
    const uint64_t t_captured = fmrb_hal_time_get_us();

    // Bake the cursor into the framebuffer so the scale-out below writes it to
    // the DSI buffer atomically with the frame (no separate post-scale patch,
    // which would flicker on the live-scanned buffer at high render rates).
    // Restored right after the push so the framebuffer stays cursor-free.
    bool cur_baked = false;
    int cur_x0 = 0, cur_y0 = 0, cur_w = 0, cur_h = 0;
#if FMRB_PARTIAL_PRESENT
    const bool shown = partial && present_damage(&damage);
#else
    const bool shown = false;
#endif
    if (g_cursor_visible && !shown) {
        cur_baked = framebuffer_bake_cursor(g_cursor_x, g_cursor_y, s_cursor_save,
                                            &cur_x0, &cur_y0, &cur_w, &cur_h);
    }

    // Hand the finished frame to the output backend: scale and rotate onto
    // the panel (PPA SRM on the device, pushRotateZoom in software).
    if (!shown) display_backend()->present(g_framebuffer, g_fb_aligned_size);

    // Restore the framebuffer region under the cursor (the cursor is now on the
    // DSI buffer as part of the pushed frame). Record it as drawn so a later
    // fast-path move erases it from the right place.
    if (cur_baked) {
        framebuffer_restore_cursor(s_cursor_save, cur_x0, cur_y0, cur_w, cur_h);
        g_cursor_drawn   = true;
        g_cursor_drawn_x = g_cursor_x;
        g_cursor_drawn_y = g_cursor_y;
    } else if (!shown) {
        g_cursor_drawn = false;
    }

    const uint64_t t_end = fmrb_hal_time_get_us();
#if FMRB_PARTIAL_PRESENT == 2
    {
        uint32_t px = shown ? 0 : (uint32_t)fb_w * fb_h;
        if (shown) for (int i = 0; i < damage.n; i++) px += (uint32_t)damage_area(&damage.r[i]);
        const int kind = shown ? PP_PARTIAL : PP_FULL;
        pp_note(kind, (uint32_t)(t_end - t_start), (uint32_t)(t_composed - t_start),
                (uint32_t)(t_end - t_captured), px);
        pp_after(kind);
    }
#endif
    s_ft.frames++;
    s_ft.canvases += composited;
    if (composited > s_ft.canvases_max) s_ft.canvases_max = composited;
    frame_timing_add(FT_TOTAL,      (uint32_t)(t_end - t_start));
    frame_timing_add(FT_CLEAR,      (uint32_t)(t_cleared - t_start));
    frame_timing_add(FT_COMPOSE,    (uint32_t)(t_composed - t_cleared));
    frame_timing_add(FT_BLEND_SYNC, blend_t.blend_sync_us);
    frame_timing_add(FT_BLEND_HW,   blend_t.blend_hw_us);
    if (captured) {
        s_ft.captures++;
        frame_timing_add(FT_CAPTURE, (uint32_t)(t_captured - t_composed));
    }
    frame_timing_add(FT_OUT,        (uint32_t)(t_end - t_captured));
    frame_timing_add(FT_OUT_SYNC,   g_display_backend_timing.out_sync_us);
    frame_timing_add(FT_OUT_HW,     g_display_backend_timing.out_hw_us);
}

// ============================================================
// Screen mode switching (see the screen mode block near the top).
// Display task context only.
// ============================================================

static uint32_t now_ms(void) {
    return (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
}

// Make the next pass of the task loop render, without waiting out the
// pacing interval: a switch has to be followed by a whole frame at once.
static void render_asap(void) {
    g_needs_render = true;
    uint32_t now = pace_now_us();
    s_pace.last_render_us = now - RENDER_MIN_INTERVAL_US;
    s_pace.last_present_render_us = now - PRESENT_MIN_INTERVAL_US;
    s_pace.last_present_us = now - PRESENT_SETTLE_US;
}

// Whether w x h is the alternate screen for this base: 640x360 from a base
// smaller than that (the fullscreen high-resolution mode), 426x240 from the
// 640x360 base (an app laid out for 426x240, doc/modern_resolution R1b).
static bool screen_mode_alt_ok(uint16_t w, uint16_t h) {
    if (w == DISPLAY_LOCAL_HIRES_W && h == DISPLAY_LOCAL_HIRES_H) {
        return g_display_width < DISPLAY_LOCAL_HIRES_W && g_display_height < DISPLAY_LOCAL_HIRES_H;
    }
    if (w == DISPLAY_LOCAL_STD_W && h == DISPLAY_LOCAL_STD_H) {
        return g_display_width == DISPLAY_LOCAL_HIRES_W && g_display_height == DISPLAY_LOCAL_HIRES_H;
    }
    return false;
}

// The alternate framebuffer, allocated the first time the mode is asked for
// and kept from then on (a second mode switch must not be able to fail on
// memory). The base never changes while the display runs, so neither does
// the alternate size.
static bool screen_mode_ensure_alt_fb(uint16_t w, uint16_t h) {
    if (g_smode.fb_alt) {
        if (g_smode.alt_w == w && g_smode.alt_h == h) return true;
        FMRB_LOGE(TAG, "screen mode: the alternate screen is %ux%u, not %ux%u",
                  g_smode.alt_w, g_smode.alt_h, w, h);
        return false;
    }
    size_t aligned = 0;
    void *buf = ppa_alloc_buffer((size_t)w * h * 2, &aligned);
    if (!buf) {
        FMRB_LOGE(TAG, "screen mode: no PSRAM for the %ux%u framebuffer", w, h);
        return false;
    }
    auto *fb = new LGFX_Sprite(&lcd());
    // Depth must be set BEFORE setBuffer (see canvas_alloc)
    set_ppa_native_depth(fb);
    fb->setBuffer(buf, w, h);
    g_smode.fb_alt = fb;
    g_smode.fb_alt_size = aligned;
    g_smode.alt_w = w;
    g_smode.alt_h = h;
    FMRB_LOGI(TAG, "screen mode: %ux%u framebuffer allocated (%u bytes PSRAM)",
              w, h, (unsigned)aligned);
    return true;
}

// Whether canvas c is at the alternate size (false before the first request).
static bool screen_mode_at_alt(const p4_canvas_t *c) {
    return g_smode.fb_alt && c->width == g_smode.alt_w && c->height == g_smode.alt_h;
}

// The input sources (touch, USB mouse, remote input) clamp and scale to the
// screen size host_task holds. The kernel sets it when it asks for a mode;
// this keeps it true when the display decides by itself (an owner that went
// away, a switch that was cancelled, the fallback in screen_mode_poll), so
// the pointer cannot be left in the coordinates of a screen not shown.
static void screen_mode_tell_input(void) {
    if (g_smode.alt) {
        fmrb_host_set_screen_size(g_smode.alt_w, g_smode.alt_h);
    } else {
        fmrb_host_set_screen_size(0, 0);
    }
}

// Swap the framebuffer: the switch itself. The cursor keeps its place on the
// screen (scaled by the ratio of the two sizes) until the next input event
// sets it in the new coordinates.
static void screen_mode_apply(bool alt, const char *why) {
    LGFX_Sprite *to     = alt ? g_smode.fb_alt : g_smode.fb_base;
    size_t       to_len = alt ? g_smode.fb_alt_size : g_smode.fb_base_size;
    // Only a pending switch has waited; an owner hidden or deleted switches
    // back at once.
    uint32_t waited = g_smode.pending ? now_ms() - g_smode.pending_since_ms : 0;
    g_smode.pending = false;
    if (!to) return;

    const int ow = g_framebuffer ? g_framebuffer->width()  : to->width();
    const int oh = g_framebuffer ? g_framebuffer->height() : to->height();
    g_framebuffer     = to;
    g_fb_aligned_size = to_len;
    g_smode.alt       = alt;
    if (!alt) {
        g_smode.owner = 0;
        g_smode.owner_resize_unacked = false;
    }
    g_smode.switches++;
    g_smode.owner_unshowable_since_ms = 0;
    screen_mode_tell_input();

    const int nw = to->width();
    const int nh = to->height();
    if (ow > 0 && oh > 0) {
        g_cursor_x = g_cursor_x * nw / ow;
        g_cursor_y = g_cursor_y * nh / oh;
    }
    // The next render bakes the cursor into the new frame; the old patch goes
    // with the old picture, which the full present overwrites.
    g_cursor_drawn = false;

    FMRB_LOGI(TAG, "screen mode: %dx%d owner=%u (%s, waited %lums, switch #%lu)",
              nw, nh, g_smode.owner, why, (unsigned long)waited,
              (unsigned long)g_smode.switches);
    render_asap();
}

// A pending switch completes when the owner has committed a frame at the
// new size. For the way back, also when the owner is gone or hidden (then
// there is nothing of it left to wait for).
static void screen_mode_try_complete(void) {
    if (!g_smode.pending) return;
    p4_canvas_t *c = canvas_find(g_smode.owner);
    if (g_smode.pending_alt) {
        if (!c) {
            g_smode.pending = false;
            g_smode.owner = 0;
            g_smode.owner_resize_unacked = false;
            FMRB_LOGW(TAG, "screen mode: owner canvas gone before the switch, staying %dx%d",
                      g_framebuffer->width(), g_framebuffer->height());
            screen_mode_tell_input();
            render_asap();
            return;
        }
        if (c->committed_fresh && screen_mode_at_alt(c)) {
            screen_mode_apply(true, "owner presented");
        }
    } else {
        if (!c || !c->is_visible) {
            screen_mode_apply(false, "owner gone");
        } else if (c->committed_fresh &&
                   c->width <= g_display_width && c->height <= g_display_height) {
            screen_mode_apply(false, "owner presented");
        }
    }
}

// The owner the screen was taken back from presented its frame at the
// alternate size after all (late_owner): it gets the screen now. The kernel
// still holds the mode for it, so nothing else will ask.
static void screen_mode_late_present(uint16_t canvas_id) {
    if (canvas_id == 0 || canvas_id != g_smode.late_owner) return;
    if (g_smode.alt || g_smode.pending || !g_smode.fb_alt) return;
    p4_canvas_t *c = canvas_find(canvas_id);
    if (!c || !c->is_visible || !c->committed_fresh || !screen_mode_at_alt(c)) return;
    g_smode.late_owner = 0;
    g_smode.owner = canvas_id;
    g_smode.owner_resize_unacked = false;
    screen_mode_apply(true, "owner presented late");
}

// SET_SCREEN_MODE. width/height 0 (or the base size) asks for the base mode.
// The last request wins: a new one replaces whatever is pending.
static void screen_mode_request(uint16_t owner, uint16_t w, uint16_t h, uint8_t flags) {
    if (!g_smode.fb_base) {
        FMRB_LOGW(TAG, "SET_SCREEN_MODE before INIT_DISPLAY, ignored");
        return;
    }
    const bool want_alt = (w != 0 && h != 0 &&
                           !(w == g_display_width && h == g_display_height));
    if (want_alt) {
        if (!screen_mode_alt_ok(w, h)) {
            FMRB_LOGW(TAG, "SET_SCREEN_MODE: %ux%u is not a mode on the %ux%u screen",
                      w, h, g_display_width, g_display_height);
            return;
        }
        if (!canvas_find(owner)) {
            FMRB_LOGW(TAG, "SET_SCREEN_MODE: owner canvas %u not found", owner);
            return;
        }
        if (!screen_mode_ensure_alt_fb(w, h)) return;
    }
    // A request, either way, supersedes a late owner's claim.
    g_smode.late_owner = 0;
    FMRB_LOGI(TAG, "SET_SCREEN_MODE: owner=%u %ux%u flags=0x%02x (now %dx%d%s)",
              owner, w, h, flags, g_framebuffer->width(), g_framebuffer->height(),
              g_smode.pending ? ", a switch pending" : "");

    if (want_alt == g_smode.alt) {
        // Already in that mode. Drop a pending switch the other way, and
        // (alternate) hand the screen to this owner.
        if (g_smode.pending) {
            g_smode.pending = false;
            render_asap();
        }
        if (want_alt && owner != g_smode.owner) {
            g_smode.owner = owner;
            g_smode.owner_resize_unacked = false;
            g_smode.owner_unshowable_since_ms = 0;  // its own wait starts now
            render_asap();
        }
        return;
    }

    g_smode.pending          = true;
    g_smode.pending_alt      = want_alt;
    g_smode.pending_since_ms = now_ms();
    // Going back, the canvas to wait for is the one on screen now.
    if (want_alt && owner != g_smode.owner) {
        g_smode.owner = owner;
        g_smode.owner_resize_unacked = false;
    }
    screen_mode_try_complete();
}

// Called when a canvas is hidden or about to be deleted. If it owns the
// alternate screen, the screen goes back to the base mode now.
static void screen_mode_owner_leaving(uint16_t canvas_id, const char *why) {
    if (canvas_id != 0 && canvas_id == g_smode.late_owner) g_smode.late_owner = 0;
    if (canvas_id == 0 || canvas_id != g_smode.owner) return;
    if (g_smode.alt) {
        screen_mode_apply(false, why);
    } else if (g_smode.pending && g_smode.pending_alt) {
        g_smode.pending = false;
        g_smode.owner = 0;
        g_smode.owner_resize_unacked = false;
        FMRB_LOGI(TAG, "screen mode: switch cancelled (%s)", why);
        screen_mode_tell_input();
        render_asap();
    }
}

static bool screen_mode_owner_showable(void);

// Task loop: give up waiting after SCREEN_MODE_WAIT_MS and switch anyway, so
// an owner that never presents cannot freeze the screen.
//
// The same bound holds once in the alternate mode. Nothing is rendered there
// unless the owner has a frame at that size to show (screen_mode_can_render),
// so an owner that stops having one -- resized to another size, hidden without
// the hide reaching this task, handed the screen while it had no frame --
// would otherwise hold the last picture for good, and the screen would look
// hung. The ordinary way out (the kernel resizes the canvas, then asks for the
// base mode) takes a few milliseconds; if the owner is still unshowable after
// SCREEN_MODE_WAIT_MS, the display goes back to the base mode by itself.
static void screen_mode_poll(void) {
    if (g_smode.pending) {
        if (now_ms() - g_smode.pending_since_ms < SCREEN_MODE_WAIT_MS) return;
        bool to_alt = g_smode.pending_alt;
        screen_mode_apply(to_alt, "timed out");
        g_smode.force_render = true;
        return;
    }
    if (!g_smode.alt) return;
    if (screen_mode_owner_showable()) {
        g_smode.owner_unshowable_since_ms = 0;
        return;
    }
    const uint32_t now = now_ms();
    if (g_smode.owner_unshowable_since_ms == 0) {
        g_smode.owner_unshowable_since_ms = now ? now : 1;
        return;
    }
    if (now - g_smode.owner_unshowable_since_ms < SCREEN_MODE_WAIT_MS) return;
    p4_canvas_t *c = canvas_find(g_smode.owner);
    FMRB_LOGW(TAG, "screen mode: owner %u has shown no %ux%u frame for %lums "
              "(%s), back to the base screen",
              g_smode.owner, g_smode.alt_w, g_smode.alt_h,
              (unsigned long)(now - g_smode.owner_unshowable_since_ms),
              !c ? "gone" : !c->is_visible ? "hidden" :
              !screen_mode_at_alt(c) ? "wrong size" : "no frame");
    // Still there (only late, or hidden for now): it may yet present its
    // frame at the alternate size, and then it gets the screen back
    // (screen_mode_late_present).
    const uint16_t late = c ? g_smode.owner : 0;
    screen_mode_apply(false, "owner unshowable");
    g_smode.late_owner = late;
    g_smode.force_render = true;
}

// Whether render_frame may run now. Pending: no, the previous picture is
// held. Alternate: only once the owner's committed frame is at the alternate
// size (on the way out the kernel resizes the canvas before it asks for the
// base mode, and that frame must not be shown at the alternate scale).
static bool screen_mode_can_render(void) {
    if (g_smode.pending) return false;
    if (g_smode.force_render) {
        g_smode.force_render = false;
        return true;
    }
    if (!g_smode.alt) return true;
    return screen_mode_owner_showable();
}

// In the alternate mode: the owner has a committed frame at that size, on a
// visible canvas.
static bool screen_mode_owner_showable(void) {
    p4_canvas_t *c = canvas_find(g_smode.owner);
    return c && c->is_visible && c->committed_fresh &&
           c->width == g_framebuffer->width() && c->height == g_framebuffer->height();
}

// ============================================================
// ACK response sender
// ============================================================

/* Fixed-buffer msgpack sink, so packing an ACK costs no allocation.
   msgpack_sbuffer would malloc and then realloc as it grows, and the packer
   inlines that write callback into this TU, out of reach of the allocator remap
   the msgpack-esp32 component applies to its own sources. Every ACK is a header
   plus a response struct of at most a handful of bytes, so a small stack buffer
   covers all of them; overflow is reported rather than truncated silently. */
struct ack_buf_t {
    uint8_t *buf;
    size_t   cap;
    size_t   len;
    bool     overflow;
};

static int ack_buf_write(void *data, const char *b, size_t l) {
    auto *f = (ack_buf_t *)data;
    if (f->len + l > f->cap) { f->overflow = true; return -1; }
    memcpy(f->buf + f->len, b, l);
    f->len += l;
    return 0;
}

/* array(4) + three small ints + a bin header, then the payload. The largest
   response is the NSF status (audio_commands.h), 12 bytes, so this has ample
   slack. */
#define DISPLAY_LOCAL_ACK_BUF_SIZE 64

static void send_ack(uint8_t msg_type, uint8_t seq, const uint8_t *data, size_t data_len) {
    uint8_t  storage[DISPLAY_LOCAL_ACK_BUF_SIZE];
    ack_buf_t sink = { storage, sizeof(storage), 0, false };
    msgpack_packer pk;
    msgpack_packer_init(&pk, &sink, ack_buf_write);

    msgpack_pack_array(&pk, 4);
    msgpack_pack_uint8(&pk, msg_type);
    msgpack_pack_uint8(&pk, seq);
    msgpack_pack_uint8(&pk, FMRB_LINK_RESPONSE_MSG_ACK);

    if (data && data_len > 0) {
        msgpack_pack_bin(&pk, data_len);
        msgpack_pack_bin_body(&pk, data, data_len);
    } else {
        msgpack_pack_nil(&pk);
    }

    if (sink.overflow) {
        FMRB_LOGE(TAG, "ACK too large to pack: type=0x%02x seq=%u data_len=%zu (cap=%d)",
                  msg_type, seq, data_len, DISPLAY_LOCAL_ACK_BUF_SIZE);
        return;
    }

    fmrb_link_message_t resp = {
        .data = sink.buf,
        .size = sink.len,
    };
    fmrb_hal_link_local_send_response(FMRB_LINK_CHANNEL_DEFAULT, &resp, 1000);
}

// Render a frame that a prior PRESENT (or composition change) left pending,
// before the command stream mutates any canvas. PRESENT sets g_needs_render
// once the frame is complete; rendering here -- at the top of the next command,
// in order -- guarantees the render never runs against a half-drawn next frame.
// A timer-fired render (the old loop) could fire between a frame's clear and
// its bars and composite the blank intermediate (doc/p4_display_flicker/).
// g_needs_render is only set at a frame boundary, so this fires at most once
// per frame (the first command after a present).
// Account one render that started at start_ms; every 5 s keep the window's
// figures (display_local_stats) and, with uart_stats, log them.
static void note_render(uint32_t start_ms) {
    uint32_t render_ms =
        (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS) - start_ms;
    shown_note_render();
    g_stat_frames++;
    g_stat_render_ms_total += render_ms;
    if (s_cst.msgs_since_render > s_cst.msgs_per_render_max)
        s_cst.msgs_per_render_max = s_cst.msgs_since_render;
    s_cst.msgs_since_render = 0;
    if (render_ms > g_stat_render_ms_max) g_stat_render_ms_max = render_ms;
    if ((uint32_t)(start_ms - g_stat_last_ms) >= 5000) {
        s_last_stats.closed_ms = start_ms;
        s_last_stats.frames = g_stat_frames;
        s_last_stats.render_avg_ms = g_stat_render_ms_total / g_stat_frames;
        s_last_stats.render_max_ms = g_stat_render_ms_max;
        if (fmrb_uart_stats_enabled()) {
            FMRB_LOGI(TAG, "render: %lu frames/5s avg=%lums max=%lums",
                      (unsigned long)s_last_stats.frames,
                      (unsigned long)s_last_stats.render_avg_ms,
                      (unsigned long)s_last_stats.render_max_ms);
        }
        cursor_stats_log();
        frame_timing_log();
        shown_log();
        flash_probe_log();
        g_stat_frames = 0;
        g_stat_render_ms_total = 0;
        g_stat_render_ms_max = 0;
        g_stat_last_ms = start_ms;
    }
}

// ============================================================
// GFX command dispatcher
// Returns: 0 = success, no ACK sent
//          1 = ACK with data already sent
//         -1 = error / unimplemented
// ============================================================

// EXPORT_FRAME: write what the last present composited to a JPEG file.
//
// Commands are handled in the task that renders, and a render is deferred and
// paced -- so when this command arrives, right behind the present it belongs
// to, that present has not reached the framebuffer yet. Render it here, out
// of the pacing, and take the pixels from the framebuffer directly: that is
// the same RGB565 the remote-desktop capture copies, before the cursor is
// baked in, so an exported slide carries no mouse pointer.
//
// Synchronous on purpose. The whole encode and write finish before the next
// command is read, so an app can queue present/export per slide and know the
// pictures come out in that order; it learns the last one landed by finding
// the file (core and display share this filesystem).
#define EXPORT_FRAME_QUALITY 90

// The same picture as a BMP, for a build with no JPEG encoder.
//
// The browser is that build: EXPORT_FRAME rides the P4's hardware encoder,
// which wasm has no answer for, so the export used to fail while PicoRabbit
// reported success (it does not read the reply -- on the Linux simulator the
// pictures land on the graphics side, out of the core's reach, so it only
// waits). A slide deck is flat colour and text; a lossless BMP is the better
// picture anyway, and it is the format the simulator has always written, so
// the app's own naming (.jpg on a device, .bmp otherwise) already fits.
//
// 24-bit BGR, bottom-up, rows padded to four bytes: what every reader
// expects and what the simulator produces, byte for byte.
//
// The pixels come out through readRectRGB rather than being unpacked here:
// reading the RGB565 buffer by hand meant guessing its byte order, and the
// guess was wrong (a comment elsewhere in this file calls the panel's format
// "swap565", which this sprite is not), so every colour came out rotated a
// channel and red arrived as blue. The library knows how its own sprite is
// stored.
//
// It fills lgfx::bgr888_t, whose members are declared r, g, b IN THAT ORDER
// -- the name describes the convention it converts from, not the bytes it
// writes. BMP wants blue first, so each pixel's ends are swapped after the
// read. Checked against the screen: with the swap the exported picture
// matches pixel for pixel, without it red and blue trade places.
static bool export_frame_bmp(const char *path)
{
    const int w = g_framebuffer->width();
    const int h = g_framebuffer->height();
    const size_t row = ((size_t)w * 3 + 3) & ~(size_t)3;
    const size_t pixels = row * (size_t)h;

    // One row at a time: 426x240 would be 300 KB held at once for no reason,
    // and a bigger screen proportionally more.
    uint8_t *line = (uint8_t *)fmrb_sys_malloc(row);
    if (!line) {
        FMRB_LOGE(TAG, "EXPORT_FRAME: no memory for a %u-byte row",
                  (unsigned)row);
        return false;
    }
    memset(line, 0, row);

    FILE *fp = fopen(path, "wb");
    if (!fp) {
        FMRB_LOGE(TAG, "EXPORT_FRAME: cannot open %s", path);
        fmrb_sys_free(line);
        return false;
    }

    uint8_t head[54];
    memset(head, 0, sizeof(head));
    const uint32_t fsz = (uint32_t)(sizeof(head) + pixels);
    head[0] = 'B'; head[1] = 'M';
    head[2] = (uint8_t)fsz; head[3] = (uint8_t)(fsz >> 8);
    head[4] = (uint8_t)(fsz >> 16); head[5] = (uint8_t)(fsz >> 24);
    head[10] = 54;                        /* pixels start here */
    head[14] = 40;                        /* BITMAPINFOHEADER  */
    head[18] = (uint8_t)w; head[19] = (uint8_t)(w >> 8);
    head[20] = (uint8_t)(w >> 16); head[21] = (uint8_t)(w >> 24);
    head[22] = (uint8_t)h; head[23] = (uint8_t)(h >> 8);
    head[24] = (uint8_t)(h >> 16); head[25] = (uint8_t)(h >> 24);
    head[26] = 1;                         /* planes            */
    head[28] = 24;                        /* bits per pixel    */
    head[34] = (uint8_t)pixels; head[35] = (uint8_t)(pixels >> 8);
    head[36] = (uint8_t)(pixels >> 16); head[37] = (uint8_t)(pixels >> 24);

    bool ok = (fwrite(head, 1, sizeof(head), fp) == sizeof(head));
    for (int y = h - 1; ok && y >= 0; y--) {
        // Bottom-up, which is what a BMP without a negative height means.
        g_framebuffer->readRectRGB(0, y, w, 1, line);
        for (size_t i = 0; i + 2 < (size_t)w * 3; i += 3) {
            const uint8_t t = line[i];
            line[i] = line[i + 2];
            line[i + 2] = t;
        }
        ok = (fwrite(line, 1, row, fp) == row);
    }

    if (fclose(fp) != 0 || !ok) {
        FMRB_LOGE(TAG, "EXPORT_FRAME: short write to %s", path);
        remove(path);
        ok = false;
    } else {
        FMRB_LOGI(TAG, "EXPORT_FRAME: wrote %s (%u bytes)", path,
                  (unsigned)fsz);
    }
    fmrb_sys_free(line);
    return ok;
}

static bool export_frame_jpeg(const char *path)
{
    if (!g_framebuffer) {
        FMRB_LOGE(TAG, "EXPORT_FRAME: no framebuffer");
        return false;
    }

    if (g_needs_render && screen_mode_can_render()) {
        g_needs_render = false;
        render_frame();
        pace_rendered(pace_now_us());
    }

    // The encoder owns one staging and one output buffer, shared with the
    // MJPEG stream. Wait for it rather than corrupt a frame someone is
    // sending; two seconds is many frames at the stream's pace.
    fmrb_err_t err = rd_encoder_jpeg_lock(3000);
    if (err != FMRB_OK) {
        FMRB_LOGE(TAG, "EXPORT_FRAME: encoder busy");
        return false;
    }

    bool ok = false;
    err = rd_encoder_jpeg_init((uint16_t)g_framebuffer->width(),
                               (uint16_t)g_framebuffer->height(),
                               EXPORT_FRAME_QUALITY);
    if (err == FMRB_ERR_NOT_SUPPORTED) {
        // No encoder in this build at all -- write the picture instead of
        // failing. Only for "not supported": a busy or broken encoder is a
        // fault to report, not a reason to quietly change format.
        rd_encoder_jpeg_unlock();
        return export_frame_bmp(path);
    }
    if (err != FMRB_OK) {
        FMRB_LOGE(TAG, "EXPORT_FRAME: encoder init failed: %d", err);
    } else {
        const uint8_t *jpeg = NULL;
        size_t jpeg_len = 0;
        err = rd_encoder_jpeg_encode_q(
            (const uint16_t *)g_framebuffer->getBuffer(),
            EXPORT_FRAME_QUALITY, &jpeg, &jpeg_len);
        if (err != FMRB_OK) {
            FMRB_LOGE(TAG, "EXPORT_FRAME: encode failed: %d", err);
        } else {
            FILE *fp = fopen(path, "wb");
            if (!fp) {
                FMRB_LOGE(TAG, "EXPORT_FRAME: cannot open %s", path);
            } else {
                size_t wrote = fwrite(jpeg, 1, jpeg_len, fp);
                // A short card write leaves a truncated picture behind, which
                // reads as a corrupt file later; say so now and delete it.
                if (fclose(fp) != 0 || wrote != jpeg_len) {
                    FMRB_LOGE(TAG, "EXPORT_FRAME: short write %u/%u to %s",
                              (unsigned)wrote, (unsigned)jpeg_len, path);
                    remove(path);
                } else {
                    FMRB_LOGI(TAG, "EXPORT_FRAME: wrote %s (%u bytes)",
                              path, (unsigned)jpeg_len);
                    ok = true;
                }
            }
        }
    }
    rd_encoder_jpeg_unlock();
    return ok;
}

// One pixel of a PNG (RGB332, by fmrb_png332_pngle.h) into an RGB565 sprite
// image, converted as a BMP's pixels are.
static void sprite_png_put(void *ud, uint32_t x, uint32_t y, uint8_t rgb332)
{
    ((LGFX_Sprite *)ud)->drawPixel((int32_t)x, (int32_t)y, rgb332);
}

static inline int imin(int a, int b) { return a < b ? a : b; }
static inline int imax(int a, int b) { return a > b ? a : b; }

// DRAW_TILE_SCALED (fmrb_link_protocol.h), as graphics-audio draws it: each
// source pixel as a k x k block (scale k >= 1), or every d-th pixel of every
// d-th row (scale -d). A row's run of one colour is one fillRect, transparent
// runs are skipped, and every rect is cut to the target and to the command's
// clip rect here, so the target's own clip state is never touched. Values are
// compared and written raw, as DRAW_TILE does.
static void draw_tile_scaled(LGFX_Sprite *src, LGFX_Sprite *dst,
                             const fmrb_link_graphics_draw_tile_scaled_t *cmd,
                             bool use_trans, uint16_t trans_raw, int *out_y0, int *out_y1)
{
    *out_y0 = *out_y1 = 0;
    int k = cmd->scale;
    if (k > FMRB_LINK_TILE_SCALE_MAX) k = FMRB_LINK_TILE_SCALE_MAX;
    if (k < -FMRB_LINK_TILE_SCALE_MAX) k = -FMRB_LINK_TILE_SCALE_MAX;
    const int step = k < -1 ? -k : 1;   // source pixels per destination pixel
    const int cell = k > 1 ? k : 1;     // destination pixels per source pixel

    int cx0 = 0, cy0 = 0, cx1 = dst->width(), cy1 = dst->height();
    if (cmd->clip_w > 0 && cmd->clip_h > 0) {
        cx0 = imax(cx0, cmd->clip_x);
        cy0 = imax(cy0, cmd->clip_y);
        cx1 = imin(cx1, cmd->clip_x + (int)cmd->clip_w);
        cy1 = imin(cy1, cmd->clip_y + (int)cmd->clip_h);
    }
    if (cx0 >= cx1 || cy0 >= cy1) return;
    *out_y0 = imax(cy0, (int)cmd->dst_y);
    *out_y1 = imin(cy1, (int)cmd->dst_y + (((int)cmd->h + step - 1) / step) * cell);

    const int sw = src->width();
    const int sh = src->height();
    const int out_w = ((int)cmd->w + step - 1) / step;
    const int out_h = ((int)cmd->h + step - 1) / step;
    for (int j = 0; j < out_h; j++) {
        const int sy = cmd->src_y + j * step;
        if (sy < 0 || sy >= sh) continue;
        int y0 = cmd->dst_y + j * cell;
        int y1 = y0 + cell;
        if (y1 <= cy0) continue;
        if (y0 >= cy1) break;
        y0 = imax(y0, cy0);
        y1 = imin(y1, cy1);
        int i = 0;
        while (i < out_w) {
            const int sx = cmd->src_x + i * step;
            if (sx < 0 || sx >= sw) { i++; continue; }
            const uint16_t c = (uint16_t)src->readPixelValue(sx, sy);
            int n = 1;
            while (i + n < out_w) {
                const int nx = cmd->src_x + (i + n) * step;
                if (nx < 0 || nx >= sw || (uint16_t)src->readPixelValue(nx, sy) != c) break;
                n++;
            }
            if (!(use_trans && c == trans_raw)) {
                const int x0 = imax(cx0, cmd->dst_x + i * cell);
                const int x1 = imin(cx1, cmd->dst_x + (i + n) * cell);
                if (x0 < x1) dst->fillRect(x0, y0, x1 - x0, y1 - y0, (lgfx::rgb565_t){c});
            }
            i += n;
        }
    }
}

// A solid fill of a canvas's own working buffer by the backend's engine
// (display_backend_t.fill_pixels), when it has one and the target is that
// buffer (not a SpriteImage). The rectangle is clipped the way LovyanGFX
// clips a fillRect, and the pixel is the one LovyanGFX would write for the
// RGB332 colour. False when the caller has to draw it.
static bool canvas_fill_hw(uint16_t canvas_id, LGFX_Sprite *s,
                           int x, int y, int w, int h, uint8_t color332) {
    const display_backend_t *be = display_backend();
    if (!be->fill_pixels || !s) return false;
    p4_canvas_t *c = canvas_find(canvas_id);
    if (!c || s != c->sprite) return false;
    void *buf = s->getBuffer();
    if (!buf) return false;
    if (w < 0) { x += w; w = -w; }  // as LovyanGFX's fillRect takes them
    if (h < 0) { y += h; h = -h; }
    int32_t cx, cy, cw, ch;
    s->getClipRect(&cx, &cy, &cw, &ch);
    int x0 = imax(x, (int)cx), y0 = imax(y, (int)cy);
    int x1 = imin(x + w, (int)(cx + cw)), y1 = imin(y + h, (int)(cy + ch));
    if (x1 <= x0 || y1 <= y0) return true;  // nothing on the canvas to fill
    lgfx::rgb332_t c332; c332.raw = color332;
    lgfx::rgb565_t c565; c565 = c332;
    return be->fill_pixels(buf, c->buf_aligned_size, (int)s->width(), (int)s->height(),
                           x0, y0, x1 - x0, y1 - y0, c565.raw);
}

// The triangle t as LGFXBase::fillTriangle fills it, the same steps down its
// two sides and so the same pixels, but with each row written straight into the
// canvas instead of through a virtual call and a pattern copy. False when it is
// not for here (flat, a line, or not a plain RGB565 sprite): the caller's
// fillTriangle does it. Keep it in step with M5GFX's.
static bool fill_triangle_565(LGFX_Sprite *s, const int16_t t[6], uint8_t color)
{
    if (s->getColorDepth() != lgfx::rgb565_nonswapped || s->getRotation() != 0) return false;
    auto *buf = (uint16_t *)s->getBuffer();
    if (!buf) return false;
    int32_t x0 = t[0], y0 = t[1], x1 = t[2], y1 = t[3], x2 = t[4], y2 = t[5];
    if (y0 > y1) { std::swap(y0, y1); std::swap(x0, x1); }
    if (y1 > y2) { std::swap(y2, y1); std::swap(x2, x1); }
    if (y0 > y1) { std::swap(y0, y1); std::swap(x0, x1); }
    if (y0 == y2 || (x1 - x0) * (y2 - y0) == (x2 - x0) * (y1 - y0)) return false;

    int32_t cx, cy, cw, ch;
    s->getClipRect(&cx, &cy, &cw, &ch);
    const int32_t right = cx + cw, bottom = cy + ch, stride = s->width();
    const uint16_t c = (uint16_t)s->getColorConverter()->convert(color);
    auto row = [&](int32_t a, int32_t y, int32_t b) {
        if (y < cy || y >= bottom) return;
        if (a < cx) a = cx;
        if (b >= right) b = right - 1;
        uint16_t *d = buf + y * stride + a;
        int32_t n = b - a + 1;
        if (n > 0 && ((uintptr_t)d & 2)) { *d++ = c; n--; }
        const uint32_t cc = ((uint32_t)c << 16) | c;
        for (; n >= 2; n -= 2, d += 2) *(uint32_t *)(void *)d = cc;
        if (n > 0) *d = c;
    };

    int32_t dy1 = y1 - y0, dy2 = y2 - y0;
    const bool change = (x1 - x0) * dy2 > (x2 - x0) * dy1;
    int32_t dx1 = abs(x1 - x0), dx2 = abs(x2 - x0);
    int32_t xstep1 = x1 < x0 ? -1 : 1, xstep2 = x2 < x0 ? -1 : 1;
    int32_t a = x0, b = x0;
    if (change) {
        std::swap(dx1, dx2);
        std::swap(dy1, dy2);
        std::swap(xstep1, xstep2);
    }
    int32_t err1 = (std::max(dx1, dy1) >> 1) + (xstep1 < 0 ? std::min(dx1, dy1) : dx1);
    int32_t err2 = (std::max(dx2, dy2) >> 1) + (xstep2 > 0 ? std::min(dx2, dy2) : dx2);
    if (y0 != y1) {
        do {
            err1 -= dx1;
            while (err1 < 0) { err1 += dy1; a += xstep1; }
            err2 -= dx2;
            while (err2 < 0) { err2 += dy2; b += xstep2; }
            row(a, y0, b);
        } while (++y0 < y1);
    }
    if (change) {
        b = x1;
        xstep2 = x2 < x1 ? -1 : 1;
        dx2 = abs(x2 - x1);
        dy2 = y2 - y1;
        err2 = (std::max(dx2, dy2) >> 1) + (xstep2 > 0 ? std::min(dx2, dy2) : dx2);
    } else {
        a = x1;
        dx1 = abs(x2 - x1);
        dy1 = y2 - y1;
        xstep1 = x2 < x1 ? -1 : 1;
        err1 = (std::max(dx1, dy1) >> 1) + (xstep1 < 0 ? std::min(dx1, dy1) : dx1);
    }
    do {
        err1 -= dx1;
        while (err1 < 0) { err1 += dy1; if ((a += xstep1) == x2) break; }
        err2 -= dx2;
        while (err2 < 0) { err2 += dy2; if ((b += xstep2) == x2) break; }
        row(a, y0, b);
    } while (++y0 <= y2);
    return true;
}

static int process_gfx_command(uint8_t msg_type, uint8_t sub_cmd, uint8_t seq,
                                const uint8_t *data, size_t size) {
    switch (sub_cmd) {

    // --- Screen-level fill ---

    case FMRB_LINK_GFX_CLEAR:
    case FMRB_LINK_GFX_FILL_SCREEN: {
        if (size < sizeof(fmrb_link_graphics_clear_t)) break;
        const auto *cmd = (const fmrb_link_graphics_clear_t *)data;
        // Clears the WORKING sprite only; the compositor reads the committed
        // buffer (filled at present), so a clear-then-redraw in progress is never
        // composited half-done -- the quick-tap / mid-burst wallpaper flicker
        // (doc/p4_display_flicker/) cannot recur.
        auto *s = get_sprite(cmd->canvas_id);
        mark_sprite_rows(cmd->canvas_id, s, 0, s ? (int)s->height() : 0);
        if (s && !canvas_fill_hw(cmd->canvas_id, s, 0, 0, (int)s->width(), (int)s->height(),
                                 cmd->color)) {
            s->fillScreen(cmd->color);
        }
        return 0;
    }

    // --- Pixel ---

    case FMRB_LINK_GFX_DRAW_PIXEL: {
        if (size < sizeof(fmrb_link_graphics_pixel_t)) break;
        const auto *cmd = (const fmrb_link_graphics_pixel_t *)data;
        auto *s = get_sprite(cmd->canvas_id);
        mark_sprite_rows(cmd->canvas_id, s, cmd->y, cmd->y + 1);
        if (s) s->drawPixel(cmd->x, cmd->y, cmd->color);
        return 0;
    }

    // --- Lines ---

    case FMRB_LINK_GFX_DRAW_LINE: {
        if (size < sizeof(fmrb_link_graphics_line_t)) break;
        const auto *cmd = (const fmrb_link_graphics_line_t *)data;
        auto *s = get_sprite(cmd->canvas_id);
        mark_sprite_rows(cmd->canvas_id, s, imin(cmd->y1, cmd->y2), imax(cmd->y1, cmd->y2) + 1);
        if (s) s->drawLine(cmd->x1, cmd->y1, cmd->x2, cmd->y2, cmd->color);
        return 0;
    }

    case FMRB_LINK_GFX_DRAW_LINES: {
        // Every line as DRAW_LINE draws it, one after the other in one write
        // transaction, and the rows they touch marked once for the message.
        if (size < sizeof(fmrb_link_graphics_lines_t)) break;
        const auto *cmd = (const fmrb_link_graphics_lines_t *)data;
        if (size < fmrb_link_graphics_lines_size(cmd)) break;
        const int n = cmd->count;
        const uint8_t *xy = data + sizeof(*cmd);
        const uint8_t *cols = xy + (size_t)n * 8;
        auto *s = get_sprite(cmd->canvas_id);
        if (!s || n == 0) return 0;
        int ymin = INT_MAX, ymax = INT_MIN;
        for (int i = 0; i < n; i++) {
            const int y0 = fmrb_link_graphics_lines_coord(xy, 4 * i + 1);
            const int y1 = fmrb_link_graphics_lines_coord(xy, 4 * i + 3);
            ymin = imin(ymin, imin(y0, y1));
            ymax = imax(ymax, imax(y0, y1));
        }
        mark_sprite_rows(cmd->canvas_id, s, ymin, ymax + 1);
        s->startWrite();
        for (int i = 0; i < n; i++) {
            const size_t k = 4 * (size_t)i;
            s->drawLine(fmrb_link_graphics_lines_coord(xy, k), fmrb_link_graphics_lines_coord(xy, k + 1),
                        fmrb_link_graphics_lines_coord(xy, k + 2), fmrb_link_graphics_lines_coord(xy, k + 3),
                        (uint8_t)(cmd->per_line ? cols[i] : cmd->color));  // RGB332, as DRAW_LINE's
        }
        s->endWrite();
        return 0;
    }

    case FMRB_LINK_GFX_DRAW_FAST_VLINE: {
        if (size < sizeof(fmrb_link_graphics_line_t)) break;
        const auto *cmd = (const fmrb_link_graphics_line_t *)data;
        auto *s = get_sprite(cmd->canvas_id);
        mark_sprite_rows(cmd->canvas_id, s, imin(cmd->y1, cmd->y2), imax(cmd->y1, cmd->y2) + 1);
        if (s) s->drawFastVLine(cmd->x1, cmd->y1, cmd->y2 - cmd->y1, cmd->color);
        return 0;
    }

    case FMRB_LINK_GFX_DRAW_FAST_HLINE: {
        if (size < sizeof(fmrb_link_graphics_line_t)) break;
        const auto *cmd = (const fmrb_link_graphics_line_t *)data;
        auto *s = get_sprite(cmd->canvas_id);
        mark_sprite_rows(cmd->canvas_id, s, cmd->y1, cmd->y1 + 1);
        if (s) s->drawFastHLine(cmd->x1, cmd->y1, cmd->x2 - cmd->x1, cmd->color);
        return 0;
    }

    // --- Rectangles ---

    case FMRB_LINK_GFX_DRAW_RECT: {
        if (size < sizeof(fmrb_link_graphics_rect_t)) break;
        const auto *cmd = (const fmrb_link_graphics_rect_t *)data;
        auto *s = get_sprite(cmd->canvas_id);
        mark_sprite_rows(cmd->canvas_id, s, imin(cmd->y, cmd->y + cmd->height),
                         imax(cmd->y, cmd->y + cmd->height) + 1);
        if (s) s->drawRect(cmd->x, cmd->y, cmd->width, cmd->height, cmd->color);
        return 0;
    }

    case FMRB_LINK_GFX_FILL_RECT: {
        if (size < sizeof(fmrb_link_graphics_rect_t)) break;
        const auto *cmd = (const fmrb_link_graphics_rect_t *)data;
        auto *s = get_sprite(cmd->canvas_id);
        mark_sprite_rows(cmd->canvas_id, s, imin(cmd->y, cmd->y + cmd->height),
                         imax(cmd->y, cmd->y + cmd->height) + 1);
        if (s && !canvas_fill_hw(cmd->canvas_id, s, cmd->x, cmd->y, cmd->width, cmd->height,
                                 cmd->color)) {
            s->fillRect(cmd->x, cmd->y, cmd->width, cmd->height, cmd->color);
        }
        return 0;
    }

    case FMRB_LINK_GFX_DRAW_ROUND_RECT: {
        if (size < sizeof(fmrb_link_graphics_round_rect_t)) break;
        const auto *cmd = (const fmrb_link_graphics_round_rect_t *)data;
        auto *s = get_sprite(cmd->canvas_id);
        mark_sprite_rows(cmd->canvas_id, s, imin(cmd->y, cmd->y + cmd->height),
                         imax(cmd->y, cmd->y + cmd->height) + 1);
        if (s) s->drawRoundRect(cmd->x, cmd->y, cmd->width, cmd->height, cmd->radius, cmd->color);
        return 0;
    }

    case FMRB_LINK_GFX_FILL_ROUND_RECT: {
        if (size < sizeof(fmrb_link_graphics_round_rect_t)) break;
        const auto *cmd = (const fmrb_link_graphics_round_rect_t *)data;
        auto *s = get_sprite(cmd->canvas_id);
        mark_sprite_rows(cmd->canvas_id, s, imin(cmd->y, cmd->y + cmd->height),
                         imax(cmd->y, cmd->y + cmd->height) + 1);
        if (s) s->fillRoundRect(cmd->x, cmd->y, cmd->width, cmd->height, cmd->radius, cmd->color);
        return 0;
    }

    // --- Circles / Ellipses ---

    case FMRB_LINK_GFX_DRAW_CIRCLE: {
        if (size < sizeof(fmrb_link_graphics_circle_t)) break;
        const auto *cmd = (const fmrb_link_graphics_circle_t *)data;
        auto *s = get_sprite(cmd->canvas_id);
        mark_sprite_rows(cmd->canvas_id, s, cmd->y - abs(cmd->radius), cmd->y + abs(cmd->radius) + 1);
        if (s) s->drawCircle(cmd->x, cmd->y, cmd->radius, cmd->color);
        return 0;
    }

    case FMRB_LINK_GFX_FILL_CIRCLE: {
        if (size < sizeof(fmrb_link_graphics_circle_t)) break;
        const auto *cmd = (const fmrb_link_graphics_circle_t *)data;
        auto *s = get_sprite(cmd->canvas_id);
        mark_sprite_rows(cmd->canvas_id, s, cmd->y - abs(cmd->radius), cmd->y + abs(cmd->radius) + 1);
        if (s) s->fillCircle(cmd->x, cmd->y, cmd->radius, cmd->color);
        return 0;
    }

    case FMRB_LINK_GFX_DRAW_ELLIPSE: {
        if (size < sizeof(fmrb_link_graphics_ellipse_t)) break;
        const auto *cmd = (const fmrb_link_graphics_ellipse_t *)data;
        auto *s = get_sprite(cmd->canvas_id);
        mark_sprite_rows(cmd->canvas_id, s, cmd->y - abs(cmd->ry), cmd->y + abs(cmd->ry) + 1);
        if (s) s->drawEllipse(cmd->x, cmd->y, cmd->rx, cmd->ry, cmd->color);
        return 0;
    }

    case FMRB_LINK_GFX_FILL_ELLIPSE: {
        if (size < sizeof(fmrb_link_graphics_ellipse_t)) break;
        const auto *cmd = (const fmrb_link_graphics_ellipse_t *)data;
        auto *s = get_sprite(cmd->canvas_id);
        mark_sprite_rows(cmd->canvas_id, s, cmd->y - abs(cmd->ry), cmd->y + abs(cmd->ry) + 1);
        if (s) s->fillEllipse(cmd->x, cmd->y, cmd->rx, cmd->ry, cmd->color);
        return 0;
    }

    // --- Triangles ---

    case FMRB_LINK_GFX_DRAW_TRIANGLE: {
        if (size < sizeof(fmrb_link_graphics_triangle_t)) break;
        const auto *cmd = (const fmrb_link_graphics_triangle_t *)data;
        auto *s = get_sprite(cmd->canvas_id);
        mark_sprite_rows(cmd->canvas_id, s, imin(cmd->y0, imin(cmd->y1, cmd->y2)),
                         imax(cmd->y0, imax(cmd->y1, cmd->y2)) + 1);
        if (s) s->drawTriangle(cmd->x0, cmd->y0, cmd->x1, cmd->y1, cmd->x2, cmd->y2, cmd->color);
        return 0;
    }

    case FMRB_LINK_GFX_FILL_TRIANGLE: {
        if (size < sizeof(fmrb_link_graphics_triangle_t)) break;
        const auto *cmd = (const fmrb_link_graphics_triangle_t *)data;
        auto *s = get_sprite(cmd->canvas_id);
        mark_sprite_rows(cmd->canvas_id, s, imin(cmd->y0, imin(cmd->y1, cmd->y2)),
                         imax(cmd->y0, imax(cmd->y1, cmd->y2)) + 1);
        if (s) s->fillTriangle(cmd->x0, cmd->y0, cmd->x1, cmd->y1, cmd->x2, cmd->y2, cmd->color);
        return 0;
    }

    case FMRB_LINK_GFX_FILL_TRIANGLES: {
        // Every triangle as FILL_TRIANGLE fills it, in order, in one write
        // transaction, and the rows they touch marked once for the message.
        if (size < sizeof(fmrb_link_graphics_triangles_t)) break;
        const auto *cmd = (const fmrb_link_graphics_triangles_t *)data;
        if (size < fmrb_link_graphics_triangles_size(cmd)) break;
        const int n = cmd->count;
        const uint8_t *xy = data + sizeof(*cmd);
        const uint8_t *cols = xy + (size_t)n * 12;
        auto *s = get_sprite(cmd->canvas_id);
        if (!s || n == 0) return 0;
        int ymin = INT_MAX, ymax = INT_MIN;
        for (int i = 0; i < 3 * n; i++) {
            const int y = fmrb_link_graphics_lines_coord(xy, 2 * i + 1);
            ymin = imin(ymin, y);
            ymax = imax(ymax, y);
        }
        mark_sprite_rows(cmd->canvas_id, s, ymin, ymax + 1);
        s->startWrite();
        for (int i = 0; i < n; i++) {
            int16_t t[6];
            for (int j = 0; j < 6; j++) t[j] = fmrb_link_graphics_lines_coord(xy, 6 * (size_t)i + j);
            const uint8_t color = cmd->per_tri ? cols[i] : cmd->color;  // RGB332, as FILL_TRIANGLE's
            if (!fill_triangle_565(s, t, color)) s->fillTriangle(t[0], t[1], t[2], t[3], t[4], t[5], color);
        }
        s->endWrite();
        return 0;
    }

    // --- Arcs ---

    case FMRB_LINK_GFX_DRAW_ARC: {
        if (size < sizeof(fmrb_link_graphics_arc_t)) break;
        const auto *cmd = (const fmrb_link_graphics_arc_t *)data;
        auto *s = get_sprite(cmd->canvas_id);
        {
            const int r = imax(abs((int)cmd->r0), abs((int)cmd->r1));
            mark_sprite_rows(cmd->canvas_id, s, cmd->y - r, cmd->y + r + 1);
        }
        if (s) s->drawArc(cmd->x, cmd->y, cmd->r0, cmd->r1, cmd->angle0, cmd->angle1, cmd->color);
        return 0;
    }

    case FMRB_LINK_GFX_FILL_ARC: {
        if (size < sizeof(fmrb_link_graphics_arc_t)) break;
        const auto *cmd = (const fmrb_link_graphics_arc_t *)data;
        auto *s = get_sprite(cmd->canvas_id);
        {
            const int r = imax(abs((int)cmd->r0), abs((int)cmd->r1));
            mark_sprite_rows(cmd->canvas_id, s, cmd->y - r, cmd->y + r + 1);
        }
        if (s) s->fillArc(cmd->x, cmd->y, cmd->r0, cmd->r1, cmd->angle0, cmd->angle1, cmd->color);
        return 0;
    }

    // --- Text ---

    case FMRB_LINK_GFX_DRAW_STRING: {
        if (size < sizeof(fmrb_link_graphics_text_t)) break;
        const auto *cmd = (const fmrb_link_graphics_text_t *)data;
        if (size < sizeof(fmrb_link_graphics_text_t) + cmd->text_len) break;
        const char *text_data = (const char *)(data + sizeof(fmrb_link_graphics_text_t));
        char buf[256];
        size_t len = cmd->text_len < 255u ? cmd->text_len : 255u;
        memcpy(buf, text_data, len);
        buf[len] = '\0';
        auto *s = get_sprite(cmd->canvas_id);
        if (s) {
            if (cmd->bg_transparent) {
                s->setTextColor(cmd->color);
            } else {
                s->setTextColor(cmd->color, cmd->bg_color);
            }
            s->setCursor(cmd->x, cmd->y);
            if (cmd->hybrid_mode == 1) {
                // Hybrid mode: render ASCII runs with Font0 and UTF-8
                // multi-byte runs with misaki_8 (same behavior as the
                // WROVER graphics_handler). print() keeps the cursor
                // between calls so runs stitch together naturally.
                const lgfx::IFont *saved_font = s->getFont();
                const uint8_t *p = (const uint8_t *)buf;
                const uint8_t *end = p + len;
                char run_buf[256];
                while (p < end) {
                    const uint8_t *run_start = p;
                    bool is_ascii = (*p < 0x80);
                    if (is_ascii) {
                        while (p < end && *p < 0x80) p++;
                        s->setFont(&fonts::Font0);
                    } else {
                        while (p < end && *p >= 0x80) p++;
                        s->setFont(&fonts::misaki_8);
                    }
                    size_t run_len = (size_t)(p - run_start);
                    if (run_len >= sizeof(run_buf)) run_len = sizeof(run_buf) - 1;
                    memcpy(run_buf, run_start, run_len);
                    run_buf[run_len] = '\0';
                    s->print(run_buf);
                }
                // Restore the caller's font selection so subsequent draws
                // (and the Ruby-side font cache) stay consistent.
                s->setFont(saved_font);
            } else {
                s->print(buf);
            }
            // The rows the text can have touched: from a line above where it
            // started (a font that draws above its datum) to a line below
            // where the cursor ended (wrapped lines and newlines move it
            // down; descenders). The height is the larger of the font's and
            // that of the 8-pixel fonts the hybrid mode switches to.
            // This holds only while LovyanGFX's own wrapping and scrolling
            // stay off (no setTextWrap(.., true) / setTextScroll here): with
            // them the cursor can come back up and rows are missed.
            const int fh = imax((int)s->fontHeight(), 8 * (int)s->getTextSizeY());
            const int cy = (int)s->getCursorY();
            mark_sprite_rows(cmd->canvas_id, s, imin(cmd->y, cy) - fh,
                             imax(cmd->y, cy) + 2 * fh);
        }
        return 0;
    }

    case FMRB_LINK_GFX_SET_TEXT_SIZE: {
        if (size < sizeof(fmrb_link_graphics_text_size_t)) break;
        const auto *cmd = (const fmrb_link_graphics_text_size_t *)data;
        auto *s = get_sprite(cmd->canvas_id);
        if (s) s->setTextSize(cmd->size);
        return 0;
    }

    case FMRB_LINK_GFX_SET_TEXT_COLOR: {
        if (size < 4) break;  // canvas_id(2) + fg(1) + bg(1)
        uint16_t canvas_id = *(const uint16_t *)data;
        uint8_t fg = data[2];
        uint8_t bg = data[3];
        auto *s = get_sprite(canvas_id);
        if (s) s->setTextColor(fg, bg);
        return 0;
    }

    case FMRB_LINK_GFX_SET_FONT: {
        if (size < sizeof(fmrb_link_graphics_set_font_t)) break;
        const auto *cmd = (const fmrb_link_graphics_set_font_t *)data;
        auto *s = get_sprite(cmd->canvas_id);
        if (s) {
            switch (cmd->family) {
            case FMRB_LINK_GFX_FONT_FAMILY_DEFAULT:
                s->setFont(&fonts::Font0);
                break;
            case FMRB_LINK_GFX_FONT_FAMILY_JA: {
                // size=8 -> misaki (matches the system 8px UI height),
                // 10, 12 and 16 -> efontJA (font_ja.h: the P4's font
                // partition, linked in elsewhere; a partition written before
                // the 10 px cut draws 10 in 12). Anything else lands on 12: a caller
                // that cares which it got asks FmrbGfx#set_font, which
                // answers from the same table. With no efontJA on this board
                // (built with FMRB_FONT_JA=0, where set_font already answers
                // [:ja, 8], or a P4 whose font partition could not be used,
                // said at boot) every size is misaki 8.
                const lgfx::IFont *f = nullptr;
                if (cmd->size == 16) {
                    f = font_ja_get(FONT_JA_16);
                } else if (cmd->size == 10) {
                    f = font_ja_get(FONT_JA_10);
                    if (!f) f = font_ja_get(FONT_JA_12);
                } else if (cmd->size != 8) {
                    if (cmd->size != 12) {
                        FMRB_LOGW(TAG, "SET_FONT: no JA %upx, using 12",
                                  cmd->size);
                    }
                    f = font_ja_get(FONT_JA_12);
                }
                s->setFont(f ? f : &fonts::misaki_8);
                break;
            }
            case FMRB_LINK_GFX_FONT_FAMILY_JA_BOLD: {
                // Only the 12px cut is carried. A heading is 16px and stands
                // out by its size and its band, so its bold is not worth the
                // flash.
                if (cmd->size != 12) {
                    FMRB_LOGW(TAG, "SET_FONT: no JA bold %upx, using 12",
                              cmd->size);
                }
                const lgfx::IFont *f = font_ja_get(FONT_JA_12_BOLD);
                s->setFont(f ? f : &fonts::misaki_8);
                break;
            }
            default:
                FMRB_LOGW(TAG, "SET_FONT: unknown family=%u", cmd->family);
                return -1;
            }
        }
        return 0;
    }

    // --- Canvas management ---

    case FMRB_LINK_GFX_CREATE_CANVAS: {
        if (size < sizeof(fmrb_link_graphics_create_canvas_t)) break;
        const auto *cmd = (const fmrb_link_graphics_create_canvas_t *)data;

        uint16_t cid = take_free_id(&g_next_canvas_id, [](uint16_t i) {
            return i == DISPLAY_LOCAL_CANVAS_INVALID || canvas_find(i) != nullptr;
        });

        p4_canvas_t *c = canvas_alloc(cid,
                                      (uint16_t)cmd->width, (uint16_t)cmd->height,
                                      cmd->z_order,
                                      cmd->transparent_color,
                                      (bool)cmd->use_transparent);
        if (!c) {
            uint16_t err = DISPLAY_LOCAL_CANVAS_INVALID;
            send_ack(msg_type, seq, (const uint8_t *)&err, sizeof(err));
        } else {
            FMRB_LOGI(TAG, "CREATE_CANVAS: id=%u %dx%d z=%d",
                      cid, (int)cmd->width, (int)cmd->height, cmd->z_order);
            send_ack(msg_type, seq, (const uint8_t *)&cid, sizeof(cid));
        }
        return 1;  // ACK already sent
    }

    case FMRB_LINK_GFX_DELETE_CANVAS: {
        if (size < sizeof(fmrb_link_graphics_delete_canvas_t)) break;
        const auto *cmd = (const fmrb_link_graphics_delete_canvas_t *)data;
        display_local_video_canvas_gone(cmd->canvas_id);
        display_local_mask_free_canvas(cmd->canvas_id);
        p4_canvas_t *c = canvas_find(cmd->canvas_id);
        if (c) canvas_free(c);
        // An app that dies in the high-resolution mode takes its canvas with
        // it; the screen goes back to the base mode without being asked.
        screen_mode_owner_leaving(cmd->canvas_id, "owner deleted");
        return 0;
    }

    case FMRB_LINK_GFX_SET_WINDOW_ORDER: {
        if (size < sizeof(fmrb_link_graphics_set_window_order_t)) break;
        const auto *cmd = (const fmrb_link_graphics_set_window_order_t *)data;
        p4_canvas_t *c = canvas_find(cmd->canvas_id);
        if (c) c->z_order = cmd->z_order;
        return 0;
    }

    case FMRB_LINK_GFX_UPDATE_WINDOW: {
        if (size < sizeof(fmrb_link_graphics_update_window_t)) break;
        const auto *cmd = (const fmrb_link_graphics_update_window_t *)data;
        p4_canvas_t *c = canvas_find(cmd->canvas_id);
        if (c) {
            // Move the active area inside the already allocated buffer, the way
            // Retro does with setBuffer. A request larger than the buffer (a
            // window resized past the size it was made at, the fullscreen
            // switch, the high-resolution size) reallocates it first; if that
            // fails the request is clamped, since drawing past the buffer
            // would write out of bounds.
            uint16_t nw = (uint16_t)cmd->width;
            uint16_t nh = (uint16_t)cmd->height;
            if (nw > c->alloc_width || nh > c->alloc_height) {
                canvas_grow(c, nw, nh);
            }
            if (nw > c->alloc_width)  nw = c->alloc_width;
            if (nh > c->alloc_height) nh = c->alloc_height;
            c->push_x = (int16_t)cmd->x;
            c->push_y = (int16_t)cmd->y;
            if ((nw != c->width || nh != c->height) && c->sprite) {
                void *buf = c->sprite->getBuffer();
                if (buf) c->sprite->setBuffer(buf, nw, nh);
                // Keep the committed buffer the same active size, so the commit
                // copy and the composite agree on dimensions.
                if (c->render_sprite) {
                    void *rbuf = c->render_sprite->getBuffer();
                    if (rbuf) c->render_sprite->setBuffer(rbuf, nw, nh);
                }
            }
            if (nw != c->width || nh != c->height) {
                // The sprite clip was sized for the old active area and may now
                // reach past the canvas. Drop it; the app resends one for the
                // new user area from its resize handler.
                c->clip_x = c->clip_y = c->clip_w = c->clip_h = 0;
                // The committed frame was laid out for the old size.
                c->committed_fresh = false;
                // ... and the rows of its ink table were for the old width.
                c->ink_valid = false;
                // Both buffers now read with the new stride: rows that were
                // the same are not the same rows any more.
                canvas_mark_all(c);
                canvas_damage_all(c);
                if (c->canvas_id == g_smode.owner) g_smode.owner_resize_unacked = true;
            }
            c->width  = nw;
            c->height = nh;
            FMRB_LOGI(TAG, "UPDATE_WINDOW: id=%u %dx%d at (%d,%d)",
                      cmd->canvas_id, nw, nh, c->push_x, c->push_y);
        }
        return 0;
    }

    case FMRB_LINK_GFX_SET_TARGET:
        return 0;  // Not used in sprite-per-canvas approach

    case FMRB_LINK_GFX_PUSH_CANVAS: {
        if (size < sizeof(fmrb_link_graphics_push_canvas_t)) break;
        const auto *cmd = (const fmrb_link_graphics_push_canvas_t *)data;
        p4_canvas_t *src = canvas_find(cmd->canvas_id);
        if (!src) return -1;

        if (cmd->dest_canvas_id == DISPLAY_LOCAL_CANVAS_RENDER ||
            cmd->dest_canvas_id == DISPLAY_LOCAL_CANVAS_SCREEN) {
            // This is "present" for one canvas: commit the working sprite into
            // the committed buffer the compositor reads. A raw copy of the
            // active area (stride == width, so it is contiguous) preserves the
            // color-key pixels the compositor needs. Only this canvas commits,
            // so an app still mid-drawing another canvas is unaffected.
            if (src->sprite && src->render_sprite) {
                void *sb = src->sprite->getBuffer();
                void *rb = src->render_sprite->getBuffer();
                if (sb && rb) {
                    const uint64_t t0 = fmrb_hal_time_get_us();
                    const size_t len =
                        canvas_commit_rows(src, (const uint16_t *)sb, (uint16_t *)rb);
                    const uint32_t us = (uint32_t)(fmrb_hal_time_get_us() - t0);
                    s_ft.commits++;
                    s_shown.commits_pending++;
                    s_ft.commit_us += us;
                    s_ft.commit_bytes += len;
                    if (us > s_ft.commit_max_us) s_ft.commit_max_us = us;
#if FMRB_PARTIAL_PRESENT == 2
                    pp_note(PP_COMMIT, us, 0, 0, (uint32_t)(len / 2));
#endif
                }
            }
            src->push_x           = (int16_t)cmd->x;
            src->push_y           = (int16_t)cmd->y;
            src->transparent_color = cmd->transparent_color;
            src->use_transparency  = (bool)cmd->use_transparency;
            src->is_visible        = true;
            viewports_take_pending();
            // The owner's frame counts only once it has handled its resize
            // (owner_resize_unacked); until then it is laid out for the old size.
            if (src->canvas_id != g_smode.owner || !g_smode.owner_resize_unacked) {
                src->committed_fresh = true;
            }
            note_present();
            if (src->canvas_id == g_smode.owner) screen_mode_try_complete();
            else screen_mode_late_present(src->canvas_id);
        } else {
            // Push canvas-to-canvas
            p4_canvas_t *dst = canvas_find(cmd->dest_canvas_id);
            if (!dst || !src->sprite || !dst->sprite) return -1;
            // Canvas-to-canvas push with direct buffer ops for reliable transparency
            uint16_t *s_buf = (uint16_t *)src->sprite->getBuffer();
            uint16_t *d_buf = (uint16_t *)dst->sprite->getBuffer();
            int s_w = src->sprite->width();
            int s_h = src->sprite->height();
            int d_w = dst->sprite->width();
            int d_h = dst->sprite->height();
            canvas_mark_rows(dst, cmd->y, cmd->y + s_h);
            if (s_buf && d_buf) {
                lgfx::rgb332_t tr332; tr332.raw = cmd->transparent_color;
                lgfx::rgb565_t tr_s; tr_s = tr332;
                uint16_t tr565 = tr_s.raw;
                for (int yy = 0; yy < s_h; yy++) {
                    int dy = cmd->y + yy;
                    if (dy < 0 || dy >= d_h) continue;
                    int sx0 = 0, dx = cmd->x;
                    int cw = s_w;
                    if (dx < 0) { sx0 = -dx; cw += dx; dx = 0; }
                    if (dx + cw > d_w) cw = d_w - dx;
                    if (cw <= 0) continue;
                    uint16_t *sr = s_buf + yy * s_w + sx0;
                    uint16_t *dr = d_buf + dy * d_w + dx;
                    if (!cmd->use_transparency) {
                        memcpy(dr, sr, (size_t)cw * 2);
                    } else {
                        for (int xx = 0; xx < cw; xx++) {
                            if (sr[xx] != tr565) dr[xx] = sr[xx];
                        }
                    }
                }
            }
        }
        return 0;
    }

    case FMRB_LINK_GFX_SET_CANVAS_VISIBLE: {
        if (size < sizeof(fmrb_link_graphics_set_canvas_visible_t)) break;
        const auto *cmd = (const fmrb_link_graphics_set_canvas_visible_t *)data;
        p4_canvas_t *c = canvas_find(cmd->canvas_id);
        if (c && c->is_visible != (cmd->visible != 0)) {
            c->is_visible = (cmd->visible != 0);
            g_needs_render = true;
            // The owner of the high-resolution screen hidden (its app was
            // suspended: parked, or another app went fullscreen over it):
            // the screen goes back to the base mode.
            if (!c->is_visible) screen_mode_owner_leaving(c->canvas_id, "owner hidden");
        }
        return 0;
    }

    case FMRB_LINK_GFX_PRESENT:
        note_present();
        return 0;

    case FMRB_LINK_GFX_SET_CANVAS_VIEWPORT: {
        if (size < sizeof(fmrb_link_graphics_set_canvas_viewport_t)) break;
        const auto *cmd = (const fmrb_link_graphics_set_canvas_viewport_t *)data;
        p4_canvas_t *c = canvas_find(cmd->canvas_id);
        if (!c) {
            FMRB_LOGW(TAG, "SET_CANVAS_VIEWPORT: canvas %u not found", cmd->canvas_id);
            return 0;
        }
        // Kept until the next present of a canvas (view_pending,
        // viewports_take_pending), which composites it
        // together with what the app draws after the move; a composite for
        // anything else in between still shows the old viewport.
        if (cmd->view_w == 0 || cmd->view_h == 0) {
            c->pend_x = c->pend_y = c->pend_w = c->pend_h = 0;
        } else {
            // Torus addressing: the source origin wraps around the canvas,
            // so a ring-buffer canvas barely larger than the viewport can
            // scroll an arbitrarily large world. Only the view size is
            // clamped (it cannot exceed the canvas).
            c->pend_x = cmd->src_x % c->width;
            c->pend_y = cmd->src_y % c->height;
            c->pend_w = (cmd->view_w < c->width)  ? cmd->view_w : c->width;
            c->pend_h = (cmd->view_h < c->height) ? cmd->view_h : c->height;
        }
        c->view_pending = true;
        return 0;
    }

    case FMRB_LINK_GFX_SET_SCREEN_MODE: {
        if (size < sizeof(fmrb_link_graphics_set_screen_mode_t)) break;
        const auto *cmd = (const fmrb_link_graphics_set_screen_mode_t *)data;
        screen_mode_request(cmd->owner_canvas_id, cmd->width, cmd->height, cmd->flags);
        return 0;
    }

    case FMRB_LINK_GFX_SET_SPRITE_CLIP: {
        if (size < sizeof(fmrb_link_graphics_set_sprite_clip_t)) break;
        const auto *cmd = (const fmrb_link_graphics_set_sprite_clip_t *)data;
        p4_canvas_t *c = canvas_find(cmd->canvas_id);
        if (!c) {
            FMRB_LOGW(TAG, "SET_SPRITE_CLIP: canvas %u not found", cmd->canvas_id);
            return 0;
        }
        if (cmd->w == 0 || cmd->h == 0 || cmd->x >= c->width || cmd->y >= c->height) {
            c->clip_x = c->clip_y = c->clip_w = c->clip_h = 0;
        } else {
            c->clip_x = cmd->x;
            c->clip_y = cmd->y;
            uint16_t max_w = c->width - cmd->x;
            uint16_t max_h = c->height - cmd->y;
            c->clip_w = (cmd->w < max_w) ? cmd->w : max_w;
            c->clip_h = (cmd->h < max_h) ? cmd->h : max_h;
        }
        // FmrbApp re-sends the clip from its resize handler: from here on the
        // owner's presents are laid out for its new size.
        if (c->canvas_id == g_smode.owner && g_smode.owner_resize_unacked) {
            g_smode.owner_resize_unacked = false;
            FMRB_LOGI(TAG, "screen mode: owner %u handled its resize", c->canvas_id);
        }
        g_needs_render = true;
        return 0;
    }

    case FMRB_LINK_GFX_GET_PIXEL: {
        if (size < sizeof(fmrb_link_graphics_get_pixel_t)) break;
        const auto *cmd = (const fmrb_link_graphics_get_pixel_t *)data;
        fmrb_link_graphics_pixel_value_t resp = {};
        auto *s = get_sprite(cmd->canvas_id);
        if (s && cmd->x >= 0 && cmd->x < (int16_t)s->width() &&
                 cmd->y >= 0 && cmd->y < (int16_t)s->height()) {
            // Every canvas (and SpriteImage) here is RGB565 non-swapped: take
            // the stored value and narrow it to the RGB332 the core speaks.
            // readPixel() hands back RGB565 too, and storing that in an
            // rgb888_t read it as the wrong channels (0xE0 came back as 0x1C,
            // the colour key 0x01 as 0x00).
            lgfx::rgb565_t px565;
            px565.raw = (uint16_t)s->readPixelValue(cmd->x, cmd->y);
            lgfx::rgb332_t px332;
            px332 = px565;
            resp.color = px332.raw;
            resp.status = 0;
        } else {
            resp.color  = 0;
            resp.status = s ? 1 : 0xFF;
        }
        send_ack(msg_type, seq, (const uint8_t *)&resp, sizeof(resp));
        return 1;
    }

    // --- Cursor ---

    case FMRB_LINK_GFX_CURSOR_SET_POSITION: {
        if (size < sizeof(fmrb_link_graphics_cursor_position_t)) break;
        cursor_stats_on_command();
        const auto *cmd = (const fmrb_link_graphics_cursor_position_t *)data;
        if (g_cursor_x != cmd->x || g_cursor_y != cmd->y) {
            g_cursor_x = cmd->x;
            g_cursor_y = cmd->y;
            // Small-patch update only; no full re-render for cursor moves.
            // Before the first full render the LCD content is undefined,
            // so just record the position (render_frame draws the patch).
            if (!g_first_render) cursor_overlay_update();
        }
        return 0;
    }

    case FMRB_LINK_GFX_CURSOR_SET_VISIBLE: {
        if (size < sizeof(fmrb_link_graphics_cursor_visible_t)) break;
        const auto *cmd = (const fmrb_link_graphics_cursor_visible_t *)data;
        if (g_cursor_visible != (bool)cmd->visible) {
            g_cursor_visible = cmd->visible;
            if (!g_first_render) cursor_overlay_update();
        }
        return 0;
    }

    // --- GfxBlock VM ---

    case FMRB_LINK_GFX_DEFINE_PROG: {
        if (size < sizeof(fmrb_link_graphics_define_prog_t)) break;
        const auto *cmd = (const fmrb_link_graphics_define_prog_t *)data;
        size_t off = sizeof(fmrb_link_graphics_define_prog_t);
        if (size < off + cmd->bytecode_len + cmd->strtable_len) break;

        const uint8_t *bytecode = data + off;
        const uint8_t *strtable = bytecode + cmd->bytecode_len;
        uint8_t prog_id = display_local_vm_define_prog(
            cmd->canvas_id, bytecode, cmd->bytecode_len,
            strtable, cmd->strtable_len);
        FMRB_LOGI(TAG, "DEFINE_PROG: canvas=%u bc=%u st=%u -> id=%u",
                  cmd->canvas_id, cmd->bytecode_len, cmd->strtable_len, prog_id);
        send_ack(msg_type, seq, &prog_id, sizeof(prog_id));
        return 1;
    }

    case FMRB_LINK_GFX_EXEC_PROG: {
        if (size < sizeof(fmrb_link_graphics_exec_prog_t)) break;
        const auto *cmd = (const fmrb_link_graphics_exec_prog_t *)data;
        size_t off = sizeof(fmrb_link_graphics_exec_prog_t);
        if (size < off + (size_t)cmd->reg_count * 3) break;
        auto *s = get_sprite(cmd->canvas_id);
        // A program can draw anywhere on the canvas.
        mark_sprite_rows(cmd->canvas_id, s, 0, s ? (int)s->height() : 0);
        if (s) {
            display_local_vm_exec_prog(cmd->canvas_id, cmd->prog_id,
                                    data + off, cmd->reg_count, s);
        }
        return 0;
    }

    case FMRB_LINK_GFX_DELETE_PROG: {
        if (size < sizeof(fmrb_link_graphics_delete_prog_t)) break;
        const auto *cmd = (const fmrb_link_graphics_delete_prog_t *)data;
        display_local_vm_delete_prog(cmd->prog_id);
        return 0;
    }

    // --- Sprite image management ---

    case FMRB_LINK_GFX_CREATE_SPRITE_IMAGE: {
        if (size < sizeof(fmrb_link_graphics_create_sprite_image_t)) break;
        const auto *cmd = (const fmrb_link_graphics_create_sprite_image_t *)data;
        uint16_t img_id = display_local_sprite_image_create(
            cmd->canvas_id, cmd->width, cmd->height,
            cmd->transparent_color, (bool)cmd->use_transparent);
        FMRB_LOGI(TAG, "CREATE_SPRITE_IMAGE: %ux%u -> id=%u",
                  (unsigned)cmd->width, (unsigned)cmd->height, img_id);
        fmrb_link_graphics_sprite_image_created_t resp = { .image_id = img_id };
        send_ack(msg_type, seq, (const uint8_t *)&resp, sizeof(resp));
        return 1;
    }

    case FMRB_LINK_GFX_DELETE_SPRITE_IMAGE: {
        if (size < sizeof(fmrb_link_graphics_delete_sprite_image_t)) break;
        const auto *cmd = (const fmrb_link_graphics_delete_sprite_image_t *)data;
        display_local_sprite_image_delete(cmd->image_id);
        return 0;
    }

    case FMRB_LINK_GFX_SET_SPRITE_IMAGE_TARGET: {
        if (size < sizeof(fmrb_link_graphics_set_sprite_image_target_t)) break;
        const auto *cmd = (const fmrb_link_graphics_set_sprite_image_target_t *)data;
        p4_canvas_t *c = canvas_find(cmd->canvas_id);
        if (!c) {
            FMRB_LOGW(TAG, "SET_SPRITE_IMAGE_TARGET: no canvas %u", cmd->canvas_id);
            return -1;
        }
        c->image_target = cmd->image_id;  // 0 = reset to canvas target
        FMRB_LOGD(TAG, "SET_SPRITE_IMAGE_TARGET: canvas=%u image_id=%u",
                  cmd->canvas_id, cmd->image_id);
        return 0;
    }

    case FMRB_LINK_GFX_SET_SPRITE_IMAGE_TRANSPARENT: {
        if (size < sizeof(fmrb_link_graphics_set_sprite_image_transparent_t)) break;
        const auto *cmd = (const fmrb_link_graphics_set_sprite_image_transparent_t *)data;
        if (!display_local_sprite_image_set_transparent(cmd->image_id, cmd->transparent_color,
                                                        cmd->use_transparent != 0)) {
            FMRB_LOGW(TAG, "SET_SPRITE_IMAGE_TRANSPARENT: no image %u", cmd->image_id);
            return -1;
        }
        return 0;
    }

    case FMRB_LINK_GFX_EXPORT_FRAME: {
        if (size < sizeof(fmrb_link_graphics_export_frame_t)) break;
        const auto *cmd = (const fmrb_link_graphics_export_frame_t *)data;
        if (size < sizeof(*cmd) + cmd->path_len) break;
        char full_path[256];
        resolve_vfs_path((const char *)(data + sizeof(*cmd)),
                         (int)cmd->path_len, full_path, sizeof(full_path));
        return export_frame_jpeg(full_path) ? 0 : -1;
    }

    case FMRB_LINK_GFX_SPRITE_IMAGE_DATA: {
        if (size < sizeof(fmrb_link_graphics_sprite_image_data_t)) break;
        const auto *cmd = (const fmrb_link_graphics_sprite_image_data_t *)data;
        const size_t n = (size_t)cmd->w * cmd->h;
        if (size < sizeof(*cmd) + n) break;
        LGFX_Sprite *spr = display_local_sprite_image_get(cmd->image_id);
        if (!spr) {
            FMRB_LOGE(TAG, "SPRITE_IMAGE_DATA: image %u not found", cmd->image_id);
            return -1;
        }
        // RGB332 into the RGB565 image the way LOAD_SPRITE_IMAGE_BMP puts a
        // BMP's pixels (drawPixel converts), so transparent-colour compares
        // see the same values. drawPixel drops what falls outside.
        const uint8_t *px = data + sizeof(*cmd);
        for (int r = 0; r < (int)cmd->h; r++) {
            for (int c = 0; c < (int)cmd->w; c++) {
                spr->drawPixel(cmd->x + c, cmd->y + r, px[(size_t)r * cmd->w + c]);
            }
        }
        return 0;
    }

    case FMRB_LINK_GFX_LOAD_SPRITE_IMAGE_BMP: {
        if (size < sizeof(fmrb_link_graphics_load_sprite_image_bmp_t)) break;
        const auto *cmd = (const fmrb_link_graphics_load_sprite_image_bmp_t *)data;
        if (size < sizeof(*cmd) + cmd->path_len) break;

        // Paths are relative to the flash mount unless they name another
        // one. The player and the still loader share this rule, so an app can
        // say "/sd/movie/demo.mjpg" and "logo.png" in the same breath.
        const char *p  = (const char *)(data + sizeof(*cmd));
        int         pl = (int)cmd->path_len;
        char full_path[256];
        resolve_vfs_path(p, pl, full_path, sizeof(full_path));

        LGFX_Sprite *spr = display_local_sprite_image_get(cmd->image_id);
        if (!spr) {
            FMRB_LOGE(TAG, "LOAD_SPRITE_BMP: image %u not found", cmd->image_id);
            return -1;
        }

        FILE *fp = fopen(full_path, "rb");
        if (!fp) {
            FMRB_LOGE(TAG, "LOAD_SPRITE_BMP: cannot open %s", full_path);
            return -1;
        }
        fseek(fp, 0, SEEK_END);
        long fsz = ftell(fp);
        fseek(fp, 0, SEEK_SET);

        // The whole file is read into the system pool (PSRAM on the P4
        // boards, 500 KB, shared). 256 KB takes one 640x360 picture, the
        // largest screen an app gets (231,478 B as an 8-bit BMP), and leaves
        // the pool room for everyone else. A PNG of the same picture is a
        // few KB.
        if (fsz <= 0 || fsz > 256 * 1024) {
            FMRB_LOGE(TAG, "LOAD_SPRITE_BMP: invalid file size %ld", fsz);
            fclose(fp);
            return -1;
        }

        uint8_t *file_buf = (uint8_t *)fmrb_sys_malloc((size_t)fsz);
        if (!file_buf) {
            fclose(fp);
            return -1;
        }
        size_t got = fread(file_buf, 1, (size_t)fsz, fp);
        fclose(fp);
        if ((long)got != fsz) {
            FMRB_LOGE(TAG, "LOAD_SPRITE_BMP: short read: %s", full_path);
            fmrb_sys_free(file_buf);
            return -1;
        }

        // The picture is an 8-bit BMP whose bytes are RGB332 colours, or a
        // PNG; the first bytes tell. Either way each pixel is an RGB332 byte
        // that goes into the RGB565 sprite through the same drawPixel, so a
        // PNG gives exactly the pixel values the BMP did (transparent-colour
        // comparisons such as mahjong's 0xE3 stay the same). A PNG is decoded
        // with the system's colour rule (fmrb_png332_pngle.h): the top 3/3/2
        // bits, and a transparent pixel (alpha below 128, tRNS) as 0x01.
        static const uint8_t k_png_sig[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
        uint16_t src_w = 0, src_h = 0;
        if (fsz >= 24 && memcmp(file_buf, k_png_sig, sizeof(k_png_sig)) == 0) {
            const uint32_t pw = ((uint32_t)file_buf[16] << 24) | ((uint32_t)file_buf[17] << 16) |
                                ((uint32_t)file_buf[18] << 8) | file_buf[19];
            const uint32_t ph = ((uint32_t)file_buf[20] << 24) | ((uint32_t)file_buf[21] << 16) |
                                ((uint32_t)file_buf[22] << 8) | file_buf[23];
            if (pw == 0 || ph == 0 || pw > 2048 || ph > 2048) {
                FMRB_LOGE(TAG, "LOAD_SPRITE_BMP: PNG %s is %lux%lu", full_path,
                          (unsigned long)pw, (unsigned long)ph);
                fmrb_sys_free(file_buf);
                return -1;
            }
            // drawPng's own decoder state (44 KB, kept by LovyanGFX) is let
            // go first, so only one is held at a time.
            spr->releasePngMemory();
            int r = fmrb_png332_pngle_decode(file_buf, (size_t)fsz, (uint32_t)spr->width(),
                                             (uint32_t)spr->height(), sprite_png_put, spr, nullptr, nullptr);
            if (r != FMRB_PNG332_PNGLE_OK) {
                FMRB_LOGE(TAG, "LOAD_SPRITE_BMP: PNG decode failed (%d): %s", r, full_path);
                fmrb_sys_free(file_buf);
                return -1;
            }
            src_w = (uint16_t)pw;
            src_h = (uint16_t)ph;
        } else {
            fmrb_bmp332_t bmp;
            if (fmrb_bmp332_parse(file_buf, (size_t)fsz, &bmp) != 0) {
                FMRB_LOGE(TAG, "LOAD_SPRITE_BMP: parse failed: %s", full_path);
                fmrb_sys_free(file_buf);
                return -1;
            }
            src_w = bmp.width;
            src_h = bmp.height;
            uint16_t copy_w = (uint16_t)((src_w < (uint16_t)spr->width())  ? src_w : spr->width());
            uint16_t copy_h = (uint16_t)((src_h < (uint16_t)spr->height()) ? src_h : spr->height());
            for (uint16_t y = 0; y < copy_h; y++) {
                for (uint16_t x = 0; x < copy_w; x++) {
                    spr->drawPixel(x, y, bmp.pixels[(size_t)y * src_w + x]);
                }
            }
        }
        fmrb_sys_free(file_buf);
        FMRB_LOGI(TAG, "LOAD_SPRITE_BMP: loaded %s -> image %u (%ux%u)",
                  full_path, cmd->image_id, src_w, src_h);
        return 0;
    }

    // --- Sprite instance management ---

    case FMRB_LINK_GFX_CREATE_SPRITE_INSTANCE: {
        if (size < sizeof(fmrb_link_graphics_create_sprite_instance_t)) break;
        const auto *cmd = (const fmrb_link_graphics_create_sprite_instance_t *)data;
        // Copy image_ids to avoid taking address of packed member; a count
        // past the slots is refused by the create below.
        uint16_t local_image_ids[FMRB_SPRITE_MAX_FRAMES];
        uint8_t n_ids = cmd->frame_count <= FMRB_SPRITE_MAX_FRAMES ? cmd->frame_count : 0;
        memcpy(local_image_ids, cmd->image_ids, sizeof(uint16_t) * n_ids);
        uint16_t inst_id = display_local_sprite_instance_create(
            cmd->canvas_id, local_image_ids, cmd->frame_count,
            cmd->x, cmd->y, cmd->z_order);
        // Same event as the sprite module's own line just above; both are
        // debug-level for the same reason.
        FMRB_LOGD(TAG, "CREATE_SPRITE_INSTANCE: canvas=%u frames=%u -> id=%u",
                  cmd->canvas_id, cmd->frame_count, inst_id);
        fmrb_link_graphics_sprite_instance_created_t resp = { .instance_id = inst_id };
        send_ack(msg_type, seq, (const uint8_t *)&resp, sizeof(resp));
        return 1;
    }

    case FMRB_LINK_GFX_DELETE_SPRITE_INSTANCE: {
        if (size < sizeof(fmrb_link_graphics_delete_sprite_instance_t)) break;
        const auto *cmd = (const fmrb_link_graphics_delete_sprite_instance_t *)data;
        display_local_sprite_instance_delete(cmd->instance_id);
        return 0;
    }

    case FMRB_LINK_GFX_SPRITE_INSTANCE_MOVE: {
        if (size < sizeof(fmrb_link_graphics_sprite_instance_move_t)) break;
        const auto *cmd = (const fmrb_link_graphics_sprite_instance_move_t *)data;
        display_local_sprite_instance_move(cmd->instance_id, cmd->x, cmd->y);
        return 0;
    }

    case FMRB_LINK_GFX_SPRITE_INSTANCE_SET_VISIBLE: {
        if (size < sizeof(fmrb_link_graphics_sprite_instance_set_visible_t)) break;
        const auto *cmd = (const fmrb_link_graphics_sprite_instance_set_visible_t *)data;
        display_local_sprite_instance_set_visible(cmd->instance_id, (bool)cmd->visible);
        return 0;
    }

    case FMRB_LINK_GFX_SPRITE_INSTANCE_SET_FRAME: {
        if (size < sizeof(fmrb_link_graphics_sprite_instance_set_frame_t)) break;
        const auto *cmd = (const fmrb_link_graphics_sprite_instance_set_frame_t *)data;
        display_local_sprite_instance_set_frame(cmd->instance_id, cmd->frame_index);
        return 0;
    }

    case FMRB_LINK_GFX_SET_SPRITE_SOURCE: {
        if (size < sizeof(fmrb_link_graphics_set_sprite_source_t)) break;
        const auto *cmd = (const fmrb_link_graphics_set_sprite_source_t *)data;
        display_local_sprite_instance_set_source(cmd->instance_id, cmd->x, cmd->y, cmd->w, cmd->h);
        return 0;
    }

    case FMRB_LINK_GFX_SET_SPRITE_Z: {
        if (size < sizeof(fmrb_link_graphics_set_sprite_z_t)) break;
        const auto *cmd = (const fmrb_link_graphics_set_sprite_z_t *)data;
        display_local_sprite_instance_set_z(cmd->instance_id, cmd->z);
        return 0;
    }

    case FMRB_LINK_GFX_DELETE_ALL_SPRITES: {
        if (size < sizeof(fmrb_link_graphics_delete_all_sprites_t)) break;
        const auto *cmd = (const fmrb_link_graphics_delete_all_sprites_t *)data;
        display_local_sprite_delete_all_for_canvas(cmd->canvas_id);
        return 0;
    }

    // --- File-based image management (PNG → LGFX_Sprite) ---

    case FMRB_LINK_GFX_CREATE_IMAGE_FROM_FILE: {
        if (size < sizeof(fmrb_link_graphics_create_image_from_file_t)) break;
        const auto *cmd = (const fmrb_link_graphics_create_image_from_file_t *)data;
        if (size < sizeof(*cmd) + cmd->path_len) break;

        const char *p  = (const char *)(data + sizeof(*cmd));
        int         pl = (int)cmd->path_len;
        char full_path[256];
        resolve_vfs_path(p, pl, full_path, sizeof(full_path));

        fmrb_link_graphics_image_created_t resp = {};

        // Find free slot
        p4_image_t *slot = nullptr;
        for (int i = 0; i < DISPLAY_LOCAL_MAX_IMAGES; i++) {
            if (!g_images_store[i].in_use) { slot = &g_images_store[i]; break; }
        }
        if (!slot) {
            FMRB_LOGE(TAG, "CREATE_IMAGE_FROM_FILE: image store full");
            send_ack(msg_type, seq, (const uint8_t *)&resp, sizeof(resp));
            return 1;
        }

#if defined(FMRB_HW_STACKCHAN)
        // Not a file: the pixels are in memory, decoded.
        if (pl == (int)strlen(SC_PICTURE_NAME) && memcmp(p, SC_PICTURE_NAME, (size_t)pl) == 0) {
            int w = 0, h = 0;
            uint16_t *pixels = stackchan_picture_take(&w, &h);
            if (pixels) {
                auto *img = new LGFX_Sprite();
                img->setColorDepth(lgfx::rgb565_nonswapped);
                img->setPsram(true);
                if (img->createSprite(w, h)) {
                    memcpy(img->getBuffer(), pixels, (size_t)w * h * 2);
                    slot->in_use   = true;
                    slot->image_id = take_free_id(&g_next_image_store_id, [](uint16_t i) {
                        return image_store_find(i) != nullptr;
                    });
                    slot->sprite   = img;
                    slot->width    = (uint16_t)w;
                    slot->height   = (uint16_t)h;
                    resp.image_id  = slot->image_id;
                    resp.width     = slot->width;
                    resp.height    = slot->height;
                } else {
                    delete img;
                }
                stackchan_picture_free(pixels);
            }
            send_ack(msg_type, seq, (const uint8_t *)&resp, sizeof(resp));
            return 1;
        }
#endif

        // Read file
        FILE *fp = fopen(full_path, "rb");
        if (!fp) {
            FMRB_LOGE(TAG, "CREATE_IMAGE_FROM_FILE: cannot open %s", full_path);
            send_ack(msg_type, seq, (const uint8_t *)&resp, sizeof(resp));
            return 1;
        }
        fseek(fp, 0, SEEK_END);
        long fsz = ftell(fp);
        fseek(fp, 0, SEEK_SET);
        if (fsz <= 0 || fsz > 256 * 1024) {
            FMRB_LOGE(TAG, "CREATE_IMAGE_FROM_FILE: bad size %ld", fsz);
            fclose(fp);
            send_ack(msg_type, seq, (const uint8_t *)&resp, sizeof(resp));
            return 1;
        }

        uint8_t *buf = (uint8_t *)fmrb_sys_malloc((size_t)fsz);
        if (!buf) {
            fclose(fp);
            send_ack(msg_type, seq, (const uint8_t *)&resp, sizeof(resp));
            return 1;
        }
        fread(buf, 1, (size_t)fsz, fp);
        fclose(fp);

        // JPEG goes through the SoC decoder; PNG stays on LovyanGFX.
        if (display_local_jpeg_is_jpeg(buf, (size_t)fsz)) {
            uint16_t jw = 0, jh = 0, jstride = 0;
            // The decoder needs its own input buffer alignment, so hand it a
            // copy rather than the plain heap block the file landed in.
            size_t in_alloc = 0;
            uint8_t *in = display_local_jpeg_alloc_input((size_t)fsz, &in_alloc);
            uint8_t *pix = nullptr;
            if (in) {
                memcpy(in, buf, (size_t)fsz);
                pix = display_local_jpeg_decode(in, (size_t)fsz, &jw, &jh, &jstride);
                display_local_jpeg_free_input(in);
            }
            fmrb_sys_free(buf);
            if (!pix) {
                FMRB_LOGE(TAG, "CREATE_IMAGE_FROM_FILE: JPEG decode failed: %s",
                          full_path);
                send_ack(msg_type, seq, (const uint8_t *)&resp, sizeof(resp));
                return 1;
            }

            auto *jspr = new LGFX_Sprite();
            jspr->setColorDepth(lgfx::rgb565_nonswapped);
            jspr->setPsram(true);
            if (!jspr->createSprite(jw, jh)) {
                FMRB_LOGE(TAG, "CREATE_IMAGE_FROM_FILE: sprite alloc failed %ux%u",
                          jw, jh);
                display_local_jpeg_free_output(pix);
                delete jspr;
                send_ack(msg_type, seq, (const uint8_t *)&resp, sizeof(resp));
                return 1;
            }
            uint16_t *dstpx = (uint16_t *)jspr->getBuffer();
            const uint16_t *srcpx = (const uint16_t *)pix;
            for (uint16_t y = 0; y < jh; y++) {
                memcpy(dstpx + (size_t)y * jw,
                       srcpx + (size_t)y * jstride,
                       (size_t)jw * 2);
            }
            display_local_jpeg_free_output(pix);

            uint16_t jid = take_free_id(&g_next_image_store_id, [](uint16_t i) {
                return image_store_find(i) != nullptr;
            });
            slot->in_use   = true;
            slot->image_id = jid;
            slot->sprite   = jspr;
            slot->width    = jw;
            slot->height   = jh;

            resp.image_id = jid;
            resp.width    = jw;
            resp.height   = jh;
            FMRB_LOGI(TAG, "CREATE_IMAGE_FROM_FILE: %s -> id=%u %ux%u (JPEG)",
                      full_path, jid, jw, jh);
            send_ack(msg_type, seq, (const uint8_t *)&resp, sizeof(resp));
            return 1;
        }

        // Extract image dimensions from PNG IHDR chunk (bytes 16..23)
        int img_w = 0, img_h = 0;
        if (fsz >= 24 && buf[0] == 0x89 && buf[1] == 'P' &&
            buf[2] == 'N' && buf[3] == 'G') {
            img_w = (int)((uint32_t)buf[16] << 24 | (uint32_t)buf[17] << 16 |
                          (uint32_t)buf[18] << 8  | (uint32_t)buf[19]);
            img_h = (int)((uint32_t)buf[20] << 24 | (uint32_t)buf[21] << 16 |
                          (uint32_t)buf[22] << 8  | (uint32_t)buf[23]);
        }
        if (img_w <= 0 || img_h <= 0 || img_w > 2048 || img_h > 2048) {
            FMRB_LOGE(TAG, "CREATE_IMAGE_FROM_FILE: bad PNG dims %dx%d: %s",
                      img_w, img_h, full_path);
            fmrb_sys_free(buf);
            send_ack(msg_type, seq, (const uint8_t *)&resp, sizeof(resp));
            return 1;
        }

        // Decode PNG into PPA-native RGB565 sprite.
        auto *spr = new LGFX_Sprite();
        spr->setColorDepth(lgfx::rgb565_nonswapped);
        spr->setPsram(true);
        if (!spr->createSprite(img_w, img_h)) {
            FMRB_LOGE(TAG, "CREATE_IMAGE_FROM_FILE: sprite alloc failed %dx%d", img_w, img_h);
            fmrb_sys_free(buf);
            delete spr;
            send_ack(msg_type, seq, (const uint8_t *)&resp, sizeof(resp));
            return 1;
        }
        spr->fillScreen(0xFFFF);
        FmrbPngData png(buf, (size_t)fsz);
        spr->drawPng(&png, 0, 0);
        fmrb_sys_free(buf);

        uint16_t id = take_free_id(&g_next_image_store_id, [](uint16_t i) {
            return image_store_find(i) != nullptr;
        });

        slot->in_use   = true;
        slot->image_id = id;
        slot->sprite   = spr;
        slot->width    = (uint16_t)img_w;
        slot->height   = (uint16_t)img_h;

        resp.image_id = id;
        resp.width    = (uint16_t)img_w;
        resp.height   = (uint16_t)img_h;
        FMRB_LOGI(TAG, "CREATE_IMAGE_FROM_FILE: %s -> id=%u %dx%d",
                  full_path, id, img_w, img_h);
        send_ack(msg_type, seq, (const uint8_t *)&resp, sizeof(resp));
        return 1;
    }

    case FMRB_LINK_GFX_DELETE_IMAGE: {
        if (size < sizeof(uint16_t)) break;
        uint16_t image_id = *(const uint16_t *)data;
        image_store_destroy(image_store_find(image_id));
        return 0;
    }

    // --- Motion-JPEG playback ---
    // The player runs on its own task and only publishes decoded frames;
    // video_service() below copies them into the canvas from this task, so
    // canvas memory keeps a single writer.

    case FMRB_LINK_GFX_VIDEO_OPEN: {
        if (size < sizeof(fmrb_link_graphics_video_open_t)) break;
        const auto *cmd = (const fmrb_link_graphics_video_open_t *)data;
        if (size < sizeof(*cmd) + cmd->path_len) break;

        const char *p  = (const char *)(data + sizeof(*cmd));
        int         pl = (int)cmd->path_len;
        char full_path[256];
        resolve_vfs_path(p, pl, full_path, sizeof(full_path));

        fmrb_link_graphics_video_opened_t resp = {};
        uint16_t vw = 0, vh = 0;
        fmrb_err_t verr = FMRB_ERR_NOT_FOUND;
        if (!canvas_find(cmd->canvas_id)) {
            FMRB_LOGE(TAG, "VIDEO_OPEN: canvas %u not found", cmd->canvas_id);
        } else {
            verr = display_local_video_open(cmd->canvas_id, cmd->x, cmd->y,
                                         full_path, cmd->fps, cmd->flags,
                                         &vw, &vh);
        }
        resp.result = (uint8_t)(verr == FMRB_OK ? 0 : (uint8_t)(-verr));
        resp.width  = vw;
        resp.height = vh;
        send_ack(msg_type, seq, (const uint8_t *)&resp, sizeof(resp));
        return 1;
    }

    case FMRB_LINK_GFX_VIDEO_CONTROL: {
        if (size < sizeof(fmrb_link_graphics_video_control_t)) break;
        const auto *cmd = (const fmrb_link_graphics_video_control_t *)data;
        display_local_video_control(cmd->action);
        display_local_video_status_t st = {};
        display_local_video_get_status(&st);
        fmrb_link_graphics_video_status_t resp = {};
        resp.state          = st.state;
        resp.canvas_id      = st.canvas_id;
        resp.frames_shown   = st.frames_shown;
        resp.frames_dropped = st.frames_dropped;
        send_ack(msg_type, seq, (const uint8_t *)&resp, sizeof(resp));
        return 1;
    }

    case FMRB_LINK_GFX_VIDEO_STATUS: {
        display_local_video_status_t st = {};
        display_local_video_get_status(&st);
        fmrb_link_graphics_video_status_t resp = {};
        resp.state          = st.state;
        resp.canvas_id      = st.canvas_id;
        resp.frames_shown   = st.frames_shown;
        resp.frames_dropped = st.frames_dropped;
        send_ack(msg_type, seq, (const uint8_t *)&resp, sizeof(resp));
        return 1;
    }

    // --- Draw image (PNG image store → canvas) ---
    // DRAW_IMAGE uses PNG image IDs (from CREATE_IMAGE_FROM_FILE).
    // Sprite images use separate commands (DRAW_TILE, sprite compositing).

    case FMRB_LINK_GFX_DRAW_IMAGE: {
        if (size < sizeof(fmrb_link_graphics_draw_image_t)) break;
        const auto *cmd = (const fmrb_link_graphics_draw_image_t *)data;
        auto *dst = get_sprite(cmd->canvas_id);
        if (!dst) {
            FMRB_LOGW(TAG, "DRAW_IMAGE: canvas %u not found", cmd->canvas_id);
            return -1;
        }

        p4_image_t *img = image_store_find(cmd->image_id);
        if (img && img->sprite) {
            // Scale is 8.8 fixed point, 0 meaning "as is" for x and "same as
            // x" for y (the graphics-audio side reads it the same way). At
            // 1:1 the plain push is cheaper; otherwise the sprite is pushed
            // through the zoom path with its pivot at the top-left corner, so
            // (x, y) stays the corner whatever the scale.
            float zx = cmd->scale_x_fp8 ? cmd->scale_x_fp8 / 256.0f : 1.0f;
            float zy = cmd->scale_y_fp8 ? cmd->scale_y_fp8 / 256.0f : zx;
            if (zy > 0.0f) {
                mark_sprite_rows(cmd->canvas_id, dst, cmd->y,
                                 cmd->y + (int)(img->height * zy) + 2);
            } else {
                mark_sprite_rows(cmd->canvas_id, dst, 0, (int)dst->height());
            }
            if (zx == 1.0f && zy == 1.0f) {
                img->sprite->pushSprite(dst, cmd->x, cmd->y);
            } else {
                img->sprite->setPivot(0.0f, 0.0f);
                img->sprite->pushRotateZoom(dst, (float)cmd->x, (float)cmd->y,
                                            0.0f, zx, zy);
            }
            FMRB_LOGI(TAG, "DRAW_IMAGE: id=%u -> canvas=%u (%d,%d) %ux%u x%.2f/%.2f",
                      cmd->image_id, cmd->canvas_id, cmd->x, cmd->y,
                      img->width, img->height, zx, zy);
            return 0;
        }

        FMRB_LOGW(TAG, "DRAW_IMAGE: image %u not found", cmd->image_id);
        return -1;
    }

    case FMRB_LINK_GFX_DRAW_TILE: {
        if (size < sizeof(fmrb_link_graphics_draw_tile_t)) break;
        const auto *cmd = (const fmrb_link_graphics_draw_tile_t *)data;
        LGFX_Sprite *src = display_local_sprite_image_get(cmd->image_id);
        if (!src) return -1;
        auto *dst = get_sprite(cmd->canvas_id);
        if (!dst) return -1;
        mark_sprite_rows(cmd->canvas_id, dst, cmd->dst_y, cmd->dst_y + (int)cmd->h);

        uint8_t trans_color_332 = 0;
        bool use_trans = display_local_sprite_image_get_transparent(cmd->image_id, &trans_color_332);
        // Convert via LovyanGFX for exact match with sprite buffer content
        lgfx::rgb332_t tc332; tc332.raw = trans_color_332;
        lgfx::rgb565_t tc565; tc565 = tc332;
        uint16_t trans_raw = tc565.raw;
        const fmrb_tile_span_t t = {cmd->src_x, cmd->src_y, cmd->dst_x, cmd->dst_y, cmd->w, cmd->h};
        fmrb_tile_copy_16((const uint16_t *)src->getBuffer(), src->width(), src->height(),
                          (uint16_t *)dst->getBuffer(), dst->width(), dst->height(),
                          t, use_trans, trans_raw);
        return 0;
    }

    case FMRB_LINK_GFX_DRAW_TILE_SCALED: {
        if (size < sizeof(fmrb_link_graphics_draw_tile_scaled_t)) break;
        const auto *cmd = (const fmrb_link_graphics_draw_tile_scaled_t *)data;
        LGFX_Sprite *src = display_local_sprite_image_get(cmd->image_id);
        if (!src) return -1;
        auto *dst = get_sprite(cmd->canvas_id);
        if (!dst) return -1;
        uint8_t trans_color_332 = 0;
        bool use_trans = display_local_sprite_image_get_transparent(cmd->image_id, &trans_color_332);
        lgfx::rgb332_t tc332; tc332.raw = trans_color_332;
        lgfx::rgb565_t tc565; tc565 = tc332;
        int y0 = 0, y1 = 0;
        draw_tile_scaled(src, dst, cmd, use_trans, tc565.raw, &y0, &y1);
        if (y0 < y1) mark_sprite_rows(cmd->canvas_id, dst, y0, y1);
        return 0;
    }

    // --- Mask operations ---

    case FMRB_LINK_GFX_CREATE_MASK: {
        if (size < sizeof(fmrb_link_graphics_create_mask_t)) break;
        const auto *cmd = (const fmrb_link_graphics_create_mask_t *)data;
        uint16_t mask_id = display_local_mask_create(cmd->canvas_id, cmd->width, cmd->height);
        fmrb_link_graphics_mask_created_t resp = { .mask_id = mask_id };
        send_ack(msg_type, seq, (const uint8_t *)&resp, sizeof(resp));
        return 1;
    }

    case FMRB_LINK_GFX_MASK_DATA: {
        if (size < sizeof(fmrb_link_graphics_mask_data_t)) break;
        const auto *cmd = (const fmrb_link_graphics_mask_data_t *)data;
        size_t off = sizeof(fmrb_link_graphics_mask_data_t);
        if (size < off + cmd->chunk_len) break;
        display_local_mask_data(cmd->mask_id, data + off, cmd->chunk_len, cmd->offset);
        return 0;
    }

    case FMRB_LINK_GFX_DELETE_MASK: {
        if (size < sizeof(fmrb_link_graphics_delete_mask_t)) break;
        const auto *cmd = (const fmrb_link_graphics_delete_mask_t *)data;
        display_local_mask_delete(cmd->mask_id);
        return 0;
    }

    case FMRB_LINK_GFX_DRAW_IMAGE_MASKED: {
        if (size < sizeof(fmrb_link_graphics_draw_image_masked_t)) break;
        const auto *cmd = (const fmrb_link_graphics_draw_image_masked_t *)data;
        LGFX_Sprite *src = display_local_sprite_image_get(cmd->image_id);
        if (!src) return -1;
        auto *dst = get_sprite(cmd->canvas_id);
        if (!dst) return -1;
        mark_sprite_rows(cmd->canvas_id, dst, 0, (int)dst->height());
        display_local_mask_blit(cmd->mask_id, src, dst, cmd->x, cmd->y);
        return 0;
    }

    // blend_rect (the same arithmetic as graphics-audio's graphics_handler):
    // the canvases here are RGB565, so each pixel is brought to RGB332, added
    // to (saturating) or XORed with the command's RGB332 colour, and drawn
    // back as RGB332 -- the result is the same colour graphics-audio gives.
    // Clipped to the canvas (readPixelValue does not check bounds).
    case FMRB_LINK_GFX_BLEND_RECT: {
        if (size < sizeof(fmrb_link_graphics_blend_rect_t)) break;
        const auto *cmd = (const fmrb_link_graphics_blend_rect_t *)data;
        auto *s = get_sprite(cmd->canvas_id);
        if (!s) return 0;
        int32_t x0 = cmd->x < 0 ? 0 : cmd->x;
        int32_t y0 = cmd->y < 0 ? 0 : cmd->y;
        int32_t x_end = (int32_t)cmd->x + cmd->width;
        int32_t y_end = (int32_t)cmd->y + cmd->height;
        if (x_end > s->width()) x_end = s->width();
        if (y_end > s->height()) y_end = s->height();
        if (x0 >= x_end || y0 >= y_end) return 0;
        mark_sprite_rows(cmd->canvas_id, s, y0, y_end);
        const uint8_t c = cmd->color;
        const uint8_t add_r = (c >> 5) & 0x07, add_g = (c >> 2) & 0x07, add_b = c & 0x03;
        for (int32_t py = y0; py < y_end; py++) {
            for (int32_t px = x0; px < x_end; px++) {
                const uint16_t v = (uint16_t)s->readPixelValue(px, py);
                const uint8_t pix = (uint8_t)((((v >> 11) & 0x1f) >> 2) << 5 |
                                              (((v >> 5) & 0x3f) >> 3) << 2 |
                                              ((v & 0x1f) >> 3));
                uint8_t out;
                if (cmd->mode == FMRB_BLEND_MODE_XOR) {
                    out = pix ^ c;
                } else {
                    uint8_t r = ((pix >> 5) & 0x07) + add_r;
                    uint8_t g = ((pix >> 2) & 0x07) + add_g;
                    uint8_t b = (pix & 0x03) + add_b;
                    out = (uint8_t)((r > 7 ? 7 : r) << 5 | (g > 7 ? 7 : g) << 2 | (b > 3 ? 3 : b));
                }
                s->drawPixel(px, py, out);
            }
        }
        return 0;
    }

    // --- Output level (no-op stubs for API completeness) ---

#if defined(FMRB_HW_STOPWATCH)
    // The StopWatch's AMOLED has no video signal to scale: the level (0-255)
    // is the panel's brightness, for the timer's dimming
    // (doc/stopwatch_timer/). The other local-display boards keep the stub.
    case FMRB_LINK_GFX_SET_OUTPUT_LEVEL:
        if (size < 1) break;
        if (g_lcd_ready) lcd().setBrightness(data[0]);
        return 0;
#else
    case FMRB_LINK_GFX_SET_OUTPUT_LEVEL:
#endif
    case FMRB_LINK_GFX_SET_CHROMA_LEVEL:
    case FMRB_LINK_GFX_SET_COMPOSITE_REGIONS:
        FMRB_LOGD(TAG, "GFX cmd 0x%02x: ACK only (not implemented)", sub_cmd);
        return 0;

    case FMRB_LINK_GFX_SET_PARTIAL_PRESENT:
        if (size < sizeof(fmrb_link_graphics_partial_present_t)) break;
#if FMRB_PARTIAL_PRESENT
        partial_set(((const fmrb_link_graphics_partial_present_t *)data)->on != 0);
#endif
        return 0;   // without FMRB_PARTIAL_PRESENT: always whole frames

    default:
        FMRB_LOGW(TAG, "Unknown GFX cmd: 0x%02x", sub_cmd);
        return -1;
    }

    FMRB_LOGE(TAG, "GFX cmd 0x%02x: payload too small (size=%zu)", sub_cmd, size);
    return -1;
}

// ============================================================
// Message dispatcher
// msgpack format: [type(u8), seq(u8), sub_cmd(u8), payload(bin|nil)]
// ============================================================

static void process_message(const uint8_t *msgpack_data, size_t msgpack_len) {
    msgpack_unpacked msg;
    msgpack_unpacked_init(&msg);

    msgpack_unpack_return ret = msgpack_unpack_next(
        &msg, (const char *)msgpack_data, msgpack_len, NULL);
    if (ret != MSGPACK_UNPACK_SUCCESS) {
        /* Dump the frame: "unpack failed" alone cannot distinguish a truncated
           frame from a well-formed one carrying garbage, and the two point at
           different layers (link framing vs. the sender's payload). */
        char hex[3 * 32 + 1];
        size_t shown = msgpack_len < 32 ? msgpack_len : 32;
        for (size_t i = 0; i < shown; i++) {
            snprintf(hex + i * 3, 4, "%02x ", msgpack_data[i]);
        }
        hex[shown ? shown * 3 - 1 : 0] = '\0';
        FMRB_LOGE(TAG, "msgpack unpack failed: ret=%d len=%u first%u=[%s]",
                  (int)ret, (unsigned)msgpack_len, (unsigned)shown, hex);
        msgpack_unpacked_destroy(&msg);
        return;
    }

    msgpack_object root = msg.data;
    if (root.type != MSGPACK_OBJECT_ARRAY || root.via.array.size < 4) {
        FMRB_LOGE(TAG, "Invalid msgpack format");
        msgpack_unpacked_destroy(&msg);
        return;
    }

    uint8_t type    = (uint8_t)root.via.array.ptr[0].via.u64;
    uint8_t seq     = (uint8_t)root.via.array.ptr[1].via.u64;
    uint8_t sub_cmd = (uint8_t)root.via.array.ptr[2].via.u64;
    uint8_t base_type    = type & FMRB_LINK_TYPE_MASK;
    bool    ack_required = (type & FMRB_LINK_FLAG_ACK_REQUIRED) != 0;

    const uint8_t *payload     = nullptr;
    size_t         payload_len = 0;
    if (root.via.array.ptr[3].type == MSGPACK_OBJECT_BIN) {
        payload     = (const uint8_t *)root.via.array.ptr[3].via.bin.ptr;
        payload_len = root.via.array.ptr[3].via.bin.size;
    }

    switch (base_type) {
    case FMRB_LINK_TYPE_CONTROL:
        if (sub_cmd == FMRB_LINK_CONTROL_VERSION &&
            payload_len >= sizeof(fmrb_control_version_req_t)) {
            uint8_t local_ver = FMRB_LINK_VERSION;
            FMRB_LOGI(TAG, "VERSION check: remote=%u local=%u seq=%u",
                      payload[0], local_ver, seq);
            send_ack(type, seq, &local_ver, sizeof(local_ver));
        } else if (sub_cmd == FMRB_LINK_CONTROL_INIT_DISPLAY &&
                   payload_len >= sizeof(fmrb_control_init_display_t)) {
            const auto *init_cmd = (const fmrb_control_init_display_t *)payload;
            FMRB_LOGI(TAG, "INIT_DISPLAY: %dx%d %d-bit margin=%d,%d",
                      init_cmd->width, init_cmd->height, init_cmd->color_depth,
                      init_cmd->margin_x, init_cmd->margin_y);

            // Allocate cache-aligned RGB565 framebuffer + PPA
            if (!g_framebuffer && init_cmd->width > 0 && init_cmd->height > 0) {
                g_display_width  = init_cmd->width;
                g_display_height = init_cmd->height;

                size_t fb_buf_size = (size_t)g_display_width * g_display_height * 2;
                size_t fb_aligned = 0;
                void *fb_buf = ppa_alloc_buffer(fb_buf_size, &fb_aligned);
                if (!fb_buf) {
                    FMRB_LOGE(TAG, "Framebuffer alloc failed: %dx%d",
                              g_display_width, g_display_height);
                } else {
                    g_framebuffer = new LGFX_Sprite(&lcd());
                    // Depth must be set BEFORE setBuffer (see canvas_alloc)
                    set_ppa_native_depth(g_framebuffer);
                    g_framebuffer->setBuffer(fb_buf, g_display_width, g_display_height);
                    g_fb_aligned_size = fb_aligned;
                    g_smode.fb_base = g_framebuffer;
                    g_smode.fb_base_size = fb_aligned;
                    FMRB_LOGI(TAG, "Framebuffer allocated: %dx%d RGB565 PPA-native",
                              g_display_width, g_display_height);
                }

                // Register the accelerators and take hold of the output
                // surface, now that the panel is up and the framebuffer exists.
                display_backend()->init(g_display_width, g_display_height);
            }
            send_ack(type, seq, nullptr, 0);
        } else if (sub_cmd == FMRB_LINK_CONTROL_GA_VERSION) {
            fmrb_control_ga_version_resp_t resp = {};
            strncpy(resp.version, FMRB_GA_VERSION, sizeof(resp.version) - 1);
            FMRB_LOGI(TAG, "GA_VERSION: responding with \"%s\"", resp.version);
            send_ack(type, seq, (const uint8_t *)&resp, sizeof(resp));
        } else {
            if (ack_required) send_ack(type, seq, nullptr, 0);
        }
        break;

    case FMRB_LINK_TYPE_GRAPHICS: {
        // An empty payload is a real command, not a malformed one: VIDEO_STATUS
        // asks a question and carries nothing. Skipping the handler for those
        // answered every such command with an empty ACK, which the caller reads
        // as "no data". Every case that dereferences the payload checks its
        // size first, so handing it a zero-length one is safe.
        int result = process_gfx_command(type, sub_cmd, seq, payload, payload_len);
        // Whatever came of it, the present is behind us (doc/present_pacing).
        if (sub_cmd == FMRB_LINK_GFX_PUSH_CANVAS) {
            static uint8_t s_presents_done;
            fmrb_present_pace_done(++s_presents_done);
        }
        // 0 = success, no ACK yet; 1 = ACK already sent; -1 = error
        if (result == 0 && ack_required) {
            send_ack(type, seq, nullptr, 0);
        }
        break;
    }

    case FMRB_LINK_TYPE_AUDIO:
        // Packed audio command bytes (see audio_commands.h); on Modern
        // the local APU backend consumes them instead of the WROVER.
        if (payload && payload_len > 0 && payload[0] == FMRB_AUDIO_CMD_NSF_STATUS) {
            // The one audio command with an answer: where the NSF is, sent
            // back in the ACK (doc/nsf_player_v2).
            uint8_t st[sizeof(fmrb_audio_nsf_status_t)];
            size_t n = audio_p4_nsf_status(st, sizeof(st));
            if (ack_required) send_ack(type, seq, n ? st : nullptr, (uint16_t)n);
            break;
        }
        if (payload && payload_len > 0) {
            audio_p4_process_command(payload, payload_len);
        }
        if (ack_required) send_ack(type, seq, nullptr, 0);
        break;

    default:
        if (ack_required) send_ack(type, seq, nullptr, 0);
        break;
    }

    msgpack_unpacked_destroy(&msg);
}

// ============================================================
// PPA / LovyanGFX verification test
// Verified on device 2026-07-03: PPA Blend/SRM I/O is little-endian RGB565;
// byte_swap affects input only, output is always non-swapped.
// Re-enable the define below to run the test again (blocks boot ~30s,
// which makes the kernel host-ready wait time out).
// ============================================================
// #define PPA_VERIFICATION_TEST

#ifdef PPA_VERIFICATION_TEST

static void hex_dump(const char *label, const void *buf, size_t len) {
    const uint8_t *p = (const uint8_t *)buf;
    char line[128];
    int off = snprintf(line, sizeof(line), "%s: ", label);
    for (size_t i = 0; i < len && off < (int)sizeof(line) - 4; i++) {
        off += snprintf(line + off, sizeof(line) - (size_t)off, "%02X ", p[i]);
    }
    FMRB_LOGI(TAG, "%s", line);
}

static void hex_dump_16(const char *label, const uint16_t *buf, size_t count) {
    char line[128];
    int off = snprintf(line, sizeof(line), "%s: ", label);
    for (size_t i = 0; i < count && off < (int)sizeof(line) - 6; i++) {
        off += snprintf(line + off, sizeof(line) - (size_t)off, "%04X ", buf[i]);
    }
    FMRB_LOGI(TAG, "%s", line);
}

static void ppa_verification_test(void) {
    FMRB_LOGI(TAG, "======== PPA VERIFICATION TEST START ========");

    const int SZ = 32;   // small sprite size
    const int SZ2 = 64;  // bg/framebuffer size for blend test

    // ========== Test 1: LovyanGFX color values in both depths ==========
    FMRB_LOGI(TAG, "--- Test 1: RGB565 color values comparison ---");
    {
        // rgb565_2Byte (swapped, depth=16)
        auto *spr_swap = new LGFX_Sprite();
        spr_swap->setColorDepth(16);
        spr_swap->setPsram(false);
        spr_swap->createSprite(4, 4);

        // rgb565_nonswapped (depth=272)
        auto *spr_native = new LGFX_Sprite();
        spr_native->setColorDepth(lgfx::rgb565_nonswapped);
        spr_native->setPsram(false);
        spr_native->createSprite(4, 4);

        // Fill with pure red (R=255, G=0, B=0)
        spr_swap->fillScreen(spr_swap->color888(255, 0, 0));
        spr_native->fillScreen(spr_native->color888(255, 0, 0));

        uint16_t *buf_swap = (uint16_t *)spr_swap->getBuffer();
        uint16_t *buf_native = (uint16_t *)spr_native->getBuffer();

        FMRB_LOGI(TAG, "RED: swap=%04X native=%04X", buf_swap[0], buf_native[0]);
        hex_dump("RED swap bytes", buf_swap, 4);
        hex_dump("RED native bytes", buf_native, 4);

        // Fill with green
        spr_swap->fillScreen(spr_swap->color888(0, 255, 0));
        spr_native->fillScreen(spr_native->color888(0, 255, 0));
        FMRB_LOGI(TAG, "GRN: swap=%04X native=%04X", buf_swap[0], buf_native[0]);
        hex_dump("GRN swap bytes", buf_swap, 4);
        hex_dump("GRN native bytes", buf_native, 4);

        // Fill with blue
        spr_swap->fillScreen(spr_swap->color888(0, 0, 255));
        spr_native->fillScreen(spr_native->color888(0, 0, 255));
        FMRB_LOGI(TAG, "BLU: swap=%04X native=%04X", buf_swap[0], buf_native[0]);
        hex_dump("BLU swap bytes", buf_swap, 4);
        hex_dump("BLU native bytes", buf_native, 4);

        // Fill with white
        spr_swap->fillScreen(spr_swap->color888(255, 255, 255));
        spr_native->fillScreen(spr_native->color888(255, 255, 255));
        FMRB_LOGI(TAG, "WHT: swap=%04X native=%04X", buf_swap[0], buf_native[0]);

        // pushImage test: display both side by side on LCD
        lcd().fillScreen(0);
        lcd().setTextSize(2);
        lcd().setTextColor(0xFFFF);

        // Test pushImage with swap565_t (as LCD expects)
        spr_swap->fillScreen(spr_swap->color888(255, 0, 0));
        lcd().pushImage(20, 20, 4, 4, (lgfx::swap565_t *)buf_swap);
        lcd().setCursor(20, 30);
        lcd().print("swap pushImage(swap565)");

        // Test pushImage with rgb565_t
        spr_native->fillScreen(spr_native->color888(255, 0, 0));
        lcd().pushImage(20, 60, 4, 4, (lgfx::rgb565_t *)buf_native);
        lcd().setCursor(20, 70);
        lcd().print("native pushImage(rgb565)");

        // Test pushSprite for both
        spr_swap->fillScreen(spr_swap->color888(0, 255, 0));
        spr_swap->pushSprite(&lcd(), 20, 100);
        lcd().setCursor(20, 110);
        lcd().print("swap pushSprite GREEN");

        spr_native->fillScreen(spr_native->color888(0, 255, 0));
        spr_native->pushSprite(&lcd(), 20, 140);
        lcd().setCursor(20, 150);
        lcd().print("native pushSprite GREEN");

        // Cleanup
        spr_swap->deleteSprite(); delete spr_swap;
        spr_native->deleteSprite(); delete spr_native;
    }
    FMRB_LOGI(TAG, "--- Test 1 complete, waiting 5s ---");
    vTaskDelay(pdMS_TO_TICKS(5000));

    // ========== Test 2: PPA SRM with both formats ==========
    FMRB_LOGI(TAG, "--- Test 2: PPA SRM scaling test ---");
    {
        ppa_client_handle_t srm_client = NULL;
        ppa_client_config_t srm_cfg = {};
        srm_cfg.oper_type = PPA_OPERATION_SRM;
        esp_err_t err = ppa_register_client(&srm_cfg, &srm_client);
        FMRB_LOGI(TAG, "PPA SRM register: %d", err);

        if (err == ESP_OK) {
            lcd().fillScreen(0);
            lcd().setTextSize(2);
            lcd().setTextColor(0xFFFF);

            // Test with rgb565_nonswapped input
            size_t in_aligned = 0, out_aligned = 0;
            void *in_buf = ppa_alloc_buffer(SZ * SZ * 2, &in_aligned);
            void *out_buf = ppa_alloc_buffer(SZ * 3 * SZ * 3 * 2, &out_aligned);

            if (in_buf && out_buf) {
                // Fill input with red (nonswapped: R=0xF800)
                uint16_t *in16 = (uint16_t *)in_buf;
                for (int i = 0; i < SZ * SZ; i++) in16[i] = 0xF800; // red nonswapped

                hex_dump_16("SRM in (nonswap red)", in16, 4);

                esp_cache_msync(in_buf, in_aligned, ESP_CACHE_MSYNC_FLAG_DIR_C2M);

                ppa_srm_oper_config_t srm = {};
                srm.in.buffer = in_buf;
                srm.in.pic_w = SZ; srm.in.pic_h = SZ;
                srm.in.block_w = SZ; srm.in.block_h = SZ;
                srm.in.block_offset_x = 0; srm.in.block_offset_y = 0;
                srm.in.srm_cm = PPA_SRM_COLOR_MODE_RGB565;
                srm.out.buffer = out_buf;
                srm.out.buffer_size = out_aligned;
                srm.out.pic_w = SZ * 3; srm.out.pic_h = SZ * 3;
                srm.out.block_offset_x = 0; srm.out.block_offset_y = 0;
                srm.out.srm_cm = PPA_SRM_COLOR_MODE_RGB565;
                srm.rotation_angle = PPA_SRM_ROTATION_ANGLE_0;
                srm.scale_x = 3.0f; srm.scale_y = 3.0f;
                srm.rgb_swap = false;
                srm.byte_swap = false;
                srm.mode = PPA_TRANS_MODE_BLOCKING;

                err = ppa_do_scale_rotate_mirror(srm_client, &srm);
                FMRB_LOGI(TAG, "SRM (byte_swap=false): %d", err);

                esp_cache_msync(out_buf, out_aligned,
                                ESP_CACHE_MSYNC_FLAG_DIR_M2C | ESP_CACHE_MSYNC_FLAG_INVALIDATE);

                uint16_t *out16 = (uint16_t *)out_buf;
                hex_dump_16("SRM out (byte_swap=false)", out16, 4);
                FMRB_LOGI(TAG, "SRM in[0]=%04X -> out[0]=%04X (same=%s)",
                          in16[0], out16[0], in16[0] == out16[0] ? "YES" : "NO");

                // Display with pushImage as rgb565_t
                lcd().pushImage(20, 20, SZ * 3, SZ * 3, (lgfx::rgb565_t *)out_buf);
                lcd().setCursor(20 + SZ * 3 + 10, 20);
                lcd().print("SRM bs=0");
                lcd().setCursor(20 + SZ * 3 + 10, 40);
                lcd().printf("in=%04X out=%04X", in16[0], out16[0]);

                // Also try with byte_swap=true
                memset(out_buf, 0, out_aligned);
                esp_cache_msync(out_buf, out_aligned, ESP_CACHE_MSYNC_FLAG_DIR_C2M);

                srm.byte_swap = true;
                err = ppa_do_scale_rotate_mirror(srm_client, &srm);
                FMRB_LOGI(TAG, "SRM (byte_swap=true): %d", err);

                esp_cache_msync(out_buf, out_aligned,
                                ESP_CACHE_MSYNC_FLAG_DIR_M2C | ESP_CACHE_MSYNC_FLAG_INVALIDATE);

                hex_dump_16("SRM out (byte_swap=true)", out16, 4);
                FMRB_LOGI(TAG, "SRM in[0]=%04X -> out[0]=%04X (swapped=%s)",
                          in16[0], out16[0],
                          in16[0] == __builtin_bswap16(out16[0]) ? "YES" : "NO");

                lcd().pushImage(20, 140, SZ * 3, SZ * 3, (lgfx::rgb565_t *)out_buf);
                lcd().setCursor(20 + SZ * 3 + 10, 140);
                lcd().print("SRM bs=1");
                lcd().setCursor(20 + SZ * 3 + 10, 160);
                lcd().printf("in=%04X out=%04X", in16[0], out16[0]);

                // Also try rgb_swap
                memset(out_buf, 0, out_aligned);
                esp_cache_msync(out_buf, out_aligned, ESP_CACHE_MSYNC_FLAG_DIR_C2M);
                srm.byte_swap = false;
                srm.rgb_swap = true;
                err = ppa_do_scale_rotate_mirror(srm_client, &srm);
                esp_cache_msync(out_buf, out_aligned,
                                ESP_CACHE_MSYNC_FLAG_DIR_M2C | ESP_CACHE_MSYNC_FLAG_INVALIDATE);
                FMRB_LOGI(TAG, "SRM (rgb_swap=true): %d, in=%04X -> out=%04X",
                          err, in16[0], out16[0]);

                lcd().pushImage(20, 360, SZ * 3, SZ * 3, (lgfx::rgb565_t *)out_buf);
                lcd().setCursor(20 + SZ * 3 + 10, 360);
                lcd().print("SRM rgb_swap=1");
                lcd().setCursor(20 + SZ * 3 + 10, 380);
                lcd().printf("in=%04X out=%04X", in16[0], out16[0]);
            }

            if (in_buf) heap_caps_free(in_buf);
            if (out_buf) heap_caps_free(out_buf);
            ppa_unregister_client(srm_client);
        }
    }
    FMRB_LOGI(TAG, "--- Test 2 complete, waiting 5s ---");
    vTaskDelay(pdMS_TO_TICKS(5000));

    // ========== Test 3: PPA Blend test ==========
    FMRB_LOGI(TAG, "--- Test 3: PPA Blend compositing test ---");
    {
        ppa_client_handle_t blend_client = NULL;
        ppa_client_config_t blend_cfg = {};
        blend_cfg.oper_type = PPA_OPERATION_BLEND;
        esp_err_t err = ppa_register_client(&blend_cfg, &blend_client);
        FMRB_LOGI(TAG, "PPA Blend register: %d", err);

        if (err == ESP_OK) {
            lcd().fillScreen(0);
            lcd().setTextSize(2);
            lcd().setTextColor(0xFFFF);

            size_t fg_aligned = 0, bg_aligned = 0;
            void *fg_buf = ppa_alloc_buffer(SZ * SZ * 2, &fg_aligned);
            void *bg_buf = ppa_alloc_buffer(SZ2 * SZ2 * 2, &bg_aligned);

            if (fg_buf && bg_buf) {
                uint16_t *fg16 = (uint16_t *)fg_buf;
                uint16_t *bg16 = (uint16_t *)bg_buf;

                // FG: red, BG: blue (nonswapped values)
                for (int i = 0; i < SZ * SZ; i++) fg16[i] = 0xF800;
                for (int i = 0; i < SZ2 * SZ2; i++) bg16[i] = 0x001F;

                hex_dump_16("Blend FG (red)", fg16, 2);
                hex_dump_16("Blend BG (blue)", bg16, 2);

                esp_cache_msync(fg_buf, fg_aligned, ESP_CACHE_MSYNC_FLAG_DIR_C2M);
                esp_cache_msync(bg_buf, bg_aligned, ESP_CACHE_MSYNC_FLAG_DIR_C2M);

                ppa_blend_oper_config_t blend = {};
                blend.in_bg.buffer = bg_buf;
                blend.in_bg.pic_w = SZ2; blend.in_bg.pic_h = SZ2;
                blend.in_bg.block_w = SZ; blend.in_bg.block_h = SZ;
                blend.in_bg.block_offset_x = 16; blend.in_bg.block_offset_y = 16;
                blend.in_bg.blend_cm = PPA_BLEND_COLOR_MODE_RGB565;

                blend.in_fg.buffer = fg_buf;
                blend.in_fg.pic_w = SZ; blend.in_fg.pic_h = SZ;
                blend.in_fg.block_w = SZ; blend.in_fg.block_h = SZ;
                blend.in_fg.block_offset_x = 0; blend.in_fg.block_offset_y = 0;
                blend.in_fg.blend_cm = PPA_BLEND_COLOR_MODE_RGB565;

                blend.out.buffer = bg_buf;
                blend.out.buffer_size = bg_aligned;
                blend.out.pic_w = SZ2; blend.out.pic_h = SZ2;
                blend.out.block_offset_x = 16; blend.out.block_offset_y = 16;
                blend.out.blend_cm = PPA_BLEND_COLOR_MODE_RGB565;

                blend.fg_alpha_update_mode = PPA_ALPHA_FIX_VALUE;
                blend.fg_alpha_fix_val = 255;
                blend.bg_alpha_update_mode = PPA_ALPHA_NO_CHANGE;

                // Test A: byte_swap=false
                blend.fg_byte_swap = false;
                blend.bg_byte_swap = false;
                blend.mode = PPA_TRANS_MODE_BLOCKING;

                err = ppa_do_blend(blend_client, &blend);
                FMRB_LOGI(TAG, "Blend (byte_swap=false): %d", err);

                esp_cache_msync(bg_buf, bg_aligned,
                                ESP_CACHE_MSYNC_FLAG_DIR_M2C | ESP_CACHE_MSYNC_FLAG_INVALIDATE);

                // Check: bg[0] should be blue (untouched), bg[16*64+16] should be red (blended)
                FMRB_LOGI(TAG, "Blend out: bg[0,0]=%04X (expect blue 001F), bg[16,16]=%04X (expect red F800)",
                          bg16[0], bg16[16 * SZ2 + 16]);
                hex_dump_16("Blend row0", bg16, 8);
                hex_dump_16("Blend row16", &bg16[16 * SZ2], 24);

                lcd().pushImage(20, 20, SZ2, SZ2, (lgfx::rgb565_t *)bg_buf);
                lcd().setCursor(20 + SZ2 + 10, 20);
                lcd().print("Blend bs=0");
                lcd().setCursor(20 + SZ2 + 10, 40);
                lcd().printf("[0,0]=%04X", bg16[0]);
                lcd().setCursor(20 + SZ2 + 10, 60);
                lcd().printf("[16,16]=%04X", bg16[16 * SZ2 + 16]);

                // Test B: reset BG, try byte_swap=true
                for (int i = 0; i < SZ2 * SZ2; i++) bg16[i] = 0x001F;
                esp_cache_msync(fg_buf, fg_aligned, ESP_CACHE_MSYNC_FLAG_DIR_C2M);
                esp_cache_msync(bg_buf, bg_aligned, ESP_CACHE_MSYNC_FLAG_DIR_C2M);

                blend.fg_byte_swap = true;
                blend.bg_byte_swap = true;

                err = ppa_do_blend(blend_client, &blend);
                FMRB_LOGI(TAG, "Blend (byte_swap=true): %d", err);

                esp_cache_msync(bg_buf, bg_aligned,
                                ESP_CACHE_MSYNC_FLAG_DIR_M2C | ESP_CACHE_MSYNC_FLAG_INVALIDATE);

                FMRB_LOGI(TAG, "Blend out bs=1: bg[0,0]=%04X, bg[16,16]=%04X",
                          bg16[0], bg16[16 * SZ2 + 16]);
                hex_dump_16("Blend bs=1 row16", &bg16[16 * SZ2], 24);

                lcd().pushImage(20, 120, SZ2, SZ2, (lgfx::rgb565_t *)bg_buf);
                lcd().setCursor(20 + SZ2 + 10, 120);
                lcd().print("Blend bs=1");
                lcd().setCursor(20 + SZ2 + 10, 140);
                lcd().printf("[0,0]=%04X", bg16[0]);
                lcd().setCursor(20 + SZ2 + 10, 160);
                lcd().printf("[16,16]=%04X", bg16[16 * SZ2 + 16]);

                // Test C: input as swap565 (byte_swap=true to unswap for PPA)
                // This simulates the original code path: sprites in swap565,
                // PPA byte_swap=true to read them correctly
                for (int i = 0; i < SZ * SZ; i++) fg16[i] = 0x00F8;  // red in swap565
                for (int i = 0; i < SZ2 * SZ2; i++) bg16[i] = 0x1F00; // blue in swap565
                esp_cache_msync(fg_buf, fg_aligned, ESP_CACHE_MSYNC_FLAG_DIR_C2M);
                esp_cache_msync(bg_buf, bg_aligned, ESP_CACHE_MSYNC_FLAG_DIR_C2M);

                blend.fg_byte_swap = true;
                blend.bg_byte_swap = true;

                err = ppa_do_blend(blend_client, &blend);
                FMRB_LOGI(TAG, "Blend (swap565 input, byte_swap=true): %d", err);

                esp_cache_msync(bg_buf, bg_aligned,
                                ESP_CACHE_MSYNC_FLAG_DIR_M2C | ESP_CACHE_MSYNC_FLAG_INVALIDATE);

                FMRB_LOGI(TAG, "Blend out swap: bg[0,0]=%04X, bg[16,16]=%04X",
                          bg16[0], bg16[16 * SZ2 + 16]);

                lcd().pushImage(20, 220, SZ2, SZ2, (lgfx::swap565_t *)bg_buf);
                lcd().setCursor(20 + SZ2 + 10, 220);
                lcd().print("swap565 in bs=1");
                lcd().setCursor(20 + SZ2 + 10, 240);
                lcd().printf("[0,0]=%04X", bg16[0]);
                lcd().setCursor(20 + SZ2 + 10, 260);
                lcd().printf("[16,16]=%04X", bg16[16 * SZ2 + 16]);

                // pushImage as swap565_t for this test
                lcd().pushImage(20, 320, SZ2, SZ2, (lgfx::rgb565_t *)bg_buf);
                lcd().setCursor(20 + SZ2 + 10, 320);
                lcd().print("same as rgb565_t");
            }

            if (fg_buf) heap_caps_free(fg_buf);
            if (bg_buf) heap_caps_free(bg_buf);
            ppa_unregister_client(blend_client);
        }
    }
    FMRB_LOGI(TAG, "--- Test 3 complete, waiting 5s ---");
    vTaskDelay(pdMS_TO_TICKS(5000));

    // ========== Test 4: Full pipeline Blend -> SRM -> pushImage ==========
    FMRB_LOGI(TAG, "--- Test 4: Full pipeline Blend -> SRM -> LCD ---");
    {
        ppa_client_handle_t blend_client = NULL, srm_client = NULL;
        ppa_client_config_t bcfg = {}, scfg = {};
        bcfg.oper_type = PPA_OPERATION_BLEND;
        scfg.oper_type = PPA_OPERATION_SRM;
        esp_err_t e1 = ppa_register_client(&bcfg, &blend_client);
        esp_err_t e2 = ppa_register_client(&scfg, &srm_client);

        if (e1 == ESP_OK && e2 == ESP_OK) {
            lcd().fillScreen(0);
            lcd().setTextSize(2);
            lcd().setTextColor(0xFFFF);

            size_t fg_al = 0, fb_al = 0, out_al = 0;
            void *fg_buf = ppa_alloc_buffer(SZ * SZ * 2, &fg_al);
            void *fb_buf = ppa_alloc_buffer(SZ2 * SZ2 * 2, &fb_al);
            void *out_buf = ppa_alloc_buffer(SZ2 * 3 * SZ2 * 3 * 2, &out_al);

            if (fg_buf && fb_buf && out_buf) {
                uint16_t *fg16 = (uint16_t *)fg_buf;
                uint16_t *fb16 = (uint16_t *)fb_buf;

                // Pattern A: nonswapped, byte_swap=false
                for (int i = 0; i < SZ * SZ; i++) fg16[i] = 0xF800; // red
                for (int i = 0; i < SZ2 * SZ2; i++) fb16[i] = 0x001F; // blue

                esp_cache_msync(fg_buf, fg_al, ESP_CACHE_MSYNC_FLAG_DIR_C2M);
                esp_cache_msync(fb_buf, fb_al, ESP_CACHE_MSYNC_FLAG_DIR_C2M);

                // Blend
                ppa_blend_oper_config_t blend = {};
                blend.in_bg.buffer = fb_buf;
                blend.in_bg.pic_w = SZ2; blend.in_bg.pic_h = SZ2;
                blend.in_bg.block_w = SZ; blend.in_bg.block_h = SZ;
                blend.in_bg.block_offset_x = 16; blend.in_bg.block_offset_y = 16;
                blend.in_bg.blend_cm = PPA_BLEND_COLOR_MODE_RGB565;
                blend.in_fg.buffer = fg_buf;
                blend.in_fg.pic_w = SZ; blend.in_fg.pic_h = SZ;
                blend.in_fg.block_w = SZ; blend.in_fg.block_h = SZ;
                blend.in_fg.block_offset_x = 0; blend.in_fg.block_offset_y = 0;
                blend.in_fg.blend_cm = PPA_BLEND_COLOR_MODE_RGB565;
                blend.out.buffer = fb_buf;
                blend.out.buffer_size = fb_al;
                blend.out.pic_w = SZ2; blend.out.pic_h = SZ2;
                blend.out.block_offset_x = 16; blend.out.block_offset_y = 16;
                blend.out.blend_cm = PPA_BLEND_COLOR_MODE_RGB565;
                blend.fg_alpha_update_mode = PPA_ALPHA_FIX_VALUE;
                blend.fg_alpha_fix_val = 255;
                blend.bg_alpha_update_mode = PPA_ALPHA_NO_CHANGE;
                blend.fg_byte_swap = false;
                blend.bg_byte_swap = false;
                blend.mode = PPA_TRANS_MODE_BLOCKING;

                esp_err_t err = ppa_do_blend(blend_client, &blend);
                esp_cache_msync(fb_buf, fb_al,
                                ESP_CACHE_MSYNC_FLAG_DIR_M2C | ESP_CACHE_MSYNC_FLAG_INVALIDATE);

                FMRB_LOGI(TAG, "Pipeline A (nonswap,bs=0): blend=%d fb[0]=%04X fb[16,16]=%04X",
                          err, fb16[0], fb16[16 * SZ2 + 16]);

                // SRM 3x
                esp_cache_msync(fb_buf, fb_al, ESP_CACHE_MSYNC_FLAG_DIR_C2M);
                ppa_srm_oper_config_t srm = {};
                srm.in.buffer = fb_buf;
                srm.in.pic_w = SZ2; srm.in.pic_h = SZ2;
                srm.in.block_w = SZ2; srm.in.block_h = SZ2;
                srm.in.srm_cm = PPA_SRM_COLOR_MODE_RGB565;
                srm.out.buffer = out_buf;
                srm.out.buffer_size = out_al;
                srm.out.pic_w = SZ2 * 3; srm.out.pic_h = SZ2 * 3;
                srm.out.srm_cm = PPA_SRM_COLOR_MODE_RGB565;
                srm.rotation_angle = PPA_SRM_ROTATION_ANGLE_0;
                srm.scale_x = 3.0f; srm.scale_y = 3.0f;
                srm.byte_swap = false;
                srm.mode = PPA_TRANS_MODE_BLOCKING;

                err = ppa_do_scale_rotate_mirror(srm_client, &srm);
                esp_cache_msync(out_buf, out_al,
                                ESP_CACHE_MSYNC_FLAG_DIR_M2C | ESP_CACHE_MSYNC_FLAG_INVALIDATE);

                uint16_t *out16 = (uint16_t *)out_buf;
                FMRB_LOGI(TAG, "Pipeline A SRM: %d, out[0]=%04X", err, out16[0]);

                lcd().pushImage(20, 20, SZ2 * 3, SZ2 * 3, (lgfx::rgb565_t *)out_buf);
                lcd().setCursor(20 + SZ2 * 3 + 10, 20);
                lcd().print("A: nonswap bs=0");

                // Pattern B: swap565, byte_swap=true (original approach)
                for (int i = 0; i < SZ * SZ; i++) fg16[i] = 0x00F8; // red swap565
                for (int i = 0; i < SZ2 * SZ2; i++) fb16[i] = 0x1F00; // blue swap565

                esp_cache_msync(fg_buf, fg_al, ESP_CACHE_MSYNC_FLAG_DIR_C2M);
                esp_cache_msync(fb_buf, fb_al, ESP_CACHE_MSYNC_FLAG_DIR_C2M);

                blend.fg_byte_swap = true;
                blend.bg_byte_swap = true;
                err = ppa_do_blend(blend_client, &blend);
                esp_cache_msync(fb_buf, fb_al,
                                ESP_CACHE_MSYNC_FLAG_DIR_M2C | ESP_CACHE_MSYNC_FLAG_INVALIDATE);

                FMRB_LOGI(TAG, "Pipeline B (swap565,bs=1): blend=%d fb[0]=%04X fb[16,16]=%04X",
                          err, fb16[0], fb16[16 * SZ2 + 16]);

                esp_cache_msync(fb_buf, fb_al, ESP_CACHE_MSYNC_FLAG_DIR_C2M);
                srm.byte_swap = true;
                err = ppa_do_scale_rotate_mirror(srm_client, &srm);
                esp_cache_msync(out_buf, out_al,
                                ESP_CACHE_MSYNC_FLAG_DIR_M2C | ESP_CACHE_MSYNC_FLAG_INVALIDATE);

                FMRB_LOGI(TAG, "Pipeline B SRM: %d, out[0]=%04X", err, out16[0]);

                lcd().pushImage(20, 240, SZ2 * 3, SZ2 * 3, (lgfx::swap565_t *)out_buf);
                lcd().setCursor(20 + SZ2 * 3 + 10, 240);
                lcd().print("B: swap bs=1");
            }

            if (fg_buf) heap_caps_free(fg_buf);
            if (fb_buf) heap_caps_free(fb_buf);
            if (out_buf) heap_caps_free(out_buf);
            if (blend_client) ppa_unregister_client(blend_client);
            if (srm_client) ppa_unregister_client(srm_client);
        }
    }
    FMRB_LOGI(TAG, "--- Test 4 complete, waiting 10s ---");
    vTaskDelay(pdMS_TO_TICKS(10000));

    FMRB_LOGI(TAG, "======== PPA VERIFICATION TEST END ========");
}

#endif // PPA_VERIFICATION_TEST

// ============================================================
// Shared I2C service (mutex-serialized).
//
// On a board where the display side owns an I2C bus (BOARD_DISPLAY_OWNS_I2C),
// the board's own code reaches it in a way other drivers must not mix with:
// LovyanGFX drives the controller at register level on the Tab5 (touch) and
// the AtomS3R (backlight), so a raw i2c_master transaction would corrupt it.
// These wrappers are the only sanctioned entry points for other modules
// (audio volume, hw_proxy mediation for mruby apps): they check the
// arguments, take g_i2c_mutex and call the board's primitive
// (board_display_i2c_*).
// ============================================================

static bool i2c_service_lock(void) {
    if (!g_lcd_ready || !g_i2c_mutex) return false;
    return xSemaphoreTake(g_i2c_mutex, pdMS_TO_TICKS(500)) == pdTRUE;
}

static void i2c_service_unlock(void) {
    xSemaphoreGive(g_i2c_mutex);
}

bool display_local_i2c_lock(void) { return i2c_service_lock(); }
void display_local_i2c_unlock(void) { i2c_service_unlock(); }

#if !BOARD_DISPLAY_OWNS_I2C
// No I2C bus is held here; the exported service answers "not supported" so
// any caller (audio volume, hw_proxy mediation) fails cleanly instead of
// linking against nothing.
extern "C" fmrb_err_t display_local_i2c_write(uint8_t addr, const uint8_t *data,
                                           size_t len, uint32_t freq) {
    (void)addr; (void)data; (void)len; (void)freq;
    return FMRB_ERR_NOT_SUPPORTED;
}
extern "C" fmrb_err_t display_local_i2c_read(uint8_t addr, uint8_t *data,
                                          size_t len, uint32_t freq) {
    (void)addr; (void)data; (void)len; (void)freq;
    return FMRB_ERR_NOT_SUPPORTED;
}
extern "C" fmrb_err_t display_local_i2c_write_reg8(uint8_t addr, uint8_t reg,
                                                uint8_t value, uint32_t freq) {
    (void)addr; (void)reg; (void)value; (void)freq;
    return FMRB_ERR_NOT_SUPPORTED;
}
#else
extern "C" fmrb_err_t display_local_i2c_write(uint8_t addr, const uint8_t *data,
                                           size_t len, uint32_t freq) {
    if (!data || len == 0 || len > 255) return FMRB_ERR_INVALID_PARAM;
    if (!i2c_service_lock()) return FMRB_ERR_INVALID_STATE;
    fmrb_err_t res = board_display_i2c_write(addr, data, len, freq);
    i2c_service_unlock();
    return res;
}

extern "C" fmrb_err_t display_local_i2c_read(uint8_t addr, uint8_t *data,
                                          size_t len, uint32_t freq) {
    if (!data || len == 0 || len > 255) return FMRB_ERR_INVALID_PARAM;
    if (!i2c_service_lock()) return FMRB_ERR_INVALID_STATE;
    fmrb_err_t res = board_display_i2c_read(addr, data, len, freq);
    i2c_service_unlock();
    return res;
}

extern "C" fmrb_err_t display_local_i2c_write_reg8(uint8_t addr, uint8_t reg,
                                                uint8_t value, uint32_t freq) {
    if (!i2c_service_lock()) return FMRB_ERR_INVALID_STATE;
    fmrb_err_t res = board_display_i2c_write_reg8(addr, reg, value, freq);
    i2c_service_unlock();
    return res;
}
#endif /* BOARD_DISPLAY_OWNS_I2C */

// The Tab5's headphone jack (the only board with one) shares the bus; the
// board code takes the lock itself.
extern "C" void display_local_poll_headphone(void) {
    board_display_poll_headphone();
}

// ============================================================
// Main task
// ============================================================

// ---- Boot screen (PC-98/DOS style, mirroring the WROVER GA boot screen) ----
// Plain white-on-black text drawn straight to the panel while the kernel is
// still booting. Cleared by the first render_frame (which also flushes the
// cached CPU writes, see g_first_render).

// A panel narrower than this gets the compact boot screen: the plain 6x8
// font, a few short lines. Decided by the panel's size, not by the board: the
// full screen's 18x24 text needs a Modern panel (480 and up).
#define BOOT_COMPACT_BELOW_W 400

// External RAM: read only by the display task.
[[maybe_unused]] FMRB_EXT_RAM_BSS_ATTR static bool g_boot_compact;

#if BOARD_DISPLAY_ROUND
// A round panel: the compact lines (21 columns at most) in 2x text, as a
// block around the centre, which keeps them inside the circle.
#define BOOT_TEXT_SIZE 2
#define BOOT_CHAR_W    (6 * BOOT_TEXT_SIZE)
#define BOOT_CHAR_H    (8 * BOOT_TEXT_SIZE)
#define BOOT_LINE_H    (BOOT_CHAR_H + 2)
#define BOOT_MARGIN_X  ((int)lcd().width() / 2 - 21 * BOOT_CHAR_W / 2)
#define BOOT_MARGIN_Y  ((int)lcd().height() / 2 - 4 * BOOT_LINE_H)
#else
#define BOOT_TEXT_SIZE (g_boot_compact ? 1 : 3)   // 6x8 base font -> 18x24 on 720p
#define BOOT_CHAR_W    (6 * BOOT_TEXT_SIZE)
#define BOOT_CHAR_H    (8 * BOOT_TEXT_SIZE)
#define BOOT_LINE_H    (BOOT_CHAR_H + (g_boot_compact ? 2 : 4))
#define BOOT_MARGIN_X  (g_boot_compact ? 2 : 8)
#define BOOT_MARGIN_Y  (g_boot_compact ? 2 : 8)
#endif

static int s_boot_line_y = 0;
static int s_boot_cursor_x = 0;   // blinking block after the last status line
static int s_boot_cursor_y = 0;

#if BOARD_DISPLAY_NO_PANEL
// No panel: the boot screen has nowhere to go (in the browser, the loading
// page is the page's job anyway).
static void boot_print_line(const char *text) { (void)text; }
static void boot_print_blank(void) {}
static void draw_boot_cursor(bool visible) { (void)visible; }
static void draw_boot_screen(void) {}
#else
static void boot_print_line(const char *text) {
    lcd().setCursor(BOOT_MARGIN_X, s_boot_line_y);
    lcd().print(text);
    s_boot_cursor_x = BOOT_MARGIN_X + (int)strlen(text) * BOOT_CHAR_W + BOOT_CHAR_W / 2;
    s_boot_cursor_y = s_boot_line_y;
    s_boot_line_y += BOOT_LINE_H;
}

static void boot_print_blank(void) {
    s_boot_line_y += BOOT_LINE_H;
}

static void draw_boot_cursor(bool visible) {
    lcd().fillRect(s_boot_cursor_x, s_boot_cursor_y, BOOT_CHAR_W, BOOT_CHAR_H,
                   visible ? 0xFFFFFFu : 0x000000u);
}

// The compact boot screen: what is starting and which build, in the 21
// columns a 128-pixel panel has.
static void draw_boot_screen_compact(void) {
    char buf[40];
    const esp_app_desc_t *app = esp_app_get_description();
    boot_print_line("Family mruby");
    snprintf(buf, sizeof(buf), "%.20s", app->version);
    boot_print_line(buf);
    snprintf(buf, sizeof(buf), "%.6s %.6s", app->date, app->time);
    boot_print_line(buf);
    boot_print_blank();
    snprintf(buf, sizeof(buf), "%s %dx%d", CONFIG_IDF_TARGET,
             (int)lcd().width(), (int)lcd().height());
    boot_print_line(buf);
    snprintf(buf, sizeof(buf), "PSRAM %uK free",
             (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
    boot_print_line(buf);
}

static void draw_boot_screen(void) {
    char buf[80];

    g_boot_compact = BOARD_DISPLAY_ROUND || lcd().width() < BOOT_COMPACT_BELOW_W;
    lcd().fillScreen(0x000000u);
    lcd().setTextSize(BOOT_TEXT_SIZE);
    lcd().setTextColor(0xFFFFFFu, 0x000000u);
    s_boot_line_y = BOOT_MARGIN_Y;

    if (g_boot_compact) {
        draw_boot_screen_compact();
        return;
    }

    boot_print_line("Family mruby Modern System");
    boot_print_line("==========================");
    boot_print_blank();

    // Which build is on screen. The app description is written at link time,
    // so unlike __DATE__ / __TIME__ it cannot linger as a stale value through
    // an incremental build. Its version is git describe, so it carries the
    // commit and whether the tree was dirty.
    const esp_app_desc_t *app = esp_app_get_description();
    snprintf(buf, sizeof(buf), "Core: %.28s  link v%d", app->version, FMRB_LINK_VERSION);
    boot_print_line(buf);
    snprintf(buf, sizeof(buf), "Built: %s %s", app->date, app->time);
    boot_print_line(buf);
    // Whole idf_ver on a line of its own: cutting it at the first dash would
    // make a master build read as the release tag.
    snprintf(buf, sizeof(buf), "IDF: %.40s", app->idf_ver);
    boot_print_line(buf);
    boot_print_blank();

    esp_chip_info_t chip;
    esp_chip_info(&chip);
    // chip.revision is encoded as major*100 + minor (IDF v5.x)
    snprintf(buf, sizeof(buf), "CPU: ESP32-P4 rev v%d.%d %d cores",
             chip.revision / 100, chip.revision % 100, chip.cores);
    boot_print_line(buf);

    uint32_t flash_size = 0;
    esp_flash_get_size(NULL, &flash_size);
    snprintf(buf, sizeof(buf), "Flash: %lu MB",
             (unsigned long)(flash_size / (1024 * 1024)));
    boot_print_line(buf);

    snprintf(buf, sizeof(buf), "Free heap:  %lu bytes",
             (unsigned long)esp_get_free_heap_size());
    boot_print_line(buf);
    snprintf(buf, sizeof(buf), "Free PSRAM: %zu bytes",
             heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    boot_print_line(buf);
    boot_print_blank();

    snprintf(buf, sizeof(buf), "Display: %dx%d MIPI-DSI",
             (int)lcd().width(), (int)lcd().height());
    boot_print_line(buf);
}
#endif /* BOARD_DISPLAY_NO_PANEL */

// Copy a frame the player finished into the canvas it owns, then commit it
// the same way a present would. Runs on the display task: the player never
// writes canvas memory itself, so the compositor's single-writer assumption
// holds. Returns true when a frame was taken.
static bool video_service(void) {
    const uint8_t *pixels = nullptr;
    uint16_t vw = 0, vh = 0, stride_px = 0, canvas_id = 0;
    int16_t dx = 0, dy = 0;
    if (!display_local_video_take_frame(&pixels, &vw, &vh, &stride_px,
                                     &canvas_id, &dx, &dy)) {
        return false;
    }

    int64_t copy_t0 = (int64_t)fmrb_hal_time_get_us();
    p4_canvas_t *c = canvas_find(canvas_id);
    if (c && c->sprite && pixels) {
        uint16_t *dst = (uint16_t *)c->sprite->getBuffer();
        const uint16_t *src = (const uint16_t *)pixels;
        if (dst) {
            // Clip the picture to the canvas, top-left first so a negative
            // origin skips source rows/columns instead of writing behind the
            // buffer.
            int sx = 0, sy = 0;
            int px = dx, py = dy;
            if (px < 0) { sx = -px; px = 0; }
            if (py < 0) { sy = -py; py = 0; }
            int cols = (int)vw - sx;
            int rows = (int)vh - sy;
            if (cols > (int)c->width  - px) cols = (int)c->width  - px;
            if (rows > (int)c->height - py) rows = (int)c->height - py;
            if (cols > 0 && rows > 0) {
                for (int y = 0; y < rows; y++) {
                    memcpy(dst + (size_t)(py + y) * c->width + px,
                           src + (size_t)(sy + y) * stride_px + sx,
                           (size_t)cols * 2);
                }
                // Commit: the compositor only ever reads the committed buffer.
                // Visibility is left alone on purpose -- a parked window must
                // stay parked even while its player keeps running.
                if (c->render_sprite) {
                    void *rb = c->render_sprite->getBuffer();
                    if (rb) memcpy(rb, dst, (size_t)c->width * c->height * 2);
                }
                // Written without the ink scan: blend it whole until the next
                // present works the ink out again. The whole working buffer
                // went over, so nothing is left to copy.
                c->ink_valid = false;
                c->ndirty = 0;
                canvas_damage_all(c);
                g_needs_render = true;
                display_local_video_note_copy_us(
                    (uint32_t)((int64_t)fmrb_hal_time_get_us() - copy_t0));
            }
        }
    }

    display_local_video_release_frame();
    return true;
}

static void display_local_task(void *arg) {
    (void)arg;
#if BOARD_DISPLAY_NO_PANEL
    // Sprite-only bring-up: no panel, no codec, no headphone jack. The
    // interpreter and compositor below run unchanged; in the browser,
    // presenting is the wasm backend's RGBA conversion
    // (wasm/backend/display_backend_wasm.cpp).
    FMRB_LOGI(TAG, "display: VM + cursor init (sprite-only, no panel)");
    display_local_vm_init();
    cursor_init();
    g_lcd_ready = true;
#else
    bool configured = board_display_configure();

    FMRB_LOGI(TAG, "Modern display: VM + cursor init");
    display_local_vm_init();
    cursor_init();

    FMRB_LOGI(TAG, "Modern display: LGFX init");
    if (!configured || !lcd().init()) {
        FMRB_LOGE(TAG, "LGFX init failed");
    } else {
        board_display_after_init();
        FMRB_LOGI(TAG, "LGFX init OK (%dx%d)", lcd().width(), lcd().height());
        draw_boot_screen();

        // Bring up the audio codec now: on Tab5 the ES8388 shares the I2C
        // bus with GT911, and the touch task only starts polling after
        // g_lcd_ready below, so this is the race-free window.
        if (audio_backend()->init() != FMRB_OK) {
            FMRB_LOGW(TAG, "audio init failed (no sound)");
            if (!g_boot_compact) boot_print_line("Audio: codec init FAILED (no sound)");
        } else if (!g_boot_compact) {
            boot_print_line("Audio: codec ready");
        }
        if (!g_boot_compact) boot_print_blank();
        boot_print_line(g_boot_compact ? "Starting..." : "Waiting for kernel...");

        board_display_after_audio();

        // Framebuffer is allocated later in INIT_DISPLAY when the kernel
        // reports the actual display_width x display_height.
        g_lcd_ready = true;

#ifdef PPA_VERIFICATION_TEST
        ppa_verification_test();
#endif
    }
#endif /* BOARD_DISPLAY_NO_PANEL */

    FMRB_LOGI(TAG, "Modern display: entering command receive loop");

    // Render throughput stats live at file scope (g_stat_*); seed the window.
    g_stat_last_ms = (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);

    // Boot-screen cursor blink state
    uint32_t boot_cursor_ms = 0;
    bool boot_cursor_on = false;

    while (1) {
        // Blink the boot-screen cursor until the first real frame replaces
        // the boot screen. Same task as render_frame, so no draw race.
#if !BOARD_DISPLAY_NO_PANEL
        if (g_first_render && g_lcd_ready) {
            uint32_t now = (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
            if ((uint32_t)(now - boot_cursor_ms) >= 500) {
                boot_cursor_ms = now;
                boot_cursor_on = !boot_cursor_on;
                draw_boot_cursor(boot_cursor_on);
            }
        }
#endif

        // Hand any finished video frame to its canvas before deciding whether
        // to render, so a new frame joins this render instead of the next one.
        video_service();
#if FMRB_PARTIAL_PRESENT == 2
        if (g_framebuffer && !g_first_render) pp_poll();
#endif

        // Render when a present (or composition change) requested it, paced by
        // render_wait_us() so the presents of one frame go out together.
        // Safe to run here regardless of what any app is doing: render_frame
        // reads only committed buffers, so it never composites a canvas mid-draw.
        // A screen-mode switch that waited too long for its owner goes ahead.
        screen_mode_poll();
        uint32_t render_wait = 0;
        if (g_needs_render) {
            uint32_t now = pace_now_us();
            render_wait = render_wait_us(now);
            if (render_wait == 0) {
                g_needs_render = false;
                // Held while a screen-mode switch is pending (the previous
                // picture stays); whatever ends the wait asks for a render.
                if (screen_mode_can_render()) {
                    uint32_t start_ms = now_ms();
                    render_frame();
                    pace_rendered(now);
                    note_render(start_ms);
                } else {
                    s_pace.by_present = false;
                }
            }
        }

        fmrb_link_message_t msg = {
            .data = g_recv_buf,
            .size = sizeof(g_recv_buf),
        };
        // While a render is pending, wait for commands only until it is due
        // (rounded up to the ms), so the pacing deadline is honored even if
        // no further commands arrive. Video playback and a pending screen
        // switch need a short loop too: they move without command traffic.
        uint32_t timeout_ms = (g_smode.pending || display_local_video_is_active()) ? 5 : 100;
        if (g_needs_render) {
            uint32_t due_ms = (render_wait + 999u) / 1000u;
            if (due_ms == 0) due_ms = 1;
            if (due_ms < timeout_ms) timeout_ms = due_ms;
        }
        fmrb_err_t err = fmrb_hal_link_local_receive_cmd(
            FMRB_LINK_CHANNEL_DEFAULT, &msg, timeout_ms);
        // Then everything else already queued, within the budget: a present
        // only marks the frame for the next render, so the commands behind
        // it (a cursor move among them) are read now instead of one per
        // render. The budget keeps a flood from holding the picture still.
        uint32_t drain_start = now_ms();
        while (err == FMRB_OK && msg.size > 0) {
            uint32_t q = (uint32_t)fmrb_hal_link_local_cmd_pending(FMRB_LINK_CHANNEL_DEFAULT);
            if (q > s_cst.qmax) s_cst.qmax = q;
            int64_t t0 = (int64_t)fmrb_hal_time_get_us();
            process_message(g_recv_buf, msg.size);
            s_cst.msg_us += (uint64_t)((int64_t)fmrb_hal_time_get_us() - t0);
            s_cst.msgs++;
            s_cst.msgs_since_render++;
            if ((uint32_t)(now_ms() - drain_start) >= CMD_DRAIN_BUDGET_MS) break;
            msg.data = g_recv_buf;
            msg.size = sizeof(g_recv_buf);
            err = fmrb_hal_link_local_receive_cmd(FMRB_LINK_CHANNEL_DEFAULT, &msg, 0);
        }
        if (err != FMRB_OK && err != FMRB_ERR_TIMEOUT) {
            // Before the kernel brings the link up, receive fails without
            // blocking; yield instead of spinning. Harmless on the device,
            // load-bearing on the cooperative wasm port, where this spin
            // would starve the boot task that is about to create the link.
            fmrb_task_delay_ms(10);
        }
    }
}

extern "C" fmrb_err_t display_local_task_init(void) {
    // The Japanese fonts first: on the P4 they are mapped from their own
    // partition, and the first SET_FONT may come as soon as the task runs.
    // A board without them logs why and draws Japanese in misaki 8.
    font_ja_init();
    if (!g_i2c_mutex) {
        g_i2c_mutex = xSemaphoreCreateMutex();
        if (!g_i2c_mutex) {
            FMRB_LOGE(TAG, "Failed to create I2C mutex");
            return FMRB_ERR_FAILED;
        }
    }
    BaseType_t ok = xTaskCreatePinnedToCore(display_local_task, "display_local",
                                            FMRB_DISPLAY_LOCAL_TASK_STACK_SIZE,
                                            NULL, FMRB_DISPLAY_LOCAL_TASK_PRIORITY,
                                            NULL, FMRB_DISPLAY_LOCAL_TASK_CORE);
    if (ok != pdPASS) {
        FMRB_LOGE(TAG, "Failed to create display_local task");
        return FMRB_ERR_FAILED;
    }
    return FMRB_OK;
}

extern "C" fmrb_err_t display_local_task_deinit(void) {
    return FMRB_OK;
}

extern "C" bool display_local_is_ready(void) {
    return g_lcd_ready;
}

extern "C" int display_local_get_touch(int16_t *out_x, int16_t *out_y) {
#if BOARD_DISPLAY_NO_PANEL
    (void)out_x; (void)out_y;
    return 0;
#else
    if (!i2c_service_lock()) return 0;
    // Ask for two points so the return value distinguishes one finger from
    // two (the touch task maps a two-finger tap to a right click). Only the
    // primary point's coordinates are reported.
    lgfx::touch_point_t tp[2];
    int count = lcd().getTouch(tp, 2);
    i2c_service_unlock();
    if (count > 0) {
        *out_x = tp[0].x;
        *out_y = tp[0].y;
    }
    return count;
#endif
}


// ============================================================
// Remote-desktop capture API (see the capture state block above).
// Enable/disable from any task; acquire/release from ONE reader task.
// ============================================================

// Reference-counted: the MJPEG and H.264 streamers enable independently
// and capture stays on until the last consumer disables it.
static int g_cap_refcount = 0;

extern "C" fmrb_err_t display_local_capture_enable(bool enable) {
    if (enable) {
        if (g_cap_buf[0]) {
            if (g_cap_refcount == 0) {
                // First consumer again. Forget the frame left in the slots:
                // a render that was already copying when the last consumer
                // disabled can publish it after the disable cleared
                // g_cap_front, and a new client would then be handed that
                // stale picture as its first frame (seen as a screenshot of
                // the previous screen mode).
                portENTER_CRITICAL(&g_cap_lock);
                g_cap_front = -1;
                portEXIT_CRITICAL(&g_cap_lock);
            }
            g_cap_refcount++;
            g_cap_enabled = true;
            return FMRB_OK;
        }
        if (!g_framebuffer) return FMRB_ERR_INVALID_STATE;
        // Sized for the largest frame the display can switch to (the
        // fullscreen high-resolution one), not the current one: the capture
        // may already be running when the mode changes. Each slot records the
        // size of the frame in it.
        size_t need = (size_t)g_display_width * g_display_height * 2;
#if defined(FMRB_HAS_PPA)
        const size_t hires_need = (size_t)DISPLAY_LOCAL_HIRES_W * DISPLAY_LOCAL_HIRES_H * 2;
        if (g_display_width < DISPLAY_LOCAL_HIRES_W && need < hires_need) need = hires_need;
#endif
        // Without the PPA (the AtomS3R's 128x128) the only reader is the
        // one-shot /fb of the development server: slots of the base screen's
        // size, 32KB each there instead of 450KB. A high-resolution frame
        // does not fit and is not captured (render_frame).
        size_t aligned = 0;
        g_cap_buf[0] = (uint8_t *)ppa_alloc_buffer(need, &aligned);
        g_cap_buf[1] = (uint8_t *)ppa_alloc_buffer(need, &aligned);
        if (!g_cap_buf[0] || !g_cap_buf[1]) {
            if (g_cap_buf[0]) { heap_caps_free(g_cap_buf[0]); g_cap_buf[0] = NULL; }
            if (g_cap_buf[1]) { heap_caps_free(g_cap_buf[1]); g_cap_buf[1] = NULL; }
            return FMRB_ERR_NO_MEMORY;
        }
        g_cap_buf_size = need;
        if (!g_cap_sem) g_cap_sem = xSemaphoreCreateBinary();
        if (!g_cap_sem) return FMRB_ERR_NO_MEMORY;
        portENTER_CRITICAL(&g_cap_lock);
        g_cap_front = -1;
        g_cap_locked_idx = -1;
        g_cap_seq = 0;
        portEXIT_CRITICAL(&g_cap_lock);
        g_cap_refcount = 1;
        g_cap_enabled = true;
        FMRB_LOGI(TAG, "Capture enabled (up to %u bytes a frame, 2 slots)",
                  (unsigned)need);
    } else {
        if (g_cap_refcount > 0) g_cap_refcount--;
        if (g_cap_refcount > 0) return FMRB_OK;  // another consumer active
        g_cap_enabled = false;
        // Do not free while a reader may hold a buffer; the reader must
        // release before disabling. Buffers are small enough to keep.
        portENTER_CRITICAL(&g_cap_lock);
        g_cap_front = -1;
        portEXIT_CRITICAL(&g_cap_lock);
        FMRB_LOGI(TAG, "Capture disabled");
    }
    return FMRB_OK;
}

extern "C" fmrb_err_t display_local_capture_acquire(uint32_t min_seq,
                                                 uint32_t timeout_ms,
                                                 display_local_capture_frame_t *out) {
    if (!out || !g_cap_enabled || !g_cap_sem) return FMRB_ERR_INVALID_STATE;

    TickType_t deadline = xTaskGetTickCount() + pdMS_TO_TICKS(timeout_ms);
    for (;;) {
        portENTER_CRITICAL(&g_cap_lock);
        bool ready = (g_cap_front >= 0 && g_cap_seq >= min_seq &&
                      g_cap_locked_idx < 0);
        int idx = -1;
        if (ready) {
            g_cap_locked_idx = g_cap_front;
            idx = g_cap_locked_idx;
            out->pixels = (const uint16_t *)g_cap_buf[g_cap_locked_idx];
            out->seq = g_cap_seq;
        }
        portEXIT_CRITICAL(&g_cap_lock);
        if (ready) {
            // The size of THIS frame (the writer never touches a locked slot),
            // not the current framebuffer's, which a mode switch may have
            // changed since.
            out->width  = g_smode.cap_w[idx];
            out->height = g_smode.cap_h[idx];
            return FMRB_OK;
        }
        TickType_t now = xTaskGetTickCount();
        if (now >= deadline) return FMRB_ERR_TIMEOUT;
        xSemaphoreTake(g_cap_sem, deadline - now);
    }
}

extern "C" void display_local_capture_release(void) {
    portENTER_CRITICAL(&g_cap_lock);
    g_cap_locked_idx = -1;
    portEXIT_CRITICAL(&g_cap_lock);
}

extern "C" void display_local_capture_kick(void) {
    g_needs_render = true;
}

extern "C" void display_local_get_cursor(int *x, int *y, bool *visible) {
    if (x) *x = g_cursor_x;
    if (y) *y = g_cursor_y;
    if (visible) *visible = g_cursor_visible;
}
