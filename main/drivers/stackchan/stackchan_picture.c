// What a picture file is, and a text made fit to draw (stackchan_picture.h).

#include "stackchan_picture.h"

#include <string.h>

static uint32_t be(const uint8_t *p, int n)
{
    uint32_t v = 0;
    while (n--) v = v << 8 | *p++;
    return v;
}

static const char *size_ok(uint32_t w, uint32_t h, int *out_w, int *out_h)
{
    if (w == 0 || h == 0) return "a broken picture";
    if (w > SC_PICTURE_W || h > SC_PICTURE_H) return "the picture is larger than 320x240";
    *out_w = (int)w;
    *out_h = (int)h;
    return NULL;
}

static const char *look_jpeg(const uint8_t *d, size_t len, int *w, int *h)
{
    size_t at = 2;
    while (at + 4 <= len) {
        if (d[at] != 0xFF) break;
        const uint8_t marker = d[at + 1];
        if (marker == 0xFF) {   // fill
            at++;
            continue;
        }
        const size_t n = be(d + at + 2, 2);
        if (n < 2 || marker == 0xD9 || marker == 0xDA) break;   // no frame before the data
        const bool frame = marker >= 0xC0 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC;
        if (frame) {
            if (marker != 0xC0) return "only a baseline JPEG can be shown";
            if (n < 8 || at + 10 > len) break;
            return size_ok(be(d + at + 7, 2), be(d + at + 5, 2), w, h);
        }
        at += 2 + n;
    }
    return "a broken picture";
}

const char *sc_picture_look(const uint8_t *data, size_t len, sc_picture_kind_t *kind, int *w, int *h)
{
    static const uint8_t png[16] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n', 0, 0, 0, 13, 'I', 'H', 'D', 'R' };
    if (len >= 3 && data[0] == 0xFF && data[1] == 0xD8 && data[2] == 0xFF) {
        *kind = SC_PICTURE_JPEG;
        return look_jpeg(data, len, w, h);
    }
    if (len >= 8 && memcmp(data, png, 8) == 0) {
        *kind = SC_PICTURE_PNG;
        if (len < 33 || memcmp(data, png, sizeof(png)) != 0) return "a broken picture";
        return size_ok(be(data + 16, 4), be(data + 20, 4), w, h);
    }
    return "neither a JPEG nor a PNG";
}

/* ---- text ---- */

// One character from s, its length, 0 when it is not valid UTF-8.
static size_t decode(const uint8_t *s, size_t left, uint32_t *code)
{
    const uint8_t c = s[0];
    if (c < 0x80) {
        *code = c;
        return 1;
    }
    const size_t n = c >= 0xC2 && c <= 0xDF ? 2 : (c & 0xF0) == 0xE0 ? 3 : c >= 0xF0 && c <= 0xF4 ? 4 : 0;
    if (n == 0 || n > left) return 0;
    uint32_t v = c & (0x7F >> n);
    for (size_t i = 1; i < n; i++) {
        if ((s[i] & 0xC0) != 0x80) return 0;
        v = v << 6 | (s[i] & 0x3F);
    }
    static const uint32_t least[5] = { 0, 0, 0x80, 0x800, 0x10000 };
    if (v < least[n] || v > 0x10FFFF || (v >= 0xD800 && v <= 0xDFFF)) return 0;
    *code = v;
    return n;
}

static bool left_out(uint32_t c)
{
    return (c < 0x20 && c != '\n') || (c >= 0x7F && c < 0xA0) || (c >= 0x200B && c <= 0x200F) || c == 0x2060 ||
           (c >= 0xFE00 && c <= 0xFE0F) || c == 0xFEFF;
}

int sc_text_fix(const char *in, size_t len, char *out, bool (*has_glyph)(uint32_t code))
{
    const uint8_t *s = (const uint8_t *)in;
    size_t at = 0, n = 0;
    while (at < len) {
        uint32_t code;
        const size_t took = decode(s + at, len - at, &code);
        if (took == 0) return -1;
        const uint8_t *from = s + at;
        at += took;
        if (code == '\r') {
            if (at < len && s[at] == '\n') continue;
            out[n++] = '\n';
        } else if (code == '\t') {
            out[n++] = ' ';
        } else if (left_out(code)) {
            continue;
        } else if (code == '\n' || has_glyph(code)) {
            memcpy(out + n, from, took);
            n += took;
        } else {
            memcpy(out + n, "\xE3\x80\x93", 3);
            n += 3;
        }
    }
    return (int)n;
}
