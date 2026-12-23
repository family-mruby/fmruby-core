/* Integers. */
#include "paot_xtensa.h"

/* ---- comparisons --------------------------------------------------------- */

/* The four bits that say v in a branch, or -1 */
static int branch_const(int64_t v, bool u)
{
    static const int32_t s[] = XT_B4, big[] = XT_B4U;
    for (int k = 0; k < 16; k++)
        if (v == (u && k < 2 ? big[k] : s[k])) return k;
    return -1;
}

/* One word with the constant k. False: there is no short way */
static bool branch_with(gen *o, paot_cc cc, bool u, paot_opnd a, int64_t k, int32_t label)
{
    if (cc == CC_GT || cc == CC_LE) {
        if (k >= (u ? UINT32_MAX : INT32_MAX)) return false;
        k++;
        cc = cc == CC_GT ? CC_GE : CC_LT;
    }
    if (cc == CC_EQ || cc == CC_NE || (u && k == 1)) {
        bool same = cc == CC_EQ || (cc == CC_LT && u);
        if (k == 0 || (u && k == 1 && cc != CC_EQ && cc != CC_NE)) {
            int x = xg_rd(o, pg_low(o, a), T0);
            xg_zero(o, same ? xt_beqz(x, 0) : xt_bnez(x, 0), label);
            return true;
        }
        int b = branch_const(u ? (int64_t)(int32_t)k : k, false);
        if (b < 0) return false;
        int x = xg_rd(o, pg_low(o, a), T0);
        xg_near(o, same ? xt_beqi(x, b, 0) : xt_bnei(x, b, 0), label);
        return true;
    }
    if (k == 0 && !u) {
        int x = xg_rd(o, pg_low(o, a), T0);
        xg_zero(o, cc == CC_LT ? xt_bltz(x, 0) : xt_bgez(x, 0), label);
        return true;
    }
    int b = branch_const(k, u), x = xg_rd(o, pg_low(o, a), T0);
    if (b >= 0) {
        xg_near(o, u ? (cc == CC_LT ? xt_bltui(x, b, 0) : xt_bgeui(x, b, 0)) : cc == CC_LT ? xt_blti(x, b, 0) : xt_bgei(x, b, 0), label);
        return true;
    }
    xg_const(o, T1, (int32_t)k);
    xg_near(o, cc == CC_LT ? (u ? xt_bltu(x, T1, 0) : xt_blt(x, T1, 0)) : u ? xt_bgeu(x, T1, 0) : xt_bge(x, T1, 0), label);
    return true;
}

/* to label when (a cc b) == when, compared at w (float32 too) */
void xg_branch_if(gen *o, bool when, paot_cc cc, int w, paot_opnd a, paot_opnd b, int32_t label)
{
    if (w == PAOT_F32) {         /* with NaN, a < b and a >= b are both false */
        bool negated = xg_fcompare(o, cc, a, b);
        xg_near(o, when != negated ? xt_bt(0, 0) : xt_bf(0, 0), label);
        return;
    }
    if (!when) cc = pg_opposite(cc);
    if (w != PAOT_I64 && pg_is_const(b) && !pg_is_const(a) &&
        branch_with(o, cc, w == PAOT_U32, a, w == PAOT_U32 ? (int64_t)(uint32_t)pg_const_of(o, b) : pg_const_of(o, b), label)) return;
    if (cc == CC_GT || cc == CC_LE) {        /* b < a, b >= a */
        paot_opnd t = a;
        a = b;
        b = t;
        cc = cc == CC_GT ? CC_LT : CC_GE;
    }
    if (w != PAOT_I64) {
        bool u = w == PAOT_U32;
        int x = xg_rd(o, pg_low(o, a), T0), y = xg_rd(o, pg_low(o, b), T1);
        xg_near(o, cc == CC_EQ ? xt_beq(x, y, 0) : cc == CC_NE ? xt_bne(x, y, 0) : cc == CC_LT ? (u ? xt_bltu(x, y, 0) : xt_blt(x, y, 0)) :
                   u ? xt_bgeu(x, y, 0) : xt_bge(x, y, 0), label);
        return;
    }
    int32_t no = pg_label(o);
    int x = xg_rd(o, pg_high(o, a), T0), y = xg_rd(o, pg_high(o, b), T1);
    if (cc == CC_EQ || cc == CC_NE) {
        xg_near(o, xt_bne(x, y, 0), cc == CC_EQ ? no : label);
        x = xg_rd(o, pg_low(o, a), T0);
        y = xg_rd(o, pg_low(o, b), T1);
        xg_near(o, cc == CC_EQ ? xt_beq(x, y, 0) : xt_bne(x, y, 0), label);
    } else {
        xg_near(o, cc == CC_LT ? xt_blt(x, y, 0) : xt_blt(y, x, 0), label);
        xg_near(o, xt_bne(x, y, 0), no);
        x = xg_rd(o, pg_low(o, a), T0);
        y = xg_rd(o, pg_low(o, b), T1);
        xg_near(o, cc == CC_LT ? xt_bltu(x, y, 0) : xt_bgeu(x, y, 0), label);
    }
    pg_place(o, no);
}

void xg_compare(gen *o, const paot_ins *i)
{
    int32_t yes = pg_label(o);
    int d = T2;
    if (i->w == PAOT_F32) {
        bool negated = xg_fcompare(o, (paot_cc)i->cc, i->a, i->b);
        d = xg_dest(o, i->d, PAOT_LO, 0, T2);
        xg_const(o, d, 1);
        xg_near(o, negated ? xt_bf(0, 0) : xt_bt(0, 0), yes);
    } else {
        if (i->w != PAOT_I64) d = xg_dest(o, i->d, PAOT_LO, pg_busy(pg_low(o, i->a)) | pg_busy(pg_low(o, i->b)), T2);
        xg_const(o, d, 1);
        xg_branch_if(o, true, (paot_cc)i->cc, i->w, i->a, i->b, yes);
    }
    xg_const(o, d, 0);
    pg_place(o, yes);
    xg_keep(o, i->d, PAOT_LO, d);
}

/* ---- arithmetic ---------------------------------------------------------- */

static uint32_t plain(int op, int d, int a, int b)
{
    switch (op) {
    case IR_ADD: return xt_add(d, a, b);
    case IR_SUB: return xt_sub(d, a, b);
    case IR_MUL: return xt_mull(d, a, b);
    case IR_AND: return xt_and(d, a, b);
    case IR_OR: return xt_or(d, a, b);
    default: return xt_xor(d, a, b);
    }
}

/* d = x + v in one instruction? */
static bool short_sum(int64_t v)
{
    return (v >= -128 && v <= 127) || (v >= -32768 && v <= 32512 && (v & 255) == 0);
}

/* d = a op b, one word; returns where it is */
static int word_op(gen *o, int op, int d, word a, word b)
{
    if (b.kind == W_CONST && op == IR_AND && b.v == 0) {
        xg_const(o, d, 0);
        return d;
    }
    int x = xg_rd(o, a, T0);
    if (b.kind == W_CONST && op != IR_MUL) {
        int64_t v = op == IR_SUB ? -(int64_t)b.v : b.v;
        if (v == (op == IR_AND ? -1 : 0)) return x;
        if ((op == IR_ADD || op == IR_SUB) && short_sum(v)) {
            xg_add(o, d, x, (int32_t)v);
            return d;
        }
        if (op == IR_AND && v > 0 && v <= 0xffff && (v & (v + 1)) == 0) {
            xg_ins(o, xt_extui(d, x, 0, 32 - __builtin_clz((unsigned)v)));
            return d;
        }
    }
    xg_ins(o, plain(op, d, x, xg_rd(o, b, T1)));
    return d;
}

void xg_bits(gen *o, const paot_ins *i)
{
    word al = pg_low(o, i->a), bl = pg_low(o, i->b);
    bool wide = pg_need(o, i->d, PAOT_HI);
    word ah = pg_k(0), bh = pg_k(0);
    if (wide) ah = pg_high(o, i->a), bh = pg_high(o, i->b);
    int d = xg_dest(o, i->d, PAOT_LO, wide ? pg_busy(ah) | pg_busy(bh) : 0, T2);
    int l = word_op(o, i->op, d, al, bl);
    if (wide) {
        xg_move(o, d, l);           /* where it is may be the home of the high word */
        l = d;
        int h = xg_dest(o, i->d, PAOT_HI, 1u << d, T3);
        xg_keep(o, i->d, PAOT_HI, word_op(o, i->op, h, ah, bh));
    }
    xg_keep(o, i->d, PAOT_LO, l);
}

/* d = 1 when x < y, unsigned, else 0; d is neither */
static void below(gen *o, int d, int x, int y)
{
    int32_t yes = pg_label(o);
    xg_const(o, d, 1);
    xg_near(o, xt_bltu(x, y, 0), yes);
    xg_const(o, d, 0);
    pg_place(o, yes);
}

void xg_add_sub(gen *o, const paot_ins *i)
{
    word bl = pg_low(o, i->b);
    if (!pg_need(o, i->d, PAOT_HI) || (bl.kind == W_CONST && bl.v == 0)) {    /* no carry */
        xg_bits(o, i);
        return;
    }
    word al = pg_low(o, i->a), ah = pg_high(o, i->a), bh = pg_high(o, i->b);
    /* T2 = low word, T3 = carry or borrow */
    int x = xg_rd(o, al, T0), y = xg_rd(o, bl, T1), d;
    if (i->op == IR_ADD) {
        d = xg_dest(o, i->d, PAOT_LO, pg_busy(ah) | pg_busy(bh) | 1u << x | 1u << y, T2);
        xg_ins(o, xt_add(d, x, y));
        below(o, T3, d, x);
    } else {
        below(o, T3, x, y);
        d = xg_dest(o, i->d, PAOT_LO, pg_busy(ah) | pg_busy(bh), T2);
        xg_ins(o, xt_sub(d, x, y));
    }
    int xh = xg_rd(o, ah, T0), h = xg_dest(o, i->d, PAOT_HI, 1u << d | pg_busy(bh), T0);
    xg_ins(o, i->op == IR_ADD ? xt_add(h, xh, T3) : xt_sub(h, xh, T3));
    if (bh.kind != W_CONST || bh.v) {
        int yh = xg_rd(o, bh, T1);
        xg_ins(o, i->op == IR_ADD ? xt_add(h, h, yh) : xt_sub(h, h, yh));
    }
    xg_keep(o, i->d, PAOT_HI, h);
    xg_keep(o, i->d, PAOT_LO, d);
}

void xg_multiply(gen *o, const paot_ins *i)
{
    if (!pg_need(o, i->d, PAOT_HI)) {
        xg_bits(o, i);
        return;
    }
    paot_opnd a = i->a, b = i->b;
    int ka = pg_one_word(o, a), kb = pg_one_word(o, b);
    if (ka && kb) {
        if (ka == 2 && kb == 1) {
            paot_opnd t = a;
            a = b;
            b = t;
        }
        int x = xg_rd(o, pg_low(o, a), T0), y = xg_rd(o, pg_low(o, b), T1);
        int h = xg_dest(o, i->d, PAOT_HI, 1u << x | 1u << y, T2);
        xg_ins(o, ka == 1 && kb == 1 ? xt_mulsh(h, x, y) : xt_muluh(h, x, y));
        if (ka != kb) {          /* x is signed: read as unsigned it is 2^32 more when negative */
            xg_ins(o, xt_srai(T3, x, 31));
            xg_ins(o, xt_and(T3, T3, y));
            xg_ins(o, xt_sub(h, h, T3));
        }
        int d = xg_dest(o, i->d, PAOT_LO, 1u << h, T3);
        xg_ins(o, xt_mull(d, x, y));
        xg_keep(o, i->d, PAOT_HI, h);
        xg_keep(o, i->d, PAOT_LO, d);
        return;
    }
    int x = xg_rd(o, pg_low(o, a), T0), y = xg_rd(o, pg_low(o, b), T1);
    xg_ins(o, xt_muluh(T2, x, y));
    xg_ins(o, xt_mull(T3, x, xg_rd(o, pg_high(o, b), T3)));
    xg_ins(o, xt_add(T2, T2, T3));
    xg_ins(o, xt_mull(T3, y, xg_rd(o, pg_high(o, a), T3)));
    xg_ins(o, xt_add(T2, T2, T3));
    int d = xg_dest(o, i->d, PAOT_LO, 0, T0);
    xg_ins(o, xt_mull(d, x, y));
    xg_keep(o, i->d, PAOT_HI, T2);
    xg_keep(o, i->d, PAOT_LO, d);
}

/* Fails when the result does not fit; d is written before the branch only
 * where the stub does not need the operands */
void xg_add_sub_trap(gen *o, const paot_ins *i)
{
    bool sub = i->op == IR_SUBT;
    if (i->w == PAOT_I64) {
        word ah = pg_high(o, i->a), bh = pg_high(o, i->b);
        int x = xg_rd(o, pg_low(o, i->a), T0), y = xg_rd(o, pg_low(o, i->b), T1);
        if (sub) below(o, T3, x, y);
        xg_ins(o, sub ? xt_sub(T2, x, y) : xt_add(T2, x, y));
        if (!sub) below(o, T3, T2, x);
        int xh = xg_rd(o, ah, T0), yh = xg_rd(o, bh, T1);
        /* T3 = the high word; then the sign of T0: it differs from a and, for sub, a from b, else it from b */
        xg_ins(o, xt_add(T3, T3, yh));
        xg_ins(o, sub ? xt_sub(T3, xh, T3) : xt_add(T3, T3, xh));
        xg_ins(o, xt_xor(T1, sub ? xh : T3, yh));
        xg_ins(o, xt_xor(T0, xh, T3));
        xg_ins(o, xt_and(T0, T0, T1));
        xg_zero(o, xt_bltz(T0, 0), pg_fail_zero(o, i->site));
        xg_keep(o, i->d, PAOT_LO, T2);
        xg_keep(o, i->d, PAOT_HI, T3);
        return;
    }
    int x = xg_rd(o, pg_low(o, i->a), T0);
    int64_t k = pg_is_const(i->b) ? (sub ? -(int64_t)(int32_t)pg_const_of(o, i->b) : (int32_t)pg_const_of(o, i->b)) : INT64_MAX;
    if (k == 0) {
        xg_keep(o, i->d, PAOT_LO, x);
        return;
    }
    if (k != INT64_MAX && k == (int32_t)k) {
        int d = xg_dest(o, i->d, PAOT_LO, 1u << x, T2);
        if (short_sum(k)) {
            xg_add(o, d, x, (int32_t)k);
        } else {
            xg_const(o, T1, (int32_t)k);
            xg_ins(o, xt_add(d, x, T1));
        }
        /* it went over when it has another sign and x the one of k */
        xg_ins(o, xt_xor(T3, x, d));
        xg_ins(o, xt_and(T3, T3, k > 0 ? d : x));
        xg_zero(o, xt_bltz(T3, 0), pg_stub(o, S_OVER, i->site, 0, 0, d, 0));
        xg_keep(o, i->d, PAOT_LO, d);
        return;
    }
    int y = xg_rd(o, pg_low(o, i->b), T1);
    int d = xg_dest(o, i->d, PAOT_LO, 1u << x | 1u << y, T2);
    xg_ins(o, sub ? xt_sub(d, x, y) : xt_add(d, x, y));
    xg_ins(o, xt_xor(T3, x, d));
    xg_ins(o, xt_xor(T0, sub ? x : d, y));   /* x is not needed any more */
    xg_ins(o, xt_and(T3, T3, T0));
    xg_zero(o, xt_bltz(T3, 0), pg_stub(o, S_OVER, i->site, 0, 0, d, 0));
    xg_keep(o, i->d, PAOT_LO, d);
}

/* To `slow` when a, whose words are now in the registers l and h, is no int32 */
static void unless_int32(gen *o, paot_opnd a, int l, int h, int t, int32_t slow)
{
    if (pg_one_word(o, a) == 1) return;
    xg_ins(o, xt_srai(t, l, 31));
    xg_unless_same(o, t, h, t, slow);
}

void xg_multiply_trap(gen *o, const paot_ins *i)
{
    if (i->w != PAOT_I64) {
        int x = xg_rd(o, pg_low(o, i->a), T0), y = xg_rd(o, pg_low(o, i->b), T1);
        xg_ins(o, xt_mulsh(T2, x, y));
        xg_ins(o, xt_mull(T3, x, y));
        xg_ins(o, xt_srai(T0, T3, 31));
        xg_unless_same(o, T0, T2, T0, pg_stub(o, S_PAIR, i->site, 0, 0, T3, T2));
        xg_keep(o, i->d, PAOT_LO, T3);
        return;
    }
    int32_t slow = pg_stub_back(o, S_WIDE, i->site, 0);
    int y = xg_rd(o, pg_low(o, i->b), T2);
    if (pg_one_word(o, i->b) != 1) unless_int32(o, i->b, y, xg_rd(o, pg_high(o, i->b), T3), T0, slow);
    int x = xg_rd(o, pg_low(o, i->a), T0);
    if (pg_one_word(o, i->a) != 1) unless_int32(o, i->a, x, xg_rd(o, pg_high(o, i->a), T1), T3, slow);
    xg_ins(o, xt_mulsh(T3, x, y));
    xg_ins(o, xt_mull(T0, x, y));
    xg_keep(o, i->d, PAOT_HI, T3);
    xg_keep(o, i->d, PAOT_LO, T0);
    pg_back_here(o, slow);
}

/* ---- shifts -------------------------------------------------------------- */

/* src takes 32 bits out of a pair: sll and sra or srl do the other word */

void xg_shift_left(gen *o, const paot_ins *i)
{
    word l = pg_low(o, i->a), n = pg_low(o, i->b);
    bool wide = pg_need(o, i->d, PAOT_HI);
    if (!wide) {
        int x = xg_rd(o, l, T0);
        if (n.kind == W_CONST) {
            int d = xg_dest(o, i->d, PAOT_LO, 0, T2);
            if (n.v > 31) xg_const(o, d, 0);
            else if (n.v) xg_ins(o, xt_slli(d, x, n.v));
            else d = x;
            xg_keep(o, i->d, PAOT_LO, d);
            return;
        }
        int y = xg_rd(o, n, T1);
        pg_ins(o, xt_ssl(y));
        if (pg_type(o, (paot_opnd)i->d) != PAOT_I64) {
            int d = xg_dest(o, i->d, PAOT_LO, 0, T2);
            xg_ins(o, xt_sll(d, x));
            xg_keep(o, i->d, PAOT_LO, d);
            return;
        }
        int32_t near = pg_label(o);              /* 32 and more: 0 */
        xg_ins(o, xt_sll(T2, x));
        xg_near(o, xt_blti(y, 12, 0), near);     /* 32 */
        xg_const(o, T2, 0);
        pg_place(o, near);
        xg_keep(o, i->d, PAOT_LO, T2);
        return;
    }
    word hw = pg_high(o, i->a);
    if (n.kind == W_CONST) {
        int k = n.v;
        int x = xg_rd(o, l, T0);
        if (k >= 32) {
            int h = k > 32 ? xg_dest(o, i->d, PAOT_HI, 0, T2) : x;
            if (k > 32) xg_ins(o, xt_slli(h, x, k - 32));
            xg_keep(o, i->d, PAOT_HI, h);
            xg_keep_const(o, i->d, PAOT_LO, 0, T2);
            return;
        }
        if (k && hw.sign) {
            int h = xg_dest(o, i->d, PAOT_HI, 1u << x, T2);
            xg_ins(o, xt_srai(h, x, 32 - k));
            int d = xg_dest(o, i->d, PAOT_LO, 1u << h, T3);
            xg_ins(o, xt_slli(d, x, k));
            xg_keep(o, i->d, PAOT_HI, h);
            xg_keep(o, i->d, PAOT_LO, d);
            return;
        }
        int y = xg_rd(o, hw, T1);
        if (k) {
            pg_ins(o, xt_ssai(32 - k));
            xg_ins(o, xt_src(T2, y, x));
            xg_ins(o, xt_slli(T0, x, k));
            x = T0;
        } else {
            xg_move(o, T2, y);
        }
        xg_keep(o, i->d, PAOT_LO, x);
        xg_keep(o, i->d, PAOT_HI, T2);
        return;
    }
    int32_t near = pg_label(o), end = pg_label(o);
    int y = xg_rd(o, n, T2), x = xg_rd(o, l, T0), z = xg_rd(o, hw, T1);
    pg_ins(o, xt_ssl(y));
    xg_near(o, xt_blti(y, 12, 0), near);
    xg_ins(o, xt_sll(T3, x));
    xg_const(o, T0, 0);
    xg_jump(o, end);
    pg_place(o, near);
    xg_ins(o, xt_src(T3, z, x));
    xg_ins(o, xt_sll(T0, x));
    pg_place(o, end);
    xg_keep(o, i->d, PAOT_HI, T3);
    xg_keep(o, i->d, PAOT_LO, T0);
}

/* d = x >> n without the sign, n within 1..31 */
static void logical_right(gen *o, int d, int x, int n)
{
    if (n >= 16) {
        xg_ins(o, xt_extui(d, x, n, 32 - n));
        return;
    }
    pg_ins(o, xt_ssai(n));
    xg_ins(o, xt_srl(d, x));
}

void xg_shift_right(gen *o, const paot_ins *i)
{
    word l = pg_low(o, i->a), n = pg_low(o, i->b);
    if (i->w != PAOT_I64) {
        bool u = i->w != PAOT_I32;
        int x = xg_rd(o, l, T0), d;
        if (n.kind == W_CONST) {
            if (n.v == 0) {
                xg_keep_int(o, i->d, x, !u);
                return;
            }
            d = xg_dest(o, i->d, PAOT_LO, 0, T2);
            if (u) logical_right(o, d, x, n.v);
            else xg_ins(o, xt_srai(d, x, n.v));
        } else {
            pg_ins(o, xt_ssr(xg_rd(o, n, T1)));
            d = xg_dest(o, i->d, PAOT_LO, 0, T2);
            xg_ins(o, u ? xt_srl(d, x) : xt_sra(d, x));
        }
        xg_keep_int(o, i->d, d, !u);
        return;
    }
    word hw = pg_high(o, i->a);
    if (n.kind == W_CONST) {
        int k = n.v;
        if (k >= 32) {
            int y = xg_rd(o, hw, T1), d = k > 32 ? xg_dest(o, i->d, PAOT_LO, 0, T2) : y;
            if (k > 32) xg_ins(o, xt_srai(d, y, k - 32));
            xg_keep_int(o, i->d, d, true);
            return;
        }
        int x = xg_rd(o, l, T0), y = xg_rd(o, hw, T1);
        if (k == 0) {
            xg_move(o, T2, y);
            xg_keep(o, i->d, PAOT_LO, x);
            xg_keep(o, i->d, PAOT_HI, T2);
            return;
        }
        int d = xg_dest(o, i->d, PAOT_LO, pg_need(o, i->d, PAOT_HI) ? 1u << y : 0, T2);
        pg_ins(o, xt_ssai(k));
        xg_ins(o, xt_src(d, y, x));
        if (pg_need(o, i->d, PAOT_HI)) {
            int h = xg_dest(o, i->d, PAOT_HI, 1u << d, T3);
            xg_ins(o, xt_srai(h, y, k));
            xg_keep(o, i->d, PAOT_HI, h);
        }
        xg_keep(o, i->d, PAOT_LO, d);
        return;
    }
    int32_t near = pg_label(o), end = pg_label(o);
    int y = xg_rd(o, n, T2), z = xg_rd(o, hw, T1), x = xg_rd(o, l, T0);
    pg_ins(o, xt_ssr(y));
    xg_near(o, xt_blti(y, 12, 0), near);
    xg_ins(o, xt_sra(T3, z));
    xg_ins(o, xt_srai(T1, z, 31));
    xg_jump(o, end);
    pg_place(o, near);
    xg_ins(o, xt_src(T3, z, x));
    xg_ins(o, xt_sra(T1, z));
    pg_place(o, end);
    xg_keep(o, i->d, PAOT_LO, T3);
    xg_keep(o, i->d, PAOT_HI, T1);
}

/* ---- division ------------------------------------------------------------ */

/* x / y or x % y, of int32 in registers, rounded down. k: the constant y is, or 0 */
static APART void divide_words(gen *o, const paot_ins *i, int x, int y, int64_t k)
{
    bool div = i->op != IR_MOD;
    if ((i->flags & IR_NN) || i->w == PAOT_U32) {
        bool u = i->w == PAOT_U32;
        xg_ins(o, div ? (u ? xt_quou(T1, x, y) : xt_quos(T1, x, y)) : u ? xt_remu(T1, x, y) : xt_rems(T1, x, y));
        xg_keep_int(o, i->d, T1, false);
        return;
    }
    if (k > 0) {
        /* only a negative remainder has to be put right */
        if (div) {
            xg_ins(o, xt_quos(T1, x, y));
            xg_ins(o, xt_mull(T3, T1, y));
            xg_ins(o, xt_sub(T3, x, T3));
            xg_ins(o, xt_srai(T3, T3, 31));
        } else {
            xg_ins(o, xt_rems(T1, x, y));
            xg_ins(o, xt_srai(T3, T1, 31));
            xg_ins(o, xt_and(T3, T3, y));
        }
        xg_ins(o, xt_add(T1, T1, T3));
        xg_keep_int(o, i->d, T1, true);
        return;
    }
    int32_t good = pg_label(o);
    if (div) xg_ins(o, xt_quos(T1, x, y));
    int r = div ? T3 : T1;
    xg_ins(o, xt_rems(r, x, y));
    xg_zero(o, xt_beqz(r, 0), good);
    xg_ins(o, xt_xor(T3, r, y));
    xg_zero(o, xt_bgez(T3, 0), good);
    xg_ins(o, div ? xt_addi(T1, T1, -1) : xt_add(T1, T1, y));
    pg_place(o, good);
    if (div && pg_need(o, i->d, PAOT_HI)) {
        /* negative when a and b differ in sign: INT32_MIN / -1 does not */
        xg_ins(o, xt_xor(T3, x, y));
        xg_ins(o, xt_and(T3, T3, T1));
        xg_ins(o, xt_srai(T3, T3, 31));
        xg_keep(o, i->d, PAOT_HI, T3);
        xg_keep(o, i->d, PAOT_LO, T1);
    } else {
        xg_keep_int(o, i->d, T1, true);
    }
}

void xg_divide(gen *o, const paot_ins *i)
{
    int64_t k = pg_is_const(i->b) ? pg_const_of(o, i->b) : 0;
    if (i->w != PAOT_I64) {
        int x = xg_rd(o, pg_low(o, i->a), T0);
        divide_words(o, i, x, xg_rd(o, pg_low(o, i->b), T2), k);
        return;
    }
    /* two int32 in 64 bits are the rule */
    int32_t slow = pg_stub_back(o, S_WIDE, i->site, 0);
    int y = xg_rd(o, pg_low(o, i->b), T2);
    if (pg_one_word(o, i->b) != 1) unless_int32(o, i->b, y, xg_rd(o, pg_high(o, i->b), T3), T0, slow);
    int x = xg_rd(o, pg_low(o, i->a), T0);
    if (pg_one_word(o, i->a) != 1) unless_int32(o, i->a, x, xg_rd(o, pg_high(o, i->a), T1), T3, slow);
    paot_ins j = *i;
    j.w = PAOT_I32;
    divide_words(o, &j, x, y, k == (int32_t)k ? k : 0);
    pg_back_here(o, slow);
}

void xg_absolute(gen *o, const paot_ins *i)
{
    int x = xg_rd(o, pg_low(o, i->a), T0);
    if (i->w != PAOT_I64) {
        xg_ins(o, xt_abs(T2, x));
        xg_keep_int(o, i->d, T2, false);
        return;
    }
    int32_t good = pg_label(o);
    int h = xg_rd(o, pg_high(o, i->a), T1);
    xg_move(o, T2, x);
    xg_move(o, T1, h);
    xg_zero(o, xt_bgez(T1, 0), good);
    xg_ins(o, xt_neg(T2, T2));
    xg_ins(o, xt_neg(T1, T1));
    xg_zero(o, xt_beqz(T2, 0), good);
    xg_ins(o, xt_addi(T1, T1, -1));
    pg_place(o, good);
    xg_keep(o, i->d, PAOT_HI, T1);
    xg_keep(o, i->d, PAOT_LO, T2);
}

void xg_check_fit(gen *o, const paot_ins *i)
{
    int from = pg_type(o, i->a), t = o->f->regs.v[i->d].type;
    int32_t l = (i->flags & IR_SUM) ? pg_stub(o, S_SUM, i->site, i->a, 0, 0, 0) : pg_fail_value(o, i->site, i->a, 0);
    int x = xg_rd(o, pg_low(o, i->a), T0);
    if (from == PAOT_I64) {
        int h = xg_rd(o, pg_high(o, i->a), T1);
        if (t == PAOT_I32) {
            xg_ins(o, xt_srai(T2, x, 31));
            xg_unless_same(o, h, T2, T2, l);
        } else {
            xg_zero(o, xt_bnez(h, 0), l);
        }
    } else if (from != t && from != PAOT_BOOL) {
        xg_zero(o, xt_bltz(x, 0), l);
    }
    xg_keep(o, i->d, PAOT_LO, x);
}

/* ---- shifts by any number ------------------------------------------------ */

/* The shift stays within 0..31 and, to the left, x is an int32: then the
 * result always fits */
void xg_shift_trap(gen *o, const paot_ins *i)
{
    bool left = i->op == IR_SHLT;
    int32_t slow = pg_stub_back(o, S_WIDE, i->site, 0);
    int64_t k = pg_is_const(i->b) ? pg_const_of(o, i->b) : 0;
    if (k < 0 || k > 31) {
        xg_jump(o, slow);
        pg_back_here(o, slow);
        return;
    }
    int n = xg_rd(o, pg_low(o, i->b), T2);
    if (!pg_is_const(i->b)) {
        if (pg_type(o, i->b) == PAOT_I64) xg_zero(o, xt_bnez(xg_rd(o, pg_high(o, i->b), T3), 0), slow);
        xg_ins(o, xt_srai(T3, n, 5));
        xg_zero(o, xt_bnez(T3, 0), slow);
    }
    int l = xg_rd(o, pg_low(o, i->a), T0), h = T1;
    if (left && pg_one_word(o, i->a) == 1) {
        xg_ins(o, xt_srai(T1, l, 31));
    } else {
        h = xg_rd(o, pg_high(o, i->a), T1);
        if (left) unless_int32(o, i->a, l, h, T3, slow);
    }
    pg_ins(o, left ? xt_ssl(n) : xt_ssr(n));
    xg_ins(o, xt_src(T3, h, l));
    if (left) {
        xg_ins(o, xt_sll(T0, l));
        xg_keep(o, i->d, PAOT_LO, T0);
        xg_keep(o, i->d, PAOT_HI, T3);
    } else {
        xg_ins(o, xt_sra(T1, h));
        xg_keep(o, i->d, PAOT_LO, T3);
        xg_keep(o, i->d, PAOT_HI, T1);
    }
    pg_back_here(o, slow);
}

/* ---- the int64 way ------------------------------------------------------- */

/* The firmware's functions do it. Those that may fail give 0 for that, and the
 * result by way of the frame */
void xg_wide(gen *o, const paot_ins *i, int32_t back)
{
    bool div = i->op == IR_DIV || i->op == IR_DIVT || i->op == IR_MOD;
    xg_save(o, true, false);
    xg_find_fn(o, i->op == IR_MOD ? FN_MOD64 : div ? FN_DIV64 : i->op == IR_MULT ? FN_MULT64 : i->op == IR_SHLT ? FN_SHIFT_LEFT : FN_SHIFT_RIGHT);
    xg_two_wide(o, i->a, i->b);
    if (i->op == IR_DIVT) {                      /* INT64_MIN / -1 */
        int32_t good = pg_label(o);
        xg_ins(o, xt_and(A14, A12, A13));
        xg_ins(o, xt_addi(A14, A14, 1));
        xg_const(o, A15, INT32_MIN);
        xg_ins(o, xt_xor(A15, A15, T2));
        xg_ins(o, xt_or(A14, A14, A15));
        xg_ins(o, xt_or(A14, A14, T1));
        xg_zero(o, xt_bnez(A14, 0), good);
        xg_save(o, true, true);
        xg_jump(o, pg_fail_zero(o, i->site));
        pg_place(o, good);
    }
    if (!div) xg_move(o, A14, SP);
    xg_call_fn(o);
    if (div) {
        xg_move(o, T0, T1);
    } else {
        xg_move(o, T3, T1);
        xg_ins(o, xt_l32i(T0, SP, 0));
        xg_ins(o, xt_l32i(T2, SP, 4));
    }
    xg_save(o, true, true);
    if (!div) xg_zero(o, xt_beqz(T3, 0), pg_fail_zero(o, i->site));
    xg_keep(o, i->d, PAOT_LO, T0);
    xg_keep(o, i->d, PAOT_HI, T2);
    xg_jump(o, back);
}
