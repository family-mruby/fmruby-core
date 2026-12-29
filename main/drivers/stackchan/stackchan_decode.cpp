// A JPEG or PNG of POST /image into RGB565 (stackchan_picture.h), with the
// decoders M5GFX brings (TJpgDec and pngle), and what the balloon's font has.
//
// The server's task decodes, so a file that does not decode is refused with
// its reason; the display's task takes the pixels when the app asks for the
// image. Everything is in external RAM and lives until then.

#include "stackchan_picture.h"

#include <M5GFX.h>
#include "stackchan_pngle.h"
#include <lgfx/utility/lgfx_pngle.h>
#include <lgfx/utility/lgfx_tjpgd.h>

#include "../display_local/fonts/font_ja/font_ja.h"
#include "fmrb_attr.h"
#include "fmrb_log.h"

#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "miniz.h"   // the ROM's inflator

#include <string.h>

static const char *TAG = "stackchan";

#define JPEG_POOL 3900   // M5GFX's own (LGFXBase::draw_jpg)

typedef struct {
    const uint8_t *data;
    size_t len, at;
    uint16_t *pixels;
    int w, h;
} job_t;

// Handed over by exchanging the pointer: a picture is taken once. The size
// is in front of the pixels.
typedef struct {
    int w, h;
    uint16_t pixels[];
} picture_t;
static picture_t *s_waiting;

static uint32_t take_bytes(void *user, uint8_t *dst, uint32_t len)
{
    job_t *j = (job_t *)user;
    const size_t left = j->len - j->at;
    if (len > left) len = (uint32_t)left;
    if (dst) memcpy(dst, j->data + j->at, len);
    j->at += len;
    return len;
}

static uint16_t rgb565(uint32_t r, uint32_t g, uint32_t b)
{
    return (uint16_t)((r & 0xF8) << 8 | (g & 0xFC) << 3 | b >> 3);
}

static uint32_t jpeg_out(void *user, void *bitmap, JRECT *rect)
{
    const job_t *j = (const job_t *)user;
    const uint8_t *p = (const uint8_t *)bitmap;
    for (uint32_t y = rect->top; y <= rect->bottom; y++) {
        for (uint32_t x = rect->left; x <= rect->right; x++, p += 3) {
            if (x < (uint32_t)j->w && y < (uint32_t)j->h) j->pixels[y * j->w + x] = rgb565(p[0], p[1], p[2]);
        }
    }
    return 1;
}

// Over black, the colour behind the picture.
static void png_out(void *user, uint32_t x, uint32_t y, uint_fast8_t div_x, size_t len, const uint8_t *argb)
{
    const job_t *j = (const job_t *)user;
    if (y >= (uint32_t)j->h) return;
    for (size_t i = 0; i < len && x < (uint32_t)j->w; i++, x += div_x, argb += 4) {
        const uint32_t a = argb[0];
        j->pixels[y * j->w + x] = rgb565(argb[1] * a / 255, argb[2] * a / 255, argb[3] * a / 255);
    }
}

static const char *decode_jpeg(job_t *j, int *status)
{
    void *pool = heap_caps_malloc(JPEG_POOL, MALLOC_CAP_SPIRAM);
    if (!pool) {
        *status = 503;
        return "no memory for the picture";
    }
    lgfxJdec dec;
    JRESULT r = lgfx_jd_prepare(&dec, take_bytes, pool, JPEG_POOL, j);
    if (r == JDR_OK) r = lgfx_jd_decomp(&dec, jpeg_out, 0);
    heap_caps_free(pool);
    if (r == JDR_OK) return NULL;
    FMRB_LOGW(TAG, "picture: JPEG error %d", (int)r);
    return r == JDR_FMT3 ? "this kind of JPEG cannot be shown" : "a broken picture";
}

// pngle must not meet a damaged stream: it never returns when the stream ends
// before its IDAT chunks do, its inflator writes without end after a length of
// 0, and it leaves the checksum alone. The ROM's inflator does look at the
// checksum, so the stream goes through that one first.
typedef struct {
    tinfl_decompressor inflator;
    uint8_t window[TINFL_LZ_DICT_SIZE];
    uint8_t spare[8];   // it copies three bytes at a time
} png_check_t;

static bool png_stream_ends(const uint8_t *d, size_t len, png_check_t *c)
{
    tinfl_init(&c->inflator);
    tinfl_status st = TINFL_STATUS_NEEDS_MORE_INPUT;
    size_t out_at = 0;
    for (size_t at = 8; len - at >= 12;) {   // length, type, data, CRC
        const size_t size = (size_t)d[at] << 24 | d[at + 1] << 16 | d[at + 2] << 8 | d[at + 3];
        if (size > len - at - 12) return false;
        const uint8_t *in = d + at + 8;
        size_t left = memcmp(d + at + 4, "IDAT", 4) == 0 ? size : 0;
        while (left) {
            if (st == TINFL_STATUS_DONE) return false;
            size_t n = left, out = sizeof(c->window) - out_at;
            st = tinfl_decompress(&c->inflator, in, &n, c->window, c->window + out_at, &out,
                                       TINFL_FLAG_HAS_MORE_INPUT | TINFL_FLAG_PARSE_ZLIB_HEADER);
            if (st < TINFL_STATUS_DONE) return false;
            in += n;
            left -= n;
            out_at = (out_at + out) % sizeof(c->window);
        }
        at += size + 12;
    }
    return st == TINFL_STATUS_DONE;
}

static const char *decode_png(job_t *j, int *status)
{
    png_check_t *check = (png_check_t *)heap_caps_malloc(sizeof(png_check_t), MALLOC_CAP_SPIRAM);
    if (!check) {
        *status = 503;
        return "no memory for the picture";
    }
    const bool ends = png_stream_ends(j->data, j->len, check);
    heap_caps_free(check);
    if (!ends) return "a broken picture";
    pngle_t *png = lgfx_pngle_new();
    if (!png) {
        *status = 503;
        return "no memory for the picture";
    }
    const bool ok = lgfx_pngle_prepare(png, take_bytes, j) >= 0 && lgfx_pngle_decomp(png, png_out) >= 0;
    lgfx_pngle_destroy(png);
    return ok ? NULL : "a broken picture";
}

static void put_waiting(picture_t *p)
{
    heap_caps_free(__atomic_exchange_n(&s_waiting, p, __ATOMIC_SEQ_CST));
}

const char *stackchan_picture_put(const uint8_t *data, size_t len, int *status)
{
    sc_picture_kind_t kind;
    int w = 0, h = 0;
    *status = 400;
    const char *why = sc_picture_look(data, len, &kind, &w, &h);
    if (why) return why;
    picture_t *p = (picture_t *)heap_caps_calloc(1, sizeof(picture_t) + (size_t)w * h * 2, MALLOC_CAP_SPIRAM);
    if (!p) {
        *status = 503;
        return "no memory for the picture";
    }
    p->w = w;
    p->h = h;
    job_t j = { data, len, 0, p->pixels, w, h };
    const int64_t t0 = esp_timer_get_time();
    why = kind == SC_PICTURE_JPEG ? decode_jpeg(&j, status) : decode_png(&j, status);
    if (why) {
        heap_caps_free(p);
        return why;
    }
    FMRB_LOGI(TAG, "picture: %s %dx%d, %u bytes, decoded in %u ms", kind == SC_PICTURE_JPEG ? "JPEG" : "PNG", w, h,
              (unsigned)len, (unsigned)((esp_timer_get_time() - t0) / 1000));
    put_waiting(p);
    return NULL;
}

uint16_t *stackchan_picture_take(int *w, int *h)
{
    picture_t *p = __atomic_exchange_n(&s_waiting, (picture_t *)NULL, __ATOMIC_SEQ_CST);
    if (!p) return NULL;
    *w = p->w;
    *h = p->h;
    return p->pixels;
}

void stackchan_picture_free(uint16_t *pixels)
{
    if (pixels) heap_caps_free((uint8_t *)pixels - offsetof(picture_t, pixels));
}

bool stackchan_has_glyph(uint32_t code)
{
    if (code >= 0x20 && code < 0x7F) return true;
    const lgfx::IFont *font = font_ja_get(FONT_JA_16);
    lgfx::FontMetrics m;
    return code <= 0xFFFF && font && font->updateFontMetric(&m, (uint16_t)code);
}
