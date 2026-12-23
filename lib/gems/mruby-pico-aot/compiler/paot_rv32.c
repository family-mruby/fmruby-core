/*
 * Instructions for the ESP32-P4 (RV32IM so far: methods with float32 are
 * refused). One IR instruction after the other, each on the places
 * paot_allocate() gave; what a check does when it fails stands behind the
 * method (the stubs), so that the usual way runs straight.
 *
 * A method's code is int32_t f(paot_ctx *c, const paot_slot *args), like a
 * paot_entry, and methods call each other the same way: arguments go through
 * the caller's frame, the result through c->ret.
 *
 * The frame: 0..area: arguments of a call, or the numbers of a 64-bit
 * division; then the cells that got no register; then the saved registers.
 *
 * T0..T3 never hold a cell. An instruction that writes a part of d before it
 * has read all its operands looks at whether they share a register (busy).
 */
#include "paot_mach.h"
#include "paot_rv32_asm.h"

enum { ZERO = 0, RA = 1, SP = 2, A0 = 10, A1 = 11, T0 = 5, T1 = 6, T2 = 7, T3 = RA };

/* paot_ctx on a 32-bit CPU (test/rv32_run.c looks) */
enum { CTX_STOP = 0, CTX_IV = 4, CTX_RET = 8, CTX_VALUE = 16 };
enum { VAL_TT = 8 };             /* paot_val */

static const uint8_t REGS[] = {
    17, 16, 15, 14, 13, 12, 11, 10, 28, 29, 30, 31,          /* a7..a0, t3..t6 */
    8, 9, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27             /* s0..s11 */
};
#define KEPT 0x0ffc0300u         /* s0..s11 */
static const paot_regset SET = { REGS, sizeof REGS, KEPT };

/* A word that can be read: a constant, a register or a word of the frame, or
 * the sign of one of these (0 or -1) */
typedef struct { uint8_t kind, reg, sign; int32_t v; } word;
enum { W_CONST, W_REG, W_FRAME };

typedef struct { int32_t at, label; uint8_t branch, far; } fix;

typedef enum {
    S_VALUE,                     /* fails: value = a + off */
    S_ZERO,                      /* fails: value = 0 */
    S_PAIR,                      /* fails: value = registers lo, hi */
    S_OVER,                      /* fails: value = lo, which has the wrong sign */
    S_SUM,                       /* CHK.SUM: a may be the marker b */
    S_WRAP,                      /* a negative index */
    S_DIV,                       /* the long way to divide */
    S_STOP
} skind;

typedef struct {
    int32_t label, back;
    int32_t ins;
    int32_t site;
    paot_opnd a;
    int16_t off;
    uint8_t kind, lo, hi;
} stub;

typedef struct {
    paot_img *g;
    paot_mach *m;
    paot_comp *c;
    paot_func *f;
    int32_t i;                   /* the instruction being written */
    uint32_t used;               /* registers written */
    int32_t area, cells;         /* the frame */
    int32_t epilogue, fail, fail32;      /* labels */
    int32_t nlabels;
    PAOT_VEC(uint32_t) code;
    PAOT_VEC(int32_t) labels;    /* where they are, or -1. The first ins.n are the instructions */
    PAOT_VEC(fix) fixes;
    PAOT_VEC(stub) stubs;
} gen;

/* Kept apart, or each of the many callers gets a copy of it */
#define APART __attribute__((noinline))

static APART void INS(gen *o, uint32_t w) { *PUSH(o->c, o->code) = w; }

/* ---- registers and memory ------------------------------------------------ */

/* What rd is written with goes through here: the saved registers follow from it */
static int to(gen *o, int rd)
{
    o->used |= 1u << rd;
    return rd;
}

static APART void load_const(gen *o, int rd, int32_t v)
{
    to(o, rd);
    if (rv_fits12(v)) {
        INS(o, rv_addi(rd, ZERO, v));
        return;
    }
    INS(o, rv_lui(rd, (uint32_t)v + 0x800));
    int32_t low = (int32_t)((uint32_t)v << 20) >> 20;
    if (low) INS(o, rv_addi(rd, rd, low));
}

static APART void move(gen *o, int rd, int rs)
{
    if (rd != rs) INS(o, rv_addi(to(o, rd), rs, 0));
}

static int32_t frame_at(const gen *o, int place) { return o->area + 4 * (place - PAOT_IN_FRAME); }

/* The registers that hold w, or t after loading it there */
static APART int rd(gen *o, word w, int t)
{
    int r = ZERO;
    if (w.kind == W_CONST) {
        if (w.v == 0) return ZERO;
        load_const(o, t, w.v);
        return t;
    }
    if (w.kind == W_REG) {
        r = w.reg;
    } else {
        INS(o, rv_lw(to(o, t), w.v, SP));
        r = t;
    }
    if (!w.sign) return r;
    INS(o, rv_srai(to(o, t), r, 31));
    return t;
}

static word constant(int32_t v)
{
    word w = { W_CONST, 0, 0, v };
    return w;
}

static word cell(const gen *o, int32_t c)
{
    word w = { W_REG, 0, 0, 0 };
    int p = o->m->place[c];
    if (p == PAOT_NO_PLACE) return constant(0);
    if (p >= PAOT_IN_FRAME) {
        w.kind = W_FRAME;
        w.v = frame_at(o, p);
    } else {
        w.reg = (uint8_t)p;
    }
    return w;
}

static int opnd_type(const gen *o, paot_opnd a) { return (a & PAOT_K) ? PAOT_I64 : o->f->regs.v[a].type; }

static int64_t const_of(const gen *o, paot_opnd a) { return o->f->consts.v[a & ~PAOT_K].v.i; }

static bool is_const(paot_opnd a) { return (a & PAOT_K) != 0; }

static APART word low(const gen *o, paot_opnd a)
{
    return is_const(a) ? constant((int32_t)const_of(o, a)) : cell(o, o->m->cell[a]);
}

static APART word high(const gen *o, paot_opnd a)
{
    if (is_const(a)) return constant((int32_t)(const_of(o, a) >> 32));
    int t = o->f->regs.v[a].type;
    if (t == PAOT_I64) return cell(o, o->m->cell[a] + 1);
    if (t != PAOT_I32) return constant(0);
    word w = low(o, a);
    if (w.kind == W_CONST) return constant(0);
    w.sign = 1;
    return w;
}

/* The registers these words are in: not to be written yet */
static uint32_t busy(word w) { return w.kind == W_REG ? 1u << w.reg : 0; }

static bool need(const gen *o, int32_t d, int part) { return paot_needed(o->m, d, part, o->i); }

/* The register to make this part of d in: its own, unless it is busy or it has
 * none; then t, and keep() brings it home */
static APART int dest(gen *o, int32_t d, int part, uint32_t not_yet, int t)
{
    if (!need(o, d, part)) return to(o, t);
    int p = o->m->place[o->m->cell[d] + (part == PAOT_HI)];
    return to(o, p < PAOT_IN_FRAME && !(not_yet >> p & 1) ? p : t);
}

static APART void keep(gen *o, int32_t d, int part, int r)
{
    if (!need(o, d, part)) return;
    int p = o->m->place[o->m->cell[d] + (part == PAOT_HI)];
    if (p >= PAOT_IN_FRAME) INS(o, rv_sw(r, frame_at(o, p), SP));
    else move(o, p, r);
}

/* d = the low word in r and its sign, or 0 */
static void keep_int(gen *o, int32_t d, int r, bool sign)
{
    if (need(o, d, PAOT_HI)) {
        if (o->m->place[o->m->cell[d] + 1] == r) {
            move(o, to(o, T2), r);
            r = T2;
        }
        if (sign) {
            int h = dest(o, d, PAOT_HI, 1u << r, T3);
            INS(o, rv_srai(h, r, 31));
            keep(o, d, PAOT_HI, h);
        } else {
            keep(o, d, PAOT_HI, ZERO);
        }
    }
    keep(o, d, PAOT_LO, r);
}

/* ---- labels -------------------------------------------------------------- */

static int32_t new_label(gen *o)
{
    *PUSH(o->c, o->labels) = -1;
    return o->labels.n - 1;
}

static void place_label(gen *o, int32_t l) { o->labels.v[l] = o->code.n; }

static void jump(gen *o, int32_t label)
{
    fix *x = PUSH(o->c, o->fixes);
    x->at = o->code.n;
    x->label = label;
    x->branch = 0;
    INS(o, 0);
}

static APART void branch(gen *o, uint32_t f3, int a, int b, int32_t label)
{
    fix *x = PUSH(o->c, o->fixes);
    x->at = o->code.n;
    x->label = label;
    x->branch = 1;
    INS(o, rv_branch(f3, a, b, 0));
}

enum { BEQ = 0, BNE = 1, BLT = 4, BGE = 5, BLTU = 6, BGEU = 7 };

static int32_t new_stub(gen *o, skind kind, int32_t site, paot_opnd a, int off, int lo, int hi)
{
    if (kind <= S_OVER || kind == S_STOP) {
        for (int32_t k = 0; k < o->stubs.n; k++) {
            const stub *t = &o->stubs.v[k];
            if (t->kind == kind && t->site == site && t->a == a && t->off == off && t->lo == lo && t->hi == hi) return t->label;
        }
    }
    int32_t l = new_label(o);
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

static int32_t returning_stub(gen *o, skind kind, int32_t site, paot_opnd a)
{
    int32_t l = new_stub(o, kind, site, a, 0, 0, 0), b = new_label(o);
    o->stubs.v[o->stubs.n - 1].back = b;
    return l;
}

static void back_here(gen *o, int32_t l)
{
    for (int32_t k = o->stubs.n - 1; k >= 0; k--) {
        if (o->stubs.v[k].label != l) continue;
        place_label(o, o->stubs.v[k].back);
        return;
    }
}

static int32_t zero_stub(gen *o, int32_t site) { return new_stub(o, S_ZERO, site, 0, 0, 0, 0); }
static int32_t value_stub(gen *o, int32_t site, paot_opnd a, int off) { return new_stub(o, S_VALUE, site, a, off, 0, 0); }

/* ---- comparisons --------------------------------------------------------- */

static paot_cc opposite(paot_cc cc)
{
    static const uint8_t t[] = { CC_NE, CC_EQ, CC_GE, CC_GT, CC_LE, CC_LT };
    return (paot_cc)t[cc];
}

static void branch_if(gen *o, paot_cc cc, int w, paot_opnd a, paot_opnd b, int32_t label)
{
    if (cc == CC_GT || cc == CC_LE) {        /* b < a, b >= a */
        paot_opnd t = a;
        a = b;
        b = t;
        cc = cc == CC_GT ? CC_LT : CC_GE;
    }
    if (w != PAOT_I64) {
        bool u = w == PAOT_U32;
        int x = rd(o, low(o, a), T0), y = rd(o, low(o, b), T1);
        branch(o, cc == CC_EQ ? BEQ : cc == CC_NE ? BNE : cc == CC_LT ? (u ? BLTU : BLT) : u ? BGEU : BGE, x, y, label);
        return;
    }
    int32_t no = new_label(o);
    int x = rd(o, high(o, a), T0), y = rd(o, high(o, b), T1);
    if (cc == CC_EQ || cc == CC_NE) {
        branch(o, BNE, x, y, cc == CC_EQ ? no : label);
        x = rd(o, low(o, a), T0);
        y = rd(o, low(o, b), T1);
        branch(o, cc == CC_EQ ? BEQ : BNE, x, y, label);
    } else {
        branch(o, BLT, cc == CC_LT ? x : y, cc == CC_LT ? y : x, label);
        branch(o, BNE, x, y, no);
        x = rd(o, low(o, a), T0);
        y = rd(o, low(o, b), T1);
        branch(o, cc == CC_LT ? BLTU : BGEU, x, y, label);
    }
    place_label(o, no);
}

static void compare(gen *o, const paot_ins *i)
{
    if (i->w == PAOT_I64) {
        int32_t yes = new_label(o), end = new_label(o);
        branch_if(o, (paot_cc)i->cc, PAOT_I64, i->a, i->b, yes);
        load_const(o, T0, 0);
        jump(o, end);
        place_label(o, yes);
        load_const(o, T0, 1);
        place_label(o, end);
        keep(o, i->d, PAOT_LO, T0);
        return;
    }
    bool u = i->w == PAOT_U32, swap = i->cc == CC_GT || i->cc == CC_LE;
    int x = rd(o, low(o, swap ? i->b : i->a), T0), y = rd(o, low(o, swap ? i->a : i->b), T1);
    int d = dest(o, i->d, PAOT_LO, 0, T0);
    if (i->cc == CC_EQ || i->cc == CC_NE) {
        INS(o, rv_xor(d, x, y));
        INS(o, i->cc == CC_EQ ? rv_sltiu(d, d, 1) : rv_sltu(d, ZERO, d));
    } else {
        INS(o, u ? rv_sltu(d, x, y) : rv_slt(d, x, y));
        if (i->cc == CC_GE || i->cc == CC_LE) INS(o, rv_xori(d, d, 1));
    }
    keep(o, i->d, PAOT_LO, d);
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
    int x = rd(o, a, T0);
    if (b.kind == W_CONST && op != IR_MUL) {
        int64_t v = op == IR_SUB ? -(int64_t)b.v : b.v;
        if (v == 0 && op != IR_AND) return x;
        if (v == 0) return ZERO;
        if (v == -1 && op == IR_AND) return x;
        if (rv_fits12(v)) {
            int32_t k = (int32_t)v;
            INS(o, op == IR_AND ? rv_andi(d, x, k) : op == IR_OR ? rv_ori(d, x, k) :
                   op == IR_XOR ? rv_xori(d, x, k) : rv_addi(d, x, k));
            return d;
        }
    }
    INS(o, plain(op, d, x, rd(o, b, T1)));
    return d;
}

static void bits(gen *o, const paot_ins *i)
{
    word al = low(o, i->a), bl = low(o, i->b);
    bool wide = need(o, i->d, PAOT_HI);
    word ah = constant(0), bh = constant(0);
    if (wide) ah = high(o, i->a), bh = high(o, i->b);
    int d = dest(o, i->d, PAOT_LO, wide ? busy(ah) | busy(bh) : 0, T2);
    int l = word_op(o, i->op, d, al, bl);
    if (wide) {
        move(o, d, l);           /* where it is may be the home of the high word */
        l = d;
        int h = dest(o, i->d, PAOT_HI, 1u << d, T3);
        keep(o, i->d, PAOT_HI, word_op(o, i->op, h, ah, bh));
    }
    keep(o, i->d, PAOT_LO, l);
}

static void add_sub(gen *o, const paot_ins *i)
{
    if (!need(o, i->d, PAOT_HI)) {
        bits(o, i);
        return;
    }
    word al = low(o, i->a), bl = low(o, i->b), ah = high(o, i->a), bh = high(o, i->b);
    if (bl.kind == W_CONST && bl.v == 0) {       /* no carry */
        bits(o, i);
        return;
    }
    /* T2 = low word, T3 = carry or borrow */
    int x = rd(o, al, T0), y = rd(o, bl, T1), d;
    if (i->op == IR_ADD) {
        d = dest(o, i->d, PAOT_LO, busy(ah) | busy(bh) | 1u << x | 1u << y, T2);
        INS(o, rv_add(d, x, y));
        INS(o, rv_sltu(to(o, T3), d, y == ZERO ? x : y));
    } else {
        INS(o, rv_sltu(to(o, T3), x, y));
        d = dest(o, i->d, PAOT_LO, busy(ah) | busy(bh), T2);
        INS(o, rv_sub(d, x, y));
    }
    int xh = rd(o, ah, T0), yh = rd(o, bh, T1), h = dest(o, i->d, PAOT_HI, 1u << d, T0);
    if (i->op == IR_ADD) {
        if (yh == ZERO) {
            INS(o, rv_add(h, xh, T3));
        } else {
            INS(o, rv_add(to(o, T0), xh, yh));
            INS(o, rv_add(h, T0, T3));
        }
    } else {
        if (yh != ZERO) INS(o, rv_sub(to(o, T0), xh, yh));
        INS(o, rv_sub(h, yh != ZERO ? T0 : xh, T3));
    }
    keep(o, i->d, PAOT_HI, h);
    keep(o, i->d, PAOT_LO, d);
}

/* What fits one word: 1 signed, 2 unsigned, 0 neither */
static int one_word(const gen *o, paot_opnd a)
{
    if (is_const(a)) {
        int64_t v = const_of(o, a);
        return v == (int32_t)v ? 1 : v == (int64_t)(uint32_t)v ? 2 : 0;
    }
    int t = o->f->regs.v[a].type;
    return t == PAOT_I32 ? 1 : t == PAOT_I64 ? 0 : 2;
}

static void multiply(gen *o, const paot_ins *i)
{
    if (!need(o, i->d, PAOT_HI)) {
        bits(o, i);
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
        int x = rd(o, low(o, a), T0), y = rd(o, low(o, b), T1);
        int h = dest(o, i->d, PAOT_HI, 1u << x | 1u << y, T2);
        INS(o, ka != kb ? rv_mulhsu(h, x, y) : ka == 1 ? rv_mulh(h, x, y) : rv_mulhu(h, x, y));
        int d = dest(o, i->d, PAOT_LO, 1u << h, T3);
        INS(o, rv_mul(d, x, y));
        keep(o, i->d, PAOT_HI, h);
        keep(o, i->d, PAOT_LO, d);
        return;
    }
    int x = rd(o, low(o, a), T0), y = rd(o, low(o, b), T1);
    INS(o, rv_mulhu(to(o, T2), x, y));
    INS(o, rv_mul(to(o, T3), x, rd(o, high(o, b), T3)));
    INS(o, rv_add(T2, T2, T3));
    INS(o, rv_mul(T3, y, rd(o, high(o, a), T3)));
    INS(o, rv_add(T2, T2, T3));
    int d = dest(o, i->d, PAOT_LO, 0, T0);
    INS(o, rv_mul(d, x, y));
    keep(o, i->d, PAOT_HI, T2);
    keep(o, i->d, PAOT_LO, d);
}

/* Fails when the result does not fit; d is written before the branch only
 * where the stub does not need the operands */
static void add_sub_trap(gen *o, const paot_ins *i)
{
    bool sub = i->op == IR_SUBT;
    if (i->w == PAOT_I64) {
        word ah = high(o, i->a), bh = high(o, i->b);
        int x = rd(o, low(o, i->a), T0), y = rd(o, low(o, i->b), T1);
        INS(o, sub ? rv_sltu(to(o, T3), x, y) : rv_add(to(o, T2), x, y));
        INS(o, sub ? rv_sub(to(o, T2), x, y) : rv_sltu(to(o, T3), T2, y == ZERO ? x : y));
        int xh = rd(o, ah, T0), yh = rd(o, bh, T1);
        /* T3 = the high word; T0 = (it differs in sign from a) and (a and b: alike, or not for sub) */
        if (sub) {
            INS(o, rv_add(T3, T3, yh));
            INS(o, rv_sub(T3, xh, T3));
        } else {
            INS(o, rv_add(T3, T3, xh));
            INS(o, rv_add(T3, T3, yh));
        }
        INS(o, rv_xor(to(o, T1), xh, yh));
        if (!sub) INS(o, rv_xori(T1, T1, -1));
        INS(o, rv_xor(to(o, T0), xh, T3));
        INS(o, rv_and(T0, T0, T1));
        branch(o, BLT, T0, ZERO, zero_stub(o, i->site));
        keep(o, i->d, PAOT_LO, T2);
        keep(o, i->d, PAOT_HI, T3);
        return;
    }
    int x = rd(o, low(o, i->a), T0);
    int64_t k = is_const(i->b) ? (sub ? -(int64_t)(int32_t)const_of(o, i->b) : (int32_t)const_of(o, i->b)) : INT64_MAX;
    if (k == 0) {
        keep(o, i->d, PAOT_LO, x);
        return;
    }
    if (k != INT64_MAX && k == (int32_t)k) {
        int y = rv_fits12(k) ? -1 : (load_const(o, T1, (int32_t)k), T1);
        int d = dest(o, i->d, PAOT_LO, 1u << x, T2);
        INS(o, y < 0 ? rv_addi(d, x, (int32_t)k) : rv_add(d, x, y));
        branch(o, BLT, k > 0 ? d : x, k > 0 ? x : d, new_stub(o, S_OVER, i->site, 0, 0, d, 0));
        keep(o, i->d, PAOT_LO, d);
        return;
    }
    int y = rd(o, low(o, i->b), T1);
    int d = dest(o, i->d, PAOT_LO, 1u << x | 1u << y, T2);
    if (sub) {
        INS(o, rv_sub(d, x, y));
        INS(o, rv_slt(to(o, T3), x, y));
        INS(o, rv_srli(to(o, T0), d, 31));
    } else {
        INS(o, rv_add(d, x, y));
        INS(o, rv_slt(to(o, T3), d, x));
        INS(o, rv_srli(to(o, T0), y, 31));
    }
    branch(o, BNE, T0, T3, new_stub(o, S_OVER, i->site, 0, 0, d, 0));
    keep(o, i->d, PAOT_LO, d);
}

static void multiply_trap(gen *o, const paot_ins *i)
{
    if (i->w == PAOT_I64) paot_refuse(o->c, o->f->line, "int64 multiplication that may need more than 64 bits is not made for this CPU yet");
    int x = rd(o, low(o, i->a), T0), y = rd(o, low(o, i->b), T1);
    INS(o, rv_mulh(to(o, T2), x, y));
    INS(o, rv_mul(to(o, T3), x, y));
    INS(o, rv_srai(to(o, T0), T3, 31));
    branch(o, BNE, T0, T2, new_stub(o, S_PAIR, i->site, 0, 0, T3, T2));
    keep(o, i->d, PAOT_LO, T3);
}

static APART void shift_left(gen *o, const paot_ins *i)
{
    word l = low(o, i->a), n = low(o, i->b);
    bool wide = need(o, i->d, PAOT_HI);
    if (!wide) {
        int x = rd(o, l, T0);
        if (n.kind == W_CONST) {
            int d = dest(o, i->d, PAOT_LO, 0, T2);
            if (n.v > 31) load_const(o, d, 0);
            else INS(o, rv_slli(d, x, n.v));
            keep(o, i->d, PAOT_LO, d);
            return;
        }
        int y = rd(o, n, T1), d = to(o, T2);
        INS(o, rv_sll(d, x, y));
        if (opnd_type(o, (paot_opnd)i->d) == PAOT_I64) {     /* 32 and more: 0 */
            INS(o, rv_sltiu(to(o, T3), y, 32));
            INS(o, rv_sub(T3, ZERO, T3));
            INS(o, rv_and(d, d, T3));
        }
        keep(o, i->d, PAOT_LO, d);
        return;
    }
    word hw = high(o, i->a);
    if (n.kind == W_CONST) {
        int k = n.v;
        if (k >= 32) {
            int x = rd(o, l, T0), h = dest(o, i->d, PAOT_HI, 0, T2);
            INS(o, rv_slli(h, x, k - 32));
            keep(o, i->d, PAOT_HI, h);
            keep(o, i->d, PAOT_LO, ZERO);
            return;
        }
        int x = rd(o, l, T0);
        if (k && hw.sign) {
            int h = dest(o, i->d, PAOT_HI, 1u << x, T2);
            INS(o, rv_srai(h, x, 32 - k));
            int d = dest(o, i->d, PAOT_LO, 1u << h, T3);
            INS(o, rv_slli(d, x, k));
            keep(o, i->d, PAOT_HI, h);
            keep(o, i->d, PAOT_LO, d);
            return;
        }
        int y = rd(o, hw, T1);
        if (k) {
            INS(o, rv_srli(to(o, T2), x, 32 - k));
            INS(o, rv_slli(to(o, T3), y, k));
            INS(o, rv_or(T2, T2, T3));
            INS(o, rv_slli(to(o, T0), x, k));
            keep(o, i->d, PAOT_HI, T2);
            keep(o, i->d, PAOT_LO, T0);
        } else {
            move(o, T2, y);
            keep(o, i->d, PAOT_LO, x);
            keep(o, i->d, PAOT_HI, T2);
        }
        return;
    }
    int32_t far = new_label(o), end = new_label(o);
    int y = rd(o, n, T2);
    INS(o, rv_addi(to(o, T3), y, -32));
    int x = rd(o, l, T0);
    branch(o, BGE, T3, ZERO, far);
    /* the high word: h << n | l >> 1 >> (31 - n) */
    INS(o, rv_xori(T3, y, 31));
    INS(o, rv_srli(to(o, T1), x, 1));
    INS(o, rv_srl(T3, T1, T3));
    int z = rd(o, hw, T1);
    INS(o, rv_sll(T1, z, y));
    INS(o, rv_or(T3, T3, T1));
    INS(o, rv_sll(to(o, T0), x, y));
    jump(o, end);
    place_label(o, far);
    INS(o, rv_sll(T3, x, T3));
    load_const(o, T0, 0);
    place_label(o, end);
    keep(o, i->d, PAOT_HI, T3);
    keep(o, i->d, PAOT_LO, T0);
}

static APART void shift_right(gen *o, const paot_ins *i)
{
    word l = low(o, i->a), n = low(o, i->b);
    if (i->w != PAOT_I64) {
        bool u = i->w != PAOT_I32;
        int x = rd(o, l, T0), d;
        if (n.kind == W_CONST) {
            if (n.v == 0) {
                keep_int(o, i->d, x, !u);
                return;
            }
            d = dest(o, i->d, PAOT_LO, 0, T2);
            INS(o, u ? rv_srli(d, x, n.v) : rv_srai(d, x, n.v));
        } else {
            int y = rd(o, n, T1);
            d = dest(o, i->d, PAOT_LO, 0, T2);
            INS(o, u ? rv_srl(d, x, y) : rv_sra(d, x, y));
        }
        keep_int(o, i->d, d, !u);
        return;
    }
    word hw = high(o, i->a);
    if (n.kind == W_CONST) {
        int k = n.v;
        if (k >= 32) {
            int y = rd(o, hw, T1), d = dest(o, i->d, PAOT_LO, 0, T2);
            if (k > 32) INS(o, rv_srai(d, y, k - 32));
            else move(o, d, y);
            keep_int(o, i->d, d, true);
            return;
        }
        int x = rd(o, l, T0), y = rd(o, hw, T1);
        if (k == 0) {
            move(o, T2, y);
            keep(o, i->d, PAOT_LO, x);
            keep(o, i->d, PAOT_HI, T2);
            return;
        }
        INS(o, rv_srli(to(o, T2), x, k));
        INS(o, rv_slli(to(o, T3), y, 32 - k));
        int d = dest(o, i->d, PAOT_LO, need(o, i->d, PAOT_HI) ? 1u << y : 0, T2);
        INS(o, rv_or(d, T2, T3));
        if (need(o, i->d, PAOT_HI)) {
            int h = dest(o, i->d, PAOT_HI, 1u << d, T3);
            INS(o, rv_srai(h, y, k));
            keep(o, i->d, PAOT_HI, h);
        }
        keep(o, i->d, PAOT_LO, d);
        return;
    }
    int32_t far = new_label(o), end = new_label(o);
    int y = rd(o, n, T2);
    int z = rd(o, hw, T1);
    INS(o, rv_addi(to(o, T3), y, -32));
    branch(o, BGE, T3, ZERO, far);
    /* the low word: l >> n | h << 1 << (31 - n) */
    INS(o, rv_xori(T3, y, 31));
    INS(o, rv_slli(to(o, T0), z, 1));
    INS(o, rv_sll(T3, T0, T3));
    int x = rd(o, l, T0);
    INS(o, rv_srl(T0, x, y));
    INS(o, rv_or(T3, T3, T0));
    INS(o, rv_sra(to(o, T1), z, y));
    jump(o, end);
    place_label(o, far);
    INS(o, rv_sra(T3, z, T3));
    INS(o, rv_srai(T1, z, 31));
    place_label(o, end);
    keep(o, i->d, PAOT_LO, T3);
    keep(o, i->d, PAOT_HI, T1);
}

/* x / y or x % y, of int32 in registers, rounded down. k: the constant y is, or 0 */
static APART void divide_words(gen *o, const paot_ins *i, int x, int y, int64_t k)
{
    bool div = i->op == IR_DIV;
    if ((i->flags & IR_NN) || i->w == PAOT_U32) {
        bool u = i->w == PAOT_U32;
        INS(o, div ? (u ? rv_divu(to(o, T1), x, y) : rv_div(to(o, T1), x, y)) : u ? rv_remu(to(o, T1), x, y) : rv_rem(to(o, T1), x, y));
        keep_int(o, i->d, T1, false);
        return;
    }
    if (k > 0) {
        /* only a negative remainder has to be put right */
        if (div) {
            INS(o, rv_div(to(o, T1), x, y));
            INS(o, rv_mul(to(o, T3), T1, y));
            INS(o, rv_sub(T3, x, T3));
            INS(o, rv_srai(T3, T3, 31));
        } else {
            INS(o, rv_rem(to(o, T1), x, y));
            INS(o, rv_srai(to(o, T3), T1, 31));
            INS(o, rv_and(T3, T3, y));
        }
        INS(o, rv_add(T1, T1, T3));
        keep_int(o, i->d, T1, true);
        return;
    }
    int32_t good = new_label(o);
    if (div) INS(o, rv_div(to(o, T1), x, y));
    int r = div ? T3 : T1;
    INS(o, rv_rem(to(o, r), x, y));
    branch(o, BEQ, r, ZERO, good);
    INS(o, rv_xor(to(o, T3), r, y));
    branch(o, BGE, T3, ZERO, good);
    INS(o, div ? rv_addi(T1, T1, -1) : rv_add(T1, T1, y));
    place_label(o, good);
    if (div && need(o, i->d, PAOT_HI)) {
        /* negative when a and b differ in sign: INT32_MIN / -1 does not */
        INS(o, rv_xor(T3, x, y));
        INS(o, rv_and(T3, T3, T1));
        INS(o, rv_srai(T3, T3, 31));
        keep(o, i->d, PAOT_HI, T3);
        keep(o, i->d, PAOT_LO, T1);
    } else {
        keep_int(o, i->d, T1, true);
    }
}

static APART void divide(gen *o, const paot_ins *i)
{
    int64_t k = is_const(i->b) ? const_of(o, i->b) : 0;
    if (i->w != PAOT_I64) {
        int x = rd(o, low(o, i->a), T0);
        divide_words(o, i, x, rd(o, low(o, i->b), T2), k);
        return;
    }
    /* two int32 in 64 bits are the rule */
    int32_t slow = returning_stub(o, S_DIV, 0, 0);
    if (one_word(o, i->b) != 1) {
        int y = rd(o, low(o, i->b), T2), h = rd(o, high(o, i->b), T3);
        INS(o, rv_srai(to(o, T0), y, 31));
        branch(o, BNE, T0, h, slow);
    }
    if (one_word(o, i->a) != 1) {
        int x = rd(o, low(o, i->a), T0), h = rd(o, high(o, i->a), T1);
        INS(o, rv_srai(to(o, T3), x, 31));
        branch(o, BNE, T3, h, slow);
    }
    paot_ins j = *i;
    j.w = PAOT_I32;
    int x = rd(o, low(o, i->a), T0);
    divide_words(o, &j, x, rd(o, low(o, i->b), T2), k == (int32_t)k ? k : 0);
    back_here(o, slow);
}

static APART void absolute(gen *o, const paot_ins *i)
{
    bool wide = i->w == PAOT_I64, both = need(o, i->d, PAOT_HI);
    int x = rd(o, low(o, i->a), T0);
    if (!wide) {
        INS(o, rv_srai(to(o, T1), x, 31));
        INS(o, rv_xor(to(o, T2), x, T1));
        INS(o, rv_sub(T2, T2, T1));
        keep_int(o, i->d, T2, false);
        return;
    }
    int h = rd(o, high(o, i->a), T1);
    INS(o, rv_srai(to(o, T3), h, 31));
    if (both) {
        INS(o, rv_xor(to(o, T1), h, T3));
        INS(o, rv_sub(T1, T1, T3));              /* + 1 when negative ... */
    }
    INS(o, rv_xor(to(o, T2), x, T3));
    INS(o, rv_sub(T2, T2, T3));
    if (both) {
        INS(o, rv_sltu(to(o, T0), ZERO, T2));    /* ... but only when the low word was 0 */
        INS(o, rv_and(T0, T0, T3));
        INS(o, rv_sub(T1, T1, T0));
        keep(o, i->d, PAOT_HI, T1);
    }
    keep(o, i->d, PAOT_LO, T2);
}

static APART void check_fit(gen *o, const paot_ins *i)
{
    int from = opnd_type(o, i->a), t = o->f->regs.v[i->d].type;
    int32_t l = (i->flags & IR_SUM) ? new_stub(o, S_SUM, i->site, i->a, 0, 0, 0) : value_stub(o, i->site, i->a, 0);
    int x = rd(o, low(o, i->a), T0);
    if (from == PAOT_I64) {
        int h = rd(o, high(o, i->a), T1);
        if (t == PAOT_I32) INS(o, rv_srai(to(o, T2), x, 31));
        branch(o, BNE, h, t == PAOT_I32 ? T2 : ZERO, l);
    } else if (from != t && from != PAOT_BOOL) {
        branch(o, BLT, x, ZERO, l);
    }
    keep(o, i->d, PAOT_LO, x);
}

/* ---- arrays -------------------------------------------------------------- */

static APART void index_check(gen *o, const paot_ins *i)
{
    int32_t l = (i->flags & IR_NN) ? value_stub(o, i->site, i->a, 0) : returning_stub(o, S_WRAP, i->site, i->a);
    if (i->w == PAOT_I64) branch(o, BNE, rd(o, high(o, i->a), T0), ZERO, l);
    int x = rd(o, low(o, i->a), T0);
    branch(o, BGEU, x, rd(o, low(o, i->b), T1), l);
    if (i->d >= 0) keep(o, i->d, PAOT_LO, x);
    if (!(i->flags & IR_NN)) back_here(o, l);
}

static APART void load(gen *o, const paot_ins *i)
{
    const paot_aref *a = &o->f->arefs.v[i->x];
    int p = rd(o, low(o, i->a), T0);
    bool hi = need(o, i->d, PAOT_HI);
    if (a->type == PAOT_STR) {
        int d = dest(o, i->d, PAOT_LO, 0, T2);
        INS(o, rv_lbu(d, i->off, p));
        keep(o, i->d, PAOT_LO, d);
        return;
    }
    bool wide = paot_elem_type(a->kind == AR_CONST ? o->g->u->karrays.v[a->index].type : a->type) == PAOT_I64;
    bool plain = a->kind == AR_CONST || (i->flags & IR_ELEM);
    if (!plain && a->type != PAOT_ABOOL) {
        INS(o, rv_lw(to(o, T1), i->off + VAL_TT, p));
        INS(o, rv_addi(T1, T1, -PAOT_TT_INTEGER));
        branch(o, BNE, T1, ZERO, value_stub(o, i->site + 1, i->b, i->voff));
    }
    if (!plain && a->type == PAOT_ABOOL) {
        /* the tag is 0 or 1; with 0, nil has 0 in the value */
        int32_t bad = value_stub(o, i->site + 1, i->b, i->voff);
        INS(o, rv_lw(to(o, T1), i->off + VAL_TT, p));
        INS(o, rv_lw(to(o, T2), i->off, p));
        INS(o, rv_addi(to(o, T3), T1, -PAOT_TT_TRUE));
        int32_t good = new_label(o);
        branch(o, BEQ, T3, ZERO, good);
        branch(o, BNE, T1, ZERO, bad);
        INS(o, rv_lw(T3, i->off + 4, p));
        INS(o, rv_or(T2, T2, T3));
        branch(o, BEQ, T2, ZERO, bad);
        place_label(o, good);
        keep(o, i->d, PAOT_LO, T1);
        return;
    }
    if (wide) {
        int d = dest(o, i->d, PAOT_LO, hi ? 1u << p : 0, T2);
        INS(o, rv_lw(d, i->off, p));
        if (hi) {
            int h = dest(o, i->d, PAOT_HI, 1u << d, T3);
            INS(o, rv_lw(h, i->off + 4, p));
            keep(o, i->d, PAOT_HI, h);
        }
        keep(o, i->d, PAOT_LO, d);
        return;
    }
    if (plain) {
        int d = dest(o, i->d, PAOT_LO, 0, T2);
        INS(o, rv_lw(d, i->off, p));
        keep(o, i->d, PAOT_LO, d);
        return;
    }
    INS(o, rv_lw(to(o, T1), i->off + 4, p));
    int d = dest(o, i->d, PAOT_LO, 0, T2);
    INS(o, rv_lw(d, i->off, p));
    INS(o, rv_srai(to(o, T3), d, 31));
    branch(o, BNE, T1, T3, new_stub(o, S_PAIR, i->site + 2, 0, 0, d, T1));
    keep(o, i->d, PAOT_LO, d);
}

static APART void store(gen *o, const paot_ins *i)
{
    const paot_aref *a = &o->f->arefs.v[i->x];
    int p = rd(o, low(o, i->a), T0), v = rd(o, low(o, i->b), T1);
    if (a->type == PAOT_STR) {
        INS(o, rv_sb(v, i->off, p));
        return;
    }
    if (a->type == PAOT_ABOOL) {                 /* PAOT_TT_FALSE, PAOT_TT_TRUE are 0, 1 */
        load_const(o, T2, 1);
        INS(o, rv_sw(v, i->off + VAL_TT, p));
        INS(o, rv_sw(T2, i->off, p));
        INS(o, rv_sw(ZERO, i->off + 4, p));
        return;
    }
    INS(o, rv_sw(v, i->off, p));
    INS(o, rv_sw(rd(o, high(o, i->b), T2), i->off + 4, p));
    if (i->flags & IR_ELEM) return;
    load_const(o, T2, PAOT_TT_INTEGER);
    INS(o, rv_sw(T2, i->off + VAL_TT, p));
}

static APART void look_through(gen *o, const paot_ins *i)
{
    int32_t again = new_label(o), bad = new_label(o), good = new_label(o), end = new_label(o);
    int n = rd(o, low(o, o->m->len[i->x]), T1);
    branch(o, BEQ, n, ZERO, good);
    INS(o, rv_slli(to(o, T1), n, 4));
    int p = rd(o, low(o, (paot_opnd)o->m->ptr[i->x]), T0);
    INS(o, rv_add(T1, T1, p));
    move(o, T0, p);
    place_label(o, again);
    INS(o, rv_lw(to(o, T2), VAL_TT, T0));
    INS(o, rv_addi(T2, T2, -PAOT_TT_INTEGER));
    branch(o, BNE, T2, ZERO, bad);
    INS(o, rv_lw(T2, 0, T0));
    INS(o, rv_lw(to(o, T3), 4, T0));
    INS(o, rv_srai(T2, T2, 31));
    branch(o, BNE, T2, T3, bad);
    INS(o, rv_addi(T0, T0, 16));
    branch(o, BNE, T0, T1, again);
    place_label(o, good);
    load_const(o, T0, 1);
    jump(o, end);
    place_label(o, bad);
    load_const(o, T0, 0);
    place_label(o, end);
    keep(o, i->d, PAOT_LO, T0);
}

/* ---- calls --------------------------------------------------------------- */

/* a to 8 bytes at base + at, as a paot_slot holds it. T2 and T3 */
static void to_slot(gen *o, paot_opnd a, int base, int32_t at)
{
    if (!rv_fits12(at + 4)) paot_refuse(o->c, o->f->line, "it has too many instance variables for this CPU's code");
    INS(o, rv_sw(rd(o, low(o, a), T2), at, base));
    INS(o, rv_sw(rd(o, high(o, a), T2), at + 4, base));
}

static void from_slot(gen *o, int32_t r, int base, int32_t at)
{
    if (!rv_fits12(at + 4)) paot_refuse(o->c, o->f->line, "it has too many instance variables for this CPU's code");
    for (int part = PAOT_LO; part <= PAOT_HI; part++) {
        if (!need(o, r, part)) continue;
        int d = dest(o, r, part, 0, T2);
        INS(o, rv_lw(d, at + (part == PAOT_HI ? 4 : 0), base));
        keep(o, r, part, d);
    }
}

/* in an instruction's place: at image offset `to` */
static void jump_to_offset(gen *o, int32_t target)
{
    fix *x = PUSH(o->c, o->fixes);
    x->at = o->code.n;
    x->label = target;
    x->branch = 2;
    to(o, RA);
    INS(o, 0);
}

static APART void call(gen *o, const paot_ins *i)
{
    const paot_func *f = o->f, *g = o->g->u->funcs[i->x];
    int c = rd(o, low(o, (paot_opnd)o->m->ctx), T0);
    bool ivars = false;
    for (int32_t k = 0; k < f->shadows.n; k++) {
        const paot_shadow *h = &f->shadows.v[k];
        if (!paot_call_flush(g, h)) continue;
        if (!ivars) INS(o, rv_lw(to(o, T1), CTX_IV, c));
        ivars = true;
        to_slot(o, (paot_opnd)h->reg, T1, h->slot * 8);
    }
    for (uint32_t k = 0; k < i->b; k++) {
        paot_opnd a = f->args.v[i->a + k];
        if (g->params[k].type < PAOT_AI32) {
            INS(o, rv_sw(rd(o, low(o, a), T2), (int)k * 8, SP));
            if (g->params[k].type == PAOT_I64) INS(o, rv_sw(rd(o, high(o, a), T2), (int)k * 8 + 4, SP));
            continue;
        }
        INS(o, rv_sw(rd(o, low(o, (paot_opnd)o->m->ptr[a]), T2), (int)k * 8, SP));
        INS(o, rv_sw(rd(o, low(o, o->m->len[a]), T2), (int)k * 8 + 4, SP));
    }
    move(o, A0, c);
    move(o, to(o, A1), SP);
    jump_to_offset(o, g->code_at);
    branch(o, BNE, A0, ZERO, o->epilogue);
    c = rd(o, low(o, (paot_opnd)o->m->ctx), T0);
    if (i->d >= 0 && need(o, i->d, PAOT_LO)) from_slot(o, i->d, c, CTX_RET);
    ivars = false;
    for (int32_t k = 0; k < f->shadows.n; k++) {
        const paot_shadow *h = &f->shadows.v[k];
        if (!paot_call_reload(g, h) || (!need(o, h->reg, PAOT_LO) && !need(o, h->reg, PAOT_HI))) continue;
        if (!ivars) INS(o, rv_lw(to(o, T1), CTX_IV, c));
        ivars = true;
        from_slot(o, h->reg, T1, h->slot * 8);
    }
}

static APART void leave(gen *o, const paot_ins *i)
{
    const paot_func *f = o->f;
    int c = rd(o, low(o, (paot_opnd)o->m->ctx), T0);
    bool ivars = false;
    for (int32_t k = 0; k < f->shadows.n; k++) {
        const paot_shadow *h = &f->shadows.v[k];
        if (!h->written) continue;
        if (!ivars) INS(o, rv_lw(to(o, T1), CTX_IV, c));
        ivars = true;
        to_slot(o, (paot_opnd)h->reg, T1, h->slot * 8);
    }
    if (i->flags & IR_HASV) to_slot(o, i->a, c, CTX_RET);
    load_const(o, A0, PAOT_DONE);
    if (o->i + 1 < f->ins.n || o->stubs.n) jump(o, o->epilogue);
}

/* ---- one instruction ----------------------------------------------------- */

static int32_t target(const gen *o, int32_t label) { return o->m->at[label]; }

/* Is instruction k the next one that does something? */
static bool is_next(const gen *o, int32_t k)
{
    const paot_ins *v = o->f->ins.v;
    int32_t j = o->i + 1;
    while (j < k && (v[j].op == IR_LABEL || v[j].op == IR_NOP)) j++;
    return j == k;
}

/* A jump back to "label; branch out": branch back in instead */
static void jump_back(gen *o, const paot_ins *i)
{
    int32_t at = target(o, i->x), k = at + 1;
    const paot_ins *v = o->f->ins.v;
    if (is_next(o, at)) return;
    while (k < o->f->ins.n && v[k].op == IR_NOP) k++;
    if (at > o->i || k >= o->i || (v[k].op != IR_BCT && v[k].op != IR_BCF)) {
        jump(o, at);
        return;
    }
    const paot_ins *b = &v[k];
    branch_if(o, b->op == IR_BCF ? (paot_cc)b->cc : opposite((paot_cc)b->cc), b->w, b->a, b->b, k + 1);
    if (!is_next(o, target(o, b->x))) jump(o, target(o, b->x));
}

static APART void instruction(gen *o, const paot_ins *i)
{
    const char *const later = "it uses an operation that is not made for this CPU yet";
    switch ((paot_op)i->op) {
    case IR_NOP: case IR_LABEL: break;
    case IR_MOV: case IR_LEN: {
        word h = need(o, i->d, PAOT_HI) ? high(o, i->a) : constant(0);
        word l = low(o, i->a);
        int d = need(o, i->d, PAOT_LO) && l.kind == W_CONST && !need(o, i->d, PAOT_HI) ? dest(o, i->d, PAOT_LO, 0, T0) : T0;
        int x = rd(o, l, d);
        if (need(o, i->d, PAOT_HI)) {
            int e = dest(o, i->d, PAOT_HI, 1u << x, T1), y = rd(o, h, e);
            /* the low word's home may be where the high one still is */
            if (y != e && need(o, i->d, PAOT_LO)) move(o, to(o, T1), y), y = T1;
            keep(o, i->d, PAOT_LO, x);
            keep(o, i->d, PAOT_HI, y);
        } else {
            keep(o, i->d, PAOT_LO, x);
        }
        break;
    }
    case IR_CHK: check_fit(o, i); break;
    case IR_ADD: case IR_SUB: add_sub(o, i); break;
    case IR_AND: case IR_OR: case IR_XOR: bits(o, i); break;
    case IR_NOT: {
        paot_ins j = *i;
        bool wide = need(o, i->d, PAOT_HI);
        word h = wide ? high(o, i->a) : constant(0);
        int x = rd(o, low(o, j.a), T0), d = dest(o, i->d, PAOT_LO, busy(h), T2);
        INS(o, rv_xori(d, x, -1));
        if (wide) {
            int y = rd(o, h, T1), e = dest(o, i->d, PAOT_HI, 1u << d, T3);
            INS(o, rv_xori(e, y, -1));
            keep(o, i->d, PAOT_HI, e);
        }
        keep(o, i->d, PAOT_LO, d);
        break;
    }
    case IR_MUL: multiply(o, i); break;
    case IR_ADDT: case IR_SUBT: add_sub_trap(o, i); break;
    case IR_MULT: multiply_trap(o, i); break;
    case IR_ZCK: {
        int x = rd(o, low(o, i->a), T0);
        if (i->w == PAOT_I64) {
            int h = rd(o, high(o, i->a), T1);
            INS(o, rv_or(to(o, T0), x, h));
            x = T0;
        }
        branch(o, BEQ, x, ZERO, zero_stub(o, i->site));
        break;
    }
    case IR_DIV: case IR_MOD: divide(o, i); break;
    case IR_SHL: shift_left(o, i); break;
    case IR_SHR: shift_right(o, i); break;
    case IR_ABS: absolute(o, i); break;
    case IR_CMP: compare(o, i); break;
    case IR_LNOT: {
        int x = rd(o, low(o, i->a), T0), d = dest(o, i->d, PAOT_LO, 0, T0);
        INS(o, rv_xori(d, x, 1));
        keep(o, i->d, PAOT_LO, d);
        break;
    }
    case IR_IDX: index_check(o, i); break;
    case IR_LD: load(o, i); break;
    case IR_ST: store(o, i); break;
    case IR_SCAN: look_through(o, i); break;
    case IR_CALL: call(o, i); break;
    case IR_JMP: jump_back(o, i); break;
    case IR_BRT: case IR_BRF:
        branch(o, i->op == IR_BRT ? BNE : BEQ, rd(o, low(o, i->a), T0), ZERO, target(o, i->x));
        break;
    case IR_BCT: case IR_BCF:
        branch_if(o, i->op == IR_BCT ? (paot_cc)i->cc : opposite((paot_cc)i->cc), i->w, i->a, i->b, target(o, i->x));
        break;
    case IR_POLL: {
        int p = rd(o, low(o, (paot_opnd)o->m->stop), T0);
        INS(o, rv_lbu(to(o, T0), 0, p));
        branch(o, BNE, T0, ZERO, new_stub(o, S_STOP, 0, 0, 0, 0, 0));
        break;
    }
    case IR_RET: leave(o, i); break;
    case IR_DIVT: paot_refuse(o->c, o->f->line, "int64 division that may need more than 64 bits is not made for this CPU yet");
    case IR_SHLT: case IR_SHRT: paot_refuse(o->c, o->f->line, "a shift of int64 by a variable that may need more than 64 bits is not made for this CPU yet");
    case IR_FADD: case IR_FSUB: case IR_FMUL: case IR_FDIV: case IR_FMOD: case IR_FNEG: case IR_FABS:
    case IR_SQRT: case IR_I2F: case IR_F2I: paot_refuse(o->c, o->f->line, later);
    }
}

/* ---- behind the method --------------------------------------------------- */

static APART void write_stub(gen *o, int32_t n)
{
    stub t = o->stubs.v[n];
    const paot_ins *i = &o->f->ins.v[t.ins];
    o->i = t.ins;
    place_label(o, t.label);
    switch ((skind)t.kind) {
    case S_SUM: {
        int32_t plain = value_stub(o, t.site, t.a, 0);
        branch(o, BNE, rd(o, low(o, i->b), T0), ZERO, plain);
        load_const(o, T1, INT32_MIN);
        branch(o, BNE, rd(o, high(o, i->b), T0), T1, plain);
        jump(o, zero_stub(o, i->x));
        break;
    }
    case S_VALUE: {
        int type = opnd_type(o, t.a);
        int x = rd(o, low(o, t.a), T0);
        if (t.off) INS(o, rv_addi(to(o, T0), x, t.off));
        else move(o, to(o, T0), x);
        load_const(o, T2, t.site);
        if (type == PAOT_I32) {
            jump(o, o->fail32);
            break;
        }
        int h = rd(o, high(o, t.a), T1);
        if (t.off && type == PAOT_I64) {
            /* the sum wrapped when it is below a (above, for a negative constant) */
            INS(o, rv_addi(to(o, T3), T0, -t.off));
            INS(o, t.off > 0 ? rv_sltu(T3, T0, T3) : rv_sltu(T3, T3, T0));
            INS(o, t.off > 0 ? rv_add(to(o, T1), h, T3) : rv_sub(to(o, T1), h, T3));
        } else {
            move(o, to(o, T1), h);
        }
        jump(o, o->fail);
        break;
    }
    case S_ZERO:
        load_const(o, T0, 0);
        load_const(o, T2, t.site);
        jump(o, o->fail32);
        break;
    case S_PAIR:
        /* hi is T1 or T2, lo never T0 */
        move(o, to(o, T0), t.lo);
        move(o, to(o, T1), t.hi);
        load_const(o, T2, t.site);
        jump(o, o->fail);
        break;
    case S_OVER:
        move(o, to(o, T0), t.lo);
        INS(o, rv_srai(to(o, T1), T0, 31));
        INS(o, rv_xori(T1, T1, -1));
        load_const(o, T2, t.site);
        jump(o, o->fail);
        break;
    case S_WRAP: {
        int32_t bad = value_stub(o, t.site, t.a, 0);
        int len = rd(o, low(o, i->b), T1);
        if (i->w == PAOT_I64) {
            INS(o, rv_addi(to(o, T3), rd(o, high(o, t.a), T3), 1));
            branch(o, BNE, T3, ZERO, bad);
        }
        INS(o, rv_add(to(o, T2), rd(o, low(o, t.a), T0), len));
        branch(o, BGEU, T2, len, bad);
        keep(o, i->d, PAOT_LO, T2);
        jump(o, t.back);
        break;
    }
    case S_DIV:
        INS(o, rv_sw(rd(o, low(o, i->a), T0), 0, SP));
        INS(o, rv_sw(rd(o, high(o, i->a), T0), 4, SP));
        INS(o, rv_sw(rd(o, low(o, i->b), T0), 8, SP));
        INS(o, rv_sw(rd(o, high(o, i->b), T0), 12, SP));
        jump_to_offset(o, o->g->divide_at);
        from_slot(o, i->d, SP, i->op == IR_DIV ? 0 : 8);
        jump(o, t.back);
        break;
    case S_STOP:
        load_const(o, A0, PAOT_STOPPED);
        jump(o, o->epilogue);
        break;
    }
}

/* ---- in front of it ------------------------------------------------------ */

static void constant_address(gen *o, int32_t r, int32_t at)
{
    fix *x = PUSH(o->c, o->fixes);
    int d = dest(o, r, PAOT_LO, 0, T3);
    x->at = o->code.n;
    x->label = at;
    x->branch = 3;
    INS(o, rv_auipc(d, 0));
    INS(o, rv_addi(d, d, 0));
    keep(o, r, PAOT_LO, d);
}

/* Loads what is needed at the start; T0 = ctx, T1 = args, T2 = ivars */
static APART void enter(gen *o)
{
    const paot_func *f = o->f;
    const paot_mach *m = o->m;
    uint8_t *given = paot_new(o->c, (size_t)f->regs.n);
    o->i = f->ins.n;             /* "after" that: at the start */
    move(o, to(o, T0), A0);
    move(o, to(o, T1), A1);
    INS(o, rv_lw(to(o, T2), CTX_IV, T0));
    for (int32_t k = 0; k < f->arefs.n; k++) {
        const paot_aref *a = &f->arefs.v[k];
        given[m->ptr[k]] = 1;
        if (a->kind == AR_CONST) {
            if (need(o, m->ptr[k], PAOT_LO)) constant_address(o, m->ptr[k], o->g->karray[a->index]);
            continue;
        }
        given[m->len[k]] = 1;
        for (int part = 0; part < 2; part++) {
            int32_t r = part ? (int32_t)m->len[k] : m->ptr[k];
            if (!need(o, r, PAOT_LO)) continue;
            if (!rv_fits12(a->index * 8 + 4)) paot_refuse(o->c, f->line, "it has too many instance variables for this CPU's code");
            int d = dest(o, r, PAOT_LO, 0, T3);
            INS(o, rv_lw(d, a->index * 8 + part * 4, a->kind == AR_PARAM ? T1 : T2));
            keep(o, r, PAOT_LO, d);
        }
    }
    for (int32_t k = 0; k < f->nparams + f->shadows.n; k++) {
        bool param = k < f->nparams;
        int32_t r = param ? f->params[k].reg : f->shadows.v[k - f->nparams].reg;
        int32_t at = 8 * (param ? k : f->shadows.v[k - f->nparams].slot);
        if (r < 0) continue;
        given[r] = 1;
        for (int part = PAOT_LO; part <= PAOT_HI; part++) {
            if (!need(o, r, part)) continue;
            if (!rv_fits12(at + 4)) paot_refuse(o->c, f->line, "it has too many instance variables for this CPU's code");
            int d = dest(o, r, part, 0, T3);
            INS(o, rv_lw(d, at + (part == PAOT_HI ? 4 : 0), param ? T1 : T2));
            keep(o, r, part, d);
        }
    }
    given[m->ctx] = given[m->stop] = 1;
    for (int32_t r = 0; r < f->regs.n; r++) {
        if (given[r]) continue;
        keep(o, r, PAOT_LO, ZERO);       /* read before it is written */
        keep(o, r, PAOT_HI, ZERO);
    }
    if (need(o, m->stop, PAOT_LO)) {
        int d = dest(o, m->stop, PAOT_LO, 0, T3);
        INS(o, rv_lw(d, CTX_STOP, T0));
        keep(o, m->stop, PAOT_LO, d);
    }
    keep(o, m->ctx, PAOT_LO, T0);
}

static void save_registers(paot_img *g, uint32_t saved, int32_t frame, bool back)
{
    int32_t at = frame;
    for (int r = 0; r < 32; r++) {
        if (!(saved >> r & 1)) continue;
        at -= 4;
        *PUSH(g->c, g->words) = back ? rv_lw(r, at, SP) : rv_sw(r, at, SP);
    }
}

/* ---- distances ----------------------------------------------------------- */

/* Code words in front of word `at` once the far branches took a second one */
static int32_t moved(const gen *o, const int32_t *far, int32_t at)
{
    int32_t lo = 0, hi = o->fixes.n;         /* the fixes in front of it */
    while (lo < hi) {
        int32_t mid = (lo + hi) / 2;
        if (o->fixes.v[mid].at < at) lo = mid + 1;
        else hi = mid;
    }
    return at + far[lo];
}

static void find_far(gen *o, int32_t *far)
{
    for (bool more = true; more;) {
        more = false;
        far[0] = 0;
        for (int32_t k = 0; k < o->fixes.n; k++) far[k + 1] = far[k] + o->fixes.v[k].far;
        for (int32_t k = 0; k < o->fixes.n; k++) {
            fix *x = &o->fixes.v[k];
            if (x->branch != 1 || x->far) continue;
            int32_t d = 4 * (moved(o, far, o->labels.v[x->label]) - moved(o, far, x->at));
            if (d >= -4096 && d <= 4094 && !(o->c->flags & PAOT_FAR)) continue;
            x->far = 1;
            more = true;
        }
    }
}

/* The body, its distances filled in, to the image. body: its first word there */
static void copy_body(gen *o, const int32_t *far, int32_t body)
{
    paot_img *g = o->g;
    int32_t k = 0;
    for (int32_t j = 0; j < o->code.n; j++) {
        uint32_t w = o->code.v[j];
        if (k == o->fixes.n || o->fixes.v[k].at != j) {
            *PUSH(g->c, g->words) = w;
            continue;
        }
        const fix *x = &o->fixes.v[k++];
        int32_t here = 4 * g->words.n;
        int32_t d = (x->branch < 2 ? 4 * (body + moved(o, far, o->labels.v[x->label])) : x->label) - here;
        if (x->branch == 3) {
            *PUSH(g->c, g->words) = w | (((uint32_t)d + 0x800) & 0xfffff000u);
            *PUSH(g->c, g->words) = o->code.v[++j] | ((uint32_t)d & 0xfff) << 20;
            continue;
        }
        if (x->branch == 1 && !x->far) {
            *PUSH(g->c, g->words) = w | rv_branch(0, 0, 0, d);
            continue;
        }
        if (x->branch == 1) {                /* the opposite, over a jump */
            *PUSH(g->c, g->words) = (w ^ 1u << 12) | rv_branch(0, 0, 0, 8);
            d -= 4;
        }
        if (d < -1048576 || d > 1048574) paot_refuse(o->c, o->f->line, "it is too long");
        *PUSH(g->c, g->words) = rv_jal(x->branch == 2 ? RA : ZERO, d);
    }
}

/* ---- a method ------------------------------------------------------------ */

static bool only_integers(const paot_func *f)
{
    for (int32_t r = 0; r < f->regs.n; r++)
        if (f->regs.v[r].type == PAOT_F32) return false;
    for (int32_t k = 0; k < f->arefs.n; k++)
        if (f->arefs.v[k].type == PAOT_AF32) return false;
    return true;
}

static void function(paot_img *g, paot_mach *m)
{
    gen *o = paot_new(g->c, sizeof *o);
    paot_func *f = m->f;
    o->g = g;
    o->m = m;
    o->c = g->c;
    o->f = f;
    if (!only_integers(f)) paot_refuse(g->c, f->line, "float32 is not made for this CPU yet");
    paot_allocate(m, &SET);
    int32_t deepest = 0;
    for (int32_t j = 0; j < f->ins.n; j++) {
        const paot_ins *i = &f->ins.v[j];
        *PUSH(g->c, o->labels) = -1;
        if ((i->op == IR_DIV || i->op == IR_MOD) && i->w == PAOT_I64 && o->area < 16) o->area = 16;
        if (i->op == IR_CALL) {
            if (o->area < 8 * (int32_t)i->b) o->area = 8 * (int32_t)i->b;
            if (deepest < g->u->funcs[i->x]->stack) deepest = g->u->funcs[i->x]->stack;
        }
        if ((i->op == IR_DIV || i->op == IR_MOD) && i->w == PAOT_I64 && deepest < 32) deepest = 32;
    }
    *PUSH(g->c, o->labels) = -1;     /* the end */
    o->epilogue = new_label(o);
    o->fail = new_label(o);
    o->fail32 = new_label(o);
    int32_t saved_words = 0, cells = o->area + 4 * m->frame_words;
    if (cells > 1900) paot_refuse(g->c, f->line, "it needs too much stack; split it into smaller methods");

    enter(o);
    for (o->i = 0; o->i < f->ins.n; o->i++) {
        place_label(o, o->i);
        instruction(o, &f->ins.v[o->i]);
    }
    place_label(o, f->ins.n);
    for (int32_t k = 0; k < o->stubs.n; k++) write_stub(o, k);
    if (o->stubs.n) {
        place_label(o, o->fail32);
        INS(o, rv_srai(to(o, T1), T0, 31));
        place_label(o, o->fail);
        o->i = f->ins.n;
        int c = rd(o, low(o, (paot_opnd)m->ctx), T3);
        INS(o, rv_sw(T0, CTX_VALUE, c));
        INS(o, rv_sw(T1, CTX_VALUE + 4, c));
        move(o, to(o, A0), T2);
    }
    place_label(o, o->epilogue);

    uint32_t saved = o->used & (KEPT | 1u << RA);
    for (uint32_t s = saved; s; s &= s - 1) saved_words++;
    f->frame = (cells + 4 * saved_words + 15) & ~15;
    f->stack = f->frame + deepest;
    if (f->stack > PAOT_MAX_STACK) paot_refuse(g->c, f->line, "it needs too much stack; split it into smaller methods");
    int32_t *far = paot_new(g->c, ((size_t)o->fixes.n + 1) * sizeof *far);
    find_far(o, far);
    f->code_at = 4 * g->words.n;
    if (f->frame) *PUSH(g->c, g->words) = rv_addi(SP, SP, -f->frame);
    save_registers(g, saved, f->frame, false);
    copy_body(o, far, g->words.n);
    save_registers(g, saved, f->frame, true);
    if (f->frame) *PUSH(g->c, g->words) = rv_addi(SP, SP, f->frame);
    *PUSH(g->c, g->words) = rv_jalr(ZERO, 0, RA);
    f->code_size = 4 * g->words.n - f->code_at;
}

/* ---- the long way to divide ---------------------------------------------- */

/*
 * floor(a / b) and the remainder of two int64. a is at sp, b at sp + 8; they
 * are replaced by the quotient and the remainder. Only T0..T2 are lost. Not
 * for b == 0; the quotient of INT64_MIN / -1 wraps.
 */
static APART void divide_routine(paot_img *g)
{
    enum { N0 = A0, N1, D0, D1, R0, R1, COUNT, SIGN };       /* a0..a7 */
    gen *o = paot_new(g->c, sizeof *o);
    paot_func *f = paot_new(g->c, sizeof *f);
    o->g = g;
    o->c = g->c;
    o->f = f;
    g->divide_at = 4 * g->words.n;
    INS(o, rv_addi(SP, SP, -32));
    for (int r = 0; r < 8; r++) INS(o, rv_sw(A0 + r, 4 * r, SP));
    for (int r = 0; r < 4; r++) INS(o, rv_lw(N0 + r, 32 + 4 * r, SP));
    INS(o, rv_xor(SIGN, N1, D1));
    for (int r = N0; r <= D0; r += 2) {          /* to their absolute values */
        int32_t l = new_label(o);
        branch(o, BGE, r + 1, ZERO, l);
        INS(o, rv_sltu(T0, ZERO, r));
        INS(o, rv_sub(r, ZERO, r));
        INS(o, rv_add(T0, T0, r + 1));
        INS(o, rv_sub(r + 1, ZERO, T0));
        place_label(o, l);
    }
    int32_t loop = new_label(o), less = new_label(o), more = new_label(o), differ = new_label(o), exact = new_label(o),
            out = new_label(o);
    load_const(o, R0, 0);
    load_const(o, R1, 0);
    load_const(o, COUNT, 64);
    branch(o, BNE, N1, ZERO, loop);
    move(o, N1, N0);
    load_const(o, N0, 0);
    load_const(o, COUNT, 32);
    place_label(o, loop);        /* R:N <<= 1 */
    INS(o, rv_slli(R1, R1, 1));
    INS(o, rv_srli(T0, R0, 31));
    INS(o, rv_or(R1, R1, T0));
    INS(o, rv_slli(R0, R0, 1));
    INS(o, rv_srli(T0, N1, 31));
    INS(o, rv_or(R0, R0, T0));
    INS(o, rv_slli(N1, N1, 1));
    INS(o, rv_srli(T0, N0, 31));
    INS(o, rv_or(N1, N1, T0));
    INS(o, rv_slli(N0, N0, 1));
    branch(o, BLTU, R1, D1, less);
    branch(o, BNE, R1, D1, more);
    branch(o, BLTU, R0, D0, less);
    place_label(o, more);
    INS(o, rv_sltu(T0, R0, D0));
    INS(o, rv_sub(R0, R0, D0));
    INS(o, rv_sub(R1, R1, D1));
    INS(o, rv_sub(R1, R1, T0));
    INS(o, rv_ori(N0, N0, 1));
    place_label(o, less);
    INS(o, rv_addi(COUNT, COUNT, -1));
    branch(o, BNE, COUNT, ZERO, loop);
    INS(o, rv_lw(T0, 36, SP));   /* the remainder takes the sign of a */
    int32_t positive = new_label(o);
    branch(o, BGE, T0, ZERO, positive);
    INS(o, rv_sltu(T0, ZERO, R0));
    INS(o, rv_sub(R0, ZERO, R0));
    INS(o, rv_add(T0, T0, R1));
    INS(o, rv_sub(R1, ZERO, T0));
    place_label(o, positive);
    branch(o, BLT, SIGN, ZERO, differ);
    jump(o, out);
    place_label(o, differ);
    INS(o, rv_or(T1, R0, R1));   /* q = -q, and one less with b added when it is not exact: ~q */
    INS(o, rv_xori(N0, N0, -1));
    INS(o, rv_xori(N1, N1, -1));
    branch(o, BEQ, T1, ZERO, exact);
    INS(o, rv_lw(T0, 40, SP));
    INS(o, rv_lw(T1, 44, SP));
    INS(o, rv_add(R0, R0, T0));
    INS(o, rv_sltu(T0, R0, T0));
    INS(o, rv_add(R1, R1, T1));
    INS(o, rv_add(R1, R1, T0));
    jump(o, out);
    place_label(o, exact);
    INS(o, rv_addi(N0, N0, 1));
    INS(o, rv_sltiu(T0, N0, 1));
    INS(o, rv_add(N1, N1, T0));
    place_label(o, out);
    INS(o, rv_sw(N0, 32, SP));
    INS(o, rv_sw(N1, 36, SP));
    INS(o, rv_sw(R0, 40, SP));
    INS(o, rv_sw(R1, 44, SP));
    for (int r = 0; r < 8; r++) INS(o, rv_lw(A0 + r, 4 * r, SP));
    INS(o, rv_addi(SP, SP, 32));
    INS(o, rv_jalr(ZERO, 0, RA));
    int32_t *far = paot_new(g->c, ((size_t)o->fixes.n + 1) * sizeof *far);
    find_far(o, far);
    copy_body(o, far, g->words.n);
}

static void start(paot_img *g)
{
    for (int32_t k = 0; k < g->u->nfuncs; k++) {
        const paot_func *f = g->u->funcs[k];
        for (int32_t j = 0; j < f->ins.n; j++) {
            const paot_ins *i = &f->ins.v[j];
            if ((i->op != IR_DIV && i->op != IR_MOD) || i->w != PAOT_I64) continue;
            divide_routine(g);
            return;
        }
    }
}

const paot_backend paot_rv32 = { start, function };
