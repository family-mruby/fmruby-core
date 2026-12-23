/* Compiles one file with the n-th allocation failing, for every n, and reports
 * the memory a compilation takes. */
#include <stdio.h>
#include <stdlib.h>

#include "paot.h"

typedef struct { long left; size_t now, peak; long calls; } pool;

static void *pool_fn(void *ud, void *p, size_t n)
{
    pool *o = ud;
    size_t *h = p ? (size_t *)p - 2 : NULL;
    if (h) o->now -= *h;
    if (!n) {
        free(h);
        return NULL;
    }
    o->calls++;
    if (o->left-- == 0) return NULL;
    h = realloc(h, n + 2 * sizeof *h);
    *h = n;
    o->now += n;
    if (o->now > o->peak) o->peak = o->now;
    return h + 2;
}

static void drop(void *ud, const char *p, size_t n) { (void)p; *(size_t *)ud += n; }

int main(int argc, char **argv)
{
    static uint8_t src[1 << 16];
    FILE *f = argc > 1 ? fopen(argv[1], "rb") : NULL;
    if (!f) return 2;
    size_t len = fread(src, 1, sizeof src - 1, f);
    fclose(f);
    for (long n = 0;; n++) {
        pool o = { n, 0, 0, 0 };
        paot_alloc a = { pool_fn, &o };
        paot_unit *u;
        paot_status s = paot_compile(&a, src, len, 0, &u);
        size_t bytes = 0;
        if (s == PAOT_C_OK) {
            paot_emit_c(u, "x", drop, &bytes);
            s = paot_emit_rv32(u, 0, drop, &bytes);
        }
        else if (u) return 3;
        paot_unit_free(u);
        if (o.now) return 4;
        if (s == PAOT_C_OK) {
            printf("compiling %s takes %zu KB in %ld blocks, besides Prism; code for both backends with it\n", "fft_q15.rb", o.peak / 1024, o.calls);
            return 0;
        }
    }
}
