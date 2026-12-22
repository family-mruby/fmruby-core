// Row copy behind DRAW_TILE, for the two display sides: 16-bit pixels in
// fmruby-core (display_local), 8-bit ones in fmruby-graphics-audio. Kept here
// so that both draw the same from one piece of code; libc only, like the wire
// headers beside it. Tested by test/tile_copy.
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

// The part of a tile inside both its image and the destination, in pixels.
typedef struct {
    int src_x, src_y, dst_x, dst_y, w, h;
} fmrb_tile_span_t;

// False when nothing of the tile is left.
static inline bool fmrb_tile_clip(fmrb_tile_span_t *t, int src_w, int src_h, int dst_w, int dst_h)
{
    int left = 0, top = 0;
    if (-t->src_x > left) left = -t->src_x;
    if (-t->dst_x > left) left = -t->dst_x;
    if (-t->src_y > top) top = -t->src_y;
    if (-t->dst_y > top) top = -t->dst_y;
    t->src_x += left;
    t->dst_x += left;
    t->w -= left;
    t->src_y += top;
    t->dst_y += top;
    t->h -= top;
    if (t->w > src_w - t->src_x) t->w = src_w - t->src_x;
    if (t->w > dst_w - t->dst_x) t->w = dst_w - t->dst_x;
    if (t->h > src_h - t->src_y) t->h = src_h - t->src_y;
    if (t->h > dst_h - t->dst_y) t->h = dst_h - t->dst_y;
    return t->w > 0 && t->h > 0;
}

// Copies the tile, leaving out the pixels equal to key when use_key is set.
// Rows are src_w and dst_w pixels long. An image drawn onto itself goes pixel
// by pixel from the top left, which repeats the overlap as it always has.
#define FMRB_TILE_COPY_DEFINE(name, pixel_t)                                              \
    static inline void name(const pixel_t *src, int src_w, int src_h,                     \
                            pixel_t *dst, int dst_w, int dst_h,                           \
                            fmrb_tile_span_t t, bool use_key, pixel_t key)                \
    {                                                                                     \
        if (!src || !dst || !fmrb_tile_clip(&t, src_w, src_h, dst_w, dst_h)) return;      \
        const bool onto_itself = src == dst;                                              \
        for (int y = 0; y < t.h; y++) {                                                   \
            const pixel_t *s = src + (size_t)(t.src_y + y) * (size_t)src_w + t.src_x;     \
            pixel_t *d = dst + (size_t)(t.dst_y + y) * (size_t)dst_w + t.dst_x;           \
            if (!use_key && !onto_itself) {                                               \
                memcpy(d, s, (size_t)t.w * sizeof(pixel_t));                              \
                continue;                                                                 \
            }                                                                             \
            for (int x = 0; x < t.w; x++) {                                               \
                const pixel_t p = s[x];                                                   \
                if (!use_key || p != key) d[x] = p;                                       \
            }                                                                             \
        }                                                                                 \
    }

FMRB_TILE_COPY_DEFINE(fmrb_tile_copy_8, uint8_t)
FMRB_TILE_COPY_DEFINE(fmrb_tile_copy_16, uint16_t)

#ifdef __cplusplus
}
#endif
