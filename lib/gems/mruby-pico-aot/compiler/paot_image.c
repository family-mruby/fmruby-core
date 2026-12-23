/*
 * A whole compiled file without a C compiler: constant arrays, what the
 * backend makes of each method, and the tables of paot_rt.h as a 32-bit CPU
 * lays them out (test/board_run.c looks). Offsets of words that hold an address
 * are listed.
 */
#include "paot_mach.h"


static int32_t here(const paot_img *g) { return 4 * g->n; }

void paot_word(paot_img *g, uint32_t v)
{
    if (g->n / PAOT_PIECE == g->pieces.n) {
        bool was = paot_keep(g->c);
        *PUSH(g->c, g->pieces) = paot_new(g->c, PAOT_PIECE * sizeof v);
        paot_keep_end(g->c, was);
    }
    g->pieces.v[g->n / PAOT_PIECE][g->n % PAOT_PIECE] = v;
    g->n++;
}

void paot_array_word(paot_img *g, int32_t array)
{
    paot_array_ref *r = PUSH_KEPT(g->c, g->refs);
    r->at = g->n;
    r->array = array;
    paot_word(g, 0);
}

/* an address in the image, or NULL for 0: nothing pointed to is there */
static void pointer(paot_img *g, int32_t at)
{
    if (at) *PUSH(g->c, g->relocs) = (uint32_t)here(g);
    paot_word(g, (uint32_t)at);
}

static void bytes(paot_img *g, const uint8_t *p, size_t n)
{
    for (size_t i = 0; i < n; i += 4) {
        uint32_t w = 0;
        for (size_t k = 0; k < 4 && i + k < n; k++) w |= (uint32_t)p[i + k] << (8 * k);
        paot_word(g, w);
    }
}

typedef struct { const char *s; int32_t at; } text_at;

typedef struct {
    paot_img img;
    PAOT_VEC(text_at) texts;
} image;

/* the same text is there once */
static int32_t text(image *m, const char *s)
{
    if (!s) return 0;
    for (int32_t k = 0; k < m->texts.n; k++)
        if (m->texts.v[k].s == s || !strcmp(m->texts.v[k].s, s)) return m->texts.v[k].at;
    text_at *t = PUSH(m->img.c, m->texts);
    t->s = s;
    t->at = here(&m->img);
    bytes(&m->img, (const uint8_t *)s, strlen(s) + 1);
    return t->at;
}

static void constant_arrays(paot_img *g)
{
    paot_unit *u = g->u;
    g->karray = paot_new(g->c, (size_t)u->karrays.n * sizeof *g->karray);
    for (int32_t i = 0; i < u->karrays.n; i++) {
        const paot_karray *k = &u->karrays.v[i];
        if (!k->used) continue;
        int t = paot_elem_type(k->type);
        if (t == PAOT_I64 && g->n % 2) paot_word(g, 0);
        g->karray[i] = here(g);
        for (int32_t j = 0; j < k->n; j++) {
            paot_word(g, (uint32_t)k->v[j].i);        /* the bits of a float too */
            if (t == PAOT_I64) paot_word(g, (uint32_t)(k->v[j].i >> 32));
        }
    }
}

static void one_method(paot_img *g, paot_backend b, paot_func *f)
{
    paot_mach *m = paot_new(g->c, sizeof *m);
    paot_func *w = paot_new(g->c, sizeof *w);
    for (int32_t j = 0; j < f->ins.n; j++)
        if (f->ins.v[j].op == IR_CALL && g->u->funcs[f->ins.v[j].x]->refused)
            paot_refuse(g->c, f->line, paot_fmt(g->c, "it calls %s, which was refused", g->u->funcs[f->ins.v[j].x]->name));
    *w = *f;
    w->regs.v = paot_new(g->c, (size_t)f->regs.n * sizeof *w->regs.v);
    if (f->regs.n) memcpy(w->regs.v, f->regs.v, (size_t)f->regs.n * sizeof *w->regs.v);
    w->regs.cap = f->regs.n;
    w->consts.v = paot_new(g->c, (size_t)f->consts.n * sizeof *w->consts.v);
    if (f->consts.n) memcpy(w->consts.v, f->consts.v, (size_t)f->consts.n * sizeof *w->consts.v);
    w->consts.cap = f->consts.n;
    m->c = g->c;
    m->u = g->u;
    m->f = w;
    paot_share(m);
    b(g, m);
    f->code_at = w->code_at;
    f->code_size = w->code_size;
    f->frame = w->frame;
    f->stack = w->stack;
}

/* False when it was refused; what it had written is cut off */
static bool try_method(paot_img *g, paot_backend b, paot_func *f)
{
    if (setjmp(g->c->refuse)) return false;
    one_method(g, b, f);
    return true;
}

static void methods(paot_img *g, paot_backend b)
{
    for (int32_t i = 0; i < g->u->nfuncs; i++) {
        paot_func *f = g->u->funcs[i];
        int32_t n = g->n;
        g->c->working = true;
        bool made = try_method(g, b, f);
        g->c->working = false;
        if (!made) {
            g->n = n;
            while (g->refs.n && g->refs.v[g->refs.n - 1].at >= n) g->refs.n--;
            f->refused = 1;
            paot_add_note(g->c, g->c->why_line, f->full, g->c->why);
        }
        paot_work_done(g->c);
    }
}

typedef struct { int32_t ivars, methods, n; } class_at;

static void class_tables(image *m, int32_t cls, class_at *at)
{
    paot_img *g = &m->img;
    const paot_unit *u = g->u;
    const paot_cls *k = &u->classes.v[cls];
    int32_t *names = paot_new(g->c, (size_t)k->ivars.n * sizeof *names);
    for (int32_t i = 0; i < k->ivars.n; i++) names[i] = text(m, k->ivars.v[i].name);
    if (k->ivars.n) at->ivars = here(g);
    for (int32_t i = 0; i < k->ivars.n; i++) {
        pointer(g, names[i]);
        paot_word(g, k->ivars.v[i].type);
    }
    typedef struct { int32_t name, params, use; } parts;
    parts *p = paot_new(g->c, (size_t)u->nfuncs * sizeof *p);
    for (int32_t i = 0; i < u->nfuncs; i++) {
        const paot_func *f = u->funcs[i];
        if (f->cls != cls || f->refused) continue;
        at->n++;
        p[i].name = text(m, f->name);
        uint8_t *use = paot_new(g->c, (size_t)k->ivars.n + 1);
        for (int32_t j = 0; j < k->ivars.n && j < f->nivar_use; j++) use[j] = f->ivar_use[j];
        p[i].use = here(g);
        bytes(g, use, (size_t)k->ivars.n + 1);
        int32_t *q = paot_new(g->c, (size_t)f->nparams * sizeof *q);
        for (int32_t j = 0; j < f->nparams; j++) q[j] = text(m, f->params[j].name);
        if (f->nparams) p[i].params = here(g);
        for (int32_t j = 0; j < f->nparams; j++) {
            pointer(g, q[j]);
            paot_word(g, f->params[j].type | (uint32_t)(PAOT_V_READ | (f->params[j].written ? PAOT_V_WRITE : 0)) << 8);
        }
    }
    if (at->n) at->methods = here(g);
    for (int32_t i = 0; i < u->nfuncs; i++) {
        const paot_func *f = u->funcs[i];
        if (f->cls != cls || f->refused) continue;
        pointer(g, p[i].name);
        *PUSH(g->c, g->relocs) = (uint32_t)here(g);
        paot_word(g, (uint32_t)f->code_at);           /* may be 0, the start of the image */
        pointer(g, p[i].params);
        pointer(g, p[i].use);
        paot_word(g, (uint32_t)f->nparams | (uint32_t)f->ret << 8);
    }
}

/* Returns the offset of the paot_unit_desc */
static int32_t tables(image *m)
{
    paot_img *g = &m->img;
    const paot_unit *u = g->u;
    class_at *k = paot_new(g->c, (size_t)u->classes.n * sizeof *k);
    for (int32_t i = 0; i < u->classes.n; i++) class_tables(m, i, &k[i]);
    int32_t *names = paot_new(g->c, (size_t)(u->classes.n + 2 * u->sites.n) * sizeof *names);
    int32_t *sn = names + u->classes.n;
    for (int32_t i = 0; i < u->classes.n; i++) names[i] = text(m, u->classes.v[i].name);
    for (int32_t i = 0; i < u->sites.n; i++) {
        sn[2 * i] = text(m, u->sites.v[i].method ? u->sites.v[i].method : "");
        sn[2 * i + 1] = text(m, u->sites.v[i].name);
    }
    int32_t classes = here(g);
    for (int32_t i = 0; i < u->classes.n; i++) {
        pointer(g, names[i]);
        pointer(g, k[i].ivars);
        pointer(g, k[i].methods);
        paot_word(g, (uint32_t)u->classes.v[i].ivars.n);
        paot_word(g, (uint32_t)k[i].n);
    }
    int32_t sites = here(g);
    for (int32_t i = 0; i < u->sites.n; i++) {
        const paot_site *t = &u->sites.v[i];
        pointer(g, sn[2 * i]);
        pointer(g, sn[2 * i + 1]);
        paot_word(g, (uint32_t)t->line);
        paot_word(g, t->err | (uint32_t)t->type << 8 | (uint32_t)t->where << 16);
    }
    int32_t unit = here(g);
    pointer(g, classes);
    pointer(g, sites);
    paot_word(g, (uint32_t)u->classes.n);
    paot_word(g, (uint32_t)u->sites.n);
    return unit;
}

static void write_words(const uint32_t *v, int32_t n, paot_write w, void *ud)
{
    for (int32_t i = 0; i < n; i++) {
        char b[4] = { (char)v[i], (char)(v[i] >> 8), (char)(v[i] >> 16), (char)(v[i] >> 24) };
        w(ud, b, 4);
    }
}

/* apart: a CPU that runs code at another address than it reads data at. All
 * code comes first then, and the first word says how much that is */
static paot_status emit(paot_comp *c, paot_backend b, bool apart, paot_write w, void *ud)
{
    if (setjmp(c->oom)) {
        paot_work_done(c);
        return PAOT_C_NOMEM;
    }
    image *m = paot_new(c, sizeof *m);
    m->img.c = c;
    m->img.u = c->u;
    paot_word(&m->img, 0);            /* so that no offset is 0 */
    if (!apart) constant_arrays(&m->img);
    methods(&m->img, b);
    if (apart) {
        m->img.pieces.v[0][0] = (uint32_t)here(&m->img);
        constant_arrays(&m->img);
        for (int32_t i = 0; i < m->img.refs.n; i++) {
            const paot_array_ref *r = &m->img.refs.v[i];
            m->img.pieces.v[r->at / PAOT_PIECE][r->at % PAOT_PIECE] = (uint32_t)m->img.karray[r->array];
            *PUSH(c, m->img.relocs) = 4u * (uint32_t)r->at;
        }
    }
    paot_sort_notes(c->u);
    int32_t unit = tables(m);
    while (m->img.n % 4) paot_word(&m->img, 0);
    const uint32_t head[3] = { (uint32_t)m->img.relocs.n, (uint32_t)here(&m->img), (uint32_t)unit };
    write_words(head, 3, w, ud);
    write_words(m->img.relocs.v, m->img.relocs.n, w, ud);
    for (int32_t i = 0; i < m->img.n; i += PAOT_PIECE)
        write_words(m->img.pieces.v[i / PAOT_PIECE], m->img.n - i < PAOT_PIECE ? m->img.n - i : PAOT_PIECE, w, ud);
    return PAOT_C_OK;
}

static paot_status emit_with(paot_unit *u, paot_backend b, bool apart, unsigned flags, paot_write w, void *ud)
{
    paot_comp *c = u->alloc.fn(u->alloc.ud, NULL, sizeof *c);
    if (!c) return PAOT_C_NOMEM;
    memset(c, 0, sizeof *c);
    c->u = u;
    c->flags = flags;
    paot_status s = emit(c, b, apart, w, ud);
    u->alloc.fn(u->alloc.ud, c, 0);
    return s;
}

/* a board has the one for its own CPU */
#ifndef __XTENSA__
paot_status paot_emit_rv32(paot_unit *u, unsigned flags, paot_write w, void *ud) { return emit_with(u, paot_rv32, false, flags, w, ud); }
#endif
#ifndef __riscv
paot_status paot_emit_xtensa(paot_unit *u, unsigned flags, paot_write w, void *ud) { return emit_with(u, paot_xtensa, true, flags, w, ud); }
#endif

const char *paot_unit_method(const paot_unit *u, int32_t k, int32_t *code, int32_t *stack)
{
    const paot_func *f = u->funcs[k];
    *code = f->code_size;
    *stack = f->stack;
    return f->refused ? NULL : f->full;
}
