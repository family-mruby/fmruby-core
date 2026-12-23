/* Registers, the frame, branches, and calls of the firmware's functions. */
#include "paot_xtensa.h"

#define F(r) (PG_FLOAT + (r))
/* first those a call loses: whoever lives across one finds the others free */
static const uint8_t INTS[] = { 15, 14, 13, 12, 2, 3, 4, 5, 6, 7 };
static const uint8_t FLOATS[] = { F(0), F(1), F(2), F(3), F(4), F(5), F(6), F(7), F(8), F(9), F(10), F(11), F(12), F(13) };
#undef F

/* Which instructions call one of the firmware's functions */
static int calls(const paot_func *f, const paot_ins *i)
{
    switch (i->op) {
    case IR_FMOD: case IR_FDIV: case IR_SQRT: return PAOT_CALLS;
    case IR_LD: return f->arefs.v[i->x].type == PAOT_AF32 && f->arefs.v[i->x].kind != AR_CONST ? PAOT_CALLS : 0;
    case IR_ST: return f->arefs.v[i->x].type == PAOT_AF32 && !(i->b & PAOT_K) ? PAOT_CALLS : 0;
    case IR_DIV: case IR_MOD: case IR_DIVT: case IR_MULT: case IR_I2F: return i->w == PAOT_I64 ? PAOT_MAY_CALL : 0;
    case IR_SHLT: case IR_SHRT: case IR_F2I: return PAOT_MAY_CALL;
    default: return 0;
    }
}

const paot_regset paot_xtensa_regs = { { INTS, FLOATS }, { sizeof INTS, sizeof FLOATS }, 0xfc, calls };

/* ---- registers and memory ------------------------------------------------ */

void xg_ins(gen *o, uint32_t w) { pg_ins(o, xt_short(w)); }

void xg_const(gen *o, int r, int32_t v)
{
    if (xt_movi_fits(v)) {
        xg_ins(o, xt_movi(r, v));
        return;
    }
    pg_fix(o, FIX_WORD, v);
    pg_ins(o, xt_l32r(r, 0));
}

void xg_move(gen *o, int d, int s)
{
    if (d != s) xg_ins(o, xt_or(d, s, s));
}

void xg_add(gen *o, int d, int s, int32_t v)
{
    int32_t low = (int32_t)((uint32_t)v << 24) >> 24;
    if (v != low) {
        xg_ins(o, xt_addmi(d, s, v - low));
        s = d;
    }
    if (low) xg_ins(o, xt_addi(d, s, low));
    else xg_move(o, d, s);
}

/* The register the word at SP + at was written from just now, or -1 */
static int just_stored(const gen *o, int32_t at)
{
    if (o->code.n == 0 || o->placed == o->code.n) return -1;
    uint32_t last = o->code.v[o->code.n - 1];
    for (int r = 2; r < 16; r++)
        if (last == xt_short(xt_s32i(r, SP, at))) return r;
    return -1;
}

int xg_rd(gen *o, word w, int t)
{
    int r = t;
    if (w.kind == W_CONST) {
        xg_const(o, t, w.v);
        return t;
    }
    if (w.kind == W_REG) r = w.reg;
    else if ((r = just_stored(o, w.v)) < 0) xg_ins(o, xt_l32i(r = t, SP, w.v));
    else if (!w.sign) xg_move(o, t, r), r = t;
    if (!w.sign) return r;
    xg_ins(o, xt_srai(t, r, 31));
    return t;
}

int xg_dest(gen *o, int32_t d, int part, uint32_t not_yet, int t)
{
    if (!pg_need(o, d, part)) return t;
    int p = o->m->place[o->m->cell[d] + (part == PAOT_HI)];
    return p < PAOT_IN_FRAME && !(not_yet >> p & 1) ? p : t;
}

void xg_keep(gen *o, int32_t d, int part, int r)
{
    if (!pg_need(o, d, part)) return;
    int p = o->m->place[o->m->cell[d] + (part == PAOT_HI)];
    if (p >= PAOT_IN_FRAME) xg_ins(o, xt_s32i(r, SP, pg_frame_at(o, p)));
    else xg_move(o, p, r);
}

void xg_keep_const(gen *o, int32_t d, int part, int32_t v, int t)
{
    if (!pg_need(o, d, part)) return;
    int r = xg_dest(o, d, part, 0, t);
    xg_const(o, r, v);
    xg_keep(o, d, part, r);
}

void xg_keep_int(gen *o, int32_t d, int r, bool sign)
{
    if (pg_need(o, d, PAOT_HI)) {
        if (o->m->place[o->m->cell[d] + 1] == r) {
            xg_move(o, T2, r);
            r = T2;
        }
        if (sign) {
            int h = xg_dest(o, d, PAOT_HI, 1u << r, T3);
            xg_ins(o, xt_srai(h, r, 31));
            xg_keep(o, d, PAOT_HI, h);
        } else {
            xg_keep_const(o, d, PAOT_HI, 0, T3);
        }
    }
    xg_keep(o, d, PAOT_LO, r);
}

int xg_base(gen *o, int p, int32_t *off, int last, int t)
{
    if (*off >= 0 && *off + last <= 1020) return p;
    if (*off < -32768 || *off > 32000) paot_refuse(o->c, o->f->line, "it has too many instance variables for this CPU's code");
    int32_t far = *off >= -128 && *off < 0 ? *off : *off & ~255;
    xg_add(o, t, p, far);
    *off -= far;
    return t;
}

/* ---- float registers ----------------------------------------------------- */

void xg_fmove(gen *o, int d, int s)
{
    if (d != s) xg_ins(o, xt_mov_s(d, s));
}

int xg_frd(gen *o, paot_opnd a, int t)
{
    word w = pg_is_const(a) ? pg_k((int32_t)pg_const_of(o, a)) : pg_cell(o, o->m->cell[a]);
    if (w.kind == W_REG) return w.reg;
    if (w.kind == W_FRAME) {
        xg_ins(o, xt_lsi(t, SP, w.v));
        return t;
    }
    static const uint32_t ready[] = { 0, 0x3f800000, 0x40000000, 0x3f000000 };        /* 0, 1, 2, 0.5 */
    for (int k = 0; k < 4; k++) {
        if ((uint32_t)w.v != ready[k]) continue;
        xg_ins(o, xt_const_s(t, k));
        return t;
    }
    xg_ins(o, xt_wfr(t, xg_rd(o, w, T3)));
    return t;
}

int xg_fdest(gen *o, int32_t d, int t)
{
    int p = pg_need(o, d, PAOT_LO) ? o->m->place[o->m->cell[d]] : PAOT_IN_FRAME;
    return p < PAOT_IN_FRAME ? p - PG_FLOAT : t;
}

void xg_fkeep(gen *o, int32_t d, int r)
{
    if (!pg_need(o, d, PAOT_LO)) return;
    int p = o->m->place[o->m->cell[d]];
    if (p >= PAOT_IN_FRAME) xg_ins(o, xt_ssi(r, SP, pg_frame_at(o, p)));
    else xg_fmove(o, p - PG_FLOAT, r);
}

/* ---- branches ------------------------------------------------------------ */

void xg_jump(gen *o, int32_t label)
{
    pg_fix(o, FIX_JUMP, label);
    pg_ins(o, xt_j(0));
}

void xg_near(gen *o, uint32_t w, int32_t label)
{
    pg_fix(o, FIX_NEAR, label);
    pg_ins(o, w);
}

void xg_zero(gen *o, uint32_t w, int32_t label)
{
    pg_fix(o, FIX_ZERO, label);
    pg_ins(o, w);
}

void xg_unless_same(gen *o, int a, int b, int t, int32_t label)
{
    xg_ins(o, xt_xor(t, a, b));
    xg_zero(o, xt_bnez(t, 0), label);
}

void xg_unless(gen *o, int r, int32_t v, int t, int32_t label)
{
    if (v) {
        xg_ins(o, xt_addi(t, r, -v));
        r = t;
    }
    xg_zero(o, xt_bnez(r, 0), label);
}

/* ---- the firmware's functions -------------------------------------------- */

void xg_save(gen *o, bool floats, bool back)
{
    uint64_t v = pg_in_danger(o, floats);
    int32_t at = 16;
    for (int r = 0; r < PAOT_IN_FRAME; r++) {
        if (!(v >> r & 1)) continue;
        int f = r - PG_FLOAT;
        if (back) xg_ins(o, f >= 0 ? xt_lsi(f, SP, at) : xt_l32i(r, SP, at));
        else xg_ins(o, f >= 0 ? xt_ssi(f, SP, at) : xt_s32i(r, SP, at));
        at += 4;
    }
}

void xg_find_fn(gen *o, int fn)
{
    int t = xg_rd(o, pg_low(o, (paot_opnd)o->m->fns), T3);
    xg_ins(o, xt_l32i(T3, t, 4 * fn));
}

void xg_call_fn(gen *o) { pg_ins(o, xt_callx8(T3)); }

void xg_two_wide(gen *o, paot_opnd a, paot_opnd b)
{
    xg_ins(o, xt_s32i(xg_rd(o, pg_low(o, a), T0), SP, 0));
    xg_ins(o, xt_s32i(xg_rd(o, pg_high(o, a), T0), SP, 4));
    xg_ins(o, xt_s32i(xg_rd(o, pg_low(o, b), T0), SP, 8));
    xg_ins(o, xt_s32i(xg_rd(o, pg_high(o, b), T0), SP, 12));
    for (int r = 0; r < 4; r++) xg_ins(o, xt_l32i(T1 + r, SP, 4 * r));
}
