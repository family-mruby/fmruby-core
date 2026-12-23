/* Source to machine code in one call (paot_make.h) */
#include <string.h>

#include "paot_make.h"

struct paot_block {
    paot_block *next, **at;          /* at: what points here */
    size_t size;                     /* with this head */
    size_t zero;
};

/* ---- the pool ------------------------------------------------------------ */

/* Between enter and leave the list and the program's heap may differ by a
 * block, so the task must not be deleted there. Both sides write their own
 * flag first and read the other's after: one of them sees the other. */
static void enter(paot_pool *p)
{
    __atomic_store_n(&p->busy, 1, __ATOMIC_SEQ_CST);
    if (!__atomic_load_n(&p->taken, __ATOMIC_SEQ_CST)) return;
    __atomic_store_n(&p->busy, 0, __ATOMIC_SEQ_CST);
    for (;;) p->wait();
}

static void leave(paot_pool *p) { __atomic_store_n(&p->busy, 0, __ATOMIC_SEQ_CST); }

bool paot_pool_take(paot_pool *p)
{
    __atomic_store_n(&p->taken, 1, __ATOMIC_SEQ_CST);
    return !__atomic_load_n(&p->busy, __ATOMIC_SEQ_CST);
}

void paot_pool_untake(paot_pool *p) { __atomic_store_n(&p->taken, 0, __ATOMIC_SEQ_CST); }

static void *give_up(paot_pool *p, paot_make_status why)
{
    p->why = (uint8_t)why;
    if (p->armed) longjmp(p->out, 1);
    return NULL;
}

void *paot_pool_realloc(void *pool, void *v, size_t n)
{
    paot_pool *p = pool;
    paot_block *b = v ? (paot_block *)v - 1 : NULL;
    if (!n) {
        if (!b) return NULL;
        enter(p);
        *b->at = b->next;
        if (b->next) b->next->at = b->at;
        p->now -= b->size;
        p->fn(p->ud, b, 0);
        leave(p);
        return NULL;
    }
    if (p->stop && *p->stop) return give_up(p, PAOT_M_STOPPED);
    size_t old = b ? b->size : 0, size = n + sizeof *b;
    if (size < n || (p->limit && p->now - old + size > p->limit)) return give_up(p, PAOT_M_NOMEM);
    enter(p);
    paot_block *was = b;
    b = p->fn(p->ud, was, size);
    if (b) {
        if (!was) {
            b->next = p->blocks;
            b->at = &p->blocks;
        }
        *b->at = b;
        if (b->next) b->next->at = &b->next;
        b->size = size;
        p->now += size - old;
        if (p->now > p->peak) p->peak = p->now;
        p->calls++;
    }
    leave(p);
    return b ? b + 1 : give_up(p, PAOT_M_NOMEM);
}

void paot_pool_free(paot_pool *p)
{
    while (p->blocks) paot_pool_realloc(p, p->blocks + 1, 0);
}

/* ---- making -------------------------------------------------------------- */

typedef struct {
    paot_pool *pool;
    paot_made *m;
    size_t at;
    uint32_t head[3];
    int64_t (*now_us)(void);
    int64_t t;
} maker;

static int64_t lap(maker *k)
{
    int64_t t = k->now_us ? k->now_us() : 0, d = t - k->t;
    k->t = t;
    return d;
}

static void parsed(void *ud)
{
    maker *k = ud;
    k->m->parse_us = lap(k);
}

/* The first three numbers tell the size of the rest */
static void take(void *ud, const char *p, size_t n)
{
    maker *k = ud;
    paot_made *m = k->m;
    if (!m->head) {
        memcpy((char *)k->head + k->at, p, n);      /* a number at a time */
        k->at += n;
        if (k->at < sizeof k->head) return;
        m->size = sizeof k->head + 4u * k->head[0] + k->head[1];
        m->head = paot_pool_realloc(k->pool, NULL, m->size);
        memcpy(m->head, k->head, sizeof k->head);
        return;
    }
    memcpy((char *)m->head + k->at, p, n);
    k->at += n;
}

static __attribute__((noinline)) paot_make_status work(maker *k, const uint8_t *src, size_t len, const paot_consts *consts,
                                        void (*note)(void *ud, const paot_note *n), void *ud)
{
    paot_alloc a = { paot_pool_realloc, k->pool };
    paot_unit *u;
    lap(k);
    paot_status s = paot_compile_with(&a, src, len, 0, consts, parsed, k, &u);
    k->m->compile_us = lap(k);
    if (s == PAOT_C_OK && paot_unit_methods(u) > 0) {
#ifdef __XTENSA__
        s = paot_emit_xtensa(u, 0, take, k);
#else
        s = paot_emit_rv32(u, 0, take, k);
#endif
        k->m->generate_us = lap(k);
    }
    if (s == PAOT_C_NOMEM) return PAOT_M_NOMEM;     /* not reached: the pool jumps */
    int32_t n;
    const paot_note *v = paot_unit_notes(u, &n);
    k->m->refused = n;
    for (int32_t i = 0; note && s == PAOT_C_OK && i < n; i++) note(ud, &v[i]);
    for (int32_t i = 0; s == PAOT_C_OK && i < paot_unit_methods(u); i++) {
        int32_t code, stack;
        if (paot_unit_method(u, i, &code, &stack)) k->m->methods++;
    }
    paot_unit_free(u);
    return s == PAOT_C_SYNTAX ? PAOT_M_SYNTAX : PAOT_M_OK;
}

/* setjmp is here alone, so nothing of work() is alive across it */
paot_make_status paot_make(paot_pool *pool, const uint8_t *src, size_t len, const paot_consts *consts, int64_t (*now_us)(void),
                           void (*note)(void *ud, const paot_note *n), void *ud, paot_made *made)
{
    maker k = { .pool = pool, .m = made, .now_us = now_us };
    memset(made, 0, sizeof *made);
    if (setjmp(pool->out)) {
        pool->armed = false;
        paot_pool_free(pool);
        memset(made, 0, sizeof *made);
        return (paot_make_status)pool->why;
    }
    pool->armed = true;
    paot_make_status s = work(&k, src, len, consts, note, ud);
    pool->armed = false;
    if (s != PAOT_M_OK || made->methods == 0) {
        paot_pool_free(pool);
        made->head = NULL;
        made->size = 0;
    }
    return s;
}

bool paot_any_mark(const uint8_t *src, size_t len)
{
    static const char mark[] = "@native";
    const size_t n = sizeof mark - 1;
    const uint8_t *end = src + len;
    while ((size_t)(end - src) >= n) {
        const uint8_t *at = memchr(src, '@', (size_t)(end - src) - n + 1);
        if (!at) return false;
        if (memcmp(at, mark, n) == 0) return true;
        src = at + 1;
    }
    return false;
}
