/*
 * quirc for NativeLib (doc/native_lib/plan.md): one function, gray image in,
 * all codes out. Everything it allocates is freed before it returns.
 */
#include <stdlib.h>
#include <string.h>

#include "fmrb_nlib.h"
#include "quirc.h"

#define SIDE_MAX 4096

static const char NO_MEMORY[] = "no memory";

static uint8_t *put16(uint8_t *p, int v)
{
    v = v < -32768 ? -32768 : v > 32767 ? 32767 : v;
    *p++ = (uint8_t)v;
    *p++ = (uint8_t)((unsigned)v >> 8);
    return p;
}

typedef struct {
    struct quirc_code code;     /* 4 KB and 9 KB: not on the stack */
    struct quirc_data data;
} work_t;

/* A record per code, little endian: 16 bits version, 16 bits length of the
 * text, 4 times x and y in signed 16 bits, the text */
#define RECORD 20

static const char *decode_all(struct quirc *q, work_t *w, fmrb_nlib_value_t *r)
{
    const int count = quirc_count(q);
    size_t used = 0;
    uint8_t *out = NULL;
    for (int i = 0; i < count; i++) {
        if (fmrb_nlib_host->stop()) {
            free(out);
            return "stopped";
        }
        quirc_extract(q, i, &w->code);
        quirc_decode_error_t e = quirc_decode(&w->code, &w->data);
        if (e == QUIRC_ERROR_DATA_ECC) {
            quirc_flip(&w->code);
            e = quirc_decode(&w->code, &w->data);
        }
        if (e != QUIRC_SUCCESS) continue;
        const size_t len = (size_t)w->data.payload_len;
        uint8_t *more = malloc(used + RECORD + len);
        if (!more) {
            free(out);
            return NO_MEMORY;
        }
        if (out) memcpy(more, out, used);
        free(out);
        out = more;
        uint8_t *p = put16(out + used, w->data.version);
        p = put16(p, (int)len);
        for (int c = 0; c < 4; c++) {
            p = put16(p, w->code.corners[c].x);
            p = put16(p, w->code.corners[c].y);
        }
        memcpy(p, w->data.payload, len);
        used += RECORD + len;
    }
    r->s.p = out;
    r->s.n = used;
    return NULL;
}

static const char *decode(const fmrb_nlib_value_t *a, fmrb_nlib_value_t *r)
{
    const int64_t width = a[1].i, height = a[2].i;
    if (width < 1 || height < 1 || width > SIDE_MAX || height > SIDE_MAX) return "the size of the image is out of range";
    if ((uint64_t)(width * height) != a[0].s.n) return "the image is not width * height bytes";
    struct quirc *q = quirc_new();
    if (!q) return NO_MEMORY;
    const char *error = NO_MEMORY;
    if (quirc_resize(q, (int)width, (int)height) == 0) {
        memcpy(quirc_begin(q, NULL, NULL), a[0].s.p, a[0].s.n);
        quirc_end(q);
        work_t *w = malloc(sizeof(*w));
        if (w) error = decode_all(q, w, r);
        free(w);
    }
    quirc_destroy(q);
    return error;
}

FMRB_NLIB_FUNCS = {
    { "decode", "sii>s", decode },
};
