/*
 * What a library may use of the C library, linked into every .fnl (fnl.rb):
 * memory from the firmware's table, and the mem and string functions and
 * rintf in plain C. Anything else that is missing is an error of the tool.
 * Compiled with -fno-builtin, or calloc below would call itself.
 */
#include <stddef.h>
#include <stdint.h>

#include "fmrb_nlib.h"

typedef uint32_t __attribute__((may_alias)) word_t;

void *malloc(size_t n)
{
    return fmrb_nlib_host->alloc(n);
}

void free(void *p)
{
    if (p) fmrb_nlib_host->free(p);
}

void *memset(void *d, int c, size_t n)
{
    uint8_t *p = d;
    while (n && (uintptr_t)p % 4) {
        *p++ = (uint8_t)c;
        n--;
    }
    const uint32_t v = (uint8_t)c * 0x01010101u;
    word_t *w = (word_t *)p;
    for (; n >= 16; n -= 16, w += 4) w[0] = w[1] = w[2] = w[3] = v;
    for (; n >= 4; n -= 4) *w++ = v;
    p = (uint8_t *)w;
    while (n--) *p++ = (uint8_t)c;
    return d;
}

void *calloc(size_t n, size_t size)
{
    if (size && n > SIZE_MAX / size) return NULL;
    void *p = malloc(n * size);
    return p ? memset(p, 0, n * size) : NULL;
}

void *memcpy(void *restrict d, const void *restrict s, size_t n)
{
    uint8_t *p = d;
    const uint8_t *q = s;
    if (((uintptr_t)p ^ (uintptr_t)q) % 4 == 0) {
        while (n && (uintptr_t)p % 4) {
            *p++ = *q++;
            n--;
        }
        word_t *w = (word_t *)p;
        const word_t *v = (const word_t *)q;
        for (; n >= 16; n -= 16, w += 4, v += 4) {
            const uint32_t a = v[0], b = v[1], c = v[2], e = v[3];
            w[0] = a, w[1] = b, w[2] = c, w[3] = e;
        }
        for (; n >= 4; n -= 4) *w++ = *v++;
        p = (uint8_t *)w;
        q = (const uint8_t *)v;
    }
    while (n--) *p++ = *q++;
    return d;
}

void *memmove(void *d, const void *s, size_t n)
{
    uint8_t *p = d;
    const uint8_t *q = s;
    if ((uintptr_t)p - (uintptr_t)q >= n) return memcpy(d, s, n);
    while (n--) p[n] = q[n];
    return d;
}

int memcmp(const void *a, const void *b, size_t n)
{
    const uint8_t *p = a, *q = b;
    for (; n; n--, p++, q++) {
        if (*p != *q) return *p - *q;
    }
    return 0;
}

size_t strlen(const char *s)
{
    const char *p = s;
    while (*p) p++;
    return (size_t)(p - s);
}

int strcmp(const char *a, const char *b)
{
    while (*a && *a == *b) a++, b++;
    return (uint8_t)*a - (uint8_t)*b;
}

int abs(int v)
{
    return v < 0 ? -v : v;
}

/* To the nearest, halves to the even one */
float rintf(float x)
{
    const float whole = 8388608.0f;     /* 2^23: from there on every float is whole */
    if (!(x < whole && x > -whole)) return x;
    volatile float t = x < 0 ? x - whole : x + whole;
    return x < 0 ? t + whole : t - whole;
}
