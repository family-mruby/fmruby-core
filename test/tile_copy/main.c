// fmrb_tile_copy.h against the pixel by pixel loop it replaced, on random
// tiles that hang over every edge (rake tile_copy:test).
#include "fmrb_tile_copy.h"

#include <stdio.h>
#include <stdlib.h>

#define MAXW 24
#define MAXH 18

static int rnd(int lo, int hi) { return lo + rand() % (hi - lo + 1); }

#define CASES(suffix, pixel_t)                                                            \
    static void plain_##suffix(const pixel_t *src, int sw, int sh, pixel_t *dst, int dw,  \
                               int dh, fmrb_tile_span_t t, bool use_key, pixel_t key)     \
    {                                                                                     \
        for (int y = 0; y < t.h; y++) {                                                   \
            for (int x = 0; x < t.w; x++) {                                               \
                int sx = t.src_x + x, sy = t.src_y + y;                                   \
                int dx = t.dst_x + x, dy = t.dst_y + y;                                   \
                if (sx < 0 || sx >= sw || sy < 0 || sy >= sh) continue;                   \
                pixel_t p = src[sy * sw + sx];                                            \
                if (use_key && p == key) continue;                                        \
                if (dx < 0 || dx >= dw || dy < 0 || dy >= dh) continue;                   \
                dst[dy * dw + dx] = p;                                                    \
            }                                                                             \
        }                                                                                 \
    }                                                                                     \
    static int run_##suffix(int n)                                                        \
    {                                                                                     \
        for (int i = 0; i < n; i++) {                                                     \
            int sw = rnd(1, MAXW), sh = rnd(1, MAXH);                                     \
            const bool self = i % 4 == 0;                                                 \
            int dw = self ? sw : rnd(1, MAXW), dh = self ? sh : rnd(1, MAXH);             \
            size_t sn = (size_t)(sw * sh), dn = (size_t)(dw * dh);                        \
            /* Exact sizes, so that ASan sees one pixel too many. */                      \
            pixel_t *s1 = malloc(sn * sizeof(pixel_t)), *s2 = malloc(sn * sizeof(pixel_t)); \
            pixel_t *d1 = malloc(dn * sizeof(pixel_t)), *d2 = malloc(dn * sizeof(pixel_t)); \
            for (size_t k = 0; k < sn; k++) s1[k] = s2[k] = (pixel_t)(rnd(0, 3) * 0x41);  \
            for (size_t k = 0; k < dn; k++) d1[k] = d2[k] = (pixel_t)(rnd(4, 7) * 0x41);  \
            fmrb_tile_span_t t = {rnd(-9, MAXW), rnd(-9, MAXH), rnd(-9, MAXW),            \
                                  rnd(-9, MAXH), rnd(0, MAXW + 9), rnd(0, MAXH + 9)};     \
            bool key = rnd(0, 1);                                                         \
            plain_##suffix(s1, sw, sh, self ? s1 : d1, dw, dh, t, key, 0x41);             \
            fmrb_tile_copy_##suffix(s2, sw, sh, self ? s2 : d2, dw, dh, t, key, 0x41);    \
            bool same = !memcmp(s1, s2, sn * sizeof(pixel_t)) &&                          \
                        !memcmp(d1, d2, dn * sizeof(pixel_t));                            \
            free(s1); free(s2); free(d1); free(d2);                                       \
            if (!same) {                                                                  \
                printf("NG " #suffix " case %d: src %dx%d dst %dx%d self %d key %d "      \
                       "tile %d,%d %dx%d to %d,%d\n", i, sw, sh, dw, dh, self, key,       \
                       t.src_x, t.src_y, t.w, t.h, t.dst_x, t.dst_y);                     \
                return 1;                                                                 \
            }                                                                             \
        }                                                                                 \
        return 0;                                                                         \
    }

CASES(8, uint8_t)
CASES(16, uint16_t)

int main(void)
{
    srand(1);
    if (run_8(200000) || run_16(200000)) return 1;
    printf("tile_copy: 400000 random tiles, all as the pixel by pixel loop\n");
    return 0;
}
