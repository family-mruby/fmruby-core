/* A method as a whole for the ESP32-P4: paot_rv32.h tells how it is made. */
#include "paot_rv32.h"

/* What the firmware's functions may take (libgcc's and newlib's take less) */
#define FN_STACK 96

/* ---- arrays -------------------------------------------------------------- */

static APART void index_check(gen *o, const paot_ins *i)
{
    int32_t l = (i->flags & IR_NN) ? pg_fail_value(o, i->site, i->a, 0) : pg_stub_back(o, S_WRAP, i->site, i->a);
    if (i->w == PAOT_I64) pg_branch(o, BNE, pg_rd(o, pg_high(o, i->a), T0), ZERO, l);
    int x = pg_rd(o, pg_low(o, i->a), T0);
    pg_branch(o, BGEU, x, pg_rd(o, pg_low(o, i->b), T1), l);
    if (i->d >= 0) pg_keep(o, i->d, PAOT_LO, x);
    if (!(i->flags & IR_NN)) pg_back_here(o, l);
}

static APART void load(gen *o, const paot_ins *i)
{
    const paot_aref *a = &o->f->arefs.v[i->x];
    if (paot_elem_type(a->type) == PAOT_F32) {
        pg_load_float(o, i);
        return;
    }
    int p = pg_rd(o, pg_low(o, i->a), T0);
    bool hi = pg_need(o, i->d, PAOT_HI);
    if (a->type == PAOT_STR) {
        int d = pg_dest(o, i->d, PAOT_LO, 0, T2);
        pg_ins(o, rv_lbu(d, i->off, p));
        pg_keep(o, i->d, PAOT_LO, d);
        return;
    }
    bool wide = paot_elem_type(a->kind == AR_CONST ? o->g->u->karrays.v[a->index].type : a->type) == PAOT_I64;
    bool plain = a->kind == AR_CONST || (i->flags & IR_ELEM);
    if (!plain && a->type != PAOT_ABOOL) {
        pg_ins(o, rv_lw(pg_to(o, T1), i->off + VAL_TT, p));
        pg_ins(o, rv_addi(T1, T1, -PAOT_TT_INTEGER));
        pg_branch(o, BNE, T1, ZERO, pg_fail_value(o, i->site + 1, i->b, i->voff));
    }
    if (!plain && a->type == PAOT_ABOOL) {
        /* the tag is 0 or 1; with 0, nil has 0 in the value */
        int32_t bad = pg_fail_value(o, i->site + 1, i->b, i->voff);
        pg_ins(o, rv_lw(pg_to(o, T1), i->off + VAL_TT, p));
        pg_ins(o, rv_lw(pg_to(o, T2), i->off, p));
        pg_ins(o, rv_addi(pg_to(o, T3), T1, -PAOT_TT_TRUE));
        int32_t good = pg_label(o);
        pg_branch(o, BEQ, T3, ZERO, good);
        pg_branch(o, BNE, T1, ZERO, bad);
        pg_ins(o, rv_lw(T3, i->off + 4, p));
        pg_ins(o, rv_or(T2, T2, T3));
        pg_branch(o, BEQ, T2, ZERO, bad);
        pg_place(o, good);
        pg_keep(o, i->d, PAOT_LO, T1);
        return;
    }
    if (wide) {
        int d = pg_dest(o, i->d, PAOT_LO, hi ? 1u << p : 0, T2);
        pg_ins(o, rv_lw(d, i->off, p));
        if (hi) {
            int h = pg_dest(o, i->d, PAOT_HI, 1u << d, T3);
            pg_ins(o, rv_lw(h, i->off + 4, p));
            pg_keep(o, i->d, PAOT_HI, h);
        }
        pg_keep(o, i->d, PAOT_LO, d);
        return;
    }
    if (plain) {
        int d = pg_dest(o, i->d, PAOT_LO, 0, T2);
        pg_ins(o, rv_lw(d, i->off, p));
        pg_keep(o, i->d, PAOT_LO, d);
        return;
    }
    pg_ins(o, rv_lw(pg_to(o, T1), i->off + 4, p));
    int d = pg_dest(o, i->d, PAOT_LO, 0, T2);
    pg_ins(o, rv_lw(d, i->off, p));
    pg_ins(o, rv_srai(pg_to(o, T3), d, 31));
    pg_branch(o, BNE, T1, T3, pg_stub(o, S_PAIR, i->site + 2, 0, 0, d, T1));
    pg_keep(o, i->d, PAOT_LO, d);
}

static APART void store(gen *o, const paot_ins *i)
{
    const paot_aref *a = &o->f->arefs.v[i->x];
    if (a->type == PAOT_AF32) {
        pg_store_float(o, i);
        return;
    }
    int p = pg_rd(o, pg_low(o, i->a), T0), v = pg_rd(o, pg_low(o, i->b), T1);
    if (a->type == PAOT_STR) {
        pg_ins(o, rv_sb(v, i->off, p));
        return;
    }
    if (a->type == PAOT_ABOOL) {                 /* PAOT_TT_FALSE, PAOT_TT_TRUE are 0, 1 */
        pg_const(o, T2, 1);
        pg_ins(o, rv_sw(v, i->off + VAL_TT, p));
        pg_ins(o, rv_sw(T2, i->off, p));
        pg_ins(o, rv_sw(ZERO, i->off + 4, p));
        return;
    }
    pg_ins(o, rv_sw(v, i->off, p));
    word h = pg_high(o, i->b);
    if (a->type == PAOT_AI32 && pg_type(o, i->b) == PAOT_I64 && !pg_is_const(i->b)) {
        h = pg_low(o, i->b);     /* it fits: its high word was not asked for */
        h.sign = 1;
    }
    pg_ins(o, rv_sw(pg_rd(o, h, T2), i->off + 4, p));
    if (i->flags & IR_ELEM) return;
    pg_const(o, T2, PAOT_TT_INTEGER);
    pg_ins(o, rv_sw(T2, i->off + VAL_TT, p));
}

static APART void look_through(gen *o, const paot_ins *i)
{
    int32_t again = pg_label(o), bad = pg_label(o), good = pg_label(o), end = pg_label(o);
    int n = pg_rd(o, pg_low(o, o->m->len[i->x]), T1);
    pg_branch(o, BEQ, n, ZERO, good);
    pg_ins(o, rv_slli(pg_to(o, T1), n, 4));
    int p = pg_rd(o, pg_low(o, (paot_opnd)o->m->ptr[i->x]), T0);
    pg_ins(o, rv_add(T1, T1, p));
    pg_move(o, T0, p);
    pg_place(o, again);
    pg_ins(o, rv_lw(pg_to(o, T2), VAL_TT, T0));
    pg_ins(o, rv_addi(T2, T2, -PAOT_TT_INTEGER));
    pg_branch(o, BNE, T2, ZERO, bad);
    pg_ins(o, rv_lw(T2, 0, T0));
    pg_ins(o, rv_lw(pg_to(o, T3), 4, T0));
    pg_ins(o, rv_srai(T2, T2, 31));
    pg_branch(o, BNE, T2, T3, bad);
    pg_ins(o, rv_addi(T0, T0, 16));
    pg_branch(o, BNE, T0, T1, again);
    pg_place(o, good);
    pg_const(o, T0, 1);
    pg_jump(o, end);
    pg_place(o, bad);
    pg_const(o, T0, 0);
    pg_place(o, end);
    pg_keep(o, i->d, PAOT_LO, T0);
}

/* ---- calls --------------------------------------------------------------- */

static bool is_float(const gen *o, paot_opnd a)
{
    return pg_is_const(a) ? o->f->consts.v[a & ~PAOT_K].is_float : o->f->regs.v[a].type == PAOT_F32;
}

/* a to 8 bytes at base + at, as a paot_slot holds it. T2 and T3 */
static void to_slot(gen *o, paot_opnd a, int base, int32_t at)
{
    if (!rv_fits12(at + 4)) paot_refuse(o->c, o->f->line, "it has too many instance variables for this CPU's code");
    if (is_float(o, a)) {
        pg_ins(o, rv_fsw(pg_frd(o, a, FT0), at, base));
        return;
    }
    pg_ins(o, rv_sw(pg_rd(o, pg_low(o, a), T2), at, base));
    pg_ins(o, rv_sw(pg_rd(o, pg_high(o, a), T2), at + 4, base));
}

/* What is needed of register r, from there. t: a register to do it with */
static void from_slot(gen *o, int32_t r, int base, int32_t at, int t)
{
    if (!rv_fits12(at + 4)) paot_refuse(o->c, o->f->line, "it has too many instance variables for this CPU's code");
    if (is_float(o, (paot_opnd)r)) {
        if (!pg_need(o, r, PAOT_LO)) return;
        int d = pg_fdest(o, r, FT0);
        pg_ins(o, rv_flw(d, at, base));
        pg_fkeep(o, r, d);
        return;
    }
    for (int part = PAOT_LO; part <= PAOT_HI; part++) {
        if (!pg_need(o, r, part)) continue;
        int d = pg_dest(o, r, part, 0, t);
        pg_ins(o, rv_lw(d, at + (part == PAOT_HI ? 4 : 0), base));
        pg_keep(o, r, part, d);
    }
}

static APART void call(gen *o, const paot_ins *i)
{
    const paot_func *f = o->f, *g = o->g->u->funcs[i->x];
    int c = pg_rd(o, pg_low(o, (paot_opnd)o->m->ctx), T0);
    bool ivars = false;
    for (int32_t k = 0; k < f->shadows.n; k++) {
        const paot_shadow *h = &f->shadows.v[k];
        if (!paot_call_flush(g, h)) continue;
        if (!ivars) pg_ins(o, rv_lw(pg_to(o, T1), CTX_IV, c));
        ivars = true;
        to_slot(o, (paot_opnd)h->reg, T1, h->slot * 8);
    }
    for (uint32_t k = 0; k < i->b; k++) {
        paot_opnd a = f->args.v[i->a + k];
        if (g->params[k].type == PAOT_F32) {
            pg_ins(o, rv_fsw(pg_frd(o, a, FT0), (int)k * 8, SP));
            continue;
        }
        if (g->params[k].type < PAOT_AI32) {
            pg_ins(o, rv_sw(pg_rd(o, pg_low(o, a), T2), (int)k * 8, SP));
            if (g->params[k].type == PAOT_I64) pg_ins(o, rv_sw(pg_rd(o, pg_high(o, a), T2), (int)k * 8 + 4, SP));
            continue;
        }
        pg_ins(o, rv_sw(pg_rd(o, pg_low(o, (paot_opnd)o->m->ptr[a]), T2), (int)k * 8, SP));
        pg_ins(o, rv_sw(pg_rd(o, pg_low(o, o->m->len[a]), T2), (int)k * 8 + 4, SP));
    }
    pg_move(o, A0, c);
    pg_move(o, pg_to(o, A1), SP);
    pg_fix(o, FIX_CALL, g->code_at);
    pg_to(o, RA);
    pg_ins(o, 0);
    pg_branch(o, BNE, A0, ZERO, o->epilogue);
    c = pg_rd(o, pg_low(o, (paot_opnd)o->m->ctx), T0);
    if (i->d >= 0 && pg_need(o, i->d, PAOT_LO)) from_slot(o, i->d, c, CTX_RET, T2);
    ivars = false;
    for (int32_t k = 0; k < f->shadows.n; k++) {
        const paot_shadow *h = &f->shadows.v[k];
        if (!paot_call_reload(g, h) || (!pg_need(o, h->reg, PAOT_LO) && !pg_need(o, h->reg, PAOT_HI))) continue;
        if (!ivars) pg_ins(o, rv_lw(pg_to(o, T1), CTX_IV, c));
        ivars = true;
        from_slot(o, h->reg, T1, h->slot * 8, T2);
    }
}

static APART void leave(gen *o, const paot_ins *i)
{
    const paot_func *f = o->f;
    int c = pg_rd(o, pg_low(o, (paot_opnd)o->m->ctx), T0);
    bool ivars = false;
    for (int32_t k = 0; k < f->shadows.n; k++) {
        const paot_shadow *h = &f->shadows.v[k];
        if (!h->written) continue;
        if (!ivars) pg_ins(o, rv_lw(pg_to(o, T1), CTX_IV, c));
        ivars = true;
        to_slot(o, (paot_opnd)h->reg, T1, h->slot * 8);
    }
    if (i->flags & IR_HASV) to_slot(o, i->a, c, CTX_RET);
    pg_const(o, A0, PAOT_DONE);
    if (o->i + 1 < f->ins.n || o->stubs.n) pg_jump(o, o->epilogue);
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
        pg_jump(o, at);
        return;
    }
    const paot_ins *b = &v[k];
    pg_branch_if(o, b->op == IR_BCF, (paot_cc)b->cc, b->w, b->a, b->b, k + 1);
    if (!is_next(o, target(o, b->x))) pg_jump(o, target(o, b->x));
}

static APART void instruction(gen *o, const paot_ins *i)
{
    switch ((paot_op)i->op) {
    case IR_NOP: case IR_LABEL: break;
    case IR_MOV: case IR_LEN: {
        if (is_float(o, (paot_opnd)i->d)) {
            pg_float(o, i);
            break;
        }
        word h = pg_need(o, i->d, PAOT_HI) ? pg_high(o, i->a) : pg_k(0);
        word l = pg_low(o, i->a);
        int d = pg_need(o, i->d, PAOT_LO) && l.kind == W_CONST && !pg_need(o, i->d, PAOT_HI) ? pg_dest(o, i->d, PAOT_LO, 0, T0) : T0;
        int x = pg_rd(o, l, d);
        if (pg_need(o, i->d, PAOT_HI)) {
            int e = pg_dest(o, i->d, PAOT_HI, 1u << x, T1), y = pg_rd(o, h, e);
            /* the low word's home may be where the high one still is */
            if (y != e && pg_need(o, i->d, PAOT_LO)) pg_move(o, pg_to(o, T1), y), y = T1;
            pg_keep(o, i->d, PAOT_LO, x);
            pg_keep(o, i->d, PAOT_HI, y);
        } else {
            pg_keep(o, i->d, PAOT_LO, x);
        }
        break;
    }
    case IR_CHK: pg_check_fit(o, i); break;
    case IR_ADD: case IR_SUB: pg_add_sub(o, i); break;
    case IR_AND: case IR_OR: case IR_XOR: pg_bits(o, i); break;
    case IR_NOT: {
        paot_ins j = *i;
        bool wide = pg_need(o, i->d, PAOT_HI);
        word h = wide ? pg_high(o, i->a) : pg_k(0);
        int x = pg_rd(o, pg_low(o, j.a), T0), d = pg_dest(o, i->d, PAOT_LO, pg_busy(h), T2);
        pg_ins(o, rv_xori(d, x, -1));
        if (wide) {
            int y = pg_rd(o, h, T1), e = pg_dest(o, i->d, PAOT_HI, 1u << d, T3);
            pg_ins(o, rv_xori(e, y, -1));
            pg_keep(o, i->d, PAOT_HI, e);
        }
        pg_keep(o, i->d, PAOT_LO, d);
        break;
    }
    case IR_MUL: pg_multiply(o, i); break;
    case IR_ADDT: case IR_SUBT: pg_add_sub_trap(o, i); break;
    case IR_MULT: pg_multiply_trap(o, i); break;
    case IR_ZCK: {
        if (i->w == PAOT_F32) {
            int x = pg_frd(o, i->a, FT0);
            pg_ins(o, rv_fmv_w_x(pg_fto(o, FT1), ZERO));
            pg_ins(o, rv_feq_s(pg_to(o, T0), x, FT1));
            pg_branch(o, BNE, T0, ZERO, pg_fail_zero(o, i->site));
            break;
        }
        int x = pg_rd(o, pg_low(o, i->a), T0);
        if (i->w == PAOT_I64) {
            int h = pg_rd(o, pg_high(o, i->a), T1);
            pg_ins(o, rv_or(pg_to(o, T0), x, h));
            x = T0;
        }
        pg_branch(o, BEQ, x, ZERO, pg_fail_zero(o, i->site));
        break;
    }
    case IR_DIV: case IR_DIVT: case IR_MOD: pg_divide(o, i); break;
    case IR_SHL: pg_shift_left(o, i); break;
    case IR_SHR: pg_shift_right(o, i); break;
    case IR_ABS: pg_absolute(o, i); break;
    case IR_CMP: pg_compare(o, i); break;
    case IR_IDX: index_check(o, i); break;
    case IR_LD: load(o, i); break;
    case IR_ST: store(o, i); break;
    case IR_SCAN: look_through(o, i); break;
    case IR_CALL: call(o, i); break;
    case IR_JMP: jump_back(o, i); break;
    case IR_BRT: case IR_BRF:
        pg_branch(o, i->op == IR_BRT ? BNE : BEQ, pg_rd(o, pg_low(o, i->a), T0), ZERO, target(o, i->x));
        break;
    case IR_BCT: case IR_BCF:
        pg_branch_if(o, i->op == IR_BCT, (paot_cc)i->cc, i->w, i->a, i->b, target(o, i->x));
        break;
    case IR_POLL: {
        int p = pg_rd(o, pg_low(o, (paot_opnd)o->m->stop), T0);
        pg_ins(o, rv_lbu(pg_to(o, T0), 0, p));
        pg_branch(o, BNE, T0, ZERO, pg_stub(o, S_STOP, 0, 0, 0, 0, 0));
        break;
    }
    case IR_RET: leave(o, i); break;
    case IR_SHLT: case IR_SHRT: pg_shift_trap(o, i); break;
    case IR_FADD: case IR_FSUB: case IR_FMUL: case IR_FDIV: case IR_FMOD: case IR_FNEG: case IR_FABS:
    case IR_SQRT: pg_float(o, i); break;
    case IR_I2F: pg_int_to_float(o, i); break;
    case IR_F2I: pg_float_to_int(o, i); break;
    }
}

/* ---- behind the method --------------------------------------------------- */

static APART void write_stub(gen *o, int32_t n)
{
    stub t = o->stubs.v[n];
    const paot_ins *i = &o->f->ins.v[t.ins];
    o->i = t.ins;
    pg_place(o, t.label);
    switch ((skind)t.kind) {
    case S_SUM: {
        int32_t plain = pg_fail_value(o, t.site, t.a, 0);
        pg_branch(o, BNE, pg_rd(o, pg_low(o, i->b), T0), ZERO, plain);
        pg_const(o, T1, INT32_MIN);
        pg_branch(o, BNE, pg_rd(o, pg_high(o, i->b), T0), T1, plain);
        pg_jump(o, pg_fail_zero(o, i->x));
        break;
    }
    case S_VALUE: {
        int type = pg_type(o, t.a);
        int x = pg_rd(o, pg_low(o, t.a), T0);
        if (t.off) pg_ins(o, rv_addi(pg_to(o, T0), x, t.off));
        else pg_move(o, pg_to(o, T0), x);
        pg_const(o, T2, t.site);
        if (type == PAOT_I32) {
            pg_jump(o, o->fail32);
            break;
        }
        int h = pg_rd(o, pg_high(o, t.a), T1);
        if (t.off && type == PAOT_I64) {
            /* the sum wrapped when it is below a (above, for a negative constant) */
            pg_ins(o, rv_addi(pg_to(o, T3), T0, -t.off));
            pg_ins(o, t.off > 0 ? rv_sltu(T3, T0, T3) : rv_sltu(T3, T3, T0));
            pg_ins(o, t.off > 0 ? rv_add(pg_to(o, T1), h, T3) : rv_sub(pg_to(o, T1), h, T3));
        } else {
            pg_move(o, pg_to(o, T1), h);
        }
        pg_jump(o, o->fail);
        break;
    }
    case S_ZERO:
        pg_const(o, T0, 0);
        pg_const(o, T2, t.site);
        pg_jump(o, o->fail32);
        break;
    case S_PAIR:
        /* hi is T1 or T2, lo never T0 */
        pg_move(o, pg_to(o, T0), t.lo);
        pg_move(o, pg_to(o, T1), t.hi);
        pg_const(o, T2, t.site);
        pg_jump(o, o->fail);
        break;
    case S_OVER:
        pg_move(o, pg_to(o, T0), t.lo);
        pg_ins(o, rv_srai(pg_to(o, T1), T0, 31));
        pg_ins(o, rv_xori(T1, T1, -1));
        pg_const(o, T2, t.site);
        pg_jump(o, o->fail);
        break;
    case S_WRAP: {
        int32_t bad = pg_fail_value(o, t.site, t.a, 0);
        int len = pg_rd(o, pg_low(o, i->b), T1);
        if (i->w == PAOT_I64) {
            pg_ins(o, rv_addi(pg_to(o, T3), pg_rd(o, pg_high(o, t.a), T3), 1));
            pg_branch(o, BNE, T3, ZERO, bad);
        }
        pg_ins(o, rv_add(pg_to(o, T2), pg_rd(o, pg_low(o, t.a), T0), len));
        pg_branch(o, BGEU, T2, len, bad);
        pg_keep(o, i->d, PAOT_LO, T2);
        pg_jump(o, t.back);
        break;
    }
    case S_WIDE:
        if (i->op == IR_I2F || i->op == IR_F2I) pg_float_stub(o, i, &t);
        else pg_wide(o, i, t.back);
        break;
    case S_ELEM: pg_float_stub(o, i, &t); break;
    case S_STOP:
        pg_const(o, A0, PAOT_STOPPED);
        pg_jump(o, o->epilogue);
        break;
    }
}

/* ---- in front of it ------------------------------------------------------ */

static void constant_address(gen *o, int32_t r, int32_t at)
{
    int d = pg_dest(o, r, PAOT_LO, 0, T3);
    pg_fix(o, FIX_ADDRESS, at);
    pg_ins(o, rv_auipc(d, 0));
    pg_ins(o, rv_addi(d, d, 0));
    pg_keep(o, r, PAOT_LO, d);
}

/* Loads what is needed at the start; T0 = ctx, T1 = args, T2 = ivars */
static APART void enter(gen *o)
{
    const paot_func *f = o->f;
    const paot_mach *m = o->m;
    uint8_t *given = paot_new(o->c, (size_t)f->regs.n);
    o->i = f->ins.n;             /* "after" that: at the start */
    pg_move(o, pg_to(o, T0), A0);
    pg_move(o, pg_to(o, T1), A1);
    pg_ins(o, rv_lw(pg_to(o, T2), CTX_IV, T0));
    for (int32_t k = 0; k < f->arefs.n; k++) {
        const paot_aref *a = &f->arefs.v[k];
        given[m->ptr[k]] = 1;
        if (a->kind == AR_CONST) {
            if (pg_need(o, m->ptr[k], PAOT_LO)) constant_address(o, m->ptr[k], o->g->karray[a->index]);
            continue;
        }
        given[m->len[k]] = 1;
        for (int part = 0; part < 2; part++) {
            int32_t r = part ? (int32_t)m->len[k] : m->ptr[k];
            if (!pg_need(o, r, PAOT_LO)) continue;
            from_slot(o, r, a->kind == AR_PARAM ? T1 : T2, a->index * 8 + part * 4, T3);
        }
    }
    for (int32_t k = 0; k < f->nparams + f->shadows.n; k++) {
        bool param = k < f->nparams;
        int32_t r = param ? f->params[k].reg : f->shadows.v[k - f->nparams].reg;
        int32_t at = 8 * (param ? k : f->shadows.v[k - f->nparams].slot);
        if (r < 0) continue;
        given[r] = 1;
        from_slot(o, r, param ? T1 : T2, at, T3);
    }
    given[m->ctx] = given[m->stop] = given[m->fns] = 1;
    for (int32_t r = 0; r < f->regs.n; r++) {
        if (given[r] || !pg_need(o, r, PAOT_LO)) {
            if (!given[r]) pg_keep(o, r, PAOT_HI, ZERO);
            continue;
        }
        /* read before it is written */
        if (is_float(o, (paot_opnd)r)) {
            int d = pg_fdest(o, r, FT0);
            pg_ins(o, rv_fmv_w_x(d, ZERO));
            pg_fkeep(o, r, d);
            continue;
        }
        pg_keep(o, r, PAOT_LO, ZERO);
        pg_keep(o, r, PAOT_HI, ZERO);
    }
    from_slot(o, m->stop, T0, CTX_STOP, T3);
    from_slot(o, m->fns, T0, CTX_FNS, T3);
    pg_keep(o, m->ctx, PAOT_LO, T0);
}

static void save_registers(paot_img *g, uint64_t saved, int32_t frame, bool back)
{
    int32_t at = frame;
    for (int r = 0; r < PAOT_IN_FRAME; r++) {
        if (!(saved >> r & 1)) continue;
        at -= 4;
        int f = r - PG_FLOAT;
        if (back) paot_word(g, f >= 0 ? rv_flw(f, at, SP) : rv_lw(r, at, SP));
        else paot_word(g, f >= 0 ? rv_fsw(f, at, SP) : rv_sw(r, at, SP));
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
            if (x->kind != FIX_BRANCH || x->far) continue;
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
            paot_word(g, w);
            continue;
        }
        const fix *x = &o->fixes.v[k++];
        int32_t here = 4 * g->n;
        int32_t d = (x->kind <= FIX_BRANCH ? 4 * (body + moved(o, far, o->labels.v[x->label])) : x->label) - here;
        if (x->kind == FIX_ADDRESS) {
            paot_word(g, w | (((uint32_t)d + 0x800) & 0xfffff000u));
            paot_word(g, o->code.v[++j] | ((uint32_t)d & 0xfff) << 20);
            continue;
        }
        if (x->kind == FIX_BRANCH && !x->far) {
            paot_word(g, w | rv_branch(0, 0, 0, d));
            continue;
        }
        if (x->kind == FIX_BRANCH) {                /* the opposite, over a jump */
            paot_word(g, (w ^ 1u << 12) | rv_branch(0, 0, 0, 8));
            d -= 4;
        }
        if (d < -1048576 || d > 1048574) paot_refuse(o->c, o->f->line, "it is too long");
        paot_word(g, rv_jal(x->kind == FIX_CALL ? RA : ZERO, d));
    }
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
        } else if (i->op != IR_NOP && paot_rv32_regs.calls(f, i)) {
            area = 16 + 4 * pg_save_words(o);
            deep = FN_STACK;
        }
        if (o->area < area) o->area = area;
        if (deepest < deep) deepest = deep;
    }
    return deepest;
}

void paot_rv32(paot_img *g, paot_mach *m)
{
    gen *o = paot_new(g->c, sizeof *o);
    paot_func *f = m->f;
    o->g = g;
    o->m = m;
    o->c = g->c;
    o->f = f;
    paot_allocate(m, &paot_rv32_regs);
    int32_t deepest = measure(o);
    for (int32_t j = 0; j < f->ins.n; j++) *PUSH(g->c, o->labels) = -1;
    *PUSH(g->c, o->labels) = -1;     /* the end */
    o->epilogue = pg_label(o);
    o->fail = pg_label(o);
    o->fail32 = pg_label(o);
    int32_t saved_words = 0, cells = o->area + 4 * m->frame_words;
    if (cells > 1900) paot_refuse(g->c, f->line, "it needs too much stack; split it into smaller methods");

    enter(o);
    for (o->i = 0; o->i < f->ins.n; o->i++) {
        pg_place(o, o->i);
        instruction(o, &f->ins.v[o->i]);
    }
    pg_place(o, f->ins.n);
    for (int32_t k = 0; k < o->stubs.n; k++) write_stub(o, k);
    if (o->stubs.n) {
        pg_place(o, o->fail32);
        pg_ins(o, rv_srai(pg_to(o, T1), T0, 31));
        pg_place(o, o->fail);
        o->i = f->ins.n;
        int c = pg_rd(o, pg_low(o, (paot_opnd)m->ctx), T3);
        pg_ins(o, rv_sw(T0, CTX_VALUE, c));
        pg_ins(o, rv_sw(T1, CTX_VALUE + 4, c));
        pg_move(o, pg_to(o, A0), T2);
    }
    pg_place(o, o->epilogue);

    uint64_t saved = o->used & (paot_rv32_regs.kept | 1u << RA);
    for (uint64_t s = saved; s; s &= s - 1) saved_words++;
    f->frame = (cells + 4 * saved_words + 15) & ~15;
    f->stack = f->frame + deepest;
    if (f->stack > PAOT_MAX_STACK) paot_refuse(g->c, f->line, "it needs too much stack; split it into smaller methods");
    int32_t *far = paot_new(g->c, ((size_t)o->fixes.n + 1) * sizeof *far);
    find_far(o, far);
    f->code_at = 4 * g->n;
    if (f->frame) paot_word(g, rv_addi(SP, SP, -f->frame));
    save_registers(g, saved, f->frame, false);
    copy_body(o, far, g->n);
    save_registers(g, saved, f->frame, true);
    if (f->frame) paot_word(g, rv_addi(SP, SP, f->frame));
    paot_word(g, rv_jalr(ZERO, 0, RA));
    f->code_size = 4 * g->n - f->code_at;
}
