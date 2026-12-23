/* Integers and branches. */
#include "paot_rv32.h"

/* ---- comparisons --------------------------------------------------------- */

static paot_cc opposite(paot_cc cc)
{
    static const uint8_t t[] = { CC_NE, CC_EQ, CC_GE, CC_GT, CC_LE, CC_LT };
    return (paot_cc)t[cc];
}

void pg_branch_if(gen *o, bool when, paot_cc cc, int w, paot_opnd a, paot_opnd b, int32_t label)
{
    if (w == PAOT_F32) {
        bool negated;            /* with NaN, a < b and a >= b are both false */
        int t = pg_fcompare(o, cc, a, b, T0, &negated);
        pg_branch(o, when != negated ? BNE : BEQ, t, ZERO, label);
        return;
    }
    if (!when) cc = opposite(cc);
    if (cc == CC_GT || cc == CC_LE) {        /* b < a, b >= a */
        paot_opnd t = a;
        a = b;
        b = t;
        cc = cc == CC_GT ? CC_LT : CC_GE;
    }
    if (w != PAOT_I64) {
        bool u = w == PAOT_U32;
        int x = pg_rd(o, pg_low(o, a), T0), y = pg_rd(o, pg_low(o, b), T1);
        pg_branch(o, cc == CC_EQ ? BEQ : cc == CC_NE ? BNE : cc == CC_LT ? (u ? BLTU : BLT) : u ? BGEU : BGE, x, y, label);
        return;
    }
    int32_t no = pg_label(o);
    int x = pg_rd(o, pg_high(o, a), T0), y = pg_rd(o, pg_high(o, b), T1);
    if (cc == CC_EQ || cc == CC_NE) {
        pg_branch(o, BNE, x, y, cc == CC_EQ ? no : label);
        x = pg_rd(o, pg_low(o, a), T0);
        y = pg_rd(o, pg_low(o, b), T1);
        pg_branch(o, cc == CC_EQ ? BEQ : BNE, x, y, label);
    } else {
        pg_branch(o, BLT, cc == CC_LT ? x : y, cc == CC_LT ? y : x, label);
        pg_branch(o, BNE, x, y, no);
        x = pg_rd(o, pg_low(o, a), T0);
        y = pg_rd(o, pg_low(o, b), T1);
        pg_branch(o, cc == CC_LT ? BLTU : BGEU, x, y, label);
    }
    pg_place(o, no);
}

void pg_compare(gen *o, const paot_ins *i)
{
    if (i->w == PAOT_I64) {
        int32_t yes = pg_label(o), end = pg_label(o);
        pg_branch_if(o, true, (paot_cc)i->cc, PAOT_I64, i->a, i->b, yes);
        pg_const(o, T0, 0);
        pg_jump(o, end);
        pg_place(o, yes);
        pg_const(o, T0, 1);
        pg_place(o, end);
        pg_keep(o, i->d, PAOT_LO, T0);
        return;
    }
    if (i->w == PAOT_F32) {
        bool negated;
        int d = pg_dest(o, i->d, PAOT_LO, 0, T0);
        pg_fcompare(o, (paot_cc)i->cc, i->a, i->b, d, &negated);
        if (negated) pg_ins(o, rv_xori(d, d, 1));
        pg_keep(o, i->d, PAOT_LO, d);
        return;
    }
    bool u = i->w == PAOT_U32, swap = i->cc == CC_GT || i->cc == CC_LE;
    int x = pg_rd(o, pg_low(o, swap ? i->b : i->a), T0), y = pg_rd(o, pg_low(o, swap ? i->a : i->b), T1);
    int d = pg_dest(o, i->d, PAOT_LO, 0, T0);
    if (i->cc == CC_EQ || i->cc == CC_NE) {
        pg_ins(o, rv_xor(d, x, y));
        pg_ins(o, i->cc == CC_EQ ? rv_sltiu(d, d, 1) : rv_sltu(d, ZERO, d));
    } else {
        pg_ins(o, u ? rv_sltu(d, x, y) : rv_slt(d, x, y));
        if (i->cc == CC_GE || i->cc == CC_LE) pg_ins(o, rv_xori(d, d, 1));
    }
    pg_keep(o, i->d, PAOT_LO, d);
}

/* ---- arithmetic ---------------------------------------------------------- */

static uint32_t plain(int op, int d, int a, int b)
{
    switch (op) {
    case IR_ADD: return rv_add(d, a, b);
    case IR_SUB: return rv_sub(d, a, b);
    case IR_MUL: return rv_mul(d, a, b);
    case IR_AND: return rv_and(d, a, b);
    case IR_OR: return rv_or(d, a, b);
    default: return rv_xor(d, a, b);
    }
}

/* d = a op b, one word; returns where it is */
static int word_op(gen *o, int op, int d, word a, word b)
{
    int x = pg_rd(o, a, T0);
    if (b.kind == W_CONST && op != IR_MUL) {
        int64_t v = op == IR_SUB ? -(int64_t)b.v : b.v;
        if (v == 0 && op != IR_AND) return x;
        if (v == 0) return ZERO;
        if (v == -1 && op == IR_AND) return x;
        if (rv_fits12(v)) {
            int32_t k = (int32_t)v;
            pg_ins(o, op == IR_AND ? rv_andi(d, x, k) : op == IR_OR ? rv_ori(d, x, k) :
                   op == IR_XOR ? rv_xori(d, x, k) : rv_addi(d, x, k));
            return d;
        }
    }
    pg_ins(o, plain(op, d, x, pg_rd(o, b, T1)));
    return d;
}

void pg_bits(gen *o, const paot_ins *i)
{
    word al = pg_low(o, i->a), bl = pg_low(o, i->b);
    bool wide = pg_need(o, i->d, PAOT_HI);
    word ah = pg_k(0), bh = pg_k(0);
    if (wide) ah = pg_high(o, i->a), bh = pg_high(o, i->b);
    int d = pg_dest(o, i->d, PAOT_LO, wide ? pg_busy(ah) | pg_busy(bh) : 0, T2);
    int l = word_op(o, i->op, d, al, bl);
    if (wide) {
        pg_move(o, d, l);           /* where it is may be the home of the high word */
        l = d;
        int h = pg_dest(o, i->d, PAOT_HI, 1u << d, T3);
        pg_keep(o, i->d, PAOT_HI, word_op(o, i->op, h, ah, bh));
    }
    pg_keep(o, i->d, PAOT_LO, l);
}

void pg_add_sub(gen *o, const paot_ins *i)
{
    if (!pg_need(o, i->d, PAOT_HI)) {
        pg_bits(o, i);
        return;
    }
    word al = pg_low(o, i->a), bl = pg_low(o, i->b), ah = pg_high(o, i->a), bh = pg_high(o, i->b);
    if (bl.kind == W_CONST && bl.v == 0) {       /* no carry */
        pg_bits(o, i);
        return;
    }
    /* T2 = low word, T3 = carry or borrow */
    int x = pg_rd(o, al, T0), y = pg_rd(o, bl, T1), d;
    if (i->op == IR_ADD) {
        d = pg_dest(o, i->d, PAOT_LO, pg_busy(ah) | pg_busy(bh) | 1u << x | 1u << y, T2);
        pg_ins(o, rv_add(d, x, y));
        pg_ins(o, rv_sltu(pg_to(o, T3), d, y == ZERO ? x : y));
    } else {
        pg_ins(o, rv_sltu(pg_to(o, T3), x, y));
        d = pg_dest(o, i->d, PAOT_LO, pg_busy(ah) | pg_busy(bh), T2);
        pg_ins(o, rv_sub(d, x, y));
    }
    int xh = pg_rd(o, ah, T0), yh = pg_rd(o, bh, T1), h = pg_dest(o, i->d, PAOT_HI, 1u << d, T0);
    if (i->op == IR_ADD) {
        if (yh == ZERO) {
            pg_ins(o, rv_add(h, xh, T3));
        } else {
            pg_ins(o, rv_add(pg_to(o, T0), xh, yh));
            pg_ins(o, rv_add(h, T0, T3));
        }
    } else {
        if (yh != ZERO) pg_ins(o, rv_sub(pg_to(o, T0), xh, yh));
        pg_ins(o, rv_sub(h, yh != ZERO ? T0 : xh, T3));
    }
    pg_keep(o, i->d, PAOT_HI, h);
    pg_keep(o, i->d, PAOT_LO, d);
}

/* What fits one word: 1 signed, 2 unsigned, 0 neither */
static int one_word(const gen *o, paot_opnd a)
{
    if (pg_is_const(a)) {
        int64_t v = pg_const_of(o, a);
        return v == (int32_t)v ? 1 : v == (int64_t)(uint32_t)v ? 2 : 0;
    }
    int t = o->f->regs.v[a].type;
    return t == PAOT_I32 ? 1 : t == PAOT_I64 ? 0 : 2;
}

void pg_multiply(gen *o, const paot_ins *i)
{
    if (!pg_need(o, i->d, PAOT_HI)) {
        pg_bits(o, i);
        return;
    }
    paot_opnd a = i->a, b = i->b;
    int ka = one_word(o, a), kb = one_word(o, b);
    if (ka && kb) {
        if (ka == 2 && kb == 1) {
            paot_opnd t = a;
            a = b;
            b = t;
        }
        int x = pg_rd(o, pg_low(o, a), T0), y = pg_rd(o, pg_low(o, b), T1);
        int h = pg_dest(o, i->d, PAOT_HI, 1u << x | 1u << y, T2);
        pg_ins(o, ka != kb ? rv_mulhsu(h, x, y) : ka == 1 ? rv_mulh(h, x, y) : rv_mulhu(h, x, y));
        int d = pg_dest(o, i->d, PAOT_LO, 1u << h, T3);
        pg_ins(o, rv_mul(d, x, y));
        pg_keep(o, i->d, PAOT_HI, h);
        pg_keep(o, i->d, PAOT_LO, d);
        return;
    }
    int x = pg_rd(o, pg_low(o, a), T0), y = pg_rd(o, pg_low(o, b), T1);
    pg_ins(o, rv_mulhu(pg_to(o, T2), x, y));
    pg_ins(o, rv_mul(pg_to(o, T3), x, pg_rd(o, pg_high(o, b), T3)));
    pg_ins(o, rv_add(T2, T2, T3));
    pg_ins(o, rv_mul(T3, y, pg_rd(o, pg_high(o, a), T3)));
    pg_ins(o, rv_add(T2, T2, T3));
    int d = pg_dest(o, i->d, PAOT_LO, 0, T0);
    pg_ins(o, rv_mul(d, x, y));
    pg_keep(o, i->d, PAOT_HI, T2);
    pg_keep(o, i->d, PAOT_LO, d);
}

/* Fails when the result does not fit; d is written before the branch only
 * where the stub does not need the operands */
void pg_add_sub_trap(gen *o, const paot_ins *i)
{
    bool sub = i->op == IR_SUBT;
    if (i->w == PAOT_I64) {
        word ah = pg_high(o, i->a), bh = pg_high(o, i->b);
        int x = pg_rd(o, pg_low(o, i->a), T0), y = pg_rd(o, pg_low(o, i->b), T1);
        pg_ins(o, sub ? rv_sltu(pg_to(o, T3), x, y) : rv_add(pg_to(o, T2), x, y));
        pg_ins(o, sub ? rv_sub(pg_to(o, T2), x, y) : rv_sltu(pg_to(o, T3), T2, y == ZERO ? x : y));
        int xh = pg_rd(o, ah, T0), yh = pg_rd(o, bh, T1);
        /* T3 = the high word; T0 = (it differs in sign from a) and (a and b: alike, or not for sub) */
        if (sub) {
            pg_ins(o, rv_add(T3, T3, yh));
            pg_ins(o, rv_sub(T3, xh, T3));
        } else {
            pg_ins(o, rv_add(T3, T3, xh));
            pg_ins(o, rv_add(T3, T3, yh));
        }
        pg_ins(o, rv_xor(pg_to(o, T1), xh, yh));
        if (!sub) pg_ins(o, rv_xori(T1, T1, -1));
        pg_ins(o, rv_xor(pg_to(o, T0), xh, T3));
        pg_ins(o, rv_and(T0, T0, T1));
        pg_branch(o, BLT, T0, ZERO, pg_fail_zero(o, i->site));
        pg_keep(o, i->d, PAOT_LO, T2);
        pg_keep(o, i->d, PAOT_HI, T3);
        return;
    }
    int x = pg_rd(o, pg_low(o, i->a), T0);
    int64_t k = pg_is_const(i->b) ? (sub ? -(int64_t)(int32_t)pg_const_of(o, i->b) : (int32_t)pg_const_of(o, i->b)) : INT64_MAX;
    if (k == 0) {
        pg_keep(o, i->d, PAOT_LO, x);
        return;
    }
    if (k != INT64_MAX && k == (int32_t)k) {
        int y = rv_fits12(k) ? -1 : (pg_const(o, T1, (int32_t)k), T1);
        int d = pg_dest(o, i->d, PAOT_LO, 1u << x, T2);
        pg_ins(o, y < 0 ? rv_addi(d, x, (int32_t)k) : rv_add(d, x, y));
        pg_branch(o, BLT, k > 0 ? d : x, k > 0 ? x : d, pg_stub(o, S_OVER, i->site, 0, 0, d, 0));
        pg_keep(o, i->d, PAOT_LO, d);
        return;
    }
    int y = pg_rd(o, pg_low(o, i->b), T1);
    int d = pg_dest(o, i->d, PAOT_LO, 1u << x | 1u << y, T2);
    if (sub) {
        pg_ins(o, rv_sub(d, x, y));
        pg_ins(o, rv_slt(pg_to(o, T3), x, y));
        pg_ins(o, rv_srli(pg_to(o, T0), d, 31));
    } else {
        pg_ins(o, rv_add(d, x, y));
        pg_ins(o, rv_slt(pg_to(o, T3), d, x));
        pg_ins(o, rv_srli(pg_to(o, T0), y, 31));
    }
    pg_branch(o, BNE, T0, T3, pg_stub(o, S_OVER, i->site, 0, 0, d, 0));
    pg_keep(o, i->d, PAOT_LO, d);
}

/* To `slow` when a, whose words are now in the registers l and h, is no int32 */
static void unless_int32(gen *o, paot_opnd a, int l, int h, int t, int32_t slow)
{
    if (one_word(o, a) == 1) return;
    pg_ins(o, rv_srai(pg_to(o, t), l, 31));
    pg_branch(o, BNE, t, h, slow);
}

void pg_multiply_trap(gen *o, const paot_ins *i)
{
    if (i->w != PAOT_I64) {
        int x = pg_rd(o, pg_low(o, i->a), T0), y = pg_rd(o, pg_low(o, i->b), T1);
        pg_ins(o, rv_mulh(pg_to(o, T2), x, y));
        pg_ins(o, rv_mul(pg_to(o, T3), x, y));
        pg_ins(o, rv_srai(pg_to(o, T0), T3, 31));
        pg_branch(o, BNE, T0, T2, pg_stub(o, S_PAIR, i->site, 0, 0, T3, T2));
        pg_keep(o, i->d, PAOT_LO, T3);
        return;
    }
    int32_t slow = pg_stub_back(o, S_WIDE, i->site, 0);
    int y = pg_rd(o, pg_low(o, i->b), T2);
    if (one_word(o, i->b) != 1) unless_int32(o, i->b, y, pg_rd(o, pg_high(o, i->b), T3), T0, slow);
    int x = pg_rd(o, pg_low(o, i->a), T0);
    if (one_word(o, i->a) != 1) unless_int32(o, i->a, x, pg_rd(o, pg_high(o, i->a), T1), T3, slow);
    pg_ins(o, rv_mulh(pg_to(o, T3), x, y));
    pg_ins(o, rv_mul(pg_to(o, T0), x, y));
    pg_keep(o, i->d, PAOT_HI, T3);
    pg_keep(o, i->d, PAOT_LO, T0);
    pg_back_here(o, slow);
}

void pg_shift_left(gen *o, const paot_ins *i)
{
    word l = pg_low(o, i->a), n = pg_low(o, i->b);
    bool wide = pg_need(o, i->d, PAOT_HI);
    if (!wide) {
        int x = pg_rd(o, l, T0);
        if (n.kind == W_CONST) {
            int d = pg_dest(o, i->d, PAOT_LO, 0, T2);
            if (n.v > 31) pg_const(o, d, 0);
            else pg_ins(o, rv_slli(d, x, n.v));
            pg_keep(o, i->d, PAOT_LO, d);
            return;
        }
        int y = pg_rd(o, n, T1), d = pg_to(o, T2);
        pg_ins(o, rv_sll(d, x, y));
        if (pg_type(o, (paot_opnd)i->d) == PAOT_I64) {     /* 32 and more: 0 */
            pg_ins(o, rv_sltiu(pg_to(o, T3), y, 32));
            pg_ins(o, rv_sub(T3, ZERO, T3));
            pg_ins(o, rv_and(d, d, T3));
        }
        pg_keep(o, i->d, PAOT_LO, d);
        return;
    }
    word hw = pg_high(o, i->a);
    if (n.kind == W_CONST) {
        int k = n.v;
        if (k >= 32) {
            int x = pg_rd(o, l, T0), h = pg_dest(o, i->d, PAOT_HI, 0, T2);
            pg_ins(o, rv_slli(h, x, k - 32));
            pg_keep(o, i->d, PAOT_HI, h);
            pg_keep(o, i->d, PAOT_LO, ZERO);
            return;
        }
        int x = pg_rd(o, l, T0);
        if (k && hw.sign) {
            int h = pg_dest(o, i->d, PAOT_HI, 1u << x, T2);
            pg_ins(o, rv_srai(h, x, 32 - k));
            int d = pg_dest(o, i->d, PAOT_LO, 1u << h, T3);
            pg_ins(o, rv_slli(d, x, k));
            pg_keep(o, i->d, PAOT_HI, h);
            pg_keep(o, i->d, PAOT_LO, d);
            return;
        }
        int y = pg_rd(o, hw, T1);
        if (k) {
            pg_ins(o, rv_srli(pg_to(o, T2), x, 32 - k));
            pg_ins(o, rv_slli(pg_to(o, T3), y, k));
            pg_ins(o, rv_or(T2, T2, T3));
            pg_ins(o, rv_slli(pg_to(o, T0), x, k));
            pg_keep(o, i->d, PAOT_HI, T2);
            pg_keep(o, i->d, PAOT_LO, T0);
        } else {
            pg_move(o, T2, y);
            pg_keep(o, i->d, PAOT_LO, x);
            pg_keep(o, i->d, PAOT_HI, T2);
        }
        return;
    }
    int32_t far = pg_label(o), end = pg_label(o);
    int y = pg_rd(o, n, T2);
    pg_ins(o, rv_addi(pg_to(o, T3), y, -32));
    int x = pg_rd(o, l, T0);
    pg_branch(o, BGE, T3, ZERO, far);
    /* the high word: h << n | l >> 1 >> (31 - n) */
    pg_ins(o, rv_xori(T3, y, 31));
    pg_ins(o, rv_srli(pg_to(o, T1), x, 1));
    pg_ins(o, rv_srl(T3, T1, T3));
    int z = pg_rd(o, hw, T1);
    pg_ins(o, rv_sll(T1, z, y));
    pg_ins(o, rv_or(T3, T3, T1));
    pg_ins(o, rv_sll(pg_to(o, T0), x, y));
    pg_jump(o, end);
    pg_place(o, far);
    pg_ins(o, rv_sll(T3, x, T3));
    pg_const(o, T0, 0);
    pg_place(o, end);
    pg_keep(o, i->d, PAOT_HI, T3);
    pg_keep(o, i->d, PAOT_LO, T0);
}

void pg_shift_right(gen *o, const paot_ins *i)
{
    word l = pg_low(o, i->a), n = pg_low(o, i->b);
    if (i->w != PAOT_I64) {
        bool u = i->w != PAOT_I32;
        int x = pg_rd(o, l, T0), d;
        if (n.kind == W_CONST) {
            if (n.v == 0) {
                pg_keep_int(o, i->d, x, !u);
                return;
            }
            d = pg_dest(o, i->d, PAOT_LO, 0, T2);
            pg_ins(o, u ? rv_srli(d, x, n.v) : rv_srai(d, x, n.v));
        } else {
            int y = pg_rd(o, n, T1);
            d = pg_dest(o, i->d, PAOT_LO, 0, T2);
            pg_ins(o, u ? rv_srl(d, x, y) : rv_sra(d, x, y));
        }
        pg_keep_int(o, i->d, d, !u);
        return;
    }
    word hw = pg_high(o, i->a);
    if (n.kind == W_CONST) {
        int k = n.v;
        if (k >= 32) {
            int y = pg_rd(o, hw, T1), d = pg_dest(o, i->d, PAOT_LO, 0, T2);
            if (k > 32) pg_ins(o, rv_srai(d, y, k - 32));
            else pg_move(o, d, y);
            pg_keep_int(o, i->d, d, true);
            return;
        }
        int x = pg_rd(o, l, T0), y = pg_rd(o, hw, T1);
        if (k == 0) {
            pg_move(o, T2, y);
            pg_keep(o, i->d, PAOT_LO, x);
            pg_keep(o, i->d, PAOT_HI, T2);
            return;
        }
        pg_ins(o, rv_srli(pg_to(o, T2), x, k));
        pg_ins(o, rv_slli(pg_to(o, T3), y, 32 - k));
        int d = pg_dest(o, i->d, PAOT_LO, pg_need(o, i->d, PAOT_HI) ? 1u << y : 0, T2);
        pg_ins(o, rv_or(d, T2, T3));
        if (pg_need(o, i->d, PAOT_HI)) {
            int h = pg_dest(o, i->d, PAOT_HI, 1u << d, T3);
            pg_ins(o, rv_srai(h, y, k));
            pg_keep(o, i->d, PAOT_HI, h);
        }
        pg_keep(o, i->d, PAOT_LO, d);
        return;
    }
    int32_t far = pg_label(o), end = pg_label(o);
    int y = pg_rd(o, n, T2);
    int z = pg_rd(o, hw, T1);
    pg_ins(o, rv_addi(pg_to(o, T3), y, -32));
    pg_branch(o, BGE, T3, ZERO, far);
    /* the low word: l >> n | h << 1 << (31 - n) */
    pg_ins(o, rv_xori(T3, y, 31));
    pg_ins(o, rv_slli(pg_to(o, T0), z, 1));
    pg_ins(o, rv_sll(T3, T0, T3));
    int x = pg_rd(o, l, T0);
    pg_ins(o, rv_srl(T0, x, y));
    pg_ins(o, rv_or(T3, T3, T0));
    pg_ins(o, rv_sra(pg_to(o, T1), z, y));
    pg_jump(o, end);
    pg_place(o, far);
    pg_ins(o, rv_sra(T3, z, T3));
    pg_ins(o, rv_srai(T1, z, 31));
    pg_place(o, end);
    pg_keep(o, i->d, PAOT_LO, T3);
    pg_keep(o, i->d, PAOT_HI, T1);
}

/* x / y or x % y, of int32 in registers, rounded down. k: the constant y is, or 0 */
static APART void divide_words(gen *o, const paot_ins *i, int x, int y, int64_t k)
{
    bool div = i->op != IR_MOD;
    if ((i->flags & IR_NN) || i->w == PAOT_U32) {
        bool u = i->w == PAOT_U32;
        pg_ins(o, div ? (u ? rv_divu(pg_to(o, T1), x, y) : rv_div(pg_to(o, T1), x, y)) : u ? rv_remu(pg_to(o, T1), x, y) : rv_rem(pg_to(o, T1), x, y));
        pg_keep_int(o, i->d, T1, false);
        return;
    }
    if (k > 0) {
        /* only a negative remainder has to be put right */
        if (div) {
            pg_ins(o, rv_div(pg_to(o, T1), x, y));
            pg_ins(o, rv_mul(pg_to(o, T3), T1, y));
            pg_ins(o, rv_sub(T3, x, T3));
            pg_ins(o, rv_srai(T3, T3, 31));
        } else {
            pg_ins(o, rv_rem(pg_to(o, T1), x, y));
            pg_ins(o, rv_srai(pg_to(o, T3), T1, 31));
            pg_ins(o, rv_and(T3, T3, y));
        }
        pg_ins(o, rv_add(T1, T1, T3));
        pg_keep_int(o, i->d, T1, true);
        return;
    }
    int32_t good = pg_label(o);
    if (div) pg_ins(o, rv_div(pg_to(o, T1), x, y));
    int r = div ? T3 : T1;
    pg_ins(o, rv_rem(pg_to(o, r), x, y));
    pg_branch(o, BEQ, r, ZERO, good);
    pg_ins(o, rv_xor(pg_to(o, T3), r, y));
    pg_branch(o, BGE, T3, ZERO, good);
    pg_ins(o, div ? rv_addi(T1, T1, -1) : rv_add(T1, T1, y));
    pg_place(o, good);
    if (div && pg_need(o, i->d, PAOT_HI)) {
        /* negative when a and b differ in sign: INT32_MIN / -1 does not */
        pg_ins(o, rv_xor(T3, x, y));
        pg_ins(o, rv_and(T3, T3, T1));
        pg_ins(o, rv_srai(T3, T3, 31));
        pg_keep(o, i->d, PAOT_HI, T3);
        pg_keep(o, i->d, PAOT_LO, T1);
    } else {
        pg_keep_int(o, i->d, T1, true);
    }
}

void pg_divide(gen *o, const paot_ins *i)
{
    int64_t k = pg_is_const(i->b) ? pg_const_of(o, i->b) : 0;
    if (i->w != PAOT_I64) {
        int x = pg_rd(o, pg_low(o, i->a), T0);
        divide_words(o, i, x, pg_rd(o, pg_low(o, i->b), T2), k);
        return;
    }
    /* two int32 in 64 bits are the rule */
    int32_t slow = pg_stub_back(o, S_WIDE, i->site, 0);
    int y = pg_rd(o, pg_low(o, i->b), T2);
    if (one_word(o, i->b) != 1) unless_int32(o, i->b, y, pg_rd(o, pg_high(o, i->b), T3), T0, slow);
    int x = pg_rd(o, pg_low(o, i->a), T0);
    if (one_word(o, i->a) != 1) unless_int32(o, i->a, x, pg_rd(o, pg_high(o, i->a), T1), T3, slow);
    paot_ins j = *i;
    j.w = PAOT_I32;
    divide_words(o, &j, x, y, k == (int32_t)k ? k : 0);
    pg_back_here(o, slow);
}

void pg_absolute(gen *o, const paot_ins *i)
{
    bool wide = i->w == PAOT_I64, both = pg_need(o, i->d, PAOT_HI);
    int x = pg_rd(o, pg_low(o, i->a), T0);
    if (!wide) {
        pg_ins(o, rv_srai(pg_to(o, T1), x, 31));
        pg_ins(o, rv_xor(pg_to(o, T2), x, T1));
        pg_ins(o, rv_sub(T2, T2, T1));
        pg_keep_int(o, i->d, T2, false);
        return;
    }
    int h = pg_rd(o, pg_high(o, i->a), T1);
    pg_ins(o, rv_srai(pg_to(o, T3), h, 31));
    if (both) {
        pg_ins(o, rv_xor(pg_to(o, T1), h, T3));
        pg_ins(o, rv_sub(T1, T1, T3));              /* + 1 when negative ... */
    }
    pg_ins(o, rv_xor(pg_to(o, T2), x, T3));
    pg_ins(o, rv_sub(T2, T2, T3));
    if (both) {
        pg_ins(o, rv_sltu(pg_to(o, T0), ZERO, T2));    /* ... but only when the low word was 0 */
        pg_ins(o, rv_and(T0, T0, T3));
        pg_ins(o, rv_sub(T1, T1, T0));
        pg_keep(o, i->d, PAOT_HI, T1);
    }
    pg_keep(o, i->d, PAOT_LO, T2);
}

void pg_check_fit(gen *o, const paot_ins *i)
{
    int from = pg_type(o, i->a), t = o->f->regs.v[i->d].type;
    int32_t l = (i->flags & IR_SUM) ? pg_stub(o, S_SUM, i->site, i->a, 0, 0, 0) : pg_fail_value(o, i->site, i->a, 0);
    int x = pg_rd(o, pg_low(o, i->a), T0);
    if (from == PAOT_I64) {
        int h = pg_rd(o, pg_high(o, i->a), T1);
        if (t == PAOT_I32) pg_ins(o, rv_srai(pg_to(o, T2), x, 31));
        pg_branch(o, BNE, h, t == PAOT_I32 ? T2 : ZERO, l);
    } else if (from != t && from != PAOT_BOOL) {
        pg_branch(o, BLT, x, ZERO, l);
    }
    pg_keep(o, i->d, PAOT_LO, x);
}

/* ---- shifts by any number ------------------------------------------------ */

/* The shift stays within 0..31 and, to the left, x is an int32: then the
 * result always fits */
void pg_shift_trap(gen *o, const paot_ins *i)
{
    bool left = i->op == IR_SHLT;
    int32_t slow = pg_stub_back(o, S_WIDE, i->site, 0);
    int64_t k = pg_is_const(i->b) ? pg_const_of(o, i->b) : 0;
    if (k < 0 || k > 31) {
        pg_jump(o, slow);
        pg_back_here(o, slow);
        return;
    }
    int n = pg_rd(o, pg_low(o, i->b), T2);
    if (!pg_is_const(i->b)) {
        if (pg_type(o, i->b) == PAOT_I64) pg_branch(o, BNE, pg_rd(o, pg_high(o, i->b), T3), ZERO, slow);
        pg_ins(o, rv_sltiu(pg_to(o, T3), n, 32));
        pg_branch(o, BEQ, T3, ZERO, slow);
    }
    int l = pg_rd(o, pg_low(o, i->a), T0);
    if (left) {
        if (one_word(o, i->a) != 1) unless_int32(o, i->a, l, pg_rd(o, pg_high(o, i->a), T1), T3, slow);
        pg_ins(o, rv_xori(pg_to(o, T3), n, 31));
        pg_ins(o, rv_srai(pg_to(o, T1), l, 1));
        pg_ins(o, rv_sra(T1, T1, T3));           /* x >> (32 - n) */
        pg_ins(o, rv_sll(pg_to(o, T0), l, n));
    } else {
        int h = pg_rd(o, pg_high(o, i->a), T1);
        pg_ins(o, rv_srl(pg_to(o, T0), l, n));
        pg_ins(o, rv_xori(pg_to(o, T3), n, 31));
        pg_ins(o, rv_sll(T3, h, T3));
        pg_ins(o, rv_slli(T3, T3, 1));           /* h << (32 - n) */
        pg_ins(o, rv_or(T0, T0, T3));
        pg_ins(o, rv_sra(pg_to(o, T1), h, n));
    }
    pg_keep(o, i->d, PAOT_LO, T0);
    pg_keep(o, i->d, PAOT_HI, T1);
    pg_back_here(o, slow);
}

/* ---- the int64 way ------------------------------------------------------- */

/* These work on a0..a3 = the two operands, may use a4..a7, and leave the
 * result in T0, T1 and in T2 whether it did not fit (not 0) */

/* lo:hi = -lo:hi where m is -1; not when it is 0 */
static void negate_if(gen *o, int m, int lo, int hi, int t)
{
    pg_ins(o, rv_xor(lo, lo, m));
    pg_ins(o, rv_xor(hi, hi, m));
    pg_ins(o, rv_sub(lo, lo, m));
    pg_ins(o, rv_sltiu(t, lo, 1));
    pg_ins(o, rv_and(t, t, m));
    pg_ins(o, rv_add(hi, hi, t));
}

/* The product of the absolute values, then its sign */
static void wide_multiply(gen *o)
{
    pg_ins(o, rv_xor(A6, A1, A3));
    for (int r = A0; r <= A2; r += 2) {
        pg_ins(o, rv_srai(A4, r + 1, 31));
        negate_if(o, A4, r, r + 1, A5);
    }
    pg_ins(o, rv_sltu(A4, ZERO, A1));            /* both have a high word, */
    pg_ins(o, rv_sltu(A5, ZERO, A3));
    pg_ins(o, rv_and(T2, A4, A5));
    pg_ins(o, rv_mulhu(A7, A1, A2));             /* or high * low is more than a word, */
    pg_ins(o, rv_or(T2, T2, A7));
    pg_ins(o, rv_mulhu(A7, A0, A3));
    pg_ins(o, rv_or(T2, T2, A7));
    pg_ins(o, rv_mul(A4, A1, A2));
    pg_ins(o, rv_mul(A5, A0, A3));
    pg_ins(o, rv_add(A4, A4, A5));
    pg_ins(o, rv_mulhu(A5, A0, A2));
    pg_ins(o, rv_mul(T0, A0, A2));
    pg_ins(o, rv_add(T1, A5, A4));
    pg_ins(o, rv_sltu(A7, T1, A5));              /* or the sum of the high words is, */
    pg_ins(o, rv_or(T2, T2, A7));
    pg_ins(o, rv_srai(A4, A6, 31));
    negate_if(o, A4, T0, T1, A5);
    pg_ins(o, rv_xor(A4, T1, A6));               /* or it has the wrong sign and is not 0 */
    pg_ins(o, rv_srli(A4, A4, 31));
    pg_ins(o, rv_or(A5, T0, T1));
    pg_ins(o, rv_sltu(A5, ZERO, A5));
    pg_ins(o, rv_and(A4, A4, A5));
    pg_ins(o, rv_or(T2, T2, A4));
}

/* T0, T1 = lo, hi shifted by k within 0..63. t is lost */
static void shift_pair(gen *o, bool left, int lo, int hi, int k, int t)
{
    int32_t far = pg_label(o), end = pg_label(o);
    pg_ins(o, rv_addi(t, k, -32));
    pg_branch(o, BGE, t, ZERO, far);
    pg_ins(o, rv_xori(t, k, 31));
    if (left) {
        pg_ins(o, rv_srli(T1, lo, 1));
        pg_ins(o, rv_srl(T1, T1, t));
        pg_ins(o, rv_sll(t, hi, k));
        pg_ins(o, rv_or(T1, T1, t));
        pg_ins(o, rv_sll(T0, lo, k));
        pg_jump(o, end);
        pg_place(o, far);
        pg_ins(o, rv_sll(T1, lo, t));
        pg_const(o, T0, 0);
    } else {
        pg_ins(o, rv_slli(T0, hi, 1));
        pg_ins(o, rv_sll(T0, T0, t));
        pg_ins(o, rv_srl(t, lo, k));
        pg_ins(o, rv_or(T0, T0, t));
        pg_ins(o, rv_sra(T1, hi, k));
        pg_jump(o, end);
        pg_place(o, far);
        pg_ins(o, rv_sra(T0, hi, t));
        pg_ins(o, rv_srai(T1, hi, 31));
    }
    pg_place(o, end);
}

/* paot_shift_left, or paot_shift_right */
static void wide_shift(gen *o, bool left)
{
    int32_t big = pg_label(o), known = pg_label(o), right = pg_label(o), fits = pg_label(o), end = pg_label(o);
    pg_ins(o, rv_srai(A5, A2, 31));              /* a4 = the number within -64..64 */
    pg_branch(o, BNE, A5, A3, big);
    pg_ins(o, rv_addi(A6, A2, 64));
    pg_ins(o, rv_sltiu(A6, A6, 129));
    pg_move(o, A4, A2);
    pg_branch(o, BNE, A6, ZERO, known);
    pg_place(o, big);
    pg_ins(o, rv_srai(A4, A3, 31));
    pg_ins(o, rv_ori(A4, A4, 1));
    pg_ins(o, rv_slli(A4, A4, 6));
    pg_place(o, known);
    if (!left) pg_ins(o, rv_sub(A4, ZERO, A4));
    pg_const(o, T0, 0);
    pg_const(o, T1, 0);
    pg_const(o, T2, 0);
    pg_ins(o, rv_or(A5, A0, A1));
    pg_branch(o, BEQ, A5, ZERO, end);
    pg_const(o, A6, 63);
    pg_branch(o, BLT, A4, ZERO, right);
    pg_const(o, T2, 1);
    pg_branch(o, BLT, A6, A4, end);
    shift_pair(o, true, A0, A1, A4, A5);
    pg_move(o, A2, T0);
    pg_move(o, A3, T1);
    shift_pair(o, false, A2, A3, A4, A5);        /* and back: is it x again? */
    pg_ins(o, rv_xor(T0, T0, A0));
    pg_ins(o, rv_xor(T1, T1, A1));
    pg_ins(o, rv_or(T2, T0, T1));
    pg_move(o, T0, A2);
    pg_move(o, T1, A3);
    pg_jump(o, end);
    pg_place(o, right);
    pg_ins(o, rv_sub(A4, ZERO, A4));
    pg_branch(o, BGE, A6, A4, fits);
    pg_move(o, A4, A6);
    pg_place(o, fits);
    shift_pair(o, false, A0, A1, A4, A5);
    pg_place(o, end);
}

void pg_wide(gen *o, const paot_ins *i, int32_t back)
{
    bool div = i->op == IR_DIV || i->op == IR_DIVT || i->op == IR_MOD;
    pg_save(o, div, false);
    if (div) pg_find_fn(o, i->op == IR_MOD ? FN_MOD64 : FN_DIV64);
    pg_two_wide(o, i->a, i->b);
    for (int r = T0; r <= T2; r++) pg_to(o, r);
    if (div) {
        if (i->op == IR_DIVT) {                  /* T2 = 0 for INT64_MIN / -1 */
            int32_t good = pg_label(o);
            pg_ins(o, rv_and(A4, A2, A3));
            pg_ins(o, rv_addi(A4, A4, 1));
            pg_const(o, A5, INT32_MIN);
            pg_ins(o, rv_xor(A5, A5, A1));
            pg_ins(o, rv_or(A4, A4, A5));
            pg_ins(o, rv_or(A4, A4, A0));
            pg_branch(o, BNE, A4, ZERO, good);
            pg_save(o, div, true);
            pg_jump(o, pg_fail_zero(o, i->site));
            pg_place(o, good);
        }
        pg_call_fn(o);
        pg_move(o, T0, A0);
        pg_move(o, T1, A1);
    } else if (i->op == IR_MULT) {
        wide_multiply(o);
    } else {
        wide_shift(o, i->op == IR_SHLT);
    }
    pg_save(o, div, true);
    if (!div) pg_branch(o, BNE, T2, ZERO, pg_fail_zero(o, i->site));
    pg_keep(o, i->d, PAOT_LO, T0);
    pg_keep(o, i->d, PAOT_HI, T1);
    pg_jump(o, back);
}
