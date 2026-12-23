/* Memory, text and places in the source. */
#include <stdarg.h>

#include "paot_int.h"

#define CHUNK_MIN 4096u
#define ALONE 1024u              /* from this size on a block is a chunk of its own */
#define ALIGN(n) (((n) + 7u) & ~(size_t)7u)
#define HEAD ALIGN(sizeof(paot_chunk))

static paot_chunk **list_of(paot_comp *c) { return c->working ? &c->work : &c->u->chunks; }

static void *start_of(paot_chunk *k) { return (char *)k + HEAD; }

static paot_chunk *new_chunk(paot_comp *c, size_t cap)
{
    paot_chunk *k = c->u->alloc.fn(c->u->alloc.ud, NULL, HEAD + cap);
    if (!k) longjmp(c->oom, 1);
    k->used = 0;
    k->cap = cap;
    k->alone = cap != CHUNK_MIN - HEAD;
    return k;
}

void *paot_new(paot_comp *c, size_t n)
{
    paot_chunk **list = list_of(c), *k = *list;
    n = ALIGN(n ? n : 1);
    if (n >= ALONE) {
        k = new_chunk(c, n == CHUNK_MIN - HEAD ? n + 8 : n);
        paot_chunk **at = *list ? &(*list)->next : list;     /* behind the current one, which has room left */
        k->next = *at;
        *at = k;
    } else if (!k || k->alone || k->cap - k->used < n) {
        k = new_chunk(c, CHUNK_MIN - HEAD);
        k->next = *list;
        *list = k;
    }
    void *p = (char *)start_of(k) + k->used;
    k->used += n;
    memset(p, 0, n);
    return p;
}

/* Where the chunk that is v alone hangs, or NULL */
static paot_chunk **alone(paot_comp *c, const void *v)
{
    for (paot_chunk **at = v ? list_of(c) : NULL; at && *at; at = &(*at)->next)
        if ((*at)->alone && start_of(*at) == v) return at;
    return NULL;
}

void paot_drop(paot_comp *c, const void *v)
{
    paot_chunk **at = alone(c, v), *k = at ? *at : NULL;
    if (!k) return;
    *at = k->next;
    c->u->alloc.fn(c->u->alloc.ud, k, 0);
}

void paot_work_done(paot_comp *c)
{
    c->working = false;
    while (c->work) {
        paot_chunk *k = c->work;
        c->work = k->next;
        c->u->alloc.fn(c->u->alloc.ud, k, 0);
    }
}

void *paot_grow(paot_comp *c, void *v, int32_t n, int32_t *cap, size_t size)
{
    int32_t more = *cap ? *cap + (*cap < 256 ? *cap : *cap / 2) : 8;
    void *w = paot_new(c, (size_t)more * size);
    if (n) memcpy(w, v, (size_t)n * size);
    paot_drop(c, v);
    *cap = more;
    return w;
}

void *paot_grow_kept(paot_comp *c, void *v, int32_t n, int32_t *cap, size_t size)
{
    bool was = paot_keep(c);
    void *w = paot_grow(c, v, n, cap, size);
    paot_keep_end(c, was);
    return w;
}

/* Text is always kept */
static char *new_text(paot_comp *c, size_t n)
{
    bool was = paot_keep(c);
    char *s = paot_new(c, n);
    paot_keep_end(c, was);
    return s;
}

static size_t put_int(char *out, int64_t v)
{
    char d[24];
    paot_text t = { d, 0, sizeof d };
    paot_puti(&t, v);
    if (out) memcpy(out, d, t.n);
    return t.n;
}

/* Length when out is NULL */
static size_t vfmt(char *out, const char *f, va_list ap)
{
    size_t n = 0;
    for (; *f; f++) {
        if (*f != '%') {
            if (out) out[n] = *f;
            n++;
            continue;
        }
        f++;
        if (*f == 's') {
            const char *s = va_arg(ap, const char *);
            size_t k = strlen(s);
            if (out) memcpy(out + n, s, k);
            n += k;
        } else {
            int64_t v = *f == 'd' ? va_arg(ap, int32_t) : va_arg(ap, int64_t);
            n += put_int(out ? out + n : NULL, v);
        }
    }
    return n;
}

const char *paot_fmt(paot_comp *c, const char *f, ...)
{
    va_list ap;
    va_start(ap, f);
    size_t n = vfmt(NULL, f, ap);
    va_end(ap);
    char *s = new_text(c, n + 1);
    va_start(ap, f);
    vfmt(s, f, ap);
    va_end(ap);
    return s;
}

const char *paot_dup(paot_comp *c, const uint8_t *s, size_t n)
{
    char *p = new_text(c, n + 1);
    memcpy(p, s, n);
    return p;
}

const char *paot_id(paot_comp *c, pm_constant_id_t id)
{
    const pm_constant_t *k = pm_parser_constant(c->parser, id);
    return paot_dup(c, pm_constant_start(k), pm_constant_length(k));
}

bool paot_id_is(paot_comp *c, pm_constant_id_t id, const char *s)
{
    const pm_constant_t *k = pm_parser_constant(c->parser, id);
    size_t n = strlen(s);
    return pm_constant_length(k) == n && memcmp(pm_constant_start(k), s, n) == 0;
}

int32_t paot_line_at(paot_comp *c, uint32_t offset)
{
    return pm_line_offset_list_line_column(c->lines, offset, 1).line;
}

int32_t paot_line(paot_comp *c, const pm_node_t *n)
{
    return paot_line_at(c, n->location.start);
}

int32_t paot_last_line(paot_comp *c, const pm_node_t *n)
{
    uint32_t end = n->location.start + n->location.length;
    return paot_line_at(c, end > n->location.start ? end - 1 : end);
}

_Noreturn void paot_refuse(paot_comp *c, int32_t line, const char *why)
{
    c->why = why;
    c->why_line = line;
    longjmp(c->refuse, 1);
}

void paot_add_note(paot_comp *c, int32_t line, const char *method, const char *text)
{
    paot_note *n = PUSH(c, c->u->notes);
    n->line = line;
    n->method = method;
    n->text = text;
}

int paot_parse_type(const char *s, size_t n)
{
    for (int t = 0; t <= PAOT_VOID; t++) {
        const char *k = paot_type_name((paot_type)t);
        if (strlen(k) == n && memcmp(k, s, n) == 0) return t;
    }
    if (n == 7 && memcmp(s, "Integer", 7) == 0) return PAOT_I32;
    if (n == 14 && memcmp(s, "Array[Integer]", 14) == 0) return PAOT_AI32;
    return -1;
}
