/* float32. The CPU has single precision only: what needs double or int64 is
 * done by the firmware's functions. */
#include "paot_rv32.h"

/* d (an integer register) = a cc b, or the opposite of it (*negated) */
int pg_fcompare(gen *o, paot_cc cc, paot_opnd a, paot_opnd b, int d, bool *negated)
{
    bool swap = cc == CC_GT || cc == CC_GE;
    int x = pg_frd(o, swap ? b : a, FT0), y = pg_frd(o, swap ? a : b, FT1);
    *negated = cc == CC_NE;
    pg_to(o, d);
    if (cc == CC_EQ || cc == CC_NE) pg_ins(o, rv_feq_s(d, x, y));
    else pg_ins(o, cc == CC_LT || cc == CC_GT ? rv_flt_s(d, x, y) : rv_fle_s(d, x, y));
    return d;
}

/* An instruction whose operands and result are float32 */
void pg_float(gen *o, const paot_ins *i)
{
    int x = pg_frd(o, i->a, FT0);
    if (i->op == IR_FMOD) {
        pg_fmove(o, FT1, pg_frd(o, i->b, FT1));  /* fa0, fa1 may be the other way round */
        pg_fmove(o, FT0, x);
        pg_find_fn(o, FN_FMOD32);
        pg_fmove(o, FA0, FT0);
        pg_fmove(o, FA1, FT1);
        pg_call_fn(o);
        pg_fkeep(o, i->d, FA0);
        return;
    }
    if (i->op == IR_SQRT) {
        pg_ins(o, rv_fmv_w_x(pg_fto(o, FT1), ZERO));
        pg_ins(o, rv_flt_s(pg_to(o, T0), x, FT1));
        pg_branch(o, BNE, T0, ZERO, pg_fail_zero(o, i->site));
    }
    bool two = i->op >= IR_FADD && i->op <= IR_FDIV;
    int y = two ? pg_frd(o, i->b, FT1) : x, d = pg_fdest(o, i->d, FT0);
    switch (i->op) {
    case IR_FADD: pg_ins(o, rv_fadd_s(d, x, y)); break;
    case IR_FSUB: pg_ins(o, rv_fsub_s(d, x, y)); break;
    case IR_FMUL: pg_ins(o, rv_fmul_s(d, x, y)); break;
    case IR_FDIV: pg_ins(o, rv_fdiv_s(d, x, y)); break;
    case IR_FNEG: pg_ins(o, rv_fsgnjn_s(d, x, x)); break;
    case IR_FABS: pg_ins(o, rv_fsgnjx_s(d, x, x)); break;
    case IR_SQRT: pg_ins(o, rv_fsqrt_s(d, x)); break;
    default: pg_fmove(o, d, x); break;           /* IR_MOV */
    }
    pg_fkeep(o, i->d, d);
}

void pg_int_to_float(gen *o, const paot_ins *i)
{
    int32_t slow = -1;
    int l = pg_rd(o, pg_low(o, i->a), T0);
    if (i->w == PAOT_I64) {
        slow = pg_stub_back(o, S_WIDE, 0, 0);
        int h = pg_rd(o, pg_high(o, i->a), T1);
        pg_ins(o, rv_srai(pg_to(o, T2), l, 31));
        pg_branch(o, BNE, T2, h, slow);
    }
    int d = pg_fdest(o, i->d, FT0);
    pg_ins(o, i->w == PAOT_U32 ? rv_fcvt_s_wu(d, l) : rv_fcvt_s_w(d, l));
    pg_fkeep(o, i->d, d);
    if (slow >= 0) pg_back_here(o, slow);
}

/* The CPU gives the nearest int32 for what is none, NaN too: those go the
 * other way, with a true -2^31 among them */
void pg_float_to_int(gen *o, const paot_ins *i)
{
    int32_t slow = pg_stub_back(o, S_WIDE, i->site, 0);
    pg_ins(o, rv_fcvt_w_s(pg_to(o, T0), pg_frd(o, i->a, FT0)));
    pg_ins(o, rv_srai(pg_to(o, T1), T0, 31));
    pg_ins(o, rv_xor(T1, T1, T0));
    pg_ins(o, rv_addi(T1, T1, 1));
    pg_branch(o, BLT, T1, ZERO, slow);
    pg_keep_int(o, i->d, T0, true);
    pg_back_here(o, slow);
}

/* a0, a1 = the 64 bits at p + off, and the function called */
static void convert_element(gen *o, int p, int32_t off, int fn)
{
    pg_find_fn(o, fn);
    if (p == A0) {
        pg_ins(o, rv_lw(pg_to(o, A1), off + 4, p));
        pg_ins(o, rv_lw(pg_to(o, A0), off, p));
    } else {
        pg_ins(o, rv_lw(pg_to(o, A0), off, p));
        pg_ins(o, rv_lw(pg_to(o, A1), off + 4, p));
    }
    pg_call_fn(o);
}

void pg_load_float(gen *o, const paot_ins *i)
{
    int p = pg_rd(o, pg_low(o, i->a), T0);
    if (o->f->arefs.v[i->x].kind == AR_CONST) {
        int d = pg_fdest(o, i->d, FT0);
        pg_ins(o, rv_flw(d, i->off, p));
        pg_fkeep(o, i->d, d);
        return;
    }
    int32_t other = pg_stub_back(o, S_ELEM, i->site, i->b);
    pg_ins(o, rv_lw(pg_to(o, T1), i->off + VAL_TT, p));
    pg_ins(o, rv_addi(T1, T1, -PAOT_TT_FLOAT));
    pg_branch(o, BNE, T1, ZERO, other);
    convert_element(o, p, i->off, FN_F64_TO_F32);
    pg_back_here(o, other);
    pg_fkeep(o, i->d, FA0);
}

void pg_store_float(gen *o, const paot_ins *i)
{
    int p = pg_rd(o, pg_low(o, i->a), T0);
    if (pg_is_const(i->b)) {
        union { double d; uint64_t u; } v;
        v.d = o->f->consts.v[i->b & ~PAOT_K].v.f;
        pg_ins(o, rv_sw(pg_rd(o, pg_k((int32_t)v.u), T1), i->off, p));
        pg_ins(o, rv_sw(pg_rd(o, pg_k((int32_t)(v.u >> 32)), T1), i->off + 4, p));
    } else {
        bool stays = paot_rv32_regs.kept >> p & 1;
        if (!stays) pg_ins(o, rv_sw(p, 0, SP));
        int x = pg_frd(o, i->b, FA0);
        pg_find_fn(o, FN_F32_TO_F64);
        pg_fmove(o, FA0, x);
        pg_call_fn(o);
        if (!stays) {
            pg_ins(o, rv_lw(pg_to(o, T0), 0, SP));
            p = T0;
        }
        pg_ins(o, rv_sw(pg_to(o, A0), i->off, p));
        pg_ins(o, rv_sw(pg_to(o, A1), i->off + 4, p));
    }
    pg_const(o, T2, PAOT_TT_FLOAT);
    pg_ins(o, rv_sw(T2, i->off + VAL_TT, p));
}

/* ---- the ways seldom taken ----------------------------------------------- */

static void wide_to_float(gen *o, const paot_ins *i)
{
    pg_save(o, true, false);
    int l = pg_rd(o, pg_low(o, i->a), T0), h = pg_rd(o, pg_high(o, i->a), T1);
    pg_move(o, T1, h);
    pg_move(o, T0, l);
    pg_find_fn(o, FN_I64_TO_F32);
    pg_move(o, A0, T0);
    pg_move(o, A1, T1);
    pg_call_fn(o);
    pg_fmove(o, FT0, FA0);
    pg_save(o, true, true);
    pg_fkeep(o, i->d, FT0);
}

static void float_to_wide(gen *o, const paot_ins *i)
{
    int x = pg_frd(o, i->a, FT0);
    pg_ins(o, rv_fclass_s(pg_to(o, T0), x));
    pg_ins(o, rv_andi(T0, T0, 0x381));           /* -inf, inf, NaN of both kinds */
    pg_branch(o, BNE, T0, ZERO, pg_fail_zero(o, i->site));
    pg_const(o, T0, (int32_t)0xdf000000);        /* -2^63 */
    pg_ins(o, rv_fmv_w_x(pg_fto(o, FT1), T0));
    pg_ins(o, rv_fle_s(T0, FT1, x));
    pg_ins(o, rv_fsgnjn_s(FT1, FT1, FT1));
    pg_ins(o, rv_flt_s(pg_to(o, T1), x, FT1));
    pg_ins(o, rv_and(T0, T0, T1));
    pg_branch(o, BEQ, T0, ZERO, pg_fail_zero(o, i->site + 1));
    pg_save(o, true, false);
    pg_find_fn(o, FN_F32_TO_I64);
    pg_fmove(o, FA0, x);
    pg_call_fn(o);
    pg_move(o, T2, A0);
    pg_move(o, T1, A1);
    pg_save(o, true, true);
    if (o->f->regs.v[i->d].type == PAOT_I32) {
        pg_ins(o, rv_srai(T0, T2, 31));
        pg_branch(o, BNE, T0, T1, pg_stub(o, S_PAIR, i->site + 2, 0, 0, T2, T1));
    }
    pg_keep(o, i->d, PAOT_LO, T2);
    pg_keep(o, i->d, PAOT_HI, T1);
}

void pg_float_stub(gen *o, const paot_ins *i, const stub *t)
{
    if (i->op == IR_I2F) {
        wide_to_float(o, i);
    } else if (i->op == IR_F2I) {
        float_to_wide(o, i);
    } else {
        pg_ins(o, rv_addi(T1, T1, PAOT_TT_FLOAT - PAOT_TT_INTEGER));
        pg_branch(o, BNE, T1, ZERO, pg_fail_value(o, i->site + 1, i->b, i->voff));
        convert_element(o, pg_rd(o, pg_low(o, i->a), T0), i->off, FN_I64_TO_F32);
    }
    pg_jump(o, t->back);
}
