/* Registers, the frame, labels, and calls of the firmware's functions. */
#include "paot_rv32.h"

static const uint8_t INTS[] = {
    17, 16, 15, 14, 13, 12, 11, 10, 28, 29, 30, 31,          /* a7..a0, t3..t6 */
    8, 9, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27             /* s0..s11 */
};
#define F(r) (PG_FLOAT + (r))
static const uint8_t FLOATS[] = {
    F(17), F(16), F(15), F(14), F(13), F(12), F(11), F(10),  /* fa7..fa0 */
    F(2), F(3), F(4), F(5), F(6), F(7), F(28), F(29), F(30), F(31),      /* ft2..ft11 */
    F(8), F(9), F(18), F(19), F(20), F(21), F(22), F(23), F(24), F(25), F(26), F(27)     /* fs0..fs11 */
};
#undef F

/* Which instructions call one of the firmware's functions */
static int calls(const paot_func *f, const paot_ins *i)
{
    switch (i->op) {
    case IR_FMOD: return PAOT_CALLS;
    case IR_LD: return f->arefs.v[i->x].type == PAOT_AF32 && f->arefs.v[i->x].kind != AR_CONST ? PAOT_CALLS : 0;
    case IR_ST: return f->arefs.v[i->x].type == PAOT_AF32 && !(i->b & PAOT_K) ? PAOT_CALLS : 0;
    case IR_DIV: case IR_MOD: case IR_DIVT: case IR_MULT: case IR_I2F: return i->w == PAOT_I64 ? PAOT_MAY_CALL : 0;
    case IR_SHLT: case IR_SHRT: case IR_F2I: return PAOT_MAY_CALL;
    default: return 0;
    }
}

const paot_regset paot_rv32_regs = {
    { INTS, FLOATS }, { sizeof INTS, sizeof FLOATS },
    0x0ffc0300ull << PG_FLOAT | 0x0ffc0300u,                 /* 8, 9, 18..27 of both */
    calls
};

/* ---- registers and memory ------------------------------------------------ */

void pg_ins(gen *o, uint32_t w) { *PUSH(o->c, o->code) = w; }

int pg_to(gen *o, int rd)
{
    o->used |= 1ull << rd;
    return rd;
}

void pg_const(gen *o, int rd, int32_t v)
{
    pg_to(o, rd);
    if (rv_fits12(v)) {
        pg_ins(o, rv_addi(rd, ZERO, v));
        return;
    }
    pg_ins(o, rv_lui(rd, (uint32_t)v + 0x800));
    int32_t low = (int32_t)((uint32_t)v << 20) >> 20;
    if (low) pg_ins(o, rv_addi(rd, rd, low));
}

void pg_move(gen *o, int rd, int rs)
{
    if (rd != rs) pg_ins(o, rv_addi(pg_to(o, rd), rs, 0));
}

int pg_rd(gen *o, word w, int t)
{
    int r = ZERO;
    if (w.kind == W_CONST) {
        if (w.v == 0) return ZERO;
        pg_const(o, t, w.v);
        return t;
    }
    if (w.kind == W_REG) {
        r = w.reg;
    } else {
        pg_ins(o, rv_lw(pg_to(o, t), w.v, SP));
        r = t;
    }
    if (!w.sign) return r;
    pg_ins(o, rv_srai(pg_to(o, t), r, 31));
    return t;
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

int pg_dest(gen *o, int32_t d, int part, uint32_t not_yet, int t)
{
    if (!pg_need(o, d, part)) return pg_to(o, t);
    int p = o->m->place[o->m->cell[d] + (part == PAOT_HI)];
    return pg_to(o, p < PAOT_IN_FRAME && !(not_yet >> p & 1) ? p : t);
}

void pg_keep(gen *o, int32_t d, int part, int r)
{
    if (!pg_need(o, d, part)) return;
    int p = o->m->place[o->m->cell[d] + (part == PAOT_HI)];
    if (p >= PAOT_IN_FRAME) pg_ins(o, rv_sw(r, pg_frame_at(o, p), SP));
    else pg_move(o, p, r);
}

void pg_keep_int(gen *o, int32_t d, int r, bool sign)
{
    if (pg_need(o, d, PAOT_HI)) {
        if (o->m->place[o->m->cell[d] + 1] == r) {
            pg_move(o, pg_to(o, T2), r);
            r = T2;
        }
        if (sign) {
            int h = pg_dest(o, d, PAOT_HI, 1u << r, T3);
            pg_ins(o, rv_srai(h, r, 31));
            pg_keep(o, d, PAOT_HI, h);
        } else {
            pg_keep(o, d, PAOT_HI, ZERO);
        }
    }
    pg_keep(o, d, PAOT_LO, r);
}

/* ---- float registers ----------------------------------------------------- */

int pg_fto(gen *o, int r)
{
    o->used |= 1ull << (PG_FLOAT + r);
    return r;
}

void pg_fmove(gen *o, int d, int s)
{
    if (d != s) pg_ins(o, rv_fsgnj_s(pg_fto(o, d), s, s));
}

int pg_frd(gen *o, paot_opnd a, int t)
{
    word w = pg_is_const(a) ? pg_k((int32_t)pg_const_of(o, a)) : pg_cell(o, o->m->cell[a]);
    if (w.kind == W_REG) return w.reg;
    if (w.kind == W_FRAME) pg_ins(o, rv_flw(pg_fto(o, t), w.v, SP));
    else pg_ins(o, rv_fmv_w_x(pg_fto(o, t), pg_rd(o, w, T3)));
    return t;
}

int pg_fdest(gen *o, int32_t d, int t)
{
    int p = pg_need(o, d, PAOT_LO) ? o->m->place[o->m->cell[d]] : PAOT_IN_FRAME;
    return pg_fto(o, p < PAOT_IN_FRAME ? p - PG_FLOAT : t);
}

void pg_fkeep(gen *o, int32_t d, int r)
{
    if (!pg_need(o, d, PAOT_LO)) return;
    int p = o->m->place[o->m->cell[d]];
    if (p >= PAOT_IN_FRAME) pg_ins(o, rv_fsw(r, pg_frame_at(o, p), SP));
    else pg_fmove(o, p - PG_FLOAT, r);
}

/* ---- labels -------------------------------------------------------------- */

int32_t pg_label(gen *o)
{
    *PUSH(o->c, o->labels) = -1;
    return o->labels.n - 1;
}

void pg_fix(gen *o, fixkind k, int32_t label)
{
    fix *x = PUSH(o->c, o->fixes);
    x->at = o->code.n;
    x->label = label;
    x->kind = (uint8_t)k;
}

void pg_jump(gen *o, int32_t label)
{
    pg_fix(o, FIX_JUMP, label);
    pg_ins(o, 0);
}

void pg_branch(gen *o, uint32_t f3, int a, int b, int32_t label)
{
    pg_fix(o, FIX_BRANCH, label);
    pg_ins(o, rv_branch(f3, a, b, 0));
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

/* ---- the firmware's functions -------------------------------------------- */

/* Registers a call may lose that are needed after this instruction, but d's */
static uint64_t in_danger(const gen *o, bool floats)
{
    const paot_mach *m = o->m;
    const paot_ins *i = &o->f->ins.v[o->i];
    int32_t d = i->d < 0 ? -1 : m->cell[i->d], wide = i->d >= 0 && o->f->regs.v[i->d].type == PAOT_I64;
    uint64_t r = 0;
    for (int32_t c = 0; c < m->ncells; c++) {
        if ((c >= d && c <= d + wide) || m->place[c] < 0 || m->place[c] >= (floats ? PAOT_IN_FRAME : PG_FLOAT)) continue;
        if (paot_live_at(m, c, o->i)) r |= 1ull << m->place[c];
    }
    return r & ~paot_rv32_regs.kept;
}

int pg_save_words(gen *o)
{
    int n = 0;
    for (uint64_t r = in_danger(o, true); r; r &= r - 1) n++;
    return n;
}

void pg_save(gen *o, bool floats, bool back)
{
    uint64_t v = in_danger(o, floats);
    int32_t at = 16;
    for (int r = 0; r < PAOT_IN_FRAME; r++) {
        if (!(v >> r & 1)) continue;
        int f = r - PG_FLOAT;
        if (back) pg_ins(o, f >= 0 ? rv_flw(f, at, SP) : rv_lw(r, at, SP));
        else pg_ins(o, f >= 0 ? rv_fsw(f, at, SP) : rv_sw(r, at, SP));
        at += 4;
    }
}

void pg_find_fn(gen *o, int fn)
{
    int t = pg_rd(o, pg_low(o, (paot_opnd)o->m->fns), T3);
    pg_ins(o, rv_lw(pg_to(o, T3), 4 * fn, t));
}

void pg_call_fn(gen *o) { pg_ins(o, rv_jalr(pg_to(o, RA), 0, T3)); }

void pg_two_wide(gen *o, paot_opnd a, paot_opnd b)
{
    pg_ins(o, rv_sw(pg_rd(o, pg_low(o, a), T0), 0, SP));
    pg_ins(o, rv_sw(pg_rd(o, pg_high(o, a), T0), 4, SP));
    pg_ins(o, rv_sw(pg_rd(o, pg_low(o, b), T0), 8, SP));
    pg_ins(o, rv_sw(pg_rd(o, pg_high(o, b), T0), 12, SP));
    for (int r = 0; r < 4; r++) pg_ins(o, rv_lw(pg_to(o, A0 + r), 4 * r, SP));
}
