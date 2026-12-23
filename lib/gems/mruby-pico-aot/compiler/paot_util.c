/* Memory, text and places in the source. */
#include <stdarg.h>

#include "paot_int.h"

#define CHUNK_MIN 4096u
#define ALIGN(n) (((n) + 7u) & ~(size_t)7u)

void *paot_new(paot_comp *c, size_t n)
{
    paot_unit *u = c->u;
    paot_chunk *k = u->chunks;
    size_t head = ALIGN(sizeof *k);
    n = ALIGN(n ? n : 1);
    if (!k || k->cap - k->used < n) {
        size_t cap = n > CHUNK_MIN - head ? n : CHUNK_MIN - head;
        k = u->alloc.fn(u->alloc.ud, NULL, head + cap);
        if (!k) longjmp(c->oom, 1);
        k->used = 0;
        k->cap = cap;
        /* a big block goes behind the current chunk, which has room left */
        if (u->chunks && cap == n) {
            k->next = u->chunks->next;
            u->chunks->next = k;
        } else {
            k->next = u->chunks;
            u->chunks = k;
        }
    }
    void *p = (char *)k + head + k->used;
    k->used += n;
    memset(p, 0, n);
    return p;
}

void *paot_grow(paot_comp *c, void *v, int32_t n, int32_t *cap, size_t size)
{
    *cap = *cap ? *cap * 2 : 8;
    void *w = paot_new(c, (size_t)*cap * size);
    if (n) memcpy(w, v, (size_t)n * size);
    return w;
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
    char *s = paot_new(c, n + 1);
    va_start(ap, f);
    vfmt(s, f, ap);
    va_end(ap);
    return s;
}

const char *paot_dup(paot_comp *c, const uint8_t *s, size_t n)
{
    char *p = paot_new(c, n + 1);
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
