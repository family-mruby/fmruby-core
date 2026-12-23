/* Places, labels and stubs, for every backend that writes machine code. */
#include "paot_gen.h"

void pg_ins(gen *o, uint32_t w) { *PUSH(o->c, o->code) = w; }

int pg_to(gen *o, int rd)
{
    o->used |= 1ull << rd;
    return rd;
}

int pg_fto(gen *o, int r)
{
    o->used |= 1ull << (PG_FLOAT + r);
    return r;
}

word pg_cell(const gen *o, int32_t c)
{
    word w = { W_REG, 0, 0, 0 };
    int p = o->m->place[c];
    if (p == PAOT_NO_PLACE) return pg_k(0);
    if (p >= PAOT_IN_FRAME) {
        w.kind = W_FRAME;
        w.v = pg_frame_at(o, p);
    } else {
        w.reg = (uint8_t)(p % PG_FLOAT);
    }
    return w;
}

word pg_low(const gen *o, paot_opnd a)
{
    return pg_is_const(a) ? pg_k((int32_t)pg_const_of(o, a)) : pg_cell(o, o->m->cell[a]);
}

word pg_high(const gen *o, paot_opnd a)
{
    if (pg_is_const(a)) return pg_k((int32_t)(pg_const_of(o, a) >> 32));
    int t = o->f->regs.v[a].type;
    if (t == PAOT_I64) return pg_cell(o, o->m->cell[a] + 1);
    if (t != PAOT_I32) return pg_k(0);
    word w = pg_low(o, a);
    if (w.kind == W_CONST) return pg_k(0);
    w.sign = 1;
    return w;
}

bool pg_is_float(const gen *o, paot_opnd a)
{
    return pg_is_const(a) ? o->f->consts.v[a & ~PAOT_K].is_float : o->f->regs.v[a].type == PAOT_F32;
}

int pg_one_word(const gen *o, paot_opnd a)
{
    if (pg_is_const(a)) {
        int64_t v = pg_const_of(o, a);
        return v == (int32_t)v ? 1 : v == (int64_t)(uint32_t)v ? 2 : 0;
    }
    int t = o->f->regs.v[a].type;
    return t == PAOT_I32 ? 1 : t == PAOT_I64 ? 0 : 2;
}

paot_cc pg_opposite(paot_cc cc)
{
    static const uint8_t t[] = { CC_NE, CC_EQ, CC_GE, CC_GT, CC_LE, CC_LT };
    return (paot_cc)t[cc];
}

int32_t pg_label(gen *o)
{
    *PUSH(o->c, o->labels) = -1;
    return o->labels.n - 1;
}

void pg_fix(gen *o, int kind, int32_t label)
{
    fix *x = PUSH(o->c, o->fixes);
    x->at = o->code.n;
    x->label = label;
    x->kind = (uint8_t)kind;
}

int32_t pg_stub(gen *o, skind kind, int32_t site, paot_opnd a, int off, int lo, int hi)
{
    if (kind <= S_STOP) {
        for (int32_t k = 0; k < o->stubs.n; k++) {
            const stub *t = &o->stubs.v[k];
            if (t->kind == kind && t->site == site && t->a == a && t->off == off && t->lo == lo && t->hi == hi) return t->label;
        }
    }
    int32_t l = pg_label(o);
    stub *t = PUSH(o->c, o->stubs);
    t->label = l;
    t->back = -1;
    t->ins = o->i;
    t->site = site;
    t->a = a;
    t->off = (int16_t)off;
    t->kind = (uint8_t)kind;
    t->lo = (uint8_t)lo;
    t->hi = (uint8_t)hi;
    return l;
}

int32_t pg_stub_back(gen *o, skind kind, int32_t site, paot_opnd a)
{
    int32_t l = pg_stub(o, kind, site, a, 0, 0, 0), b = pg_label(o);
    o->stubs.v[o->stubs.n - 1].back = b;
    return l;
}

void pg_back_here(gen *o, int32_t l)
{
    for (int32_t k = o->stubs.n - 1; k >= 0; k--) {
        if (o->stubs.v[k].label != l) continue;
        pg_place(o, o->stubs.v[k].back);
        return;
    }
}

bool pg_is_next(const gen *o, int32_t k)
{
    const paot_ins *v = o->f->ins.v;
    int32_t j = o->i + 1;
    while (j < k && (v[j].op == IR_LABEL || v[j].op == IR_NOP)) j++;
    return j == k;
}

const paot_ins *pg_loop_test(const gen *o, int32_t x, int32_t *in)
{
    int32_t at = o->m->at[x], k = at + 1;
    const paot_ins *v = o->f->ins.v;
    while (k < o->f->ins.n && v[k].op == IR_NOP) k++;
    if (at > o->i || k >= o->i || (v[k].op != IR_BCT && v[k].op != IR_BCF)) return NULL;
    *in = k + 1;
    return &v[k];
}

uint64_t pg_in_danger(const gen *o, bool floats)
{
    const paot_mach *m = o->m;
    const paot_ins *i = &o->f->ins.v[o->i];
    int32_t d = i->d < 0 ? -1 : m->cell[i->d], wide = i->d >= 0 && o->f->regs.v[i->d].type == PAOT_I64;
    uint64_t r = 0;
    for (int32_t c = 0; c < m->ncells; c++) {
        if ((c >= d && c <= d + wide) || m->place[c] < 0 || m->place[c] >= (floats ? PAOT_IN_FRAME : PG_FLOAT)) continue;
        if (paot_live_at(m, c, o->i)) r |= 1ull << m->place[c];
    }
    return r & ~m->set->kept;
}

int pg_save_words(gen *o)
{
    int n = 0;
    for (uint64_t r = pg_in_danger(o, true); r; r &= r - 1) n++;
    return n;
}
