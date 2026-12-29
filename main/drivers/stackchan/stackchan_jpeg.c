// The JPEG encoder (stackchan_jpeg.h). The transform is the AAN one (Arai,
// Agui, Nakajima 1988), whose scale factors go into the divisors.

#include "stackchan_jpeg.h"

#include <math.h>
#include <string.h>

static const uint8_t ZIGZAG[64] = {
    0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63,
};

// T.81 tables K.1 and K.2, by rows.
static const uint8_t QUANT[2][64] = {
    { 16, 11, 10, 16, 24, 40, 51, 61, 12, 12, 14, 19, 26, 58, 60, 55, 14, 13, 16, 24, 40, 57, 69, 56,
      14, 17, 22, 29, 51, 87, 80, 62, 18, 22, 37, 56, 68, 109, 103, 77, 24, 35, 55, 64, 81, 104, 113, 92,
      49, 64, 78, 87, 103, 121, 120, 101, 72, 92, 95, 98, 112, 100, 103, 99 },
    { 17, 18, 24, 47, 99, 99, 99, 99, 18, 21, 26, 66, 99, 99, 99, 99, 24, 26, 56, 99, 99, 99, 99, 99,
      47, 66, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99,
      99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99 },
};

// T.81 tables K.3 to K.6: how many codes of each length, then their symbols.
static const uint8_t DC_BITS[2][16] = {
    { 0, 1, 5, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0 },
    { 0, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0 },
};
static const uint8_t DC_VALS[12] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 };
static const uint8_t AC_BITS[2][16] = {
    { 0, 2, 1, 3, 3, 2, 4, 3, 5, 5, 4, 4, 0, 0, 1, 0x7D },
    { 0, 2, 1, 2, 4, 4, 3, 4, 7, 5, 4, 4, 0, 1, 2, 0x77 },
};
static const uint8_t AC_VALS[2][162] = {
    { 0x01, 0x02, 0x03, 0x00, 0x04, 0x11, 0x05, 0x12, 0x21, 0x31, 0x41, 0x06, 0x13, 0x51, 0x61, 0x07, 0x22, 0x71,
      0x14, 0x32, 0x81, 0x91, 0xA1, 0x08, 0x23, 0x42, 0xB1, 0xC1, 0x15, 0x52, 0xD1, 0xF0, 0x24, 0x33, 0x62, 0x72,
      0x82, 0x09, 0x0A, 0x16, 0x17, 0x18, 0x19, 0x1A, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2A, 0x34, 0x35, 0x36, 0x37,
      0x38, 0x39, 0x3A, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4A, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59,
      0x5A, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6A, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7A, 0x83,
      0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8A, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9A, 0xA2, 0xA3,
      0xA4, 0xA5, 0xA6, 0xA7, 0xA8, 0xA9, 0xAA, 0xB2, 0xB3, 0xB4, 0xB5, 0xB6, 0xB7, 0xB8, 0xB9, 0xBA, 0xC2, 0xC3,
      0xC4, 0xC5, 0xC6, 0xC7, 0xC8, 0xC9, 0xCA, 0xD2, 0xD3, 0xD4, 0xD5, 0xD6, 0xD7, 0xD8, 0xD9, 0xDA, 0xE1, 0xE2,
      0xE3, 0xE4, 0xE5, 0xE6, 0xE7, 0xE8, 0xE9, 0xEA, 0xF1, 0xF2, 0xF3, 0xF4, 0xF5, 0xF6, 0xF7, 0xF8, 0xF9, 0xFA },
    { 0x00, 0x01, 0x02, 0x03, 0x11, 0x04, 0x05, 0x21, 0x31, 0x06, 0x12, 0x41, 0x51, 0x07, 0x61, 0x71, 0x13, 0x22,
      0x32, 0x81, 0x08, 0x14, 0x42, 0x91, 0xA1, 0xB1, 0xC1, 0x09, 0x23, 0x33, 0x52, 0xF0, 0x15, 0x62, 0x72, 0xD1,
      0x0A, 0x16, 0x24, 0x34, 0xE1, 0x25, 0xF1, 0x17, 0x18, 0x19, 0x1A, 0x26, 0x27, 0x28, 0x29, 0x2A, 0x35, 0x36,
      0x37, 0x38, 0x39, 0x3A, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4A, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58,
      0x59, 0x5A, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6A, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7A,
      0x82, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8A, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9A,
      0xA2, 0xA3, 0xA4, 0xA5, 0xA6, 0xA7, 0xA8, 0xA9, 0xAA, 0xB2, 0xB3, 0xB4, 0xB5, 0xB6, 0xB7, 0xB8, 0xB9, 0xBA,
      0xC2, 0xC3, 0xC4, 0xC5, 0xC6, 0xC7, 0xC8, 0xC9, 0xCA, 0xD2, 0xD3, 0xD4, 0xD5, 0xD6, 0xD7, 0xD8, 0xD9, 0xDA,
      0xE2, 0xE3, 0xE4, 0xE5, 0xE6, 0xE7, 0xE8, 0xE9, 0xEA, 0xF2, 0xF3, 0xF4, 0xF5, 0xF6, 0xF7, 0xF8, 0xF9, 0xFA },
};

/* ---- bytes and bits ---- */

static void byte(sc_jpeg_t *j, int v)
{
    if (j->len < j->cap) j->out[j->len] = (uint8_t)v;
    j->len++;
}

static void bytes(sc_jpeg_t *j, const uint8_t *p, size_t n)
{
    while (n--) byte(j, *p++);
}

static void word(sc_jpeg_t *j, int v)
{
    byte(j, v >> 8);
    byte(j, v & 0xFF);
}

static void put(sc_jpeg_t *j, uint32_t v, int n)
{
    j->bits = j->bits << n | (v & ((1u << n) - 1));
    j->nbits += n;
    while (j->nbits >= 8) {
        const int b = (j->bits >> (j->nbits - 8)) & 0xFF;
        byte(j, b);
        if (b == 0xFF) byte(j, 0);
        j->nbits -= 8;
    }
}

/* ---- tables ---- */

static void codes(uint16_t code[256], uint8_t size[256], const uint8_t bits[16], const uint8_t *vals)
{
    uint32_t c = 0;
    memset(size, 0, 256);
    for (int len = 1; len <= 16; len++, c <<= 1) {
        for (int i = 0; i < bits[len - 1]; i++, c++, vals++) {
            code[*vals] = (uint16_t)c;
            size[*vals] = (uint8_t)len;
        }
    }
}

static void huffman(sc_jpeg_t *j, int id, const uint8_t bits[16], const uint8_t *vals, int n)
{
    byte(j, id);
    bytes(j, bits, 16);
    bytes(j, vals, (size_t)n);
}

static void head(sc_jpeg_t *j, int w, int h, int quality)
{
    static const uint8_t jfif[] = { 0xFF, 0xD8, 0xFF, 0xE0, 0, 16, 'J', 'F', 'I', 'F', 0, 1, 1, 0, 0, 1, 0, 1, 0, 0 };
    static const float aan[8] = { 1.0f, 1.387039845f, 1.306562965f, 1.175875602f, 1.0f, 0.785694958f, 0.541196100f, 0.275899379f };
    quality = quality < 1 ? 1 : quality > 100 ? 100 : quality;
    const int scale = quality < 50 ? 5000 / quality : 200 - quality * 2;
    bytes(j, jfif, sizeof(jfif));
    word(j, 0xFFDB);
    word(j, 2 + 2 * 65);
    for (int t = 0; t < 2; t++) {
        byte(j, t);
        for (int i = 0; i < 64; i++) {
            const int at = ZIGZAG[i];
            int d = (QUANT[t][at] * scale + 50) / 100;
            d = d < 1 ? 1 : d > 255 ? 255 : d;
            byte(j, d);
            j->q[t][at] = 1.0f / ((float)d * aan[at / 8] * aan[at % 8] * 8.0f);
        }
    }
    word(j, 0xFFC0);
    word(j, 17);
    byte(j, 8);
    word(j, h);
    word(j, w);
    static const uint8_t parts[] = { 3, 1, 0x21, 0, 2, 0x11, 1, 3, 0x11, 1 };
    bytes(j, parts, sizeof(parts));
    word(j, 0xFFC4);
    word(j, 2 + 2 * (17 + 12) + 2 * (17 + 162));
    for (int t = 0; t < 2; t++) {
        huffman(j, t, DC_BITS[t], DC_VALS, 12);
        huffman(j, 0x10 | t, AC_BITS[t], AC_VALS[t], 162);
        codes(j->code[t][0], j->size[t][0], DC_BITS[t], DC_VALS);
        codes(j->code[t][1], j->size[t][1], AC_BITS[t], AC_VALS[t]);
    }
    static const uint8_t scan[] = { 0xFF, 0xDA, 0, 12, 3, 1, 0x00, 2, 0x11, 3, 0x11, 0, 63, 0 };
    bytes(j, scan, sizeof(scan));
}

/* ---- a block ---- */

// Eight values, step apart.
static void dct8(float *d, int step)
{
#define D(i) d[(i) * step]
    const float t0 = D(0) + D(7), t7 = D(0) - D(7), t1 = D(1) + D(6), t6 = D(1) - D(6);
    const float t2 = D(2) + D(5), t5 = D(2) - D(5), t3 = D(3) + D(4), t4 = D(3) - D(4);
    const float a = t0 + t3, b = t0 - t3, c = t1 + t2, e = (t1 - t2 + b) * 0.707106781f;
    D(0) = a + c;
    D(4) = a - c;
    D(2) = b + e;
    D(6) = b - e;
    const float f = t4 + t5, g = (t5 + t6) * 0.707106781f, h = t6 + t7;
    const float k = (f - h) * 0.382683433f, m = 0.541196100f * f + k, n = 1.306562965f * h + k;
    const float p = t7 + g, q = t7 - g;
    D(5) = q + m;
    D(3) = q - m;
    D(1) = p + n;
    D(7) = p - n;
#undef D
}

// The size class of v, and the bits that follow its code.
static int class_of(int v, uint32_t *extra)
{
    int n = 0;
    for (int a = v < 0 ? -v : v; a; a >>= 1) n++;
    *extra = (uint32_t)(v < 0 ? v - 1 : v);
    return n;
}

static void block(sc_jpeg_t *j, float d[64], int part)
{
    const int t = part > 0;
    for (int i = 0; i < 8; i++) dct8(d + i * 8, 1);
    for (int i = 0; i < 8; i++) dct8(d + i, 8);
    int v[64];
    for (int i = 0; i < 64; i++) v[i] = (int)lrintf(d[ZIGZAG[i]] * j->q[t][ZIGZAG[i]]);
    uint32_t extra;
    int n = class_of(v[0] - j->dc[part], &extra);
    j->dc[part] = v[0];
    put(j, j->code[t][0][n], j->size[t][0][n]);
    if (n) put(j, extra, n);
    int last = 63;
    while (last > 0 && v[last] == 0) last--;
    int run = 0;
    for (int i = 1; i <= last; i++) {
        if (v[i] == 0) {
            run++;
            continue;
        }
        for (; run > 15; run -= 16) put(j, j->code[t][1][0xF0], j->size[t][1][0xF0]);
        n = class_of(v[i], &extra);
        put(j, j->code[t][1][run << 4 | n], j->size[t][1][run << 4 | n]);
        put(j, extra, n);
        run = 0;
    }
    if (last < 63) put(j, j->code[t][1][0], j->size[t][1][0]);
}

size_t sc_jpeg_yuyv(sc_jpeg_t *j, const uint8_t *yuyv, int w, int h, int quality, uint8_t *out, size_t cap)
{
    if (w <= 0 || h <= 0 || w % 16 || h % 8) return 0;
    memset(j, 0, sizeof(*j));
    j->out = out;
    j->cap = cap;
    head(j, w, h, quality);
    float d[64];
    for (int y = 0; y < h; y += 8) {
        for (int x = 0; x < w; x += 16) {
            const uint8_t *at = yuyv + ((size_t)y * (size_t)w + (size_t)x) * 2;
            // Two of Y side by side, one of Cb, one of Cr: where each starts
            // and how far apart its samples are.
            static const uint8_t start[4] = { 0, 16, 1, 3 }, step[4] = { 2, 2, 4, 4 };
            for (int b = 0; b < 4; b++) {
                for (int r = 0; r < 8; r++) {
                    const uint8_t *p = at + (size_t)r * (size_t)w * 2 + start[b];
                    for (int c = 0; c < 8; c++) d[r * 8 + c] = (float)p[c * step[b]] - 128.0f;
                }
                block(j, d, b < 2 ? 0 : b - 1);
            }
        }
        if (j->len > cap) return 0;
    }
    if (j->nbits) put(j, 0x7F, 8 - j->nbits);
    word(j, 0xFFD9);
    return j->len <= cap ? j->len : 0;
}
