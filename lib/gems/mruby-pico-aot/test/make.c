/*
 * paot_make as the board runs it: Prism's memory and the compiler's from one
 * pool. Built for the PC with the sanitizers, and for the P4 and the S3 with the options
 * of the firmware (qemu runs it; test/board_run.c has its system calls).
 *
 *   make x.rb show           makes it; prints what it took, and the image
 *   make x.rb each [step]    the same with every step-th allocation failing,
 *                            and with the stop flag up at every step-th one
 *   make x.rb take           another thread takes the pool in the middle (PC)
 */
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* for a board: run by qemu */
#if defined __riscv || defined __XTENSA__
#define BOARD 1
#endif
#ifndef BOARD
#include <pthread.h>
#include <unistd.h>
#endif

#include "paot_make.h"

static paot_pool pool;
static long live, asked, fail_at = -1, stop_at = -1;
static volatile uint8_t stop;

static void *raw(void *ud, void *p, size_t n)
{
    (void)ud;
    if (!n) {
        live--;
        free(p);
        return NULL;
    }
    if (asked++ == fail_at) return NULL;
    if (asked == stop_at) stop = 1;
    void *q = realloc(p, n);
    if (q && !p) {
        live++;
        memset(q, 0xa5, n);         /* nobody may count on zeros */
    }
    return q;
}

void *make_prism_realloc(void *p, size_t n) { return paot_pool_realloc(&pool, p, n); }

void *make_prism_calloc(size_t k, size_t n)
{
    void *p = make_prism_realloc(NULL, k && n ? k * n : 1);
    memset(p, 0, k * n);
    return p;
}

static void note(void *ud, const paot_note *n)
{
    (void)ud;
    printf("note %d: %s%s%s\n", (int)n->line, n->method ? n->method : "", n->method ? ": " : "", n->text);
}

static size_t length(const uint8_t *s) { return strlen((const char *)s); }

#ifdef BOARD
/* How deep the stack goes: what is far below this frame, before and after */
#define DEEP 65536
static __attribute__((noinline)) uint8_t *below(void) { return (uint8_t *)__builtin_frame_address(0) - DEEP; }

/* What the board answers Prism that has this question (Family mruby's patch):
 * 32 KB for a compile, and "nearly out" below that */
static uint8_t *used_up = (uint8_t *)0;
bool pm_stack_low(void);
bool pm_stack_low(void) { return (uint8_t *)__builtin_frame_address(0) < used_up; }
#endif

static int each(const uint8_t *src, long step)
{
    long n = 0, made = 0;
    for (;; n += step) {
        paot_made m;
        asked = 0;
        fail_at = n;
        paot_make_status s = paot_make(&pool, src, length(src), NULL, NULL, NULL, NULL, &m);
        if (s == PAOT_M_OK) made = asked;
        else if (s != PAOT_M_NOMEM || live || pool.now || m.head) return 3;
        paot_pool_free(&pool);
        if (live || pool.now) return 4;
        if (s == PAOT_M_OK) break;
    }
    fail_at = -1;
    long stops = 0;
    for (long k = 1; k < made; k += step, stops++) {
        paot_made m;
        asked = 0;
        stop_at = k;
        paot_make_status s = paot_make(&pool, src, length(src), NULL, NULL, NULL, NULL, &m);
        stop = 0;
        if (s != PAOT_M_STOPPED) return 5;      /* the next one looks at the flag */
        if (live || pool.now) return 6;
    }
    stop_at = -1;
    for (size_t k = 1000; k < pool.peak; k += pool.peak / 40) {
        paot_made m;
        pool.limit = k;
        if (paot_make(&pool, src, length(src), NULL, NULL, NULL, NULL, &m) != PAOT_M_NOMEM || live || pool.now) return 7;
    }
    printf("%ld allocations failed, %ld stops, nothing left\n", (made + step - 1) / step, stops);
    return 0;
}

#ifndef BOARD
static void wait_here(void) { pthread_exit(NULL); }

static void *maker(void *src)
{
    for (;;) {
        paot_made m;
        paot_make(&pool, src, length(src), NULL, NULL, NULL, NULL, &m);
        paot_pool_free(&pool);
    }
    return NULL;
}

static int take(uint8_t *src)
{
    pool.wait = wait_here;
    for (int i = 0; i < 300; i++) {
        pthread_t t;
        if (pthread_create(&t, NULL, maker, src)) return 8;
        usleep((useconds_t)(i * 37 % 5000));
        while (!paot_pool_take(&pool)) usleep(10);
        long now = live;            /* from here on the heap and the list agree, and stay */
        usleep(200);
        if (live != now) return 9;
        pthread_join(t, NULL);
        paot_pool_untake(&pool);
        pool.armed = false;
        paot_pool_free(&pool);
        if (live || pool.now) return 10;
    }
    puts("taken 300 times, nothing left");
    return 0;
}
#endif

int main(int argc, char **argv)
{
    static uint8_t src[1 << 20];
    FILE *f = argc > 2 ? fopen(argv[1], "rb") : NULL;
    if (!f) return 2;
    size_t len = fread(src, 1, sizeof src - 1, f);
    fclose(f);
    pool = (paot_pool){ .fn = raw, .stop = &stop };
    if (!strcmp(argv[2], "each")) return each(src, argc > 3 ? atol(argv[3]) : 1);
#ifndef BOARD
    if (!strcmp(argv[2], "take")) return take(src);
#endif
    paot_made m;
#ifdef BOARD
    uint8_t *low = below();
    memset(low, 0xa5, DEEP - 256);
    used_up = low + DEEP - 32768;
#endif
    paot_make_status s = paot_make(&pool, src, len, NULL, NULL, note, NULL, &m);
    long stack = -1;
#ifdef BOARD
    for (stack = DEEP; *low == 0xa5; low++) stack--;
#endif
    printf("status %d, %d methods, %d refused, %zu bytes, peak %zu KB in %u allocations, stack %ld\n", (int)s, (int)m.methods,
           (int)m.refused, m.size, (pool.peak + 1023) / 1024, (unsigned)pool.calls, stack);
    for (size_t i = 0; i < m.size; i++) printf("%s%02x", i % 32 ? "" : "\nimage ", ((uint8_t *)m.head)[i]);
    puts("");
    paot_pool_free(&pool);
    return live || pool.now ? 11 : 0;
}
