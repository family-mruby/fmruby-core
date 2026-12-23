/*
 * Fewer checks, on the IR, so that every backend gains.
 *
 * versions(): an innermost loop is written twice. In front of it stand a few
 * comparisons (the guard) on where its indices begin and end. When they hold,
 * the first copy runs, without the checks they prove; otherwise the second
 * one, the loop as it was. So every exception comes from the same place, with
 * the same state, as without this file. When the guard is known to hold, the
 * loop is not doubled.
 * A loop inside another gets a third copy, without the checks of the elements.
 * It runs once every element of its arrays was looked at, which is done after
 * the loop has checked as many elements as they have: a method that touches a
 * small part of a large array never pays for all of it.
 *
 * shorten(): sums and differences that are halved, without 64 bits.
 * narrow(): 64-bit temporaries of which only the low 32 bits are used.
 *
 * What the first part knows of a register r inside a loop, "at" a place:
 *  - not written there: its value;
 *  - a counter: every write is r = r + c, c a constant or not written in the
 *    loop. Its values lie between those of the first and the last iteration.
 *    The last one is known from an exit "r < n" that every iteration passes;
 *  - bounded: every write has a small range of its own, like x % 160;
 *  - a temporary made of these by + - * << >>.
 * Always as lo..hi, each "register + constant", exact in 64 bits.
 */
#include "paot_int.h"

#define NOREG 0xffffffffu        /* never an operand: constants are fewer */
#define FAR ((int64_t)1 << 62)   /* the guard computes within -FAR..FAR */
#define MOST ((int64_t)1 << 30)  /* iterations; more take the second copy */
#define DEEP 8                   /* definitions followed */

/* base + off; base NOREG: just off. r = the range of base */
typedef struct { paot_opnd base; int64_t off; paot_range r; } ep;
typedef struct { ep lo, hi; } lin;

/* base >= c, base <= c, base + c < length of aref; the last one is only made
 * in the end: base <= length */
typedef enum { G_GE, G_LE, G_LT, G_LEN_LE } gkind;
typedef struct { paot_opnd base; int64_t c; paot_range r; int32_t aref; uint8_t kind; } guard;

typedef struct { int32_t n, at; } defs;      /* writes, and where the last one is */

typedef struct {
    paot_comp *c;
    paot_func *f;
    const paot_ins *v;           /* the code before */
    int32_t n;
    int32_t *label;              /* where each label is */
    defs *all, *in;              /* per register: in the function, in the loop */
    int32_t nregs;               /* of the function as it was */
    int32_t head, end;           /* the loop: its label and its jump back */
    /* the exit that counts, and the counter it is about */
    int32_t exit, counter;
    ep bound;                    /* the counter's last value at the head */
    ep trips;                    /* iterations - 1 */
    bool has_trips;
    PAOT_VEC(paot_ins) g;        /* what the guard computes */
    PAOT_VEC(guard) guards;
    PAOT_VEC(paot_ins) out;
} opt;

/* What a failed attempt added is cut off again */
typedef struct { int32_t g, guards, regs; bool has_trips; } mark;

static mark here(const opt *o)
{
    mark m = { o->g.n, o->guards.n, o->f->regs.n, o->has_trips };
    return m;
}

static void back_to(opt *o, const mark *m)
{
    o->g.n = m->g;
    o->guards.n = m->guards;
    o->f->regs.n = m->regs;
    o->has_trips = m->has_trips;
}

/* ---- the guard's arithmetic ---------------------------------------------- */

static paot_opnd konst(opt *o, int64_t v)
{
    paot_const k;
    memset(&k, 0, sizeof k);
    k.v.i = v;
    for (int32_t j = 0; j < o->f->consts.n; j++)
        if (memcmp(&o->f->consts.v[j], &k, sizeof k) == 0) return PAOT_K | (uint32_t)j;
    *PUSH(o->c, o->f->consts) = k;
    return PAOT_K | (uint32_t)(o->f->consts.n - 1);
}

static int32_t new_reg(opt *o, int type)
{
    paot_reg *t = PUSH(o->c, o->f->regs);
    t->name = NULL;
    t->type = (uint8_t)type;
    return o->f->regs.n - 1;
}

static ep number(int64_t v)
{
    ep e = { NOREG, v, { 0, 0, false } };
    return e;
}

static ep reg(paot_opnd a, paot_range r)
{
    ep e = { a, 0, r };
    return e;
}

static bool is_number(const ep *e) { return e->base == NOREG; }

static bool ep_range(const ep *e, paot_range *r)
{
    paot_range k = { e->off, e->off, false };
    *r = paot_r_add(e->r, k);
    return !r->wide && r->lo >= -FAR && r->hi <= FAR;
}

/* An operation of the guard; the same one is made once */
static bool compute(opt *o, paot_op op, paot_opnd a, paot_opnd b, int32_t x, paot_range r, ep *out)
{
    if (r.wide || r.lo < -FAR || r.hi > FAR) return false;
    for (int32_t i = 0; i < o->g.n; i++) {
        const paot_ins *k = &o->g.v[i];
        if (k->op != op || k->a != a || k->b != b || k->x != x) continue;
        *out = reg((paot_opnd)k->d, r);
        return true;
    }
    int type = paot_r_fit(r);
    paot_ins *i = PUSH(o->c, o->g);
    memset(i, 0, sizeof *i);
    i->op = (uint8_t)op;
    i->d = new_reg(o, type);
    i->a = a;
    i->b = b;
    i->x = x;
    i->w = (uint8_t)type;
    if (op == IR_SHR || op == IR_DIV) i->w = o->f->regs.v[a].type == PAOT_I32 ? PAOT_I32 : PAOT_I64;
    *out = reg((paot_opnd)i->d, r);
    return true;
}

/* e as one operand */
static bool whole(opt *o, const ep *e, paot_opnd *a, paot_range *r)
{
    if (!ep_range(e, r)) return false;
    if (is_number(e)) {
        *a = konst(o, e->off);
        return true;
    }
    *a = e->base;
    if (e->off == 0) return true;
    ep t;
    if (!compute(o, IR_ADD, e->base, konst(o, e->off), 0, *r, &t)) return false;
    *a = t.base;
    return true;
}

static APART bool ep_add(opt *o, const ep *a, const ep *b, ep *out)
{
    int64_t off;
    if (__builtin_add_overflow(a->off, b->off, &off)) return false;
    if (is_number(a) || is_number(b)) *out = is_number(a) ? *b : *a;
    else if (!compute(o, IR_ADD, a->base, b->base, 0, paot_r_add(a->r, b->r), out)) return false;
    out->off = off;
    paot_range r;
    return ep_range(out, &r);
}

static APART bool ep_sub(opt *o, const ep *a, const ep *b, ep *out)
{
    int64_t off;
    if (__builtin_sub_overflow(a->off, b->off, &off)) return false;
    if (is_number(b)) *out = *a;
    else if (a->base == b->base) *out = number(0);
    else if (!compute(o, IR_SUB, is_number(a) ? konst(o, 0) : a->base, b->base, 0, paot_r_sub(a->r, b->r), out))
        return false;
    out->off = off;
    paot_range r;
    return ep_range(out, &r);
}

static APART bool ep_mul(opt *o, const ep *a, const ep *b, ep *out)
{
    if (is_number(a)) {
        const ep *t = a;
        a = b;
        b = t;
    }
    paot_opnd x, y;
    paot_range p, q;
    if (is_number(b)) {
        int64_t off, c = b->off;
        if (__builtin_mul_overflow(a->off, c, &off)) return false;
        if (is_number(a) || c == 0) {
            *out = number(off);
        } else if (c == 1) {
            *out = *a;
        } else {
            paot_range k = { c, c, false };
            if (!compute(o, IR_MUL, a->base, konst(o, c), 0, paot_r_mul(a->r, k), out)) return false;
            out->off = off;
        }
        return ep_range(out, &p);
    }
    return whole(o, a, &x, &p) && whole(o, b, &y, &q) && compute(o, IR_MUL, x, y, 0, paot_r_mul(p, q), out);
}

static bool ep_shr(opt *o, const ep *a, int64_t n, ep *out)
{
    paot_opnd x;
    paot_range p, k = { n, n, false };
    if (is_number(a)) {
        *out = number(a->off >> n);
        return true;
    }
    return whole(o, a, &x, &p) && compute(o, IR_SHR, x, konst(o, n), 0, paot_r_shr(p, k), out);
}

/* Ask for a comparison; false when it can never hold */
static bool want(opt *o, gkind kind, const ep *e, int64_t c, int32_t aref)
{
    if (kind == G_LT) {
        const paot_aref *a = &o->f->arefs.v[aref];
        paot_range r;
        if (!ep_range(e, &r)) return false;
        if (a->kind == AR_CONST) {
            c = o->c->u->karrays.v[a->index].n - 1;
            kind = G_LE;
            aref = -1;
        } else if (is_number(e)) {
            if (e->off >= INT32_MAX) return false;
        } else {
            for (int32_t i = 0; i < o->g.n; i++)
                if (o->g.v[i].op == IR_LEN && o->g.v[i].x == aref && (paot_opnd)o->g.v[i].d == e->base) return e->off < 0;
        }
    }
    if (kind == G_LT) {
        c = e->off;
    } else {
        if (__builtin_sub_overflow(c, e->off, &c)) return false;
        if (is_number(e)) return kind == G_GE ? 0 >= c : 0 <= c;
        if (kind == G_GE ? e->r.lo >= c : e->r.hi <= c) return true;
        if (kind == G_GE ? e->r.hi < c : e->r.lo > c) return false;
    }
    guard g = { e->base, c, e->r, aref, (uint8_t)kind };
    *PUSH(o->c, o->guards) = g;
    return true;
}

/* ---- registers in the loop ----------------------------------------------- */

static bool jumps(const paot_ins *i) { return i->op == IR_JMP || i->op == IR_BRT || i->op == IR_BRF; }

/* Can one iteration come to `to` without passing `at`? */
static bool skipped(const opt *o, int32_t at, int32_t to)
{
    for (int32_t i = o->head; i < at; i++)
        if (jumps(&o->v[i]) && o->label[o->v[i].x] > at && o->label[o->v[i].x] <= to) return true;
    return false;
}

static void count(const opt *o, defs *d, int32_t from, int32_t to)
{
    memset(d, 0, (size_t)o->nregs * sizeof *d);
    for (int32_t i = from; i <= to; i++) {
        const paot_ins *k = &o->v[i];
        if (k->d >= 0) {
            d[k->d].n++;
            d[k->d].at = i;
        }
        if (k->op != IR_CALL) continue;
        for (int32_t j = 0; j < o->f->shadows.n; j++) {
            const paot_shadow *h = &o->f->shadows.v[j];
            if (!paot_call_reload(o->c->u->funcs[k->x], h)) continue;
            d[h->reg].n++;
            d[h->reg].at = i;
        }
    }
}

static bool const_of(const opt *o, paot_opnd a, int64_t *v)
{
    if (!(a & PAOT_K) || o->f->consts.v[a & ~PAOT_K].is_float) return false;
    *v = o->f->consts.v[a & ~PAOT_K].v.i;
    return true;
}

static paot_range type_range(const opt *o, paot_opnd a) { return paot_r_type(o->f->regs.v[a].type); }

/* The value that only one write of this iteration can have made */
static const paot_ins *made_by(const opt *o, paot_opnd a, int32_t at)
{
    if ((a & PAOT_K) || o->in[a].n != 1 || o->in[a].at >= at || skipped(o, o->in[a].at, at)) return NULL;
    return &o->v[o->in[a].at];
}

/* A range from the operations alone */
static paot_range span_of(const opt *o, const paot_ins *k, int depth);

static paot_range span(const opt *o, paot_opnd a, int32_t at, int depth)
{
    paot_range r = { 0, 0, false };
    if (const_of(o, a, &r.lo)) {
        r.hi = r.lo;
        return r;
    }
    const paot_ins *k = depth < DEEP ? made_by(o, a, at) : NULL;
    return k ? span_of(o, k, depth + 1) : type_range(o, a);
}

static paot_range span_of(const opt *o, const paot_ins *k, int depth)
{
    int32_t at = (int32_t)(k - o->v);
    paot_range all = type_range(o, (paot_opnd)k->d), a, b, r = all;
    int64_t c;
    switch (k->op) {
    case IR_LD:
        if (o->f->arefs.v[k->x].type == PAOT_STR) {
            r.lo = 0;
            r.hi = 255;
        }
        return r;
    case IR_MOV: case IR_CHK:
        r = span(o, k->a, at, depth);
        break;
    case IR_ADD: case IR_SUB: case IR_MUL: case IR_AND: case IR_MOD: case IR_SHR:
        a = span(o, k->a, at, depth);
        b = span(o, k->b, at, depth);
        if (k->op == IR_ADD) r = paot_r_add(a, b);
        else if (k->op == IR_SUB) r = paot_r_sub(a, b);
        else if (k->op == IR_MUL) r = paot_r_mul(a, b);
        else if (k->op == IR_AND) r = paot_r_and(a, b);
        else if (k->op == IR_SHR && const_of(o, k->b, &c) && c >= 0 && c <= 63) r = paot_r_shr(a, b);
        else if (k->op == IR_MOD && (b.lo > 0 || b.hi < 0)) r = paot_r_mod(a, b);
        break;
    default:
        return all;
    }
    if (r.wide || r.lo < all.lo || r.hi > all.hi) return all;
    return r;
}

/* The value a register has when the loop begins */
static ep at_entry(opt *o, paot_opnd a)
{
    int64_t v;
    for (int32_t i = o->head - 1; i >= 0; i--) {
        const paot_ins *k = &o->v[i];
        if (k->op == IR_LABEL || k->op == IR_CALL || jumps(k) || k->op == IR_RET) break;
        if (k->d != (int32_t)a) continue;
        if (k->op == IR_MOV && const_of(o, k->a, &v)) return number(v);
        break;
    }
    return reg(a, type_range(o, a));
}

/* Is there a value before the first write? */
static bool from_outside(const opt *o, paot_opnd a)
{
    for (int32_t i = 0; i < o->f->nparams; i++)
        if (o->f->params[i].reg == (int32_t)a) return true;
    for (int32_t i = 0; i < o->f->shadows.n; i++)
        if (o->f->shadows.v[i].reg == (int32_t)a) return true;
    return false;
}

/* A register the loop does not write: what it is a copy of */
static bool unchanged(opt *o, paot_opnd a, ep *out)
{
    int64_t v;
    for (int n = 0; n < DEEP && o->all[a].n == 1 && !from_outside(o, a); n++) {
        const paot_ins *k = &o->v[o->all[a].at];
        if (k->op == IR_LEN) {
            paot_range r = { 0, INT32_MAX, false };
            return compute(o, IR_LEN, 0, 0, k->x, r, out);
        }
        if (k->op != IR_MOV) break;
        if (const_of(o, k->a, &v)) {
            *out = number(v);
            return true;
        }
        if ((k->a & PAOT_K) || o->all[k->a].n + (from_outside(o, k->a) ? 0 : -1) != 0) break;
        a = k->a;
    }
    *out = reg(a, type_range(o, a));
    return true;
}

/* k writes d = d + c: c, as a constant (*by NOREG) or a register the loop
 * does not write (*sign -1: minus it) */
static bool step_of(const opt *o, const paot_ins *k, paot_opnd *by, int64_t *c, int *sign)
{
    int32_t at = (int32_t)(k - o->v);
    paot_opnd d = (paot_opnd)k->d;
    if (k->op == IR_CHK || k->op == IR_MOV) {    /* t = d + c; d = t */
        if ((k->a & PAOT_K) || at == 0 || k[-1].d != (int32_t)k->a || k->a == d) return false;
        k--;
    }
    bool sub = k->op == IR_SUB || k->op == IR_SUBT;
    if (!sub && k->op != IR_ADD && k->op != IR_ADDT) return false;
    paot_opnd b = k->b;
    if (k->a != d) {
        if (sub || k->b != d) return false;
        b = k->a;
    }
    *sign = sub ? -1 : 1;
    *by = NOREG;
    if (const_of(o, b, c)) {
        if (*c < INT32_MIN || *c > INT32_MAX) return false;
        *c *= *sign;
        *sign = *c < 0 ? -1 : 1;
        return true;
    }
    if ((b & PAOT_K) || o->in[b].n != 0) return false;
    *by = b;
    return true;
}

typedef struct {
    int sign;
    bool once;                   /* every iteration makes the step, and only one */
    ep step;                     /* all steps of an iteration */
    ep before;                   /* those before the place asked about */
} counter;

static APART bool counter_of(opt *o, paot_opnd a, int32_t at, counter *k)
{
    int t = o->f->regs.v[a].type;
    if ((t != PAOT_I32 && t != PAOT_U32) || o->in[a].n == 0) return false;
    int64_t sum = 0, before = 0;
    k->sign = 0;
    k->once = o->in[a].n == 1 && !skipped(o, o->in[a].at, o->end);
    for (int32_t i = o->head; i <= o->end; i++) {
        paot_opnd by;
        int64_t c = 0;
        int sign;
        if (o->v[i].d != (int32_t)a) continue;
        if (!step_of(o, &o->v[i], &by, &c, &sign) || (k->sign && k->sign != sign)) return false;
        k->sign = sign;
        if (by != NOREG) {
            ep s, zero = number(0);
            if (o->in[a].n != 1 || !unchanged(o, by, &s) || !want(o, G_GE, &s, 0, -1)) return false;
            if (sign < 0 && !ep_sub(o, &zero, &s, &s)) return false;
            k->step = s;
            k->before = i < at ? s : zero;
            return true;
        }
        sum += c;
        if (i < at) before += c;
    }
    k->step = number(sum);
    k->before = number(before);
    return k->sign != 0;                         /* 0: a call writes it */
}

/* t /= s, rounded down */
static APART bool per_step(opt *o, int64_t s, ep *t)
{
    if (is_number(t)) {
        t->off = t->off < 0 ? -1 : t->off / s;
        return true;
    }
    if ((s & (s - 1)) == 0) return ep_shr(o, t, __builtin_ctzll((uint64_t)s), t);
    paot_opnd x;
    paot_range r, d = { s, s, false };
    return whole(o, t, &x, &r) && compute(o, IR_DIV, x, konst(o, s), 0, paot_r_div(r, d), t);
}

/* What the guard says about t, which holds from here on */
static APART bool guarded(opt *o, ep *t)
{
    paot_range r = { -t->off, MOST - t->off, false };
    if (r.lo < t->r.lo) r.lo = t->r.lo;
    if (r.hi > t->r.hi) r.hi = t->r.hi;
    if (o->f->regs.v[t->base].type == PAOT_I64 && paot_r_in(r, PAOT_I32)) {
        int64_t off = t->off;
        if (!compute(o, IR_MOV, t->base, 0, 0, r, t)) return false;
        t->off = off;
    }
    t->r = r;
    return true;
}

static APART bool get_trips(opt *o)
{
    if (o->has_trips) return true;
    counter k;
    ep first = at_entry(o, (paot_opnd)o->counter), t;
    if (o->exit < 0 || !counter_of(o, (paot_opnd)o->counter, o->exit, &k)) return false;
    if (!(k.sign > 0 ? ep_sub(o, &o->bound, &first, &t) : ep_sub(o, &first, &o->bound, &t))) return false;
    int64_t s = k.step.off < 0 ? -k.step.off : k.step.off;
    if (s != 1 && !per_step(o, s, &t)) return false;
    if (!want(o, G_GE, &t, 0, -1) || !want(o, G_LE, &t, MOST, -1)) return false;
    if (!is_number(&t) && !guarded(o, &t)) return false;
    o->trips = t;
    o->has_trips = true;
    return true;
}

/* A counter's values at a place after the exit that counts */
static APART bool counted(opt *o, paot_opnd a, int32_t at, lin *out)
{
    counter k;
    if (o->exit < 0 || at <= o->exit || !counter_of(o, a, at, &k)) return false;
    ep first = at_entry(o, a), last;
    if ((int32_t)a == o->counter) last = o->bound;
    else if (!get_trips(o) || !ep_mul(o, &k.step, &o->trips, &last) || !ep_add(o, &first, &last, &last)) return false;
    if (!ep_add(o, &last, &k.before, &last) || (k.once && !ep_add(o, &first, &k.before, &first))) return false;
    out->lo = k.sign > 0 ? first : last;
    out->hi = k.sign > 0 ? last : first;
    return true;
}

static bool made(opt *o, const paot_ins *k, int depth, lin *out);

/* Everything a can be at this place, in any iteration that gets there */
static bool value(opt *o, paot_opnd a, int32_t at, int depth, lin *out)
{
    int64_t v;
    if (const_of(o, a, &v)) {
        out->lo = out->hi = number(v);
        return true;
    }
    if ((a & PAOT_K) || depth > DEEP) return false;
    if (o->in[a].n == 0) {
        if (!unchanged(o, a, &out->lo)) return false;
        out->hi = out->lo;
        return true;
    }
    const paot_ins *m = made_by(o, a, at);
    mark before = here(o);
    if (m && made(o, m, depth + 1, out)) return true;
    back_to(o, &before);
    if (counted(o, a, at, out)) return true;
    back_to(o, &before);
    if (m) {
        paot_range r = span_of(o, m, depth);
        out->lo = number(r.lo);
        out->hi = number(r.hi);
        return r.lo > INT32_MIN / 2 && r.hi < INT32_MAX / 2;
    }
    /* bounded */
    paot_range r = { INT64_MAX, INT64_MIN, false };
    for (int32_t i = o->head; i <= o->end; i++) {
        if (o->v[i].op == IR_CALL) return false;
        if (o->v[i].d != (int32_t)a) continue;
        paot_range s = span_of(o, &o->v[i], depth);
        if (s.lo < r.lo) r.lo = s.lo;
        if (s.hi > r.hi) r.hi = s.hi;
    }
    if (r.lo <= INT32_MIN / 2 || r.hi >= INT32_MAX / 2) return false;
    ep first = at_entry(o, a);
    if (is_number(&first) && first.off < r.lo && first.off > INT32_MIN / 2) r.lo = first.off;
    if (is_number(&first) && first.off > r.hi && first.off < INT32_MAX / 2) r.hi = first.off;
    out->lo = number(r.lo);
    out->hi = number(r.hi);
    return want(o, G_GE, &first, r.lo, -1) && want(o, G_LE, &first, r.hi, -1);
}

static bool is_one(const lin *a) { return a->lo.base == a->hi.base && a->lo.off == a->hi.off; }

/* a * b, for a b that is one value */
static APART bool times(opt *o, const lin *a, const lin *b, lin *out)
{
    bool minus = is_number(&b->lo) && b->lo.off < 0;
    if (!minus && !want(o, G_GE, &b->lo, 0, -1)) return false;
    return ep_mul(o, minus ? &a->hi : &a->lo, &b->lo, &out->lo) && ep_mul(o, minus ? &a->lo : &a->hi, &b->lo, &out->hi);
}

/* The result of k, when it does not fail */
static APART bool made(opt *o, const paot_ins *k, int depth, lin *out)
{
    int32_t at = (int32_t)(k - o->v);
    lin a, b;
    int64_t c;
    switch (k->op) {
    case IR_MOV: case IR_CHK:
        return value(o, k->a, at, depth, out);
    case IR_LEN: {
        paot_range r = { 0, INT32_MAX, false };
        if (!compute(o, IR_LEN, 0, 0, k->x, r, &out->lo)) return false;
        out->hi = out->lo;
        return true;
    }
    case IR_ADD: case IR_ADDT:
        return value(o, k->a, at, depth, &a) && value(o, k->b, at, depth, &b) &&
               ep_add(o, &a.lo, &b.lo, &out->lo) && ep_add(o, &a.hi, &b.hi, &out->hi);
    case IR_SUB: case IR_SUBT:
        return value(o, k->a, at, depth, &a) && value(o, k->b, at, depth, &b) &&
               ep_sub(o, &a.lo, &b.hi, &out->lo) && ep_sub(o, &a.hi, &b.lo, &out->hi);
    case IR_SHL: case IR_SHR:
        if (!const_of(o, k->b, &c) || c < 0 || c > 31 || !value(o, k->a, at, depth, &a)) return false;
        if (k->op == IR_SHR) return ep_shr(o, &a.lo, c, &out->lo) && ep_shr(o, &a.hi, c, &out->hi);
        b.lo = b.hi = number((int64_t)1 << c);
        return times(o, &a, &b, out);
    case IR_MUL: case IR_MULT:
        if (!value(o, k->a, at, depth, &a) || !value(o, k->b, at, depth, &b)) return false;
        return is_one(&b) ? times(o, &a, &b, out) : is_one(&a) && times(o, &b, &a, out);
    default:
        return false;
    }
}

/* ---- the loop ------------------------------------------------------------ */

/* a = *r + *k, r read at *at, through additions of constants */
static bool plus(const opt *o, paot_opnd a, int32_t *at, int32_t *r, int64_t *k)
{
    *k = 0;
    for (int n = 0; n < DEEP && !(a & PAOT_K); n++) {
        const paot_ins *m = made_by(o, a, *at);
        int64_t c = 0;
        if (!m || m->d == (int32_t)m->a) break;
        bool sub = m->op == IR_SUB || m->op == IR_SUBT;
        if (m->op != IR_MOV && m->op != IR_CHK &&
            !((sub || m->op == IR_ADD || m->op == IR_ADDT) && const_of(o, m->b, &c))) break;
        if (c < INT32_MIN || c > INT32_MAX) return false;
        *k += sub ? -c : c;
        a = m->a;
        *at = (int32_t)(m - o->v);
    }
    *r = (int32_t)a;
    return !(a & PAOT_K) && o->in[a].n != 0;
}

/* o->bound = a, compared at `at`, + off */
static APART bool bound_at(opt *o, paot_opnd a, int32_t at, bool up, int64_t off)
{
    lin n;
    ep more = number(off);
    return value(o, a, at, 0, &n) && ep_add(o, up ? &n.hi : &n.lo, &more, &o->bound);
}

/* The exit at i ends a counter, which is on this side of its comparison */
static APART bool ends(opt *o, int32_t i, int side)
{
    static const uint8_t swapped[] = { CC_EQ, CC_NE, CC_GT, CC_GE, CC_LT, CC_LE };
    static const uint8_t negated[] = { CC_NE, CC_EQ, CC_GE, CC_GT, CC_LE, CC_LT };
    const paot_ins *k = &o->v[i - 1];
    int cc = side ? swapped[k->cc] : k->cc;
    if (o->v[i].op == IR_BRT) cc = negated[cc];
    bool up = cc == CC_LT || cc == CC_LE;
    int32_t r, at = i - 1;
    int64_t off;
    counter q;
    if ((!up && cc != CC_GT && cc != CC_GE) || !plus(o, side ? k->b : k->a, &at, &r, &off) ||
        !counter_of(o, (paot_opnd)r, at, &q) || !q.once || !is_number(&q.step) || q.step.off == 0 || (q.sign > 0) != up) return false;
    off = -off - q.before.off - (cc == CC_LT) + (cc == CC_GT);
    if (!bound_at(o, side ? k->a : k->b, i - 1, up, off)) return false;
    o->exit = i;
    o->counter = r;
    return true;
}

/* Find an exit that every iteration passes and that ends a counter */
static APART void find_exit(opt *o)
{
    for (int32_t i = o->head + 1; i < o->end; i++) {
        const paot_ins *b = &o->v[i], *k = b - 1;
        if ((b->op != IR_BRT && b->op != IR_BRF) || o->label[b->x] <= o->end) continue;
        if (k->op != IR_CMP || k->d != (int32_t)b->a || k->w > PAOT_I64 || skipped(o, i, o->end)) continue;
        for (int side = 0; side < 2; side++) {
            mark before = here(o);
            if (ends(o, i, side)) return;
            back_to(o, &before);
        }
    }
}

/* Try to prove that k needs no check; asks for guards */
static APART bool proves(opt *o, const paot_ins *k)
{
    lin v;
    switch (k->op) {
    case IR_LD: case IR_ST:
        return value(o, k->a, (int32_t)(k - o->v), 0, &v) && want(o, G_GE, &v.lo, 0, -1) && want(o, G_LT, &v.hi, 0, k->x);
    case IR_CHK: case IR_ADDT: case IR_SUBT: case IR_MULT: {
        paot_range t = type_range(o, (paot_opnd)k->d);
        if (!made(o, k, 0, &v)) return false;
        if (o->f->regs.v[k->d].type == PAOT_I64) return true;
        return want(o, G_GE, &v.lo, t.lo, -1) && want(o, G_LE, &v.hi, t.hi, -1);
    }
    default:
        return false;
    }
}

static void unchecked(paot_ins *k)
{
    switch (k->op) {
    case IR_LD: case IR_ST:
        k->flags |= IR_NN | IR_INB;
        k->w = PAOT_I32;
        break;
    case IR_CHK: k->op = IR_MOV; k->site = 0; break;
    default: k->op = (uint8_t)(k->op - IR_ADDT + IR_ADD); k->site = 0; break;
    }
}

static void emit(opt *o, const paot_ins *k) { *PUSH(o->c, o->out) = *k; }

static void compare(opt *o, paot_opnd a, paot_range ra, int cc, paot_opnd b, paot_range rb, int32_t slow)
{
    paot_ins i;
    memset(&i, 0, sizeof i);
    i.op = IR_CMP;
    i.d = new_reg(o, PAOT_BOOL);
    i.a = a;
    i.b = b;
    i.cc = (uint8_t)cc;
    i.w = paot_r_in(ra, PAOT_I32) && paot_r_in(rb, PAOT_I32) ? PAOT_I32
        : paot_r_in(ra, PAOT_U32) && paot_r_in(rb, PAOT_U32) ? PAOT_U32 : PAOT_I64;
    emit(o, &i);
    i.op = IR_BRF;
    i.a = (paot_opnd)i.d;
    i.b = 0;
    i.d = -1;
    i.x = slow;
    i.w = i.cc = 0;
    i.flags = IR_COLD;
    emit(o, &i);
}

/* base <= c follows from base + k->c < length */
static bool follows(const opt *o, const guard *g)
{
    for (int32_t i = 0; g->kind == G_LE && i < o->guards.n; i++) {
        const guard *k = &o->guards.v[i];
        if (k->kind == G_LT && k->base == g->base && INT32_MAX - 1 - k->c <= g->c) return true;
    }
    return false;
}

static APART void guard_code(opt *o, int32_t slow)
{
    static const uint8_t cc[] = { CC_GE, CC_LE, CC_LT, CC_LE };
    int32_t n = o->guards.n;
    for (int32_t i = 0; i < n; i++) {            /* first all arithmetic: it cannot fail */
        guard *g = &o->guards.v[i];
        if (g->kind != G_LT) continue;
        bool le = g->c < 0;                      /* x - 1 < length is x <= length */
        ep e = { g->base, g->c + le, g->r }, len;
        paot_range r = { 0, INT32_MAX, false };
        paot_opnd a;
        if (!whole(o, &e, &a, &g->r) || !compute(o, IR_LEN, 0, 0, g->aref, r, &len)) paot_refuse(o->c, o->f->line, "loop");
        g->base = a;
        g->aref = (int32_t)len.base;
        g->kind = le ? G_LEN_LE : G_LT;
    }
    for (int32_t i = 0; i < o->g.n; i++) emit(o, &o->g.v[i]);
    for (int32_t i = 0; i < n; i++) {
        const guard *g = &o->guards.v[i];
        paot_range r = { g->c, g->c, false };
        if (g->kind >= G_LT) {
            r.lo = 0;
            r.hi = INT32_MAX;
        }
        compare(o, g->base, g->r, cc[g->kind], g->kind >= G_LT ? (paot_opnd)g->aref : konst(o, g->c), r, slow);
    }
}

/* Of comparisons that say the same the strongest stays */
static void tidy(opt *o)
{
    int32_t n = 0;
    for (int32_t i = 0; i < o->guards.n; i++) {
        const guard g = o->guards.v[i];
        int32_t j = 0;
        while (j < n && (o->guards.v[j].kind != g.kind || o->guards.v[j].base != g.base || o->guards.v[j].aref != g.aref)) j++;
        if (j == n) o->guards.v[n++] = g;
        else if (g.kind == G_LE ? g.c < o->guards.v[j].c : g.c > o->guards.v[j].c) o->guards.v[j].c = g.c;
    }
    o->guards.n = n;
    for (int32_t i = 0; i < o->guards.n;) {
        if (follows(o, &o->guards.v[i])) o->guards.v[i] = o->guards.v[--o->guards.n];
        else i++;
    }
}

/* The first copy gets temporaries of its own, for narrow() */
static void rename_temps(opt *o, paot_ins *k, int32_t *to)
{
    paot_func *f = o->f;
    paot_opnd *a[2] = { &k->a, &k->b };
    if (k->op == IR_CALL) {
        int32_t first = f->args.n;
        for (uint32_t j = 0; j < k->b; j++) {
            paot_opnd x = f->args.v[k->a + j];
            bool number = o->c->u->funcs[k->x]->params[j].type < PAOT_AI32;
            *PUSH(o->c, f->args) = number && !(x & PAOT_K) && to[x] ? (paot_opnd)to[x] : x;
        }
        k->a = (paot_opnd)first;
    } else if (k->op != IR_LABEL && k->op != IR_JMP && k->op != IR_POLL && k->op != IR_LEN && k->op != IR_SCAN) {
        for (int j = 0; j < 2; j++)
            if (!(*a[j] & PAOT_K) && to[*a[j]]) *a[j] = (paot_opnd)to[*a[j]];
    }
    if (k->d >= 0 && to[k->d]) k->d = to[k->d];
}

/* The loop once more, under new names; elem: its arrays have only int32 */
static APART void copy(opt *o, const uint8_t *ok, bool elem, const uint8_t *arrays)
{
    int32_t n = o->end - o->head + 1;
    int32_t *names = paot_new(o->c, (size_t)o->f->nlabels * sizeof *names);
    int32_t *to = paot_new(o->c, ((size_t)o->nregs + 1) * sizeof *to);
    for (int32_t i = o->head; i <= o->end; i++)
        if (o->v[i].op == IR_LABEL) names[o->v[i].x] = o->f->nlabels++;
    for (int32_t i = 0; i < o->nregs; i++) {
        const paot_reg t = o->f->regs.v[i];
        if (t.name || o->in[i].n == 0 || o->in[i].n != o->all[i].n) continue;
        *PUSH(o->c, o->f->regs) = t;
        to[i] = o->f->regs.n - 1;
    }
    for (int32_t i = 0; i < n; i++) {
        paot_ins k = o->v[o->head + i];
        if (ok[i]) unchecked(&k);
        if ((k.op == IR_LABEL || jumps(&k)) && names[k.x]) k.x = names[k.x];
        if (elem && ok[i] && (k.op == IR_LD || k.op == IR_ST) && arrays[k.x]) k.flags |= IR_ELEM;
        rename_temps(o, &k, to);
        emit(o, &k);
    }
}

static void put(opt *o, paot_op op, int32_t d, paot_opnd a, paot_opnd b, int32_t x)
{
    paot_ins i;
    memset(&i, 0, sizeof i);
    i.op = (uint8_t)op;
    i.d = d;
    i.a = a;
    i.b = b;
    i.x = x;
    i.w = d >= 0 ? o->f->regs.v[d].type : 0;
    emit(o, &i);
}

/* Which arrays the third copy is about, and how many loads they have here; 0
 * when it is not made. Another array written with other elements could be the
 * same one. */
static int32_t elements(const opt *o, const uint8_t *ok, uint8_t *arrays)
{
    const paot_func *f = o->f;
    int32_t loads = 0;
    bool nested = false;
    for (int32_t i = o->end + 1; i < o->n; i++) nested |= jumps(&o->v[i]) && o->label[o->v[i].x] < o->head;
    for (int32_t i = 0; i < o->n; i++) nested &= o->v[i].op != IR_CALL;
    for (int32_t i = 0; i < f->arefs.n; i++)
        nested &= !f->arefs.v[i].written || f->arefs.v[i].type == PAOT_AI32 || f->arefs.v[i].type == PAOT_STR;
    for (int32_t i = o->head; nested && i <= o->end; i++) {
        const paot_ins *k = &o->v[i];
        if (k->op != IR_LD || !ok[i - o->head] || f->arefs.v[k->x].type != PAOT_AI32 || f->arefs.v[k->x].kind == AR_CONST) continue;
        arrays[k->x] = 1;
        loads++;
    }
    return loads;
}

/* Go to `elem` when the arrays are known, look at them when it is time */
static APART void look(opt *o, const uint8_t *arrays, int32_t loads, paot_opnd trips, int32_t elem)
{
    int32_t known = new_reg(o, PAOT_BOOL), seen = new_reg(o, PAOT_I64), t = new_reg(o, PAOT_I64);
    int32_t no = o->f->nlabels++, later = o->f->nlabels++, sum = new_reg(o, PAOT_I64), now = new_reg(o, PAOT_BOOL);
    put(o, IR_BRT, -1, (paot_opnd)known, 0, elem);
    put(o, IR_MUL, t, trips, konst(o, loads), 0);
    put(o, IR_ADD, seen, (paot_opnd)seen, (paot_opnd)t, 0);
    put(o, IR_MOV, sum, konst(o, 0), 0, 0);
    for (int32_t i = 0; i < o->f->arefs.n; i++) {
        if (!arrays[i]) continue;
        int32_t len = new_reg(o, PAOT_I32);
        put(o, IR_LEN, len, 0, 0, i);
        put(o, IR_ADD, sum, (paot_opnd)sum, (paot_opnd)len, 0);
    }
    put(o, IR_CMP, now, (paot_opnd)seen, (paot_opnd)sum, 0);
    o->out.v[o->out.n - 1].w = PAOT_I64;
    o->out.v[o->out.n - 1].cc = CC_GE;
    put(o, IR_BRF, -1, (paot_opnd)now, 0, later);
    for (int32_t i = 0; i < o->f->arefs.n; i++) {
        if (!arrays[i]) continue;
        put(o, IR_SCAN, now, 0, 0, i);
        put(o, IR_BRF, -1, (paot_opnd)now, 0, no);
    }
    put(o, IR_MOV, known, konst(o, 1), 0, 0);
    put(o, IR_JMP, -1, 0, 0, elem);
    put(o, IR_LABEL, -1, 0, 0, no);
    put(o, IR_MOV, seen, konst(o, -FAR), 0, 0);  /* not again */
    put(o, IR_LABEL, -1, 0, 0, later);
}

static APART void loop(opt *o)
{
    int32_t n = o->end - o->head + 1, won = 0;
    uint8_t *ok = paot_new(o->c, (size_t)n);
    o->g.n = o->guards.n = 0;
    o->exit = o->counter = -1;
    o->has_trips = false;
    mark start = here(o);
    count(o, o->in, o->head, o->end);
    find_exit(o);
    for (int32_t i = 0; i < n; i++) {
        mark before = here(o);
        ok[i] = proves(o, &o->v[o->head + i]);
        won += ok[i];
        if (!ok[i]) back_to(o, &before);
    }
    tidy(o);
    if (o->guards.n > 0 && won < 2) won = 0;
    if (o->guards.n == 0 || won == 0) {          /* one copy */
        back_to(o, &start);
        for (int32_t i = 0; i < n; i++) {
            paot_ins k = o->v[o->head + i];
            if (won && ok[i]) unchecked(&k);
            emit(o, &k);
        }
        return;
    }
    uint8_t *arrays = paot_new(o->c, (size_t)o->f->arefs.n + 1);
    int32_t loads = elements(o, ok, arrays), slow = o->f->nlabels++, elem = o->f->nlabels++;
    paot_opnd trips = 0;
    paot_range r;
    if (loads && (!get_trips(o) || !whole(o, &o->trips, &trips, &r))) loads = 0;
    tidy(o);
    guard_code(o, slow);
    if (loads) look(o, arrays, loads, trips, elem);
    copy(o, ok, false, arrays);
    if (loads) {
        put(o, IR_LABEL, -1, 0, 0, elem);
        copy(o, ok, true, arrays);
    }
    put(o, IR_LABEL, -1, 0, 0, slow);
    for (int32_t i = o->head; i <= o->end; i++) emit(o, &o->v[i]);
}

/* The jump back of the loop that begins at i, when no other loop is in it and
 * it is entered at its head only */
static int32_t loop_end(const opt *o, int32_t i)
{
    int32_t end = -1;
    for (int32_t j = i; j < o->n; j++)
        if (jumps(&o->v[j]) && o->label[o->v[j].x] == i) {
            if (end >= 0 || o->v[j].op != IR_JMP) return -1;
            end = j;
        }
    for (int32_t j = 0; end >= 0 && j < o->n; j++) {
        if (!jumps(&o->v[j])) continue;
        int32_t to = o->label[o->v[j].x];
        if (j >= i && j < end ? to <= j : j != end && to > i && to <= end) return -1;
    }
    return end;
}

static void versions(opt *o)
{
    o->v = o->f->ins.v;
    o->n = o->f->ins.n;
    o->nregs = o->f->regs.n;
    o->label = paot_new(o->c, ((size_t)o->f->nlabels + 1) * sizeof *o->label);
    o->all = paot_new(o->c, ((size_t)o->nregs + 1) * sizeof *o->all);
    o->in = paot_new(o->c, ((size_t)o->nregs + 1) * sizeof *o->in);
    for (int32_t i = 0; i < o->n; i++)
        if (o->v[i].op == IR_LABEL) o->label[o->v[i].x] = i;
    count(o, o->all, 0, o->n - 1);
    for (int32_t i = 0; i < o->n; i++) {
        o->head = i;
        o->end = o->v[i].op == IR_LABEL ? loop_end(o, i) : -1;
        if (o->end < 0) {
            emit(o, &o->v[i]);
            continue;
        }
        loop(o);
        i = o->end;
    }
    o->f->ins.v = o->out.v;
    o->f->ins.n = o->out.n;
    o->f->ins.cap = o->out.cap;
}

/* ---- short: fewer 64-bit operations -------------------------------------- */

static bool is_i32(const opt *o, paot_opnd a)
{
    int64_t v;
    return const_of(o, a, &v) ? v == (int32_t)v : !(a & PAOT_K) && o->f->regs.v[a].type == PAOT_I32;
}

static paot_opnd short_op(opt *o, paot_op op, int32_t d, paot_opnd a, paot_opnd b)
{
    if (d < 0) d = new_reg(o, PAOT_I32);
    put(o, op, d, a, b, 0);
    return (paot_opnd)d;
}

/* k[0] is t = a + b or a - b in 64 bits, k[1] is d = t >> n: the same from
 * a + b = (a ^ b) + 2 * (a & b) and a - b = (a ^ b) - 2 * (~a & b) */
static bool halve(opt *o, const paot_ins *k)
{
    int64_t n, v;
    if ((k->op != IR_ADD && k->op != IR_SUB) || k[1].op != IR_SHR || k[1].a != (paot_opnd)k->d ||
        o->f->regs.v[k[1].d].type != PAOT_I32 || !const_of(o, k[1].b, &n) || n < 1 || n > 32 ||
        !is_i32(o, k->a) || !is_i32(o, k->b)) return false;
    paot_opnd half = short_op(o, IR_SHR, -1, short_op(o, IR_XOR, -1, k->a, k->b), konst(o, 1)), a = k->a;
    if (k->op == IR_SUB) a = const_of(o, a, &v) ? konst(o, ~v) : short_op(o, IR_NOT, -1, a, 0);
    paot_opnd both = short_op(o, IR_AND, -1, a, k->b);
    if (n == 1) short_op(o, k->op, k[1].d, half, both);
    else short_op(o, IR_SHR, k[1].d, short_op(o, k->op, -1, half, both), konst(o, n - 1));
    return true;
}

/* The product of two int32 is within -2^62 + 2^31 .. 2^62 */
static bool product(const opt *o, paot_opnd a, int32_t at)
{
    if ((a & PAOT_K) || o->f->regs.v[a].name || o->all[a].n != 1 || o->all[a].at >= at) return false;
    const paot_ins *k = &o->v[o->all[a].at];
    return k->op == IR_MUL && is_i32(o, k->a) && is_i32(o, k->b);
}

/* t = a + b, d = t >> n, checked to fit: a sum of two products overflows in
 * one case only, to INT64_MIN, and that does not fit either */
static bool late(opt *o, const paot_ins *k, int32_t at)
{
    int64_t n;
    if (k->op != IR_ADDT || k->w != PAOT_I64 || k[1].op != IR_SHR || k[1].w != PAOT_I64 || k[1].a != (paot_opnd)k->d ||
        k[2].op != IR_CHK || k[2].a != (paot_opnd)k[1].d || !const_of(o, k[1].b, &n) || n < 0 || n > 30 ||
        !product(o, k->a, at) || !product(o, k->b, at)) return false;
    paot_ins i = *k, c = k[2];
    i.op = IR_ADD;
    i.site = 0;
    c.flags |= IR_SUM;
    c.b = (paot_opnd)k->d;
    c.x = k->site;
    emit(o, &i);
    emit(o, &k[1]);
    emit(o, &c);
    return true;
}

static void shorten(opt *o)
{
    paot_func *f = o->f;
    o->v = f->ins.v;
    o->n = f->ins.n;
    o->nregs = f->regs.n;
    o->all = paot_new(o->c, ((size_t)o->nregs + 1) * sizeof *o->all);
    count(o, o->all, 0, o->n - 1);
    int32_t *used = paot_new(o->c, ((size_t)o->nregs + 1) * sizeof *used);
    for (int32_t i = 0; i < o->n; i++) {         /* or fewer: unused fields count too */
        const paot_ins *k = &o->v[i];
        if (k->op == IR_CALL) {
            for (uint32_t j = 0; j < k->b; j++)
                if (f->args.v[k->a + j] < (paot_opnd)o->nregs) used[f->args.v[k->a + j]]++;
            continue;
        }
        if (k->a < (paot_opnd)o->nregs) used[k->a]++;
        if (k->b < (paot_opnd)o->nregs) used[k->b]++;
    }
    memset(&o->out, 0, sizeof o->out);
    for (int32_t i = 0; i < o->n; i++) {
        const paot_ins *k = &o->v[i];
        bool temp = k->d >= 0 && !f->regs.v[k->d].name && f->regs.v[k->d].type == PAOT_I64;
        if (temp && i + 1 < o->n && used[k->d] == 1 && halve(o, k)) i++;
        else if (temp && i + 2 < o->n && late(o, k, i)) i += 2;
        else emit(o, k);
    }
    f->ins.v = o->out.v;
    f->ins.n = o->out.n;
    f->ins.cap = o->out.cap;
}

/* ---- narrow -------------------------------------------------------------- */

static bool low_op(int op)
{
    return op == IR_MOV || op == IR_ADD || op == IR_SUB || op == IR_MUL || op == IR_AND || op == IR_OR ||
           op == IR_XOR || op == IR_NOT || op == IR_SHL;
}

static void narrow(opt *o)
{
    paot_func *f = o->f;
    uint8_t *yes = paot_new(o->c, (size_t)f->regs.n + 1);
    for (int32_t i = 0; i < f->regs.n; i++) yes[i] = f->regs.v[i].type == PAOT_I64 && !f->regs.v[i].name;
    for (bool again = true; again;) {
        again = false;
        for (int32_t i = 0; i < f->ins.n; i++) {
            const paot_ins *k = &f->ins.v[i];
            int64_t c;
            bool low = low_op(k->op) && (f->regs.v[k->d].type < PAOT_I64 || yes[k->d]);
            bool index = (k->op == IR_LD || k->op == IR_ST) && (k->flags & IR_INB) && k->w == PAOT_I32;
            if (k->d >= 0 && yes[k->d] &&
                (!low_op(k->op) || (k->op == IR_SHL && (!const_of(o, k->b, &c) || c > 31)))) {
                yes[k->d] = 0;
                again = true;
            }
            if (k->op == IR_CALL) {
                for (uint32_t j = 0; j < k->b; j++) {
                    paot_opnd a = f->args.v[k->a + j];
                    if (o->c->u->funcs[k->x]->params[j].type < PAOT_AI32 && !(a & PAOT_K) && yes[a]) again = true, yes[a] = 0;
                }
                continue;
            }
            if (!(k->a & PAOT_K) && k->a < (paot_opnd)f->regs.n && yes[k->a] && !low && !index) {
                yes[k->a] = 0;
                again = true;
            }
            if (!(k->b & PAOT_K) && k->b < (paot_opnd)f->regs.n && yes[k->b] && (!low || k->op == IR_SHL)) {
                yes[k->b] = 0;
                again = true;
            }
        }
    }
    for (int32_t i = 0; i < f->regs.n; i++)
        if (yes[i]) f->regs.v[i].type = PAOT_I32;
}

void paot_optimize(paot_comp *c, paot_func *f)
{
    opt *o = paot_new(c, sizeof *o);
    o->c = c;
    o->f = f;
    versions(o);
    shorten(o);
    narrow(o);
}
