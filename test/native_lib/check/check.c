/* Every type of argument and result, and what a library can do wrong */
#include <stdlib.h>
#include <string.h>

#include "fmrb_nlib.h"

typedef struct {
    int64_t value;
} box_t;

static const char *add(const fmrb_nlib_value_t *a, fmrb_nlib_value_t *r)
{
    r->i = a[0].i + a[1].i;
    return NULL;
}

static const char *half(const fmrb_nlib_value_t *a, fmrb_nlib_value_t *r)
{
    r->f = a[0].f / 2;
    return NULL;
}

static const char *twice(const fmrb_nlib_value_t *a, fmrb_nlib_value_t *r)
{
    char *p = malloc(a[0].s.n * 2);
    if (!p) return "no memory";
    memcpy(p, a[0].s.p, a[0].s.n);
    memcpy(p + a[0].s.n, a[0].s.p, a[0].s.n);
    r->s.p = (const uint8_t *)p;
    r->s.n = a[0].s.n * 2;
    return NULL;
}

/* -1 for nil */
static const char *size(const fmrb_nlib_value_t *a, fmrb_nlib_value_t *r)
{
    r->i = a[0].s.p ? (int64_t)a[0].s.n : -1;
    return NULL;
}

static const char *none(const fmrb_nlib_value_t *a, fmrb_nlib_value_t *r)
{
    (void)a;
    (void)r;
    return NULL;
}

static const char *fail(const fmrb_nlib_value_t *a, fmrb_nlib_value_t *r)
{
    (void)a;
    (void)r;
    return "failed on purpose";
}

static const char *box(const fmrb_nlib_value_t *a, fmrb_nlib_value_t *r)
{
    box_t *b = calloc(1, sizeof(*b));
    if (!b) return "no memory";
    b->value = a[0].i;
    r->h = b;
    return NULL;
}

static const char *unbox(const fmrb_nlib_value_t *a, fmrb_nlib_value_t *r)
{
    r->i = ((const box_t *)a[0].h)->value;
    return NULL;
}

static const char *drop(const fmrb_nlib_value_t *a, fmrb_nlib_value_t *r)
{
    (void)r;
    free(a[0].h);
    return NULL;
}

static const char *drop2(const fmrb_nlib_value_t *a, fmrb_nlib_value_t *r)
{
    (void)r;
    free(a[0].h);
    free(a[1].h);
    return NULL;
}

/* Memory that is never freed by the library */
static const char *leak(const fmrb_nlib_value_t *a, fmrb_nlib_value_t *r)
{
    void *p = malloc((size_t)a[0].i);
    if (!p) return "no memory";
    memset(p, 0x5a, (size_t)a[0].i);
    r->i = a[0].i;
    return NULL;
}

/* Bytes that are not from malloc: refused */
static const char *stray(const fmrb_nlib_value_t *a, fmrb_nlib_value_t *r)
{
    r->s.p = a[0].s.p;
    r->s.n = a[0].s.n;
    return NULL;
}

/* So many ms, or until the app is told to end; the ms it was */
static const char *spin(const fmrb_nlib_value_t *a, fmrb_nlib_value_t *r)
{
    const int64_t from = fmrb_nlib_host->now_us();
    while (fmrb_nlib_host->now_us() - from < a[0].i * 1000) {
        if (fmrb_nlib_host->stop()) {
            fmrb_nlib_host->log("spin: told to stop");
            return "stopped";
        }
    }
    r->i = (fmrb_nlib_host->now_us() - from) / 1000;
    return NULL;
}

/* The same without asking */
static const char *deaf(const fmrb_nlib_value_t *a, fmrb_nlib_value_t *r)
{
    (void)r;
    const int64_t from = fmrb_nlib_host->now_us();
    while (fmrb_nlib_host->now_us() - from < a[0].i * 1000) {
    }
    return NULL;
}

/* 13 KB of stack: more than an app has left of its own on the boards */
static const char *deep(const fmrb_nlib_value_t *a, fmrb_nlib_value_t *r)
{
    volatile uint8_t big[13 * 1024];
    for (size_t i = 0; i < sizeof(big); i++) big[i] = (uint8_t)(i + (size_t)a[0].i);
    int64_t sum = 0;
    for (size_t i = 0; i < sizeof(big); i++) sum += big[i];
    r->i = sum;
    return NULL;
}

FMRB_NLIB_FUNCS = {
    { "add", "ii>i", add },
    { "half", "f>f", half },
    { "twice", "s>s", twice },
    { "size", "S>i", size },
    { "none", ">s", none },
    { "nothing", ">v", none },
    { "fail", ">v", fail },
    { "box", "i>h0", box },
    { "box1", "i>h1", box },
    { "unbox", "h0>i", unbox },
    { "drop", "x0>v", drop },
    { "drop2", "x0x0>v", drop2 },
    { "leak", "i>i", leak },
    { "stray", "s>s", stray },
    { "spin", "i>i", spin },
    { "deaf", "i>v", deaf },
    { "deep", "i>i", deep },
};
