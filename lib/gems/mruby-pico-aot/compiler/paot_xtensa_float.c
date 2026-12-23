/* float32. The CPU adds, multiplies and compares; a quotient and a root take
 * some twenty instructions each, which libgcc and newlib have. They, and what
 * needs double or int64, are functions of the firmware. A float32 goes to one
 * and comes back in an integer register. */
#include "paot_xtensa.h"

bool xg_fcompare(gen *o, paot_cc cc, paot_opnd a, paot_opnd b)
{
    bool swap = cc == CC_GT || cc == CC_GE;
    int x = xg_frd(o, swap ? b : a, FT0), y = xg_frd(o, swap ? a : b, FT1);
    if (cc == CC_EQ || cc == CC_NE) xg_ins(o, xt_oeq_s(0, x, y));
    else xg_ins(o, cc == CC_LT || cc == CC_GT ? xt_olt_s(0, x, y) : xt_ole_s(0, x, y));
    return cc == CC_NE;
}

/* r = the bits of a */
static void bits(gen *o, paot_opnd a, int r)
{
    word w = pg_is_const(a) ? pg_k((int32_t)pg_const_of(o, a)) : pg_cell(o, o->m->cell[a]);
    if (w.kind == W_REG) xg_ins(o, xt_rfr(r, w.reg));
    else xg_rd(o, w, r);
}

static void keep_bits(gen *o, int32_t d, int r)
{
    int f = xg_fdest(o, d, FT0);
    xg_ins(o, xt_wfr(f, r));
    xg_fkeep(o, d, f);
}

/* An instruction whose operands and result are float32 */
void xg_float(gen *o, const paot_ins *i)
{
    if (i->op == IR_FMOD || i->op == IR_FDIV || i->op == IR_SQRT) {
        if (i->op == IR_SQRT) {
            int x = xg_frd(o, i->a, FT0);
            xg_ins(o, xt_const_s(FT1, 0));
            xg_ins(o, xt_olt_s(0, x, FT1));
            xg_near(o, xt_bt(0, 0), pg_fail_zero(o, i->site));
        }
        xg_find_fn(o, i->op == IR_FMOD ? FN_FMOD32 : i->op == IR_FDIV ? FN_DIV32F : FN_SQRT32);
        bits(o, i->a, T1);
        if (i->op != IR_SQRT) bits(o, i->b, T2);
        xg_call_fn(o);
        keep_bits(o, i->d, T1);
        return;
    }
    bool two = i->op >= IR_FADD && i->op <= IR_FMUL;
    int x = xg_frd(o, i->a, FT0), y = two ? xg_frd(o, i->b, FT1) : x, d = xg_fdest(o, i->d, FT0);
    switch (i->op) {
    case IR_FADD: xg_ins(o, xt_add_s(d, x, y)); break;
    case IR_FSUB: xg_ins(o, xt_sub_s(d, x, y)); break;
    case IR_FMUL: xg_ins(o, xt_mul_s(d, x, y)); break;
    case IR_FNEG: xg_ins(o, xt_neg_s(d, x)); break;
    case IR_FABS: xg_ins(o, xt_abs_s(d, x)); break;
    default: xg_fmove(o, d, x); break;           /* IR_MOV */
    }
    xg_fkeep(o, i->d, d);
}

void xg_int_to_float(gen *o, const paot_ins *i)
{
    int32_t slow = -1;
    int l = xg_rd(o, pg_low(o, i->a), T0);
    if (i->w == PAOT_I64) {
        slow = pg_stub_back(o, S_WIDE, 0, 0);
        int h = xg_rd(o, pg_high(o, i->a), T1);
        xg_ins(o, xt_srai(T2, l, 31));
        xg_unless_same(o, T2, h, T2, slow);
    }
    int d = xg_fdest(o, i->d, FT0);
    xg_ins(o, i->w == PAOT_U32 ? xt_ufloat_s(d, l) : xt_float_s(d, l));
    xg_fkeep(o, i->d, d);
    if (slow >= 0) pg_back_here(o, slow);
}

/* The CPU gives the smallest or the largest int32 for what is none, NaN too:
 * those go the other way, with a true -2^31 among them */
void xg_float_to_int(gen *o, const paot_ins *i)
{
    int32_t slow = pg_stub_back(o, S_WIDE, i->site, 0);
    xg_ins(o, xt_trunc_s(T0, xg_frd(o, i->a, FT0)));
    xg_ins(o, xt_srai(T1, T0, 31));
    xg_ins(o, xt_xor(T1, T1, T0));
    xg_ins(o, xt_addi(T1, T1, 1));
    xg_zero(o, xt_bltz(T1, 0), slow);
    xg_keep_int(o, i->d, T0, true);
    pg_back_here(o, slow);
}

/* a10 = the float32 of the 64 bits at p + off; p is not a10 */
static void convert_element(gen *o, int p, int32_t off, int fn)
{
    xg_find_fn(o, fn);
    xg_ins(o, xt_l32i(T1, p, off));
    xg_ins(o, xt_l32i(T2, p, off + 4));
    xg_call_fn(o);
}

void xg_load_float(gen *o, const paot_ins *i)
{
    int32_t off = i->off;
    int p = xg_base(o, xg_rd(o, pg_low(o, i->a), T0), &off, VAL_TT, T0);
    if (o->f->arefs.v[i->x].kind == AR_CONST) {
        int d = xg_fdest(o, i->d, FT0);
        xg_ins(o, xt_lsi(d, p, off));
        xg_fkeep(o, i->d, d);
        return;
    }
    int32_t other = pg_stub_back(o, S_ELEM, i->site, i->b);
    xg_ins(o, xt_l32i(T1, p, off + VAL_TT));
    xg_unless(o, T1, PAOT_TT_FLOAT, T1, other);
    convert_element(o, p, off, FN_F64_TO_F32);
    pg_back_here(o, other);
    keep_bits(o, i->d, T1);
}

void xg_store_float(gen *o, const paot_ins *i)
{
    int32_t off = i->off;
    int p = xg_base(o, xg_rd(o, pg_low(o, i->a), T0), &off, VAL_TT, T0);
    if (pg_is_const(i->b)) {
        union { double d; uint64_t u; } v;
        v.d = o->f->consts.v[i->b & ~PAOT_K].v.f;
        xg_ins(o, xt_s32i(xg_rd(o, pg_k((int32_t)v.u), T1), p, off));
        xg_ins(o, xt_s32i(xg_rd(o, pg_k((int32_t)(v.u >> 32)), T1), p, off + 4));
    } else {
        bool stays = paot_xtensa_regs.kept >> p & 1;
        if (!stays) xg_ins(o, xt_s32i(p, SP, 0));
        xg_find_fn(o, FN_F32_TO_F64);
        bits(o, i->b, T1);
        xg_call_fn(o);
        if (!stays) {
            xg_ins(o, xt_l32i(T0, SP, 0));
            p = T0;
        }
        xg_ins(o, xt_s32i(T1, p, off));
        xg_ins(o, xt_s32i(T2, p, off + 4));
    }
    xg_const(o, T2, PAOT_TT_FLOAT);
    xg_ins(o, xt_s32i(T2, p, off + VAL_TT));
}

/* ---- the ways seldom taken ----------------------------------------------- */

static void wide_to_float(gen *o, const paot_ins *i)
{
    xg_save(o, true, false);
    xg_find_fn(o, FN_I64_TO_F32);
    xg_move(o, T1, xg_rd(o, pg_low(o, i->a), T1));
    xg_move(o, T2, xg_rd(o, pg_high(o, i->a), T2));
    xg_call_fn(o);
    xg_save(o, true, true);
    keep_bits(o, i->d, T1);
}

static void float_to_wide(gen *o, const paot_ins *i)
{
    int32_t good = pg_label(o);
    bits(o, i->a, T1);
    xg_ins(o, xt_extui(T0, T1, 23, 8));          /* the exponent */
    xg_const(o, T2, 255);
    xg_near(o, xt_beq(T0, T2, 0), pg_fail_zero(o, i->site));
    xg_const(o, T2, 127 + 63);
    xg_near(o, xt_bltu(T0, T2, 0), good);
    xg_const(o, T2, (int32_t)0xdf000000);        /* -2^63 */
    xg_near(o, xt_bne(T1, T2, 0), pg_fail_zero(o, i->site + 1));
    pg_place(o, good);
    xg_save(o, true, false);
    xg_find_fn(o, FN_F32_TO_I64);
    xg_call_fn(o);
    xg_save(o, true, true);
    xg_move(o, T3, T1);
    if (o->f->regs.v[i->d].type == PAOT_I32) {
        xg_ins(o, xt_srai(T0, T3, 31));
        xg_unless_same(o, T0, T2, T0, pg_stub(o, S_PAIR, i->site + 2, 0, 0, T3, T2));
    }
    xg_keep(o, i->d, PAOT_LO, T3);
    xg_keep(o, i->d, PAOT_HI, T2);
}

void xg_float_stub(gen *o, const paot_ins *i, const stub *t)
{
    if (i->op == IR_I2F) {
        wide_to_float(o, i);
    } else if (i->op == IR_F2I) {
        float_to_wide(o, i);
    } else {
        xg_unless(o, T1, PAOT_TT_INTEGER - PAOT_TT_FLOAT, T1, pg_fail_value(o, i->site + 1, i->b, i->voff));
        int32_t off = i->off;
        int p = xg_base(o, xg_rd(o, pg_low(o, i->a), T0), &off, VAL_TT, T0);
        convert_element(o, p, off, FN_I64_TO_F32);
    }
    xg_jump(o, t->back);
}
