#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "fmrb_msg.h"
#include "fmrb_gfx.h"
#include "fmrb_reply.h"
#include "fmrb_link_protocol.h"  // FMRB_SPRITE_MAX_FRAMES

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Graphics message definitions for FMRB_MSG_TYPE_APP_GFX
 *
 * This header defines the message payload structure for graphics commands
 * sent via the fmrb_msg system to the Host Task.
 */

// The longest answer a gfx command has (an id, a pixel and its status).
#define GFX_SYNC_RESPONSE_MAX 4

// The most pixels one SPRITE_IMAGE_DATA command carries through the host
// queue (fmrb_bnd_gfx_write_sprite_image splits a larger rect).
#define FMRB_GFX_SPRITE_DATA_CHUNK 128

// The most lines one LINES command carries: of one color, and with a color
// per line. Sized so the command is no bigger than the text command (the
// union, and so gfx_cmd_t, does not grow); fmrb_bnd_gfx_draw_lines_raw
// splits a longer list into several commands, each standing on its own.
#define FMRB_GFX_LINES_MAX      17
#define FMRB_GFX_LINES_EACH_MAX 15
// The same for the triangles of a TRIANGLES command (fill_triangles_raw).
#define FMRB_GFX_TRIANGLES_MAX      11
#define FMRB_GFX_TRIANGLES_EACH_MAX 10

// Graphics command types
typedef enum {
    GFX_CMD_CLEAR = 0,
    GFX_CMD_PIXEL,
    GFX_CMD_LINE,
    GFX_CMD_RECT,
    GFX_CMD_CIRCLE,
    GFX_CMD_TEXT,
    GFX_CMD_PRESENT,
    GFX_CMD_CREATE_IMAGE_FROM_FILE,
    GFX_CMD_DRAW_IMAGE,
    GFX_CMD_DELETE_IMAGE,
    GFX_CMD_ROUND_RECT,
    GFX_CMD_ELLIPSE,
    GFX_CMD_TRIANGLE,
    GFX_CMD_ARC,
    GFX_CMD_TEXT_SIZE,
    GFX_CMD_SET_FONT,
    GFX_CMD_BLEND_RECT,
    GFX_CMD_SET_OUTPUT_LEVEL,
    GFX_CMD_SET_CHROMA_LEVEL,
    // Sprite image target switch. Must travel the same queue as the pixel
    // commands it brackets, otherwise the trailing draws can be processed on
    // WROVER after target=0 already arrived through a faster path, causing
    // tail-of-icon clipping in launcher sprites.
    GFX_CMD_SET_SPRITE_IMAGE_TARGET,
    // Sprite lifecycle / instance state. All routed through host_task queue so
    // they stay in order with surrounding draw commands.
    GFX_CMD_DELETE_SPRITE_IMAGE,
    GFX_CMD_DELETE_SPRITE_INSTANCE,
    GFX_CMD_SPRITE_INSTANCE_MOVE,
    GFX_CMD_SPRITE_INSTANCE_SET_VISIBLE,
    GFX_CMD_SPRITE_INSTANCE_SET_FRAME,
    GFX_CMD_DELETE_ALL_SPRITES,
    GFX_CMD_DELETE_CANVAS,
    GFX_CMD_SET_COMPOSITE_REGIONS,  // Async; updates per-canvas sub-rect compositing list
    GFX_CMD_SET_CANVAS_VIEWPORT,    // Async; source-rect scroll register (P4 backend only)
    GFX_CMD_SET_SPRITE_CLIP,        // Async; confines sprite compositing to a canvas sub-rect
    // Sync commands (require response from WROVER)
    GFX_CMD_CREATE_CANVAS,
    GFX_CMD_CREATE_SPRITE_IMAGE,
    GFX_CMD_CREATE_SPRITE_INSTANCE,
    GFX_CMD_LOAD_SPRITE_IMAGE_BMP,  // Sync (returns success/failure)
    GFX_CMD_DEFINE_PROG,         // Sync; returns prog_id
    GFX_CMD_EXEC_PROG,           // Async
    GFX_CMD_DELETE_PROG,         // Async
    GFX_CMD_GET_PIXEL,           // Sync; returns RGB332 byte
    // CREATE_MASK is NOT in this enum — it is sent directly via
    // fmrb_transport_send_sync (variable-length payload up to ~10 KB,
    // bypasses host_task batching). DELETE_MASK and DRAW_IMAGE_MASKED
    // ride the batching queue so they preserve order with surrounding
    // drawing commands.
    GFX_CMD_DELETE_MASK,         // Async
    GFX_CMD_DRAW_IMAGE_MASKED,   // Async
    // Stateless sub-rect stamp from a SpriteImage onto a canvas. No
    // SpriteInstance allocated. Source pixels equal to the SpriteImage's
    // transparent_color (when use_transparent is set) are skipped.
    GFX_CMD_DRAW_TILE,           // Async
    // Write the last presented frame to a file on the display side. Async on
    // this side (it rides the queue so it stays behind the PRESENT it belongs
    // to); the display side does the encode and the write before it takes the
    // next command.
    GFX_CMD_EXPORT_FRAME,        // Async
    // DRAW_TILE at a whole-number scale (larger, or 1/k), clipped to a rect.
    GFX_CMD_DRAW_TILE_SCALED,    // Async
    // A piece of RGB332 pixels written into a sprite image. Rides the queue
    // (not the transport) so it stays in order with the draw_tile calls
    // before and after it that read the image.
    GFX_CMD_SPRITE_IMAGE_DATA,   // Async
    // A sprite image's colour key set again after it was made.
    GFX_CMD_SET_SPRITE_IMAGE_TRANSPARENT, // Async
    // Which rect of its image a sprite instance shows (w or h 0: all of it).
    GFX_CMD_SET_SPRITE_SOURCE,            // Async
    // A sprite instance's z after it was placed.
    GFX_CMD_SET_SPRITE_Z,                 // Async
    // An app's extra canvas shown or hidden (FmrbGfx#set_visible), in order
    // with the presents around it.
    GFX_CMD_SET_CANVAS_VISIBLE,           // Async
    // Many lines at once (draw_lines): FMRB_GFX_LINES_MAX of one color or
    // FMRB_GFX_LINES_EACH_MAX with a color each.
    GFX_CMD_LINES,                        // Async
    // Many filled triangles at once (fill_triangles, fill_mesh):
    // FMRB_GFX_TRIANGLES_MAX of one color or FMRB_GFX_TRIANGLES_EACH_MAX
    // with a color each.
    GFX_CMD_TRIANGLES                     // Async
} gfx_cmd_type_t;

// Graphics command structure
typedef struct {
    gfx_cmd_type_t cmd_type;
    fmrb_canvas_handle_t canvas_id;
    union {
        struct {
            fmrb_color_t color;
        } clear;
        struct {
            int16_t x;
            int16_t y;
            fmrb_color_t color;
        } pixel;
        struct {
            int16_t x1;
            int16_t y1;
            int16_t x2;
            int16_t y2;
            fmrb_color_t color;
        } line;
        // count lines of x0, y0, x1, y1: in xy when per_line is 0 (all of
        // them color), in each.xy with each.colors when it is 1.
        struct {
            uint8_t count;
            uint8_t per_line;
            fmrb_color_t color;
            union {
                int16_t xy[4 * FMRB_GFX_LINES_MAX];
                struct {
                    int16_t xy[4 * FMRB_GFX_LINES_EACH_MAX];
                    uint8_t colors[FMRB_GFX_LINES_EACH_MAX];
                } each;
            } u;
        } lines;
        // count triangles of x0, y0, x1, y1, x2, y2: in xy when per_tri is 0
        // (all of them color), in each.xy with each.colors when it is 1.
        struct {
            uint8_t count;
            uint8_t per_tri;
            fmrb_color_t color;
            union {
                int16_t xy[6 * FMRB_GFX_TRIANGLES_MAX];
                struct {
                    int16_t xy[6 * FMRB_GFX_TRIANGLES_EACH_MAX];
                    uint8_t colors[FMRB_GFX_TRIANGLES_EACH_MAX];
                } each;
            } u;
        } triangles;
        struct {
            fmrb_rect_t rect;
            fmrb_color_t color;
            bool filled;
        } rect;
        struct {
            int16_t x;
            int16_t y;
            int16_t radius;
            fmrb_color_t color;
            bool filled;
        } circle;
        struct {
            int16_t x;
            int16_t y;
            char text[FMRB_GFX_MAX_TEXT_LEN];
            fmrb_color_t color;
            fmrb_color_t bg_color;
            bool bg_transparent;  // true = no background, false = use bg_color
            fmrb_font_size_t font_size;
            uint8_t hybrid_mode;  // 0 = use current font, 1 = ASCII/JA hybrid render
        } text;
        struct {
            int16_t x;  // Screen X position
            int16_t y;  // Screen Y position
            fmrb_color_t transparent_color;  // Transparent color (0xFF = no transparency)
        } present;
        struct {
            uint16_t image_id;
            int16_t x;
            int16_t y;
            uint8_t flags;
            int16_t scale_x_fp8;  // Fixed-point scale (x256): 256 = 1.0
            int16_t scale_y_fp8;  // 0 = same as scale_x
        } draw_image;
        struct {
            uint16_t image_id;
        } delete_image;
        struct {
            int16_t x, y;
            int16_t w, h;
            int16_t radius;
            fmrb_color_t color;
            bool filled;
        } round_rect;
        struct {
            int16_t x, y;
            int16_t rx, ry;
            fmrb_color_t color;
            bool filled;
        } ellipse;
        struct {
            int16_t x0, y0;
            int16_t x1, y1;
            int16_t x2, y2;
            fmrb_color_t color;
            bool filled;
        } triangle;
        struct {
            int16_t x, y;
            int16_t r0, r1;
            int16_t angle0, angle1;
            fmrb_color_t color;
            bool filled;
        } arc;
        struct {
            uint8_t size;
        } text_size;
        struct {
            uint8_t family;  // 0=default, 1=ja
            uint8_t size;    // pixel height (JA: 12 supported now)
        } set_font;
        struct {
            fmrb_rect_t rect;
            fmrb_color_t color;
            uint8_t mode;  // FMRB_BLEND_MODE_*
        } blend_rect;
        struct {
            uint8_t level;
        } set_output_level;
        struct {
            uint8_t level;
        } set_chroma_level;
        struct {
            int32_t width, height;
            int16_t z_order;
            uint8_t use_transparent;
            uint8_t transparent_color;
        } create_canvas;
        struct {
            uint16_t width, height;
            uint8_t transparent_color;
            uint8_t use_transparent;
        } create_sprite_image;
        struct {
            uint16_t image_id;  // 0 = reset target to canvas
        } set_sprite_image_target;
        struct {
            uint16_t image_id;
            uint8_t  transparent_color;
            uint8_t  use_transparent;
        } set_sprite_image_transparent;
        struct {
            uint16_t image_id;
        } delete_sprite_image;
        // Sync load: path is NUL-terminated and stays within this fixed buffer.
        // Caps at FMRB_GFX_LOAD_BMP_PATH_MAX bytes including NUL.
        struct {
            uint16_t image_id;
            char path[120];
        } load_sprite_image_bmp;
        // Destination path on the display side's filesystem, NUL-terminated
        // and truncated into this buffer by the builder.
        struct {
            char path[120];
        } export_frame;
        struct {
            uint16_t instance_id;
        } delete_sprite_instance;
        struct {
            uint16_t instance_id;
            int16_t x, y;
        } sprite_instance_move;
        struct {
            uint16_t instance_id;
            uint8_t visible;  // 0 = hidden, 1 = visible
        } sprite_instance_set_visible;
        struct {
            uint16_t instance_id;
            uint8_t frame_index;
        } sprite_instance_set_frame;
        struct {
            uint16_t instance_id;
            int16_t x, y;
            uint16_t w, h;
        } set_sprite_source;
        struct {
            uint16_t instance_id;
            int16_t z;
        } set_sprite_z;
        struct {
            uint8_t visible;
        } set_canvas_visible;
        // delete_all_sprites uses cmd->canvas_id only — no extra params.
        struct {
            uint8_t frame_count;
            uint16_t image_ids[FMRB_SPRITE_MAX_FRAMES];
            int16_t x, y;
            int16_t z_order;
        } create_sprite_instance;
        // GfxBlock VM: define program. The bytecode and then the string table
        // are in sync->data.
        struct {
            uint16_t bytecode_len;
            uint16_t strtable_len;
        } define_prog;
        // GfxBlock VM: execute program. Inlined fixed-size buffer so the
        // gfx_cmd_t can travel through the host_task queue without lifetime
        // worries. Packed as [uint8_t reg_id, int16_t value] * reg_count
        // = 3 bytes per entry. 16 regs max matches the prior stack budget.
        struct {
            uint8_t prog_id;
            uint8_t reg_count;
            uint8_t reg_updates[3 * 16];
        } exec_prog;
        struct {
            uint8_t prog_id;
        } delete_prog;
        // Sync readback: returns 2 bytes (color, status) via sync_ctx.
        struct {
            int16_t x, y;
        } get_pixel;
        // Composite region list update (async). 8 regions x 9 bytes = 72 B
        // inline; fits comfortably inside the gfx_cmd_t payload budget.
        struct {
            uint8_t count;  // 0 = clear, 1..FMRB_GFX_MAX_COMPOSITE_REGIONS = valid entries
            fmrb_gfx_composite_region_t regions[FMRB_GFX_MAX_COMPOSITE_REGIONS];
        } set_composite_regions;
        // Canvas viewport (source-rect scroll). view_w == 0 clears.
        struct {
            uint16_t src_x, src_y;
            uint16_t view_w, view_h;
        } set_canvas_viewport;
        // Sprite compositing clip rect. w == 0 or h == 0 clears.
        struct {
            uint16_t x, y;
            uint16_t w, h;
        } set_sprite_clip;
        // Mask lifetime / masked image blit (both async).
        struct {
            uint16_t mask_id;
        } delete_mask;
        struct {
            uint16_t image_id;
            uint16_t mask_id;
            int16_t x, y;
        } draw_image_masked;
        struct {
            uint16_t image_id;
            int16_t  src_x, src_y;
            uint16_t w, h;
            int16_t  dst_x, dst_y;
        } draw_tile;
        struct {
            uint16_t image_id;
            int16_t  src_x, src_y;
            uint16_t w, h;
            int16_t  dst_x, dst_y;
            int8_t   scale;   // 1..32 larger, -2..-32 for 1/2..1/32
            int16_t  clip_x, clip_y;
            uint16_t clip_w, clip_h;   // 0: no clip of its own
        } draw_tile_scaled;
        // w * h <= FMRB_GFX_SPRITE_DATA_CHUNK bytes of pixels, top row first.
        // No bigger than the text command, so gfx_cmd_t does not grow
        // (fmrb_gfx_cmd.c asserts it).
        struct {
            uint16_t image_id;
            int16_t  x, y;
            uint16_t w, h;
            uint8_t  pixels[FMRB_GFX_SPRITE_DATA_CHUNK];
        } sprite_image_data;
    } params;

    // Sync context pointer (NULL = fire-and-forget, non-NULL = response expected)
    // A heap block (fmrb_gfx_sync_new); the host task answers it exactly once.
    struct gfx_cmd_sync_ctx *sync;

    // Set when the sender did NOT take a flow-control slot, so the host task
    // knows not to give one back for this command. Everything an app draws is
    // metered (fmrb_gfx_submit); this is for the few commands issued from a
    // task that must not block on a semaphore an app paces - see
    // fmrb_gfx_submit_unmetered.
    uint8_t unmetered;
} gfx_cmd_t;

// The answer to a command that has one. Made by fmrb_gfx_sync_new, waited for
// with fmrb_reply_wait, given by the host task with fmrb_reply_done.
typedef struct gfx_cmd_sync_ctx {
    fmrb_reply_t reply;           // first: the block is waited for through it
    // What the command makes, so that it can be deleted again when the answer
    // comes after the waiter has given up. Set by the host task.
    uint8_t cmd_type;
    fmrb_canvas_handle_t canvas_id;
    int8_t result;                // 0=success, <0=error
    uint16_t response_len;        // bytes of response filled in
    uint8_t response[GFX_SYNC_RESPONSE_MAX];
    uint8_t data[];               // what the command points to (DEFINE_PROG)
} gfx_cmd_sync_ctx_t;

#ifdef __cplusplus
}
#endif
