// Sprite manager for the ESP32-P4 / Tab5 display task.
// Mirrors the sprite_manager interface (fmruby-graphics-audio) but is a
// self-contained local implementation.
//
// SpriteImage: LGFX_Sprite (8bpp/RGB332, PSRAM) serving as a named bitmap
//   that can be drawn into and composited onto canvases.
// SpriteInstance: a positioned reference to one or more SpriteImages
//   (animation frames) that is rendered on top of its parent canvas.
// Mask: 1bpp bit-packed bitmap used for per-pixel masked blitting.
#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "fmrb_link_protocol.h"

// Pool limits. Modern has abundant PSRAM, so these are well above the
// Retro ones (the WROVER backend keeps its own smaller tables). The
// desktop launcher alone holds 25 instances, so the previous limit of
// 32 starved windowed apps (FlappyDemo needed 8 more and failed).
// Images and frames are Modern's (fmrb_link_protocol.h,
// doc/game_tiles_sprites/ S2); the instances are this side's own.
// The pools live in PSRAM (EXT_RAM_BSS_ATTR in display_local_sprite.cpp).
#define DISPLAY_LOCAL_MAX_SPRITE_IMAGES    FMRB_SPRITE_MAX_IMAGES_MODERN
#define DISPLAY_LOCAL_MAX_SPRITE_INSTANCES 320
#define DISPLAY_LOCAL_MAX_MASKS             8

// LovyanGFX uses inline namespace v1 inside lgfx, so a plain forward
// declaration in namespace lgfx creates an ambiguous symbol.  Pull in the
// real definition instead.
#include <M5GFX.h>

// ---------------------------------------------------------------------------
// SpriteImage
// ---------------------------------------------------------------------------

// Create a sprite image (8bpp PSRAM sprite).
// Returns image_id > 0 on success, 0 on failure.
uint16_t display_local_sprite_image_create(uint16_t canvas_id,
                                         uint16_t width, uint16_t height,
                                         uint8_t transparent_color,
                                         bool use_transparent);

// Return the LGFX_Sprite for drawing into an image. NULL if not found.
lgfx::LGFX_Sprite* display_local_sprite_image_get(uint16_t image_id);

// True if the image uses color-key transparency; out_color receives the key.
bool display_local_sprite_image_get_transparent(uint16_t image_id,
                                              uint8_t *out_color);

// Change an image's color key after it was made. False if not found.
bool display_local_sprite_image_set_transparent(uint16_t image_id,
                                              uint8_t transparent_color,
                                              bool use_transparent);

// Delete a single image (also removes instances referencing it).
void display_local_sprite_image_delete(uint16_t image_id);

// Delete all images and instances belonging to canvas_id.
void display_local_sprite_delete_all_for_canvas(uint16_t canvas_id);

// How many images and instances are taken (display_local_usage).
void display_local_sprite_counts(uint16_t *images, uint16_t *instances);

// ---------------------------------------------------------------------------
// SpriteInstance
// ---------------------------------------------------------------------------

// Create a sprite instance. Returns instance_id > 0 on success, 0 on failure.
uint16_t display_local_sprite_instance_create(uint16_t canvas_id,
                                            const uint16_t *image_ids,
                                            uint8_t frame_count,
                                            int16_t x, int16_t y,
                                            int16_t z_order);

void display_local_sprite_instance_delete(uint16_t instance_id);
void display_local_sprite_instance_move(uint16_t instance_id, int16_t x, int16_t y);
void display_local_sprite_instance_set_visible(uint16_t instance_id, bool visible);
void display_local_sprite_instance_set_frame(uint16_t instance_id, uint8_t frame_index);
// Show only the rect (x, y, w, h) of the instance's image; w or h 0: all of it.
void display_local_sprite_instance_set_source(uint16_t instance_id, int16_t x, int16_t y,
                                              uint16_t w, uint16_t h);
// Change the instance's z (stacked by it from the next composite on).
void display_local_sprite_instance_set_z(uint16_t instance_id, int16_t z_order);

// Composite visible instances for canvas_id onto the destination LGFX_Sprite,
// sorted by z_order (the order within one z is not defined: qsort).  Instance positions are offset by (offset_x, offset_y)
// so that sprites placed relative to a canvas origin can be composited onto
// a shared framebuffer at the canvas's screen position.
void display_local_sprite_composite(uint16_t canvas_id,
                                  lgfx::LGFX_Sprite *target,
                                  int16_t offset_x, int16_t offset_y);

// The rectangle (canvas coordinates, [x0, x1) x [y0, y1)) that holds every
// visible instance of canvas_id. False when it has none.
bool display_local_sprite_bounds(uint16_t canvas_id, int *x0, int *y0, int *x1, int *y1);

// ---------------------------------------------------------------------------
// Mask
// ---------------------------------------------------------------------------

// Allocate a 1bpp mask buffer. Returns mask_id > 0, or 0 on failure.
uint16_t display_local_mask_create(uint16_t canvas_id,
                                 uint16_t width, uint16_t height);

// Append chunk to an existing mask buffer (offset in bytes).
void display_local_mask_data(uint16_t mask_id,
                           const uint8_t *chunk, uint16_t chunk_len,
                           uint32_t offset);

void display_local_mask_delete(uint16_t mask_id);
/* Free every mask made for canvas_id (the canvas is going away); how many. */
int display_local_mask_free_canvas(uint16_t canvas_id);

// Blit src_sprite → dst_sprite at (x, y) using the 1bpp mask.
void display_local_mask_blit(uint16_t mask_id,
                           lgfx::LGFX_Sprite *src_sprite,
                           lgfx::LGFX_Sprite *dst_sprite,
                           int16_t x, int16_t y);

