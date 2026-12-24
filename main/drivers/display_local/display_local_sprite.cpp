// Sprite manager for the ESP32-P4 / Tab5 display task.
// Logic mirrors fmruby-graphics-audio/main/graphics/sprite_manager.cpp and
// graphics_handler.cpp but is a self-contained local implementation.

#include "display_local_sprite.h"

#include <cstring>
#include "esp_heap_caps.h"
#ifndef FMRB_PLATFORM_HOSTED
#include "esp_private/esp_cache_private.h"
#endif
#include "fmrb_attr.h"
#include <cstdlib>   // qsort

#include "fmrb_log.h"
#include "fmrb_mem.h"
#include "fmrb_link_protocol.h"

static const char *TAG = "display_local_spr";

// Ids count up in a uint16_t and go round after 65,535 creations. Take the
// next one that is not 0 (the error value) and not held by a live entry, so
// a long-running app never gets an id that still names another one. The
// pools are far smaller than the id space, so a free id comes within a few
// steps; 0 only if every id were taken.
template <typename Taken>
static uint16_t take_free_id(uint16_t *next, Taken taken) {
    for (uint32_t tries = 0; tries < 0x10000u; tries++) {
        uint16_t id = (*next)++;
        if (id != 0 && !taken(id)) return id;
    }
    return 0;
}

// ============================================================
// SpriteImage pool
// ============================================================

typedef struct {
    bool         in_use;
    uint16_t     image_id;
    uint16_t     canvas_id;
    LGFX_Sprite *sprite;
    uint16_t     width, height;
    uint8_t      transparent_color;
    bool         use_transparent;
} p4_sprite_image_t;

// Pools are large (see display_local_sprite.h); keep them in PSRAM
FMRB_EXT_RAM_BSS_ATTR static p4_sprite_image_t g_images[DISPLAY_LOCAL_MAX_SPRITE_IMAGES];
static uint16_t g_next_image_id = 1;

static p4_sprite_image_t* image_find(uint16_t id) {
    for (int i = 0; i < DISPLAY_LOCAL_MAX_SPRITE_IMAGES; i++) {
        if (g_images[i].in_use && g_images[i].image_id == id)
            return &g_images[i];
    }
    return nullptr;
}

uint16_t display_local_sprite_image_create(uint16_t canvas_id,
                                         uint16_t width, uint16_t height,
                                         uint8_t transparent_color,
                                         bool use_transparent) {
    // Find free slot
    p4_sprite_image_t *slot = nullptr;
    for (int i = 0; i < DISPLAY_LOCAL_MAX_SPRITE_IMAGES; i++) {
        if (!g_images[i].in_use) { slot = &g_images[i]; break; }
    }
    if (!slot) {
        FMRB_LOGE(TAG, "Sprite image pool full (%d images)", DISPLAY_LOCAL_MAX_SPRITE_IMAGES);
        return 0;
    }

    // Cache-aligned buffer for PPA compatibility
    size_t buf_size = (size_t)width * height * 2;
    size_t cache_line_size = 64;
#ifndef FMRB_PLATFORM_HOSTED
    esp_cache_get_alignment(MALLOC_CAP_SPIRAM | MALLOC_CAP_DMA, &cache_line_size);
#endif
    buf_size = (buf_size + cache_line_size - 1) & ~(cache_line_size - 1);
    void *buf = heap_caps_aligned_alloc(cache_line_size, buf_size,
                                         MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) {
        FMRB_LOGE(TAG, "Sprite image alloc failed: %ux%u", (unsigned)width, (unsigned)height);
        return 0;
    }
    memset(buf, 0, buf_size);

    auto *spr = new LGFX_Sprite();
    // PPA-native RGB565 (non-byte-swapped). Depth must be set BEFORE
    // setBuffer: setColorDepth() on a sprite that already has a buffer
    // deletes it and reallocates internally (leak + wrong memory for PPA).
    spr->setColorDepth(lgfx::rgb565_nonswapped);
    spr->setBuffer(buf, width, height);

    uint16_t id = take_free_id(&g_next_image_id,
                               [](uint16_t i) { return image_find(i) != nullptr; });

    slot->in_use           = true;
    slot->image_id         = id;
    slot->canvas_id        = canvas_id;
    slot->sprite           = spr;
    slot->width            = width;
    slot->height           = height;
    slot->transparent_color = transparent_color;
    slot->use_transparent   = use_transparent;

    FMRB_LOGI(TAG, "Image create: id=%u %ux%u canvas=%u", id, width, height, canvas_id);
    return id;
}

lgfx::LGFX_Sprite* display_local_sprite_image_get(uint16_t image_id) {
    p4_sprite_image_t *img = image_find(image_id);
    return img ? img->sprite : nullptr;
}

bool display_local_sprite_image_get_transparent(uint16_t image_id, uint8_t *out_color) {
    p4_sprite_image_t *img = image_find(image_id);
    if (!img) return false;
    if (img->use_transparent && out_color) *out_color = img->transparent_color;
    return img->use_transparent;
}

bool display_local_sprite_image_set_transparent(uint16_t image_id,
                                              uint8_t transparent_color,
                                              bool use_transparent) {
    p4_sprite_image_t *img = image_find(image_id);
    if (!img) return false;
    img->transparent_color = transparent_color;
    img->use_transparent   = use_transparent;
    return true;
}

static void image_destroy(p4_sprite_image_t *img) {
    if (!img || !img->in_use) return;
    if (img->sprite) {
        void *buf = img->sprite->getBuffer();
        img->sprite->deleteSprite();
        delete img->sprite;
        img->sprite = nullptr;
        if (buf) heap_caps_free(buf);
    }
    img->in_use = false;
    FMRB_LOGI(TAG, "Image free: id=%u", img->image_id);
}

void display_local_sprite_image_delete(uint16_t image_id) {
    // Also invalidate instances that reference this image
    // (handled in display_local_sprite.cpp - instances will skip missing images)
    image_destroy(image_find(image_id));
}

// ============================================================
// SpriteInstance pool
// ============================================================

typedef struct {
    bool     in_use;
    uint16_t instance_id;
    uint16_t canvas_id;
    uint16_t image_ids[FMRB_SPRITE_MAX_FRAMES];
    uint8_t  frame_count;
    uint8_t  current_frame;
    int16_t  x, y;
    int16_t  z_order;
    bool     visible;
    // The rect of the image shown (SET_SPRITE_SOURCE); src_w 0: the whole image.
    int16_t  src_x, src_y;
    uint16_t src_w, src_h;
} p4_sprite_instance_t;

FMRB_EXT_RAM_BSS_ATTR static p4_sprite_instance_t g_instances[DISPLAY_LOCAL_MAX_SPRITE_INSTANCES];
static uint16_t g_next_instance_id = 1;

// Scratch array for z-order sort in composite (PSRAM, like the instances).
FMRB_EXT_RAM_BSS_ATTR static p4_sprite_instance_t *g_sorted[DISPLAY_LOCAL_MAX_SPRITE_INSTANCES];

static p4_sprite_instance_t* instance_find(uint16_t id) {
    for (int i = 0; i < DISPLAY_LOCAL_MAX_SPRITE_INSTANCES; i++) {
        if (g_instances[i].in_use && g_instances[i].instance_id == id)
            return &g_instances[i];
    }
    return nullptr;
}

static int instance_z_cmp(const void *a, const void *b) {
    return (int)((*(const p4_sprite_instance_t **)a)->z_order)
         - (int)((*(const p4_sprite_instance_t **)b)->z_order);
}

uint16_t display_local_sprite_instance_create(uint16_t canvas_id,
                                            const uint16_t *image_ids,
                                            uint8_t frame_count,
                                            int16_t x, int16_t y,
                                            int16_t z_order) {
    if (frame_count == 0 || frame_count > FMRB_SPRITE_MAX_FRAMES) {
        FMRB_LOGE(TAG, "Instance create: frame_count %u not in 1..%d", frame_count,
                  FMRB_SPRITE_MAX_FRAMES);
        return 0;
    }

    p4_sprite_instance_t *slot = nullptr;
    for (int i = 0; i < DISPLAY_LOCAL_MAX_SPRITE_INSTANCES; i++) {
        if (!g_instances[i].in_use) { slot = &g_instances[i]; break; }
    }
    if (!slot) {
        FMRB_LOGE(TAG, "Sprite instance pool full (%d instances)", DISPLAY_LOCAL_MAX_SPRITE_INSTANCES);
        return 0;
    }

    uint16_t id = take_free_id(&g_next_instance_id,
                               [](uint16_t i) { return instance_find(i) != nullptr; });

    slot->in_use        = true;
    slot->instance_id   = id;
    slot->canvas_id     = canvas_id;
    slot->frame_count   = frame_count;
    slot->current_frame = 0;
    slot->x             = x;
    slot->y             = y;
    slot->z_order       = z_order;
    slot->visible       = true;
    slot->src_x = slot->src_y = 0;
    slot->src_w = slot->src_h = 0;
    memcpy(slot->image_ids, image_ids, sizeof(uint16_t) * frame_count);

    // One line per sprite instance, and a game makes them by the dozen while
    // it runs -- too much for a normal capture to stay readable. The failure
    // cases above stay at error level.
    FMRB_LOGD(TAG, "Instance create: id=%u canvas=%u frames=%u pos=(%d,%d) z=%d",
              id, canvas_id, frame_count, (int)x, (int)y, (int)z_order);
    return id;
}

void display_local_sprite_instance_delete(uint16_t instance_id) {
    p4_sprite_instance_t *inst = instance_find(instance_id);
    if (!inst) return;
    inst->in_use = false;
    FMRB_LOGI(TAG, "Instance delete: id=%u", instance_id);
}

void display_local_sprite_instance_move(uint16_t instance_id, int16_t x, int16_t y) {
    p4_sprite_instance_t *inst = instance_find(instance_id);
    if (inst) { inst->x = x; inst->y = y; }
}

void display_local_sprite_instance_set_visible(uint16_t instance_id, bool visible) {
    p4_sprite_instance_t *inst = instance_find(instance_id);
    if (inst) inst->visible = visible;
}

void display_local_sprite_instance_set_frame(uint16_t instance_id, uint8_t frame_index) {
    p4_sprite_instance_t *inst = instance_find(instance_id);
    if (inst && frame_index < inst->frame_count) inst->current_frame = frame_index;
}

void display_local_sprite_instance_set_source(uint16_t instance_id, int16_t x, int16_t y,
                                              uint16_t w, uint16_t h) {
    p4_sprite_instance_t *inst = instance_find(instance_id);
    if (!inst) return;
    bool whole = (w == 0 || h == 0);
    inst->src_x = whole ? 0 : x;
    inst->src_y = whole ? 0 : y;
    inst->src_w = whole ? 0 : w;
    inst->src_h = whole ? 0 : h;
}

void display_local_sprite_instance_set_z(uint16_t instance_id, int16_t z_order) {
    p4_sprite_instance_t *inst = instance_find(instance_id);
    if (inst) inst->z_order = z_order;
}

void display_local_sprite_counts(uint16_t *images, uint16_t *instances) {
    uint16_t ni = 0, nn = 0;
    for (int i = 0; i < DISPLAY_LOCAL_MAX_SPRITE_IMAGES; i++) {
        if (g_images[i].in_use) ni++;
    }
    for (int i = 0; i < DISPLAY_LOCAL_MAX_SPRITE_INSTANCES; i++) {
        if (g_instances[i].in_use) nn++;
    }
    if (images) *images = ni;
    if (instances) *instances = nn;
}

void display_local_sprite_delete_all_for_canvas(uint16_t canvas_id) {
    int ni = 0, nm = 0;
    for (int i = 0; i < DISPLAY_LOCAL_MAX_SPRITE_INSTANCES; i++) {
        if (g_instances[i].in_use && g_instances[i].canvas_id == canvas_id) {
            g_instances[i].in_use = false;
            ni++;
        }
    }
    for (int i = 0; i < DISPLAY_LOCAL_MAX_SPRITE_IMAGES; i++) {
        if (g_images[i].in_use && g_images[i].canvas_id == canvas_id) {
            image_destroy(&g_images[i]);
            nm++;
        }
    }
    if (ni || nm) {
        FMRB_LOGI(TAG, "Delete all for canvas %u: %d images, %d instances", canvas_id, nm, ni);
    }
}

void display_local_sprite_composite(uint16_t canvas_id,
                                  lgfx::LGFX_Sprite *target,
                                  int16_t offset_x, int16_t offset_y) {
    if (!target) return;

    int count = 0;
    for (int i = 0; i < DISPLAY_LOCAL_MAX_SPRITE_INSTANCES; i++) {
        p4_sprite_instance_t *inst = &g_instances[i];
        if (inst->in_use && inst->visible && inst->canvas_id == canvas_id) {
            g_sorted[count++] = inst;
        }
    }
    if (count == 0) return;

    if (count > 1) {
        qsort(g_sorted, (size_t)count, sizeof(p4_sprite_instance_t *), instance_z_cmp);
    }

    for (int i = 0; i < count; i++) {
        p4_sprite_instance_t *inst = g_sorted[i];
        p4_sprite_image_t *img = image_find(inst->image_ids[inst->current_frame]);
        if (!img || !img->sprite) continue;

        int32_t dx = inst->x + offset_x;
        int32_t dy = inst->y + offset_y;

        // A source rect: the image is pushed so that the rect's top-left
        // lands on the instance position, under a clip of the rect (cut to
        // the image) within the clip the caller set. pushSprite clips before
        // it copies, so only the rect's pixels are read.
        bool sub = (inst->src_w > 0 && inst->src_h > 0);
        int32_t ox = 0, oy = 0, ow = 0, oh = 0;
        if (sub) {
            int32_t sx0 = inst->src_x, sy0 = inst->src_y;
            int32_t sx1 = sx0 + inst->src_w, sy1 = sy0 + inst->src_h;
            if (sx0 < 0) sx0 = 0;
            if (sy0 < 0) sy0 = 0;
            if (sx1 > img->width) sx1 = img->width;
            if (sy1 > img->height) sy1 = img->height;
            if (sx1 <= sx0 || sy1 <= sy0) continue;  // nothing of the image in it
            int32_t px = dx - inst->src_x, py = dy - inst->src_y;  // where the image goes
            int32_t cx0 = px + sx0, cy0 = py + sy0, cx1 = px + sx1, cy1 = py + sy1;
            target->getClipRect(&ox, &oy, &ow, &oh);
            if (cx0 < ox) cx0 = ox;
            if (cy0 < oy) cy0 = oy;
            if (cx1 > ox + ow) cx1 = ox + ow;
            if (cy1 > oy + oh) cy1 = oy + oh;
            if (cx1 <= cx0 || cy1 <= cy0) continue;  // all of it outside the clip
            target->setClipRect(cx0, cy0, cx1 - cx0, cy1 - cy0);
            dx = px;
            dy = py;
        }
        if (img->use_transparent) {
            // The key is an RGB332 value, as the pixels were written; passed
            // as uint32_t LovyanGFX would read it as RGB888, so 0x01 became
            // (0,0,1) -- black in RGB565 -- and black went through instead.
            lgfx::rgb332_t key;
            key.raw = img->transparent_color;
            img->sprite->pushSprite(target, dx, dy, key);
        } else {
            img->sprite->pushSprite(target, dx, dy);
        }
        if (sub) target->setClipRect(ox, oy, ow, oh);
    }
}

bool display_local_sprite_bounds(uint16_t canvas_id, int *x0, int *y0, int *x1, int *y1) {
    bool any = false;
    for (int i = 0; i < DISPLAY_LOCAL_MAX_SPRITE_INSTANCES; i++) {
        const p4_sprite_instance_t *inst = &g_instances[i];
        if (!inst->in_use || !inst->visible || inst->canvas_id != canvas_id) continue;
        const p4_sprite_image_t *img = image_find(inst->image_ids[inst->current_frame]);
        if (!img || !img->sprite) continue;
        const bool sub = (inst->src_w > 0 && inst->src_h > 0);
        const int w = sub ? inst->src_w : img->width;
        const int h = sub ? inst->src_h : img->height;
        if (!any || inst->x < *x0) *x0 = inst->x;
        if (!any || inst->y < *y0) *y0 = inst->y;
        if (!any || inst->x + w > *x1) *x1 = inst->x + w;
        if (!any || inst->y + h > *y1) *y1 = inst->y + h;
        any = true;
    }
    return any;
}

// ============================================================
// Mask pool
// ============================================================

typedef struct {
    bool     in_use;
    uint16_t mask_id;
    uint16_t canvas_id;
    uint16_t width, height;
    uint32_t data_len;
    uint8_t *data;   // bit-packed, MSB-first; fmrb_sys_malloc
} p4_mask_t;

FMRB_EXT_RAM_BSS_ATTR static p4_mask_t g_masks[DISPLAY_LOCAL_MAX_MASKS];
static uint16_t g_next_mask_id = 1;

static p4_mask_t* mask_find(uint16_t id) {
    for (int i = 0; i < DISPLAY_LOCAL_MAX_MASKS; i++) {
        if (g_masks[i].in_use && g_masks[i].mask_id == id)
            return &g_masks[i];
    }
    return nullptr;
}

static void mask_destroy(p4_mask_t *m) {
    if (!m || !m->in_use) return;
    if (m->data) {
        fmrb_sys_free(m->data);
        m->data = nullptr;
    }
    m->in_use = false;
    FMRB_LOGI(TAG, "Mask free: id=%u", m->mask_id);
}

uint16_t display_local_mask_create(uint16_t canvas_id,
                                 uint16_t width, uint16_t height) {
    p4_mask_t *slot = nullptr;
    for (int i = 0; i < DISPLAY_LOCAL_MAX_MASKS; i++) {
        if (!g_masks[i].in_use) { slot = &g_masks[i]; break; }
    }
    if (!slot) {
        FMRB_LOGE(TAG, "Mask pool full");
        return 0;
    }

    uint32_t row_bytes = ((uint32_t)width + 7) / 8;
    uint32_t data_len  = row_bytes * height;
    uint8_t *buf = (uint8_t *)fmrb_sys_malloc(data_len);
    if (!buf) {
        FMRB_LOGE(TAG, "Mask alloc failed: %ux%u (%lu bytes)",
                  (unsigned)width, (unsigned)height, (unsigned long)data_len);
        return 0;
    }
    memset(buf, 0, data_len);

    uint16_t id = take_free_id(&g_next_mask_id,
                               [](uint16_t i) { return mask_find(i) != nullptr; });

    slot->in_use   = true;
    slot->mask_id  = id;
    slot->canvas_id = canvas_id;
    slot->width    = width;
    slot->height   = height;
    slot->data_len = data_len;
    slot->data     = buf;

    FMRB_LOGI(TAG, "Mask create: id=%u %ux%u canvas=%u", id, width, height, canvas_id);
    return id;
}

void display_local_mask_data(uint16_t mask_id,
                           const uint8_t *chunk, uint16_t chunk_len,
                           uint32_t offset) {
    p4_mask_t *m = mask_find(mask_id);
    if (!m) return;
    if (offset + chunk_len > m->data_len) {
        FMRB_LOGE(TAG, "Mask data overflow: id=%u off=%lu+%u > %lu",
                  mask_id, (unsigned long)offset, (unsigned)chunk_len,
                  (unsigned long)m->data_len);
        return;
    }
    memcpy(m->data + offset, chunk, chunk_len);
}

void display_local_mask_delete(uint16_t mask_id) {
    mask_destroy(mask_find(mask_id));
}

// Every mask made for a canvas goes with the canvas (as graphics-audio's
// mask_store_free_for_canvas): an app that exits without delete_mask would
// otherwise keep its slots, and after a few runs the pool of
// DISPLAY_LOCAL_MAX_MASKS is full and create_mask fails.
int display_local_mask_free_canvas(uint16_t canvas_id) {
    int n = 0;
    for (int i = 0; i < DISPLAY_LOCAL_MAX_MASKS; i++) {
        if (g_masks[i].in_use && g_masks[i].canvas_id == canvas_id) {
            mask_destroy(&g_masks[i]);
            n++;
        }
    }
    return n;
}

void display_local_mask_blit(uint16_t mask_id,
                           lgfx::LGFX_Sprite *src_sprite,
                           lgfx::LGFX_Sprite *dst_sprite,
                           int16_t x, int16_t y) {
    p4_mask_t *m = mask_find(mask_id);
    if (!m || !src_sprite || !dst_sprite) return;

    int mw = m->width;
    int mh = m->height;
    int sw = src_sprite->width();
    int sh = src_sprite->height();
    int row_bytes = (mw + 7) / 8;

    for (int yy = 0; yy < mh && yy < sh; yy++) {
        const uint8_t *row = m->data + yy * row_bytes;
        for (int xx = 0; xx < mw && xx < sw; xx++) {
            uint8_t bit = (row[xx >> 3] >> (7 - (xx & 7))) & 1;
            if (!bit) continue;
            // readPixelValue returns RGB565 value for 16bpp sprites
            uint16_t pixel = (uint16_t)src_sprite->readPixelValue(xx, yy);
            dst_sprite->drawPixel(x + xx, y + yy, pixel);
        }
    }
}
