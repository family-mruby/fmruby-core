/*
 * From the IR to one a machine is near to: an array's address and length are
 * registers, an element is read at "address + constant", a comparison is part
 * of its branch. What was computed before and still holds is not computed
 * again; C compilers do that by themselves, the machine code backends do not.
 *
 * The code is read once, from top to bottom. A fact (this register is that
 * expression, a copy, or another register plus a constant) holds until one of
 * its registers is written. At a label, facts found after the first jump to it
 * are dropped, and so is, at a loop's label, all that the loop writes: what is
 * left was computed on every way to that place.
 */
#include "paot_mach.h"

#define FACTS 96                 /* the last ones are looked at */

typedef struct {
    paot_ins i;
    int32_t va, vb, vd;          /* the versions of its registers */
    int32_t pos;
} fact;

/* What a register is, while version `self` of it is the current one */
typedef struct {
    paot_opnd copy;              /* or NONE */
    paot_opnd root;              /* or NONE: root + k, modulo 2^32 */
    int32_t k;
    int32_t vcopy, vroot, self;
    int32_t pos;
} known;

#define NONE 0xffffffffu

typedef struct {
    paot_mach *m;
    paot_comp *c;
    paot_func *f;
    int32_t pos;                 /* in the old code */
    int32_t *ver;
    known *is;
    int32_t cap;                 /* registers there is room for in both */
    PAOT_VEC(fact) facts;
    PAOT_VEC(paot_ins) out;
} share;

static paot_opnd konst(share *s, int64_t v)
{
    paot_func *f = s->f;
    for (int32_t j = 0; j < f->consts.n; j++)
        if (!f->consts.v[j].is_float && f->consts.v[j].v.i == v) return PAOT_K | (uint32_t)j;
    paot_const *k = PUSH(s->c, f->consts);
    k->v.i = v;
    k->is_float = 0;
    return PAOT_K | (uint32_t)(f->consts.n - 1);
}

static bool int_const(const share *s, paot_opnd a, int64_t *v)
{
    if (!(a & PAOT_K) || s->f->consts.v[a & ~PAOT_K].is_float) return false;
    *v = s->f->consts.v[a & ~PAOT_K].v.i;
    return true;
}

static int32_t new_reg(share *s, int type)
{
    paot_reg *r = PUSH(s->c, s->f->regs);
    r->name = NULL;
    r->type = (uint8_t)type;
    int32_t n = s->f->regs.n;
    if (n > s->cap) {
        int32_t cap = s->cap;
        s->ver = paot_grow(s->c, s->ver, s->cap, &cap, sizeof *s->ver);
        s->is = paot_grow(s->c, s->is, s->cap, &s->cap, sizeof *s->is);
    }
    s->ver[n - 1] = 0;
    s->is[n - 1].copy = s->is[n - 1].root = NONE;
    return n - 1;
}

static int32_t version(const share *s, paot_opnd a) { return (a & PAOT_K) ? 0 : s->ver[a]; }

static void written(share *s, int32_t r)
{
    s->ver[r]++;
    s->is[r].copy = s->is[r].root = NONE;
}

/* a, or what it is a copy of */
static paot_opnd origin(const share *s, paot_opnd a)
{
    if (a & PAOT_K) return a;
    const known *k = &s->is[a];
    return k->copy != NONE && k->self == s->ver[a] && k->vcopy == version(s, k->copy) ? k->copy : a;
}

static void is_copy(share *s, int32_t d, paot_opnd a)
{
    known *k = &s->is[d];
    k->copy = a;
    k->vcopy = version(s, a);
    k->self = s->ver[d];
    k->pos = s->pos;
}

static bool commutes(int op)
{
    return op == IR_ADD || op == IR_MUL || op == IR_AND || op == IR_OR || op == IR_XOR || op == IR_ADDT || op == IR_MULT;
}

/* Worth remembering: the same operands give the same result, and what could
 * fail did not */
static bool lasting(const paot_ins *i)
{
    switch (i->op) {
    case IR_CHK: return !(i->flags & IR_SUM);
    case IR_ADD: case IR_SUB: case IR_MUL: case IR_ADDT: case IR_SUBT: case IR_MULT:
    case IR_DIV: case IR_MOD: case IR_AND: case IR_OR: case IR_XOR: case IR_NOT:
    case IR_SHL: case IR_SHR: case IR_ABS: case IR_IDX:
    case IR_FADD: case IR_FSUB: case IR_FMUL: case IR_FDIV: case IR_FNEG: case IR_FABS: case IR_I2F: return true;
    default: return false;
    }
}

static int type_of(const share *s, int32_t d) { return d < 0 ? -1 : s->f->regs.v[d].type; }

static const fact *find(const share *s, const paot_ins *i)
{
    int32_t from = s->facts.n > FACTS ? s->facts.n - FACTS : 0;
    for (int32_t j = s->facts.n - 1; j >= from; j--) {
        const fact *k = &s->facts.v[j];
        if (k->i.op == i->op && k->i.a == i->a && k->i.b == i->b && k->i.w == i->w && k->i.cc == i->cc &&
            (i->op != IR_IDX || k->i.x == i->x) && (k->i.flags & IR_NN) == (i->flags & IR_NN) &&
            type_of(s, k->i.d) == type_of(s, i->d) && k->va == version(s, i->a) && k->vb == version(s, i->b) &&
            (k->i.d < 0 || k->vd == s->ver[k->i.d]))
            return k;
    }
    return NULL;
}

/* root + k that d is, from an addition of a constant */
static void note_sum(share *s, const paot_ins *i, paot_opnd root, int32_t vroot)
{
    int64_t k;
    if ((i->op != IR_ADD && i->op != IR_ADDT && i->op != IR_SUB && i->op != IR_SUBT) || !int_const(s, i->b, &k)) return;
    if ((root & PAOT_K) || k < -2047 || k > 2047) return;
    if (i->op == IR_SUB || i->op == IR_SUBT) k = -k;
    const known *r = &s->is[root];
    if (r->root != NONE && r->self == vroot && r->vroot == version(s, r->root) && root != (paot_opnd)i->d) {
        k += r->k;
        vroot = r->vroot;
        root = r->root;
    }
    if (root == (paot_opnd)i->d) return;
    known *d = &s->is[i->d];
    d->root = root;
    d->k = (int32_t)k;
    d->vroot = vroot;
    d->self = s->ver[i->d];
    d->pos = s->pos;
}

/* One instruction whose operands are origins, into the new code */
static void put(share *s, paot_ins i)
{
    int64_t k;
    if (commutes(i.op) && ((i.a & PAOT_K) || (!(i.b & PAOT_K) && i.a > i.b))) {
        paot_opnd t = i.a;
        i.a = i.b;
        i.b = t;
    }
    if (i.op == IR_MUL || i.op == IR_DIV || i.op == IR_MOD) {
        if (int_const(s, i.b, &k) && k > 0 && (k & (k - 1)) == 0 && !(i.a & PAOT_K)) {
            int n = 0;
            while (k >> n > 1) n++;
            if (i.op == IR_MUL && n > 31 && type_of(s, i.d) != PAOT_I64) goto kept;
            i.b = konst(s, i.op == IR_MOD ? k - 1 : n);
            i.op = i.op == IR_MUL ? IR_SHL : i.op == IR_DIV ? IR_SHR : IR_AND;
            i.flags = 0;
        }
    }
kept:
    if (lasting(&i)) {
        const fact *k2 = find(s, &i);
        if (k2) {
            if (i.d < 0) return;
            int32_t from = k2->i.d;
            i.op = IR_MOV;
            i.a = (paot_opnd)from;
            i.b = konst(s, 0);
            i.flags = 0;
            i.site = 0;
            if (from == i.d) return;
        } else {
            fact *n = PUSH(s->c, s->facts);
            n->i = i;
            n->va = version(s, i.a);
            n->vb = version(s, i.b);
            n->vd = i.d < 0 ? 0 : s->ver[i.d] + 1;
            n->pos = s->pos;
        }
    }
    int32_t va = version(s, i.a);
    *PUSH(s->c, s->out) = i;
    if (i.d < 0) return;
    written(s, i.d);
    if (i.op == IR_MOV && i.a != (paot_opnd)i.d && ((i.a & PAOT_K) || type_of(s, (int32_t)i.a) == type_of(s, i.d)))
        is_copy(s, i.d, i.a);
    note_sum(s, &i, i.a, va);
}

/* The register that holds a op b */
static int32_t value(share *s, paot_op op, paot_opnd a, paot_opnd b)
{
    paot_ins i;
    memset(&i, 0, sizeof i);
    i.op = (uint8_t)op;
    i.w = PAOT_I32;
    i.d = new_reg(s, PAOT_I32);
    i.a = a;
    i.b = b;
    int32_t d = i.d, n = s->out.n;
    put(s, i);
    paot_opnd o = origin(s, (paot_opnd)d);
    if (o != (paot_opnd)d && !(o & PAOT_K)) {        /* it was there */
        s->out.n = n;
        return (int32_t)o;
    }
    return d;
}

static int log_size(const share *s, const paot_aref *a)
{
    if (a->type == PAOT_STR) return 0;
    if (a->kind != AR_CONST) return 4;
    return paot_elem_type(s->m->u->karrays.v[a->index].type) == PAOT_I64 ? 3 : 2;
}

static void element(share *s, paot_ins i)
{
    const paot_aref *a = &s->f->arefs.v[i.x];
    int log = log_size(s, a);
    paot_opnd at = i.a;          /* the index that counts from the start */
    if (!(i.flags & IR_INB)) {
        paot_ins k;
        memset(&k, 0, sizeof k);
        k.op = IR_IDX;
        k.w = i.w;
        k.flags = i.flags & IR_NN;
        k.d = k.flags ? -1 : new_reg(s, PAOT_I32);
        k.a = i.a;
        k.b = origin(s, s->m->len[i.x]);
        k.x = i.x;
        k.site = i.site;
        put(s, k);
        if (k.d >= 0) at = origin(s, (paot_opnd)k.d);
    }
    paot_opnd shown = i.a;
    int64_t off = 0, k;
    bool fixed = int_const(s, at, &k);
    if (fixed && k >= 0 && k <= 2000 >> log) {
        off = k << log;
    } else {
        fixed = false;
        const known *r = (at & PAOT_K) ? NULL : &s->is[at];
        if (r && r->root != NONE && r->self == s->ver[at] && r->vroot == version(s, r->root) &&
            (int64_t)r->k * (1 << log) >= -2000 && (int64_t)r->k * (1 << log) <= 2000) {
            off = (int64_t)r->k * (1 << log);
            if (at == i.a && type_of(s, (int32_t)r->root) == type_of(s, (int32_t)at)) {
                shown = r->root;
                i.voff = (int16_t)r->k;
            }
            at = r->root;
        }
    }
    int32_t p = s->m->ptr[i.x];
    if (!fixed) {
        if (log) at = (paot_opnd)value(s, IR_SHL, at, konst(s, log));
        p = value(s, IR_ADD, (paot_opnd)p, at);
    }
    i.a = (paot_opnd)p;
    i.off = (int16_t)off;
    i.flags |= IR_AT;
    if (i.op == IR_LD) {
        bool checked = a->kind != AR_CONST && a->type != PAOT_STR && !(i.flags & IR_ELEM);
        i.b = checked ? shown : konst(s, 0);
        if (!checked) i.voff = 0;
    }
    *PUSH(s->c, s->out) = i;
    if (i.d >= 0) written(s, i.d);
}

/* first[l]: the first jump to label l, last[l]: the last one */
static void at_label(share *s, const int32_t *first, const int32_t *last, const paot_ins *v, int32_t l)
{
    if (last[l] > s->pos) {      /* a loop */
        for (int32_t j = s->pos; j <= last[l]; j++) {
            if (v[j].d >= 0) written(s, v[j].d);
            if (v[j].op != IR_CALL) continue;
            for (int32_t k = 0; k < s->f->shadows.n; k++)
                if (paot_call_reload(s->m->u->funcs[v[j].x], &s->f->shadows.v[k])) written(s, s->f->shadows.v[k].reg);
        }
    }
    int32_t p = first[l];
    if (p > s->pos) return;
    while (s->facts.n && s->facts.v[s->facts.n - 1].pos > p) s->facts.n--;
    for (int32_t r = 0; r < s->f->regs.n; r++)
        if ((s->is[r].copy != NONE || s->is[r].root != NONE) && s->is[r].pos > p) s->is[r].copy = s->is[r].root = NONE;
}

static bool reads_b(int op)
{
    return (op >= IR_ADD && op <= IR_MULT) || (op >= IR_DIV && op <= IR_XOR) || (op >= IR_SHL && op <= IR_SHRT) ||
           op == IR_CMP || (op >= IR_FADD && op <= IR_FMOD) || op == IR_ST;
}

/* cmp and the branch that is alone in using it become one */
static void join_branches(share *s)
{
    paot_func *f = s->f;
    int32_t *n = paot_new(s->c, (size_t)f->regs.n * sizeof *n);
    for (int32_t j = 0; j < f->ins.n; j++) {
        const paot_ins *i = &f->ins.v[j];
        if (i->d >= 0) n[i->d]++;
        if (i->op == IR_CALL) {
            for (uint32_t k = 0; k < i->b; k++)
                if (!(f->args.v[i->a + k] & PAOT_K)) n[f->args.v[i->a + k]] += 9;    /* array numbers too: harmless */
            continue;
        }
        if (!(i->a & PAOT_K) && i->op != IR_LABEL && i->op != IR_JMP && i->op != IR_LEN && i->op != IR_SCAN) n[i->a]++;
        if (!(i->b & PAOT_K) && (reads_b(i->op) || i->op == IR_IDX || i->op == IR_LD || i->op == IR_CHK)) n[i->b]++;
    }
    for (int32_t k = 0; k < f->shadows.n; k++) n[f->shadows.v[k].reg] += 9;
    for (int32_t j = 0; j + 1 < f->ins.n; j++) {
        paot_ins *i = &f->ins.v[j], *b = i + 1;
        if (i->op != IR_CMP || (b->op != IR_BRT && b->op != IR_BRF) || b->a != (paot_opnd)i->d || n[i->d] != 2) continue;
        b->op = b->op == IR_BRT ? IR_BCT : IR_BCF;
        b->a = i->a;
        b->b = i->b;
        b->w = i->w;
        b->cc = i->cc;
        i->op = IR_NOP;
        i->d = -1;
        j++;
    }
    int32_t k = 0;
    for (int32_t j = 0; j < f->ins.n; j++)
        if (f->ins.v[j].op != IR_NOP) f->ins.v[k++] = f->ins.v[j];
    f->ins.n = k;
}

void paot_share(paot_mach *m)
{
    share *s = paot_new(m->c, sizeof *s);
    paot_func *f = m->f;
    s->m = m;
    s->c = m->c;
    s->f = f;
    s->cap = f->regs.n + 64;
    s->ver = paot_new(m->c, (size_t)s->cap * sizeof *s->ver);
    s->is = paot_new(m->c, (size_t)s->cap * sizeof *s->is);
    for (int32_t r = 0; r < s->cap; r++) s->is[r].copy = s->is[r].root = NONE;
    m->ctx = new_reg(s, PAOT_I32);
    m->stop = new_reg(s, PAOT_I32);
    m->fns = new_reg(s, PAOT_I32);
    m->ptr = paot_new(m->c, (size_t)f->arefs.n * sizeof *m->ptr);
    m->len = paot_new(m->c, (size_t)f->arefs.n * sizeof *m->len);
    for (int32_t k = 0; k < f->arefs.n; k++) {
        const paot_aref *a = &f->arefs.v[k];
        m->ptr[k] = new_reg(s, PAOT_I32);
        m->len[k] = a->kind == AR_CONST ? konst(s, m->u->karrays.v[a->index].n) : (paot_opnd)new_reg(s, PAOT_I32);
    }
    int32_t *first = paot_new(m->c, (size_t)f->nlabels * sizeof *first);
    int32_t *last = paot_new(m->c, (size_t)f->nlabels * sizeof *last);
    for (int32_t l = 0; l < f->nlabels; l++) first[l] = INT32_MAX;
    const paot_ins *v = f->ins.v;
    for (int32_t j = 0; j < f->ins.n; j++) {
        if (v[j].op != IR_JMP && v[j].op != IR_BRT && v[j].op != IR_BRF) continue;
        if (first[v[j].x] == INT32_MAX) first[v[j].x] = j;
        last[v[j].x] = j;
    }
    for (int32_t j = 0; j < f->ins.n; j++) {
        s->pos = j;
        paot_ins i = v[j];
        i.off = i.voff = 0;
        if (i.op == IR_LABEL) at_label(s, first, last, v, i.x);
        if (i.op == IR_CALL) {
            /* the arguments are read where they are; the call may write the ivars */
            *PUSH(s->c, s->out) = i;
            for (int32_t k = 0; k < f->shadows.n; k++)
                if (paot_call_reload(m->u->funcs[i.x], &f->shadows.v[k])) written(s, f->shadows.v[k].reg);
            if (i.d >= 0) written(s, i.d);
            continue;
        }
        if (i.op != IR_LABEL && i.op != IR_JMP && i.op != IR_POLL && i.op != IR_LEN && i.op != IR_SCAN &&
            (i.op != IR_RET || (i.flags & IR_HASV))) {
            i.a = origin(s, i.a);
            if (reads_b(i.op) || (i.op == IR_CHK && (i.flags & IR_SUM))) i.b = origin(s, i.b);
            else i.b = konst(s, 0);
        } else {
            i.a = i.b = konst(s, 0);
        }
        if (i.op == IR_LEN) {
            i.op = IR_MOV;
            i.a = m->len[i.x];
        }
        if (i.op == IR_LD || i.op == IR_ST) element(s, i);
        else put(s, i);
    }
    paot_drop(m->c, s->facts.v);
    paot_drop(m->c, s->ver);
    paot_drop(m->c, s->is);
    paot_drop(m->c, first);
    paot_drop(m->c, last);
    f->ins.v = s->out.v;
    f->ins.n = s->out.n;
    f->ins.cap = s->out.cap;
    join_branches(s);
    m->at = paot_new(m->c, (size_t)f->nlabels * sizeof *m->at);
    for (int32_t j = 0; j < f->ins.n; j++)
        if (f->ins.v[j].op == IR_LABEL) m->at[f->ins.v[j].x] = j;
}
