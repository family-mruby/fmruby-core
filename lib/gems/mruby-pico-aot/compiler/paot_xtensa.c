/* A method as a whole for the ESP32-S3: paot_xtensa.h tells how it is made. */
#include "paot_xtensa.h"

/* What the firmware's functions may take, with what they call (libgcc, newlib) */
#define FN_STACK 160
#define WINDOW 32                /* at the top of every frame */

/* ---- arrays -------------------------------------------------------------- */

static APART void index_check(gen *o, const paot_ins *i)
{
    int32_t l = (i->flags & IR_NN) ? pg_fail_value(o, i->site, i->a, 0) : pg_stub_back(o, S_WRAP, i->site, i->a);
    if (i->w == PAOT_I64) xg_zero(o, xt_bnez(xg_rd(o, pg_high(o, i->a), T0), 0), l);
    int x = xg_rd(o, pg_low(o, i->a), T0);
    xg_near(o, xt_bgeu(x, xg_rd(o, pg_low(o, i->b), T1), 0), l);
    if (i->d >= 0) xg_keep(o, i->d, PAOT_LO, x);
    if (!(i->flags & IR_NN)) pg_back_here(o, l);
}

/* The register and, in *off, the distance to reach a byte from */
static int byte_base(gen *o, const paot_ins *i, int32_t *off)
{
    int p = xg_rd(o, pg_low(o, i->a), T0);
    *off = i->off;
    if (*off >= 0 && *off <= 255) return p;
    xg_add(o, T0, p, *off);
    *off = 0;
    return T0;
}

static APART void load(gen *o, const paot_ins *i)
{
    const paot_aref *a = &o->f->arefs.v[i->x];
    int32_t off = i->off;
    if (paot_elem_type(a->type) == PAOT_F32) {
        xg_load_float(o, i);
        return;
    }
    if (a->type == PAOT_STR) {
        int p = byte_base(o, i, &off), d = xg_dest(o, i->d, PAOT_LO, 0, T2);
        xg_ins(o, xt_l8ui(d, p, off));
        xg_keep(o, i->d, PAOT_LO, d);
        return;
    }
    int p = xg_base(o, xg_rd(o, pg_low(o, i->a), T0), &off, VAL_TT, T0);
    bool hi = pg_need(o, i->d, PAOT_HI);
    bool wide = paot_elem_type(a->kind == AR_CONST ? o->g->u->karrays.v[a->index].type : a->type) == PAOT_I64;
    bool plain = a->kind == AR_CONST || (i->flags & IR_ELEM);
    if (!plain && a->type != PAOT_ABOOL) {
        xg_ins(o, xt_l32i(T1, p, off + VAL_TT));
        xg_unless(o, T1, PAOT_TT_INTEGER, T1, pg_fail_value(o, i->site + 1, i->b, i->voff));
    }
    if (!plain && a->type == PAOT_ABOOL) {
        /* the tag is 0 or 1; with 0, nil has 0 in the value */
        int32_t bad = pg_fail_value(o, i->site + 1, i->b, i->voff), good = pg_label(o);
        xg_ins(o, xt_l32i(T1, p, off + VAL_TT));
        xg_ins(o, xt_l32i(T2, p, off));
        xg_near(o, xt_beqi(T1, 1, 0), good);
        xg_zero(o, xt_bnez(T1, 0), bad);
        xg_ins(o, xt_l32i(T3, p, off + 4));
        xg_ins(o, xt_or(T2, T2, T3));
        xg_zero(o, xt_beqz(T2, 0), bad);
        pg_place(o, good);
        xg_keep(o, i->d, PAOT_LO, T1);
        return;
    }
    if (wide) {
        int d = xg_dest(o, i->d, PAOT_LO, hi ? 1u << p : 0, T2);
        xg_ins(o, xt_l32i(d, p, off));
        if (hi) {
            int h = xg_dest(o, i->d, PAOT_HI, 1u << d, T3);
            xg_ins(o, xt_l32i(h, p, off + 4));
            xg_keep(o, i->d, PAOT_HI, h);
        }
        xg_keep(o, i->d, PAOT_LO, d);
        return;
    }
    int d = xg_dest(o, i->d, PAOT_LO, 0, T2);
    if (!plain) xg_ins(o, xt_l32i(T1, p, off + 4));
    xg_ins(o, xt_l32i(d, p, off));
    if (!plain) {
        xg_ins(o, xt_srai(T3, d, 31));
        xg_unless_same(o, T1, T3, T3, pg_stub(o, S_PAIR, i->site + 2, 0, 0, d, T1));
    }
    xg_keep(o, i->d, PAOT_LO, d);
}

static APART void store(gen *o, const paot_ins *i)
{
    const paot_aref *a = &o->f->arefs.v[i->x];
    int32_t off = i->off;
    if (a->type == PAOT_AF32) {
        xg_store_float(o, i);
        return;
    }
    if (a->type == PAOT_STR) {
        int p = byte_base(o, i, &off);
        xg_ins(o, xt_s8i(xg_rd(o, pg_low(o, i->b), T1), p, off));
        return;
    }
    int p = xg_base(o, xg_rd(o, pg_low(o, i->a), T0), &off, VAL_TT, T0);
    int v = xg_rd(o, pg_low(o, i->b), T1);
    if (a->type == PAOT_ABOOL) {                 /* PAOT_TT_FALSE, PAOT_TT_TRUE are 0, 1 */
        xg_const(o, T2, 1);
        xg_const(o, T3, 0);
        xg_ins(o, xt_s32i(v, p, off + VAL_TT));
        xg_ins(o, xt_s32i(T2, p, off));
        xg_ins(o, xt_s32i(T3, p, off + 4));
        return;
    }
    xg_ins(o, xt_s32i(v, p, off));
    word h = pg_high(o, i->b);
    if (a->type == PAOT_AI32 && pg_type(o, i->b) == PAOT_I64 && !pg_is_const(i->b)) {
        h = pg_low(o, i->b);     /* it fits: its high word was not asked for */
        h.sign = 1;
    }
    xg_ins(o, xt_s32i(xg_rd(o, h, T2), p, off + 4));
    if (i->flags & IR_ELEM) return;
    xg_const(o, T2, PAOT_TT_INTEGER);
    xg_ins(o, xt_s32i(T2, p, off + VAL_TT));
}

static APART void look_through(gen *o, const paot_ins *i)
{
    int32_t again = pg_label(o), bad = pg_label(o), good = pg_label(o), end = pg_label(o);
    int n = xg_rd(o, pg_low(o, o->m->len[i->x]), T1);
    xg_zero(o, xt_beqz(n, 0), good);
    xg_ins(o, xt_slli(T1, n, 4));
    int p = xg_rd(o, pg_low(o, (paot_opnd)o->m->ptr[i->x]), T0);
    xg_ins(o, xt_add(T1, T1, p));
    xg_move(o, T0, p);
    pg_place(o, again);
    xg_ins(o, xt_l32i(T2, T0, VAL_TT));
    xg_unless(o, T2, PAOT_TT_INTEGER, T2, bad);
    xg_ins(o, xt_l32i(T2, T0, 0));
    xg_ins(o, xt_l32i(T3, T0, 4));
    xg_ins(o, xt_srai(T2, T2, 31));
    xg_near(o, xt_bne(T2, T3, 0), bad);
    xg_ins(o, xt_addi(T0, T0, 16));
    xg_near(o, xt_bne(T0, T1, 0), again);
    pg_place(o, good);
    xg_const(o, T0, 1);
    xg_jump(o, end);
    pg_place(o, bad);
    xg_const(o, T0, 0);
    pg_place(o, end);
    xg_keep(o, i->d, PAOT_LO, T0);
}

/* ---- calls --------------------------------------------------------------- */

/* a to 8 bytes at base + at, as a paot_slot holds it. T2 and T3 */
static void to_slot(gen *o, paot_opnd a, int base, int32_t at)
{
    base = xg_base(o, base, &at, 4, T3);
    if (pg_is_float(o, a)) {
        word w = pg_is_const(a) ? pg_low(o, a) : pg_cell(o, o->m->cell[a]);
        if (w.kind == W_REG) xg_ins(o, xt_ssi(w.reg, base, at));
        else xg_ins(o, xt_s32i(xg_rd(o, w, T2), base, at));
        return;
    }
    xg_ins(o, xt_s32i(xg_rd(o, pg_low(o, a), T2), base, at));
    xg_ins(o, xt_s32i(xg_rd(o, pg_high(o, a), T2), base, at + 4));
}

/* What is needed of register r, from there. t: a register to do it with */
static void from_slot(gen *o, int32_t r, int base, int32_t at, int t)
{
    for (int part = PAOT_LO; part <= PAOT_HI; part++) {
        if (!pg_need(o, r, part)) continue;
        int32_t off = at + (part == PAOT_HI ? 4 : 0);
        int p = xg_base(o, base, &off, 0, t);
        if (pg_is_float(o, (paot_opnd)r)) {
            int f = xg_fdest(o, r, FT0);
            xg_ins(o, xt_lsi(f, p, off));
            xg_fkeep(o, r, f);
            continue;
        }
        int d = xg_dest(o, r, part, 0, t);
        xg_ins(o, xt_l32i(d, p, off));
        xg_keep(o, r, part, d);
    }
}

static APART void call(gen *o, const paot_ins *i)
{
    const paot_func *f = o->f, *g = o->g->u->funcs[i->x];
    int c = xg_rd(o, pg_low(o, (paot_opnd)o->m->ctx), T0);
    bool ivars = false;
    for (int32_t k = 0; k < f->shadows.n; k++) {
        const paot_shadow *h = &f->shadows.v[k];
        if (!paot_call_flush(g, h)) continue;
        if (!ivars) xg_ins(o, xt_l32i(T1, c, CTX_IV));
        ivars = true;
        to_slot(o, (paot_opnd)h->reg, T1, h->slot * 8);
    }
    for (uint32_t k = 0; k < i->b; k++) {
        paot_opnd a = f->args.v[i->a + k];
        int32_t at = (int32_t)k * 8;
        if (g->params[k].type >= PAOT_AI32) {
            xg_ins(o, xt_s32i(xg_rd(o, pg_low(o, (paot_opnd)o->m->ptr[a]), T2), SP, at));
            xg_ins(o, xt_s32i(xg_rd(o, pg_low(o, o->m->len[a]), T2), SP, at + 4));
        } else if (g->params[k].type == PAOT_F32 || g->params[k].type == PAOT_I64) {
            to_slot(o, a, SP, at);
        } else {
            xg_ins(o, xt_s32i(xg_rd(o, pg_low(o, a), T2), SP, at));
        }
    }
    xg_move(o, T1, c);
    xg_move(o, T2, SP);
    pg_fix(o, FIX_CALL, g->code_at);
    pg_ins(o, xt_call8(0));
    xg_zero(o, xt_bnez(T1, 0), o->epilogue);
    c = xg_rd(o, pg_low(o, (paot_opnd)o->m->ctx), T0);
    if (i->d >= 0 && pg_need(o, i->d, PAOT_LO)) from_slot(o, i->d, c, CTX_RET, T2);
    ivars = false;
    for (int32_t k = 0; k < f->shadows.n; k++) {
        const paot_shadow *h = &f->shadows.v[k];
        if (!paot_call_reload(g, h) || (!pg_need(o, h->reg, PAOT_LO) && !pg_need(o, h->reg, PAOT_HI))) continue;
        if (!ivars) xg_ins(o, xt_l32i(T1, c, CTX_IV));
        ivars = true;
        from_slot(o, h->reg, T1, h->slot * 8, T2);
    }
}

static APART void leave(gen *o, const paot_ins *i)
{
    const paot_func *f = o->f;
    int c = xg_rd(o, pg_low(o, (paot_opnd)o->m->ctx), T0);
    bool ivars = false;
    for (int32_t k = 0; k < f->shadows.n; k++) {
        const paot_shadow *h = &f->shadows.v[k];
        if (!h->written) continue;
        if (!ivars) xg_ins(o, xt_l32i(T1, c, CTX_IV));
        ivars = true;
        to_slot(o, (paot_opnd)h->reg, T1, h->slot * 8);
    }
    if (i->flags & IR_HASV) to_slot(o, i->a, c, CTX_RET);
    xg_const(o, A2, PAOT_DONE);
    pg_ins(o, XT_RETW);
}

/* ---- one instruction ----------------------------------------------------- */

static int32_t target(const gen *o, int32_t label) { return o->m->at[label]; }

/* A jump back to "label; branch out": branch back in instead */
static void jump_back(gen *o, const paot_ins *i)
{
    int32_t at = target(o, i->x), in;
    if (pg_is_next(o, at)) return;
    const paot_ins *b = pg_loop_test(o, i->x, &in);
    if (!b) {
        xg_jump(o, at);
        return;
    }
    xg_branch_if(o, b->op == IR_BCF, (paot_cc)b->cc, b->w, b->a, b->b, in);
    if (!pg_is_next(o, target(o, b->x))) xg_jump(o, target(o, b->x));
}

static APART void instruction(gen *o, const paot_ins *i)
{
    switch ((paot_op)i->op) {
    case IR_NOP: case IR_LABEL: break;
    case IR_MOV: case IR_LEN: {
        if (pg_is_float(o, (paot_opnd)i->d)) {
            xg_float(o, i);
            break;
        }
        word l = pg_low(o, i->a);
        if (!pg_need(o, i->d, PAOT_HI)) {
            xg_keep(o, i->d, PAOT_LO, xg_rd(o, l, l.kind == W_REG ? T0 : xg_dest(o, i->d, PAOT_LO, 0, T0)));
            break;
        }
        word h = pg_high(o, i->a);
        int x = xg_rd(o, l, T0), e = xg_dest(o, i->d, PAOT_HI, 1u << x, T1), y = xg_rd(o, h, e);
        /* the low word's home may be where the high one still is */
        if (y != e && pg_need(o, i->d, PAOT_LO)) xg_move(o, T1, y), y = T1;
        xg_keep(o, i->d, PAOT_LO, x);
        xg_keep(o, i->d, PAOT_HI, y);
        break;
    }
    case IR_CHK: xg_check_fit(o, i); break;
    case IR_ADD: case IR_SUB: xg_add_sub(o, i); break;
    case IR_AND: case IR_OR: case IR_XOR: xg_bits(o, i); break;
    case IR_NOT: {
        bool wide = pg_need(o, i->d, PAOT_HI);
        word h = wide ? pg_high(o, i->a) : pg_k(0);
        int x = xg_rd(o, pg_low(o, i->a), T0), d = xg_dest(o, i->d, PAOT_LO, pg_busy(h), T2);
        xg_const(o, T3, -1);
        xg_ins(o, xt_xor(d, x, T3));
        if (wide) {
            int y = xg_rd(o, h, T1), e = xg_dest(o, i->d, PAOT_HI, 1u << d, T3);
            xg_ins(o, xt_xor(e, y, T3));
            xg_keep(o, i->d, PAOT_HI, e);
        }
        xg_keep(o, i->d, PAOT_LO, d);
        break;
    }
    case IR_MUL: xg_multiply(o, i); break;
    case IR_ADDT: case IR_SUBT: xg_add_sub_trap(o, i); break;
    case IR_MULT: xg_multiply_trap(o, i); break;
    case IR_ZCK: {
        if (i->w == PAOT_F32) {
            int x = xg_frd(o, i->a, FT0);
            xg_ins(o, xt_const_s(FT1, 0));
            xg_ins(o, xt_oeq_s(0, x, FT1));
            xg_near(o, xt_bt(0, 0), pg_fail_zero(o, i->site));
            break;
        }
        int x = xg_rd(o, pg_low(o, i->a), T0);
        if (i->w == PAOT_I64) {
            xg_ins(o, xt_or(T0, x, xg_rd(o, pg_high(o, i->a), T1)));
            x = T0;
        }
        xg_zero(o, xt_beqz(x, 0), pg_fail_zero(o, i->site));
        break;
    }
    case IR_DIV: case IR_DIVT: case IR_MOD: xg_divide(o, i); break;
    case IR_SHL: xg_shift_left(o, i); break;
    case IR_SHR: xg_shift_right(o, i); break;
    case IR_ABS: xg_absolute(o, i); break;
    case IR_CMP: xg_compare(o, i); break;
    case IR_IDX: index_check(o, i); break;
    case IR_LD: load(o, i); break;
    case IR_ST: store(o, i); break;
    case IR_SCAN: look_through(o, i); break;
    case IR_CALL: call(o, i); break;
    case IR_JMP: jump_back(o, i); break;
    case IR_BRT: case IR_BRF: {
        int x = xg_rd(o, pg_low(o, i->a), T0);
        xg_zero(o, i->op == IR_BRT ? xt_bnez(x, 0) : xt_beqz(x, 0), target(o, i->x));
        break;
    }
    case IR_BCT: case IR_BCF:
        xg_branch_if(o, i->op == IR_BCT, (paot_cc)i->cc, i->w, i->a, i->b, target(o, i->x));
        break;
    case IR_POLL:
        xg_ins(o, xt_l8ui(T0, xg_rd(o, pg_low(o, (paot_opnd)o->m->stop), T0), 0));
        xg_zero(o, xt_bnez(T0, 0), pg_stub(o, S_STOP, 0, 0, 0, 0, 0));
        break;
    case IR_RET: leave(o, i); break;
    case IR_SHLT: case IR_SHRT: xg_shift_trap(o, i); break;
    case IR_FADD: case IR_FSUB: case IR_FMUL: case IR_FDIV: case IR_FMOD: case IR_FNEG: case IR_FABS:
    case IR_SQRT: xg_float(o, i); break;
    case IR_I2F: xg_int_to_float(o, i); break;
    case IR_F2I: xg_float_to_int(o, i); break;
    }
}

/* ---- behind the method --------------------------------------------------- */

/* The value goes to T0, T1, the site to T2 */
static APART void write_stub(gen *o, int32_t n)
{
    stub t = o->stubs.v[n];
    const paot_ins *i = &o->f->ins.v[t.ins];
    o->i = t.ins;
    pg_place(o, t.label);
    switch ((skind)t.kind) {
    case S_SUM: {
        int32_t plain = pg_fail_value(o, t.site, t.a, 0);
        xg_zero(o, xt_bnez(xg_rd(o, pg_low(o, i->b), T0), 0), plain);
        xg_const(o, T1, INT32_MIN);
        xg_near(o, xt_bne(xg_rd(o, pg_high(o, i->b), T0), T1, 0), plain);
        xg_jump(o, pg_fail_zero(o, i->x));
        break;
    }
    case S_VALUE: {
        int type = pg_type(o, t.a);
        int x = xg_rd(o, pg_low(o, t.a), T0);
        if (type == PAOT_I32) {
            xg_add(o, T0, x, t.off);
        } else if (t.off && type == PAOT_I64) {  /* the high word grows or shrinks by the carry */
            int32_t same = pg_label(o);
            xg_move(o, T1, xg_rd(o, pg_high(o, t.a), T1));
            xg_add(o, T3, x, t.off);
            xg_near(o, t.off > 0 ? xt_bgeu(T3, x, 0) : xt_bltu(T3, x, 0), same);
            xg_ins(o, xt_addi(T1, T1, t.off > 0 ? 1 : -1));
            pg_place(o, same);
            xg_move(o, T0, T3);
        } else {
            xg_add(o, T0, x, t.off);
            xg_move(o, T1, xg_rd(o, pg_high(o, t.a), T1));
        }
        xg_const(o, T2, t.site);
        xg_jump(o, type == PAOT_I32 ? o->fail32 : o->fail);
        break;
    }
    case S_ZERO:
        xg_const(o, T0, 0);
        xg_const(o, T2, t.site);
        xg_jump(o, o->fail32);
        break;
    case S_PAIR:
        /* hi is T1 or T2, lo never T0 or T1 */
        xg_move(o, T0, t.lo);
        xg_move(o, T1, t.hi);
        xg_const(o, T2, t.site);
        xg_jump(o, o->fail);
        break;
    case S_OVER:
        xg_move(o, T0, t.lo);
        xg_const(o, T1, -1);
        xg_ins(o, xt_xor(T1, T1, T0));
        xg_ins(o, xt_srai(T1, T1, 31));
        xg_const(o, T2, t.site);
        xg_jump(o, o->fail);
        break;
    case S_WRAP: {
        int32_t bad = pg_fail_value(o, t.site, t.a, 0);
        int len = xg_rd(o, pg_low(o, i->b), T1);
        if (i->w == PAOT_I64) {
            xg_ins(o, xt_addi(T3, xg_rd(o, pg_high(o, t.a), T3), 1));
            xg_zero(o, xt_bnez(T3, 0), bad);
        }
        xg_ins(o, xt_add(T2, xg_rd(o, pg_low(o, t.a), T0), len));
        xg_near(o, xt_bgeu(T2, len, 0), bad);
        xg_keep(o, i->d, PAOT_LO, T2);
        xg_jump(o, t.back);
        break;
    }
    case S_WIDE:
        if (i->op == IR_I2F || i->op == IR_F2I) xg_float_stub(o, i, &t);
        else xg_wide(o, i, t.back);
        break;
    case S_ELEM: xg_float_stub(o, i, &t); break;
    case S_STOP:
        xg_const(o, A2, PAOT_STOPPED);
        pg_ins(o, XT_RETW);
        break;
    }
}

/* ---- in front of it ------------------------------------------------------ */

/* Loads what is needed at the start; T0 = ctx, T1 = args, T2 = ivars */
static APART void enter(gen *o)
{
    const paot_func *f = o->f;
    const paot_mach *m = o->m;
    uint8_t *given = paot_new(o->c, (size_t)f->regs.n);
    o->i = f->ins.n;             /* "after" that: at the start */
    xg_move(o, T0, A2);
    xg_move(o, T1, A3);
    xg_ins(o, xt_l32i(T2, T0, CTX_IV));
    for (int32_t k = 0; k < f->arefs.n; k++) {
        const paot_aref *a = &f->arefs.v[k];
        given[m->ptr[k]] = 1;
        if (a->kind == AR_CONST) {
            if (!pg_need(o, m->ptr[k], PAOT_LO)) continue;
            int d = xg_dest(o, m->ptr[k], PAOT_LO, 0, T3);
            pg_fix(o, FIX_ARRAY, a->index);
            pg_ins(o, xt_l32r(d, 0));
            xg_keep(o, m->ptr[k], PAOT_LO, d);
            continue;
        }
        given[m->len[k]] = 1;
        for (int part = 0; part < 2; part++)
            from_slot(o, part ? (int32_t)m->len[k] : m->ptr[k], a->kind == AR_PARAM ? T1 : T2, a->index * 8 + part * 4, T3);
    }
    for (int32_t k = 0; k < f->nparams + f->shadows.n; k++) {
        bool param = k < f->nparams;
        int32_t r = param ? f->params[k].reg : f->shadows.v[k - f->nparams].reg;
        int32_t at = 8 * (param ? k : f->shadows.v[k - f->nparams].slot);
        if (r < 0) continue;
        given[r] = 1;
        from_slot(o, r, param ? T1 : T2, at, T3);
    }
    from_slot(o, m->stop, T0, CTX_STOP, T3);
    from_slot(o, m->fns, T0, CTX_FNS, T3);
    xg_keep(o, m->ctx, PAOT_LO, T0);
    given[m->ctx] = given[m->stop] = given[m->fns] = 1;
    for (int32_t r = 0; r < f->regs.n; r++) {
        if (given[r]) continue;  /* the others are read before they are written: 0 */
        if (!pg_is_float(o, (paot_opnd)r)) {
            xg_keep_const(o, r, PAOT_LO, 0, T3);
            xg_keep_const(o, r, PAOT_HI, 0, T3);
        } else if (pg_need(o, r, PAOT_LO)) {
            int d = xg_fdest(o, r, FT0);
            xg_ins(o, xt_const_s(d, 0));
            xg_fkeep(o, r, d);
        }
    }
}

/* ---- distances ----------------------------------------------------------- */

typedef struct { int32_t v; bool array; } literal;

typedef struct {
    int32_t *at;                 /* per instruction: its bytes from "entry" on; [n]: the end */
    PAOT_VEC(literal) words;     /* in front of the method */
    uint32_t part;               /* bytes not yet a word of the image */
    int32_t bytes;               /* written since "entry" */
} layout;

static int32_t literal_index(gen *o, layout *l, int32_t v, bool array)
{
    for (int32_t k = 0; k < l->words.n; k++)
        if (l->words.v[k].v == v && l->words.v[k].array == array) return k;
    literal *n = PUSH(o->c, l->words);
    n->v = v;
    n->array = array;
    return l->words.n - 1;
}

/* Where everything is, once the branches that are too long have their jump */
static void measure_code(gen *o, layout *l)
{
    l->at = paot_new(o->c, ((size_t)o->code.n + 1) * sizeof *l->at);
    for (int32_t k = 0; k < o->fixes.n; k++) {
        fix *x = &o->fixes.v[k];
        if (x->kind == FIX_WORD || x->kind == FIX_ARRAY) x->label = literal_index(o, l, x->label, x->kind == FIX_ARRAY);
    }
    for (bool more = true; more;) {
        more = false;
        int32_t at = 3, k = 0;                   /* "entry" */
        for (int32_t j = 0; j < o->code.n; j++) {
            l->at[j] = at;
            at += xt_size(o->code.v[j]);
            if (k < o->fixes.n && o->fixes.v[k].at == j) at += 3 * o->fixes.v[k++].far;
        }
        l->at[o->code.n] = at;
        for (k = 0; k < o->fixes.n; k++) {
            fix *x = &o->fixes.v[k];
            if ((x->kind != FIX_NEAR && x->kind != FIX_ZERO) || x->far) continue;
            int32_t d = l->at[o->labels.v[x->label]] - l->at[x->at] - 4, most = x->kind == FIX_NEAR ? 128 : 2048;
            if (d >= -most && d < most && !(o->c->flags & PAOT_FAR)) continue;
            x->far = 1;
            more = true;
        }
    }
    if (l->at[o->code.n] > 120000) paot_refuse(o->c, o->f->line, "it is too long");
}

static void put(gen *o, layout *l, uint32_t w, int size)
{
    for (; size > 0; size--, w >>= 8) {
        l->part |= (w & 0xff) << 8 * (l->bytes & 3);
        if ((++l->bytes & 3) != 0) continue;
        paot_word(o->g, l->part);
        l->part = 0;
    }
}

static void copy_code(gen *o, layout *l, int32_t start)
{
    int32_t k = 0;
    for (int32_t j = 0; j < o->code.n; j++) {
        uint32_t w = o->code.v[j];
        if (k == o->fixes.n || o->fixes.v[k].at != j) {
            put(o, l, w, xt_size(w));
            continue;
        }
        const fix *x = &o->fixes.v[k++];
        int32_t here = l->at[j];
        if (x->kind == FIX_WORD || x->kind == FIX_ARRAY) {
            put(o, l, w | xt_l32r(0, 4 * (x->label - l->words.n) - ((here + 3) & ~3)), 3);
            continue;
        }
        if (x->kind == FIX_CALL) {
            int32_t d = x->label - ((start + here) & ~3) - 4;
            if (d < -524288) paot_refuse(o->c, o->f->line, "it is too far from a method it calls");
            put(o, l, w | xt_call8(d), 3);
            continue;
        }
        int32_t d = l->at[o->labels.v[x->label]] - here - 4;
        if (x->far) {                            /* the opposite, over a jump */
            put(o, l, xt_opposite(w) | (x->kind == FIX_NEAR ? 2u << 16 : 2u << 12), 3);
            put(o, l, xt_j(d - 3), 3);
            continue;
        }
        put(o, l, w | (x->kind == FIX_JUMP ? xt_j(d) : x->kind == FIX_NEAR ? ((uint32_t)d & 0xff) << 16 : ((uint32_t)d & 0xfff) << 12), 3);
    }
    if (l->bytes & 3) put(o, l, 0, 4 - (l->bytes & 3));
}

/* ---- a method ------------------------------------------------------------ */

/* Room for the arguments of calls and for what a function of the firmware
 * needs, and the deepest stack of both */
static int32_t measure(gen *o)
{
    const paot_func *f = o->f;
    int32_t deepest = 0;
    for (o->i = 0; o->i < f->ins.n; o->i++) {
        const paot_ins *i = &f->ins.v[o->i];
        int32_t area = 0, deep = 0;
        if (i->op == IR_CALL) {
            area = 8 * (int32_t)i->b;
            deep = o->g->u->funcs[i->x]->stack;
        } else if (i->op != IR_NOP && paot_xtensa_regs.calls(f, i)) {
            area = 16 + 4 * pg_save_words(o);
            deep = FN_STACK;
        }
        if (o->area < area) o->area = area;
        if (deepest < deep) deepest = deep;
    }
    return deepest;
}

/* jump_back() enters a loop behind one of these */
static bool branches(const paot_ins *i) { return i->op == IR_BRT || i->op == IR_BRF || i->op == IR_BCT || i->op == IR_BCF; }

void paot_xtensa(paot_img *g, paot_mach *m)
{
    gen *o = paot_new(g->c, sizeof *o);
    layout *l = paot_new(g->c, sizeof *l);
    paot_func *f = m->f;
    o->g = g;
    o->m = m;
    o->c = g->c;
    o->f = f;
    paot_allocate(m, &paot_xtensa_regs);
    int32_t deepest = measure(o);
    f->frame = (o->area + 4 * m->frame_words + WINDOW + 15) & ~15;
    f->stack = f->frame + deepest;
    if (f->stack > PAOT_MAX_STACK) paot_refuse(g->c, f->line, "it needs too much stack; split it into smaller methods");
    for (int32_t j = 0; j <= f->ins.n; j++) *PUSH(g->c, o->labels) = -1;     /* and the end */
    o->epilogue = pg_label(o);
    o->fail = pg_label(o);
    o->fail32 = pg_label(o);

    enter(o);
    for (o->i = 0; o->i < f->ins.n; o->i++) {
        const paot_ins *i = &f->ins.v[o->i];
        if (i->op == IR_LABEL || (o->i > 0 && branches(i - 1))) pg_place(o, o->i);
        else o->labels.v[o->i] = o->code.n;      /* nobody jumps here */
        instruction(o, i);
    }
    pg_place(o, f->ins.n);
    for (int32_t k = 0; k < o->stubs.n; k++) write_stub(o, k);
    pg_place(o, o->fail32);
    xg_ins(o, xt_srai(T1, T0, 31));
    pg_place(o, o->fail);
    o->i = f->ins.n;
    int c = xg_rd(o, pg_low(o, (paot_opnd)m->ctx), T3);
    xg_ins(o, xt_s32i(T0, c, CTX_VALUE));
    xg_ins(o, xt_s32i(T1, c, CTX_VALUE + 4));
    xg_move(o, A2, T2);
    pg_ins(o, XT_RETW);
    pg_place(o, o->epilogue);    /* a method that was called did not end with PAOT_DONE */
    xg_move(o, A2, T1);
    pg_ins(o, XT_RETW);

    measure_code(o, l);
    int32_t from = 4 * g->n;
    for (int32_t k = 0; k < l->words.n; k++) {
        if (l->words.v[k].array) paot_array_word(g, l->words.v[k].v);
        else paot_word(g, (uint32_t)l->words.v[k].v);
    }
    f->code_at = 4 * g->n;
    put(o, l, xt_entry(f->frame), 3);
    copy_code(o, l, f->code_at);
    f->code_size = 4 * g->n - from;
}
