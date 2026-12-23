/* One method: the checks of the language, and its IR. */
#include "paot_int.h"

typedef enum { K_NONE, K_INT, K_FLT, K_BOOL, K_ARR } ekind;

/* The value of an expression */
typedef struct {
    ekind kind;
    paot_opnd op;                /* K_INT, K_FLT, K_BOOL */
    int32_t aref;                /* K_ARR (arrays and String) */
    paot_range r;                /* K_INT */
} ev;

/* Where an int32 result goes next: an operation can then check for it itself */
typedef struct {
    const char *name;
    int32_t line;
    uint8_t type;
    uint8_t where;
} dest;

typedef struct {
    pm_constant_id_t id;
    const char *name;
    int8_t type;                 /* paot_type; -1 = not assigned yet */
    int8_t declared;             /* from "#: type", -1 = none */
    uint8_t is_param;
    int32_t reg;
    int32_t aref;
} local;

typedef struct {
    int32_t next, brk;           /* labels */
    uint8_t *seen;               /* locals assigned at every break */
    bool broken;
} loop;

typedef struct {
    paot_comp *c;
    paot_mdef *m;
    paot_func *f;
    PAOT_VEC(local) locals;
    size_t seen_n;               /* bytes in a set of locals */
    uint8_t *seen;               /* locals that are assigned here on every path */
    bool dead;                   /* this place is not reached */
    loop *loop;
    int32_t line;                /* of the innermost node, for the messages */
} low;

static void expr(low *w, const pm_node_t *n, const dest *to, ev *out);
static void stmt(low *w, const pm_node_t *n);
static void stmts(low *w, const pm_statements_node_t *n);

static _Noreturn void no(low *w, const char *why) { paot_refuse(w->c, w->line, why); }
#define NO(w, ...) no((w), paot_fmt((w)->c, __VA_ARGS__))

/* ---- emitting ------------------------------------------------------------ */

static paot_ins *put(low *w, paot_op op, int32_t d, paot_opnd a, paot_opnd b)
{
    paot_ins *i = PUSH(w->c, w->f->ins);
    memset(i, 0, sizeof *i);
    i->op = (uint8_t)op;
    i->d = d;
    i->a = a;
    i->b = b;
    return i;
}

static int32_t new_reg(low *w, int type, const char *name)
{
    paot_reg *r = PUSH(w->c, w->f->regs);
    r->name = name;
    r->type = (uint8_t)type;
    return w->f->regs.n - 1;
}

static int32_t site(low *w, paot_err err, int type, const char *name, paot_where where, int32_t line)
{
    paot_site *s = PUSH(w->c, w->c->u->sites);
    s->method = w->f->full;
    s->name = name;
    s->line = line;
    s->err = (uint8_t)err;
    s->type = (uint8_t)type;
    s->where = (uint8_t)where;
    return w->c->u->sites.n - 1;
}

static paot_opnd konst(low *w, bool is_float, int64_t i, float f)
{
    paot_const k;
    memset(&k, 0, sizeof k);
    k.is_float = is_float;
    if (is_float) k.v.f = f;
    else k.v.i = i;
    for (int32_t j = 0; j < w->f->consts.n; j++)
        if (memcmp(&w->f->consts.v[j], &k, sizeof k) == 0) return PAOT_K | (uint32_t)j;
    *PUSH(w->c, w->f->consts) = k;
    return PAOT_K | (uint32_t)(w->f->consts.n - 1);
}

static void int_ev(ev *e, paot_opnd op, paot_range r)
{
    e->kind = K_INT;
    e->op = op;
    r.wide = false;
    e->r = r;
}

static void kint(low *w, int64_t v, ev *e)
{
    paot_range r = { v, v, false };
    int_ev(e, konst(w, false, v, 0), r);
}

static void kbool(low *w, bool v, ev *e)
{
    e->kind = K_BOOL;
    e->op = konst(w, false, v, 0);
    e->r.lo = e->r.hi = v;
}

static int op_type(low *w, const ev *e)
{
    if (e->op & PAOT_K) return e->kind == K_FLT ? PAOT_F32 : e->kind == K_BOOL ? PAOT_BOOL : paot_r_fit(e->r);
    return w->f->regs.v[e->op].type;
}

static int32_t label(low *w) { return w->f->nlabels++; }

static void put_label(low *w, int32_t l) { put(w, IR_LABEL, -1, 0, 0)->x = l; }

static void jump(low *w, int32_t l) { put(w, IR_JMP, -1, 0, 0)->x = l; }

/* reg = e, which fits. The last instruction writes to it directly when it made
 * e; not a call, which reads the ivars back after its result is written. */
static void move(low *w, int32_t reg, ev *e)
{
    paot_func *f = w->f;
    if (!(e->op & PAOT_K) && f->ins.n > 0) {
        paot_ins *last = &f->ins.v[f->ins.n - 1];
        if (last->op != IR_LABEL && last->op != IR_CALL && last->d == (int32_t)e->op && !f->regs.v[e->op].name &&
            f->regs.v[e->op].type == f->regs.v[reg].type) {
            last->d = reg;
            e->op = (paot_opnd)reg;
            return;
        }
    }
    put(w, IR_MOV, reg, e->op, 0);
    e->op = (paot_opnd)reg;
}

static bool is_int(int t) { return t <= PAOT_I64; }

static const char *kind_name(low *w, const ev *e)
{
    switch (e->kind) {
    case K_INT: return "an integer";
    case K_FLT: return "a float";
    case K_BOOL: return "a bool";
    case K_ARR: return w->f->arefs.v[e->aref].type == PAOT_STR ? "a String" : "an array";
    default: return "nothing";
    }
}

static void to_f32(low *w, ev *e)
{
    if (e->kind == K_FLT) return;
    if (e->op & PAOT_K) {
        e->op = konst(w, true, 0, (float)e->r.lo);
    } else {
        int32_t d = new_reg(w, PAOT_F32, NULL);
        put(w, IR_I2F, d, e->op, 0)->w = (uint8_t)op_type(w, e);
        e->op = (paot_opnd)d;
    }
    e->kind = K_FLT;
}

/* The one rule for every place a value is put: reg NULL makes a temporary.
 * e then is the value as stored. */
static void put_into(low *w, ev *e, const dest *to, int32_t *reg)
{
    int t = to->type;
    if (e->kind == K_NONE) no(w, "this has no value");
    if (is_int(t)) {
        if (e->kind == K_FLT)
            NO(w, "%s is %s and this is a float: write to_i where the fraction should go", to->name,
               paot_type_name((paot_type)t));
        if (e->kind != K_INT) NO(w, "%s is %s, not %s", to->name, paot_type_name((paot_type)t), kind_name(w, e));
        if (paot_r_in(e->r, t)) {
            if (reg) move(w, *reg, e);
            return;
        }
        if (e->r.lo == e->r.hi)
            NO(w, to->where == PAOT_W_LOCAL ? "%l does not fit %s (%s). Declare it \"#: int64\" or \"#: uint32\""
                                            : "%l does not fit %s (%s). Give it a wider type", e->r.lo,
               paot_type_name((paot_type)t), to->name);
        int32_t d = reg ? *reg : new_reg(w, t, NULL);
        put(w, IR_CHK, d, e->op, 0)->site = site(w, PAOT_E_RANGE, t, to->name, (paot_where)to->where, to->line);
        e->op = (paot_opnd)d;
        paot_range all = paot_r_type(t);
        if (e->r.lo < all.lo) e->r.lo = all.lo;
        if (e->r.hi > all.hi) e->r.hi = all.hi;
        if (e->r.lo > e->r.hi) e->r = all;       /* it always fails */
        return;
    }
    if (t == PAOT_F32 && e->kind == K_INT) to_f32(w, e);
    if (t == PAOT_F32 ? e->kind != K_FLT : e->kind != K_BOOL)
        NO(w, "%s is %s, not %s", to->name, paot_type_name((paot_type)t), kind_name(w, e));
    if (reg) move(w, *reg, e);
}

/* Can evaluating n change a variable? (a value read before it is then copied) */
static pm_visit_result_t look_for_effect(const pm_node_t *n, void *data)
{
    switch (PM_NODE_TYPE(n)) {
    case PM_LOCAL_VARIABLE_WRITE_NODE: case PM_LOCAL_VARIABLE_OPERATOR_WRITE_NODE:
    case PM_INSTANCE_VARIABLE_WRITE_NODE: case PM_INSTANCE_VARIABLE_OPERATOR_WRITE_NODE:
        *(bool *)data = true;
        return PM_VISIT_STOP;
    case PM_CALL_NODE:
        if (!((const pm_call_node_t *)n)->receiver) {
            *(bool *)data = true;
            return PM_VISIT_STOP;
        }
        return PM_VISIT_DESCEND;
    default:
        return PM_VISIT_DESCEND;
    }
}

static bool has_effect(const pm_node_t *n)
{
    bool yes = false;
    pm_visit_node(n, look_for_effect, &yes);
    return yes;
}

static void keep(low *w, ev *e, const pm_node_t *later)
{
    if (e->kind == K_ARR || e->kind == K_NONE || (e->op & PAOT_K)) return;
    if (!w->f->regs.v[e->op].name || !later || !has_effect(later)) return;
    int32_t d = new_reg(w, w->f->regs.v[e->op].type, NULL);
    put(w, IR_MOV, d, e->op, 0);
    e->op = (paot_opnd)d;
}

/* ---- which locals are assigned ------------------------------------------- */

static uint8_t *seen_copy(low *w)
{
    uint8_t *s = paot_new(w->c, w->seen_n);
    memcpy(s, w->seen, w->seen_n);
    return s;
}

/* This place is reached from here and from a place with (seen, dead) */
static void seen_join(low *w, const uint8_t *seen, bool dead)
{
    if (dead) return;
    if (w->dead) memcpy(w->seen, seen, w->seen_n);
    else
        for (size_t i = 0; i < w->seen_n; i++) w->seen[i] &= seen[i];
    w->dead = false;
}

static local *find_local(low *w, pm_constant_id_t id)
{
    for (int32_t i = 0; i < w->locals.n; i++)
        if (w->locals.v[i].id == id) return &w->locals.v[i];
    no(w, "this variable is not one of the method's");
}

static void set_seen(low *w, const local *v)
{
    size_t i = (size_t)(v - w->locals.v);
    w->seen[i / 8] |= (uint8_t)(1u << (i % 8));
}

static bool is_seen(low *w, const local *v)
{
    size_t i = (size_t)(v - w->locals.v);
    return w->dead || (w->seen[i / 8] >> (i % 8) & 1);
}

/* ---- instance variables -------------------------------------------------- */

static int32_t aref_of(low *w, paot_akind kind, int32_t index, int type, const char *name)
{
    for (int32_t i = 0; i < w->f->arefs.n; i++)
        if (w->f->arefs.v[i].kind == kind && w->f->arefs.v[i].index == index) return i;
    paot_aref *a = PUSH(w->c, w->f->arefs);
    a->name = name;
    a->index = index;
    a->kind = (uint8_t)kind;
    a->type = (uint8_t)type;
    a->written = 0;
    return w->f->arefs.n - 1;
}

/* Its type. For a number *shadow is the register's record, else *aref is set. */
static int ivar(low *w, pm_constant_id_t id, paot_shadow **shadow, int32_t *aref, const char **namep)
{
    paot_comp *c = w->c;
    const char *name = paot_id(c, id);
    paot_ivdef *d = NULL;
    for (int32_t i = 0; i < c->ivars.n; i++) {
        paot_ivdef *e = &c->ivars.v[i];
        if (e->cls != w->f->cls || strcmp(e->name, name) != 0) continue;
        if (d && strcmp(d->text, e->text) != 0)
            NO(w, "%s is declared twice, as %s and %s", name, d->text, e->text);
        if (!d) d = e;
    }
    if (!d) NO(w, "%s has no type: add \"# @rbs %s: int32\" (or its type) to the class", name, name);
    int t = paot_parse_type(d->text, strlen(d->text));
    if (t < 0 && strcmp(d->text, "Float") == 0)
        NO(w, "%s is declared Float: write float32 (it is computed in single precision)", name);
    if (t < 0 || t == PAOT_VOID) NO(w, "%s: the type %s is not supported", name, d->text);
    paot_cls *k = &c->u->classes.v[w->f->cls];
    if (d->slot < 0) {
        paot_var *v = PUSH(c, k->ivars);
        v->name = d->name;
        v->type = (uint8_t)t;
        d->slot = k->ivars.n - 1;
    }
    *namep = d->name;
    *shadow = NULL;
    *aref = -1;
    if (t >= PAOT_AI32) {
        *aref = aref_of(w, AR_IVAR, d->slot, t, d->name);
        return t;
    }
    for (int32_t i = 0; i < w->f->shadows.n; i++)
        if (w->f->shadows.v[i].slot == d->slot) *shadow = &w->f->shadows.v[i];
    if (!*shadow) {
        *shadow = PUSH(c, w->f->shadows);
        (*shadow)->slot = d->slot;
        (*shadow)->reg = new_reg(w, t, d->name);
        (*shadow)->written = 0;
    }
    return t;
}

/* ---- operations ---------------------------------------------------------- */

static paot_ins *temp(low *w, paot_op op, int type, const ev *a, const ev *b, ev *out, ekind kind)
{
    int32_t d = new_reg(w, type, NULL);
    paot_ins *i = put(w, op, d, a->op, b ? b->op : 0);
    i->w = (uint8_t)type;
    out->kind = kind;
    out->op = (paot_opnd)d;
    return i;
}

/* The type a and b are both computed in */
static int both(const ev *a, const ev *b)
{
    if (paot_r_in(a->r, PAOT_I32) && paot_r_in(b->r, PAOT_I32)) return PAOT_I32;
    if (paot_r_in(a->r, PAOT_U32) && paot_r_in(b->r, PAOT_U32)) return PAOT_U32;
    return PAOT_I64;
}

static void add_sub_mul(low *w, paot_op op, const ev *a, const ev *b, const dest *to, ev *out)
{
    paot_range r = op == IR_ADD ? paot_r_add(a->r, b->r) : op == IR_SUB ? paot_r_sub(a->r, b->r)
                                                                       : paot_r_mul(a->r, b->r);
    if (!r.wide && r.lo == r.hi) {
        kint(w, r.lo, out);
        return;
    }
    paot_op trap = op == IR_ADD ? IR_ADDT : op == IR_SUB ? IR_SUBT : IR_MULT;
    if (to && to->type == PAOT_I32 && !paot_r_in(r, PAOT_I32) && both(a, b) == PAOT_I32) {
        int32_t s = site(w, PAOT_E_RANGE, PAOT_I32, to->name, (paot_where)to->where, to->line);
        temp(w, trap, PAOT_I32, a, b, out, K_INT)->site = s;
        r = paot_r_type(PAOT_I32);
    } else if (r.wide) {
        int32_t s = site(w, PAOT_E_WIDE, 0, NULL, PAOT_W_NONE, w->line);
        temp(w, trap, PAOT_I64, a, b, out, K_INT)->site = s;
    } else {
        temp(w, op, paot_r_fit(r), a, b, out, K_INT);
    }
    r.wide = false;
    out->r = r;
}

static int log2_of(int64_t v)
{
    if (v <= 0 || (v & (v - 1))) return -1;
    int n = 0;
    while (v >> n != 1) n++;
    return n;
}

static void shift(low *w, bool left, const ev *a, const ev *b, ev *out);

static void div_mod(low *w, bool div, const ev *a, ev *b, ev *out)
{
    if (b->r.lo <= 0 && b->r.hi >= 0) {
        paot_ins *z = put(w, IR_ZCK, -1, b->op, 0);
        z->w = (uint8_t)op_type(w, b);
        int32_t s = site(w, PAOT_E_ZERO, 0, NULL, PAOT_W_NONE, w->line);
        w->f->ins.v[w->f->ins.n - 1].site = s;
        if (b->r.lo == 0 && b->r.hi == 0) {      /* it always fails; any value will do */
            kint(w, 0, out);
            return;
        }
        if (b->r.lo == 0) b->r.lo = 1;
        if (b->r.hi == 0) b->r.hi = -1;
    }
    int k = b->r.lo == b->r.hi ? log2_of(b->r.lo) : -1;
    if (k >= 0) {
        ev m;
        kint(w, div ? k : b->r.lo - 1, &m);
        if (div) {
            shift(w, false, a, &m, out);
        } else {
            paot_range r = paot_r_and(a->r, m.r);
            temp(w, IR_AND, paot_r_fit(r), a, &m, out, K_INT);
            out->r = r;
        }
        return;
    }
    paot_range r = div ? paot_r_div(a->r, b->r) : paot_r_mod(a->r, b->r);
    int width = both(a, b);
    if (div && r.wide) {
        int32_t s = site(w, PAOT_E_WIDE, 0, NULL, PAOT_W_NONE, w->line);
        temp(w, IR_DIVT, PAOT_I64, a, b, out, K_INT)->site = s;
    } else {
        paot_ins *i = temp(w, div ? IR_DIV : IR_MOD, paot_r_fit(r), a, b, out, K_INT);
        i->w = (uint8_t)width;
        if (a->r.lo >= 0 && b->r.lo > 0) i->flags = IR_NN;
    }
    r.wide = false;
    out->r = r;
}

static void shift(low *w, bool left, const ev *a, const ev *b, ev *out)
{
    paot_range n = b->r, r = paot_r_type(PAOT_I64);
    if (left && n.lo >= 0 && n.hi <= 62) {
        r = paot_r_shl(a->r, n);
        if (!r.wide) {
            int t = paot_r_fit(r);
            if (n.hi > 31) t = PAOT_I64;
            if (r.lo == r.hi) kint(w, r.lo, out);
            else temp(w, IR_SHL, t, a, b, out, K_INT);
            out->r = r;
            return;
        }
        r = paot_r_type(PAOT_I64);
    }
    if (!left && n.lo >= 0) {
        if (n.lo > 63) n.lo = 63;
        if (n.hi > 63) n.hi = 63;
        r = paot_r_shr(a->r, n);
        if (r.lo == r.hi) {
            kint(w, r.lo, out);
            return;
        }
        if (b->r.hi <= 63) {
            int width = b->r.hi > 31 ? PAOT_I64 : paot_r_fit(a->r);
            temp(w, IR_SHR, paot_r_fit(r), a, b, out, K_INT)->w = (uint8_t)width;
            out->r = r;
            return;
        }
    }
    int32_t s = site(w, PAOT_E_WIDE, 0, NULL, PAOT_W_NONE, w->line);
    temp(w, left ? IR_SHLT : IR_SHRT, PAOT_I64, a, b, out, K_INT)->site = s;
    out->r = r;
}

static void bits(low *w, paot_op op, const ev *a, const ev *b, ev *out)
{
    paot_range r = op == IR_AND ? paot_r_and(a->r, b->r) : op == IR_OR ? paot_r_or(a->r, b->r)
                                                                      : paot_r_xor(a->r, b->r);
    if (a->r.lo == a->r.hi && b->r.lo == b->r.hi) {
        int64_t x = a->r.lo, y = b->r.lo;
        kint(w, op == IR_AND ? x & y : op == IR_OR ? x | y : x ^ y, out);
        return;
    }
    temp(w, op, paot_r_fit(r), a, b, out, K_INT);
    out->r = r;
}

static int compare_code(const char *op)
{
    if (op[0] == '=' && op[1] == '=' && !op[2]) return CC_EQ;
    if (op[0] == '!' && op[1] == '=') return CC_NE;
    if (op[0] == '<' && !op[1]) return CC_LT;
    if (op[0] == '<' && op[1] == '=' && !op[2]) return CC_LE;
    if (op[0] == '>' && !op[1]) return CC_GT;
    if (op[0] == '>' && op[1] == '=') return CC_GE;
    return -1;
}

/* -1 = depends */
static int known(int cc, paot_range a, paot_range b)
{
    switch (cc) {
    case CC_LT: return a.hi < b.lo ? 1 : a.lo >= b.hi ? 0 : -1;
    case CC_LE: return a.hi <= b.lo ? 1 : a.lo > b.hi ? 0 : -1;
    case CC_GT: return known(CC_LT, b, a);
    case CC_GE: return known(CC_LE, b, a);
    default:
        if (a.hi < b.lo || a.lo > b.hi) return cc == CC_NE;
        if (a.lo == a.hi && b.lo == b.hi) return cc == CC_EQ;
        return -1;
    }
}

static void compare(low *w, int cc, ev *a, ev *b, ev *out)
{
    int width;
    if (a->kind == K_BOOL && b->kind == K_BOOL && cc <= CC_NE) {
        width = PAOT_BOOL;
    } else if ((a->kind == K_INT || a->kind == K_FLT) && (b->kind == K_INT || b->kind == K_FLT)) {
        if (a->kind == K_FLT || b->kind == K_FLT) {
            to_f32(w, a);
            to_f32(w, b);
            width = PAOT_F32;
        } else {
            int k = known(cc, a->r, b->r);
            if (k >= 0) {
                kbool(w, k, out);
                return;
            }
            width = both(a, b);
        }
    } else {
        NO(w, "%s and %s cannot be compared", kind_name(w, a), kind_name(w, b));
    }
    if (a->op == b->op && width != PAOT_F32) {   /* x == x; not for NaN */
        kbool(w, cc == CC_EQ || cc == CC_LE || cc == CC_GE, out);
        return;
    }
    paot_ins *i = temp(w, IR_CMP, PAOT_BOOL, a, b, out, K_BOOL);
    i->w = (uint8_t)width;
    i->cc = (uint8_t)cc;
}

static void binary(low *w, const char *op, ev *a, ev *b, const dest *to, ev *out)
{
    int cc = compare_code(op);
    if (cc >= 0) {
        compare(w, cc, a, b, out);
        return;
    }
    bool two = op[1] != '\0';
    if (!strchr("+-*/%&|^<>", op[0]) || (two && strcmp(op, "<<") != 0 && strcmp(op, ">>") != 0))
        NO(w, "the operator %s is not supported", op);
    if ((a->kind != K_INT && a->kind != K_FLT) || (b->kind != K_INT && b->kind != K_FLT))
        NO(w, "%s %s %s is not supported", kind_name(w, a), op, kind_name(w, b));
    if (a->kind == K_FLT || b->kind == K_FLT) {
        if (strchr("&|^<>", op[0])) NO(w, "%s needs integers: write to_i", op);
        to_f32(w, a);
        to_f32(w, b);
        if (op[0] == '%') {
            put(w, IR_ZCK, -1, b->op, 0)->w = PAOT_F32;
            int32_t s = site(w, PAOT_E_ZERO, 0, NULL, PAOT_W_NONE, w->line);
            w->f->ins.v[w->f->ins.n - 1].site = s;
        }
        temp(w, op[0] == '+' ? IR_FADD : op[0] == '-' ? IR_FSUB : op[0] == '*' ? IR_FMUL
                : op[0] == '/' ? IR_FDIV : IR_FMOD, PAOT_F32, a, b, out, K_FLT);
        return;
    }
    switch (op[0]) {
    case '+': add_sub_mul(w, IR_ADD, a, b, to, out); break;
    case '-': add_sub_mul(w, IR_SUB, a, b, to, out); break;
    case '*': add_sub_mul(w, IR_MUL, a, b, to, out); break;
    case '/': div_mod(w, true, a, b, out); break;
    case '%': div_mod(w, false, a, b, out); break;
    case '&': bits(w, IR_AND, a, b, out); break;
    case '|': bits(w, IR_OR, a, b, out); break;
    case '^': bits(w, IR_XOR, a, b, out); break;
    default: shift(w, op[0] == '<', a, b, out); break;
    }
}

/* ---- arrays and String --------------------------------------------------- */

static void index_ev(low *w, const pm_node_t *n, ev *i)
{
    expr(w, n, NULL, i);
    if (i->kind != K_INT) NO(w, "an index must be an integer, not %s", kind_name(w, i));
}

static void load(low *w, int32_t aref, const ev *i, ev *out)
{
    const paot_aref a = w->f->arefs.v[aref];
    int t = a.type == PAOT_AI64 ? PAOT_I64 : a.type == PAOT_AF32 ? PAOT_F32 : PAOT_I32;
    int32_t s = site(w, PAOT_E_INDEX, 0, a.name, PAOT_W_ELEM, w->line);
    if (a.kind != AR_CONST && a.type != PAOT_STR) {
        site(w, PAOT_E_ELEM, t, a.name, PAOT_W_ELEM, w->line);
        if (t == PAOT_I32) site(w, PAOT_E_RANGE, t, a.name, PAOT_W_ELEM, w->line);
    }
    int width = op_type(w, i);
    paot_ins *p = temp(w, IR_LD, t, i, NULL, out, t == PAOT_F32 ? K_FLT : K_INT);
    p->x = aref;
    p->w = (uint8_t)width;
    p->site = s;
    if (i->r.lo >= 0) p->flags = IR_NN;
    if (a.type == PAOT_STR) {
        out->r.lo = 0;
        out->r.hi = 255;
        out->r.wide = false;
    } else if (t != PAOT_F32) {
        out->r = paot_r_type(t);
    }
}

static void store(low *w, int32_t aref, const ev *i, ev *v, bool known_index)
{
    paot_aref *a = &w->f->arefs.v[aref];
    if (a->kind == AR_CONST) NO(w, "%s is a constant: it can only be read", a->name);
    a->written = 1;
    const char *name = a->name;
    if (a->type == PAOT_STR) {
        if (v->kind != K_INT) NO(w, "setbyte needs an integer, not %s", kind_name(w, v));
    } else {
        dest to = { name, w->line, a->type == PAOT_AI64 ? PAOT_I64 : a->type == PAOT_AF32 ? PAOT_F32 : PAOT_I32,
                    PAOT_W_ELEM };
        put_into(w, v, &to, NULL);
    }
    int32_t s = site(w, PAOT_E_INDEX, 0, name, PAOT_W_ELEM, w->line);
    paot_ins *p = put(w, IR_ST, -1, i->op, v->op);
    p->x = aref;
    p->w = (uint8_t)op_type(w, i);
    p->site = s;
    if (i->r.lo >= 0) p->flags = (uint8_t)(IR_NN | (known_index ? IR_INB : 0));
}

static dest elem_dest(low *w, int32_t aref)
{
    const paot_aref *a = &w->f->arefs.v[aref];
    dest to = { a->name, w->line, a->type == PAOT_AI32 ? PAOT_I32 : PAOT_I64, PAOT_W_ELEM };
    return to;
}

/* ---- conditions ---------------------------------------------------------- */

static const pm_node_t *unwrap(const pm_node_t *n)
{
    while (PM_NODE_TYPE_P(n, PM_PARENTHESES_NODE)) {
        const pm_node_t *b = ((const pm_parentheses_node_t *)n)->body;
        if (!b || !PM_NODE_TYPE_P(b, PM_STATEMENTS_NODE)) break;
        const pm_node_list_t *l = &((const pm_statements_node_t *)b)->body;
        if (l->size != 1) break;
        n = l->nodes[0];
    }
    return n;
}

/* Jump to l when n is `when`, go on otherwise */
static void cond(low *w, const pm_node_t *n, int32_t l, bool when)
{
    n = unwrap(n);
    w->line = paot_line(w->c, n);
    bool is_and = PM_NODE_TYPE_P(n, PM_AND_NODE);
    if (is_and || PM_NODE_TYPE_P(n, PM_OR_NODE)) {
        const pm_node_t *left = is_and ? ((const pm_and_node_t *)n)->left : ((const pm_or_node_t *)n)->left;
        const pm_node_t *right = is_and ? ((const pm_and_node_t *)n)->right : ((const pm_or_node_t *)n)->right;
        if (is_and != when) {                    /* one side is enough to jump */
            cond(w, left, l, when);
            uint8_t *s = seen_copy(w);
            cond(w, right, l, when);
            w->seen = s;
        } else {
            int32_t past = label(w);
            cond(w, left, past, !when);
            uint8_t *s = seen_copy(w);
            cond(w, right, l, when);
            w->seen = s;
            put_label(w, past);
        }
        return;
    }
    if (PM_NODE_TYPE_P(n, PM_CALL_NODE)) {
        const pm_call_node_t *k = (const pm_call_node_t *)n;
        if (k->receiver && !k->arguments && !k->block && paot_id_is(w->c, k->name, "!")) {
            cond(w, k->receiver, l, !when);
            return;
        }
    }
    ev e;
    expr(w, n, NULL, &e);
    w->line = paot_line(w->c, n);
    if (e.kind == K_INT) no(w, "an integer is used as a condition: write != 0 (in Ruby 0 is true too)");
    if (e.kind != K_BOOL) NO(w, "%s is used as a condition", kind_name(w, &e));
    if (e.op & PAOT_K) {
        if ((e.r.lo != 0) == when) jump(w, l);
        return;
    }
    put(w, when ? IR_BRT : IR_BRF, -1, e.op, 0)->x = l;
}

/* ---- expressions --------------------------------------------------------- */

static void read_local(low *w, pm_constant_id_t id, ev *out)
{
    local *v = find_local(w, id);
    if (v->type < 0 || !is_seen(w, v)) NO(w, "%s can be nil here: assign it on every path before this", v->name);
    if (v->aref >= 0) {
        out->kind = K_ARR;
        out->aref = v->aref;
        return;
    }
    out->kind = is_int(v->type) ? K_INT : v->type == PAOT_F32 ? K_FLT : K_BOOL;
    out->op = (paot_opnd)v->reg;
    if (out->kind == K_INT) out->r = paot_r_type(v->type);
}

static void read_ivar(low *w, pm_constant_id_t id, ev *out)
{
    paot_shadow *s;
    const char *name;
    int t = ivar(w, id, &s, &out->aref, &name);
    if (!s) {
        out->kind = K_ARR;
        return;
    }
    out->kind = is_int(t) ? K_INT : t == PAOT_F32 ? K_FLT : K_BOOL;
    out->op = (paot_opnd)s->reg;
    if (out->kind == K_INT) out->r = paot_r_type(t);
}

/* v = value, or v = v op value when op is given. */
static void write_local(low *w, pm_constant_id_t id, const char *op, const pm_node_t *value, ev *out)
{
    int32_t line = w->line;
    local *v = find_local(w, id);
    dest to = { v->name, line, (uint8_t)(v->type >= 0 ? v->type : v->declared >= 0 ? v->declared : PAOT_I32),
                (uint8_t)(v->is_param ? PAOT_W_PARAM : PAOT_W_LOCAL) };
    if (op) {
        ev a, b;
        read_local(w, id, &a);
        keep(w, &a, value);
        expr(w, value, NULL, &b);
        w->line = line;
        binary(w, op, &a, &b, &to, out);
    } else {
        expr(w, value, &to, out);
    }
    w->line = line;
    if (out->kind == K_ARR) {
        if (v->type >= 0 || v->declared >= 0)
            NO(w, "%s: a variable for an array is assigned once, and needs no type", v->name);
        v->type = (int8_t)w->f->arefs.v[out->aref].type;
        v->aref = out->aref;
        set_seen(w, v);
        return;
    }
    if (v->aref >= 0) NO(w, "%s is an array: it cannot be assigned again", v->name);
    if (v->type < 0) {
        int t = v->declared >= 0 ? v->declared
            : out->kind == K_FLT ? PAOT_F32 : out->kind == K_BOOL ? PAOT_BOOL : PAOT_I32;
        if (out->kind == K_NONE) no(w, "this has no value");
        to.type = (uint8_t)t;
        v->type = (int8_t)t;
        v->reg = new_reg(w, t, v->name);
    }
    put_into(w, out, &to, &v->reg);
    set_seen(w, v);
}

static void write_ivar(low *w, pm_constant_id_t id, const char *op, const pm_node_t *value, ev *out)
{
    int32_t line = w->line, aref;
    paot_shadow *s;
    const char *name;
    int t = ivar(w, id, &s, &aref, &name);
    if (!s) NO(w, "%s is an array or a String: only its contents can be changed here", name);
    int32_t reg = s->reg;
    s->written = 1;
    dest to = { name, line, (uint8_t)t, PAOT_W_IVAR };
    if (op) {
        ev a, b;
        read_ivar(w, id, &a);
        keep(w, &a, value);
        expr(w, value, NULL, &b);
        w->line = line;
        binary(w, op, &a, &b, &to, out);
    } else {
        expr(w, value, &to, out);
    }
    w->line = line;
    put_into(w, out, &to, &reg);
}

static void index_op_write(low *w, const pm_index_operator_write_node_t *n, ev *out)
{
    int32_t line = w->line;
    ev arr, i, a, b;
    if (n->block || !n->receiver || !n->arguments || n->arguments->arguments.size != 1)
        no(w, "only a[i] with one index is supported");
    expr(w, n->receiver, NULL, &arr);
    if (arr.kind != K_ARR || w->f->arefs.v[arr.aref].type == PAOT_STR)
        no(w, "[] is for arrays (a String has getbyte and setbyte)");
    index_ev(w, n->arguments->arguments.nodes[0], &i);
    keep(w, &i, n->value);
    w->line = line;
    load(w, arr.aref, &i, &a);
    expr(w, n->value, NULL, &b);
    w->line = line;
    dest to = elem_dest(w, arr.aref);
    binary(w, paot_id(w->c, n->binary_operator), &a, &b, &to, out);
    store(w, arr.aref, &i, out, true);
}

/* A value from two branches: e is moved to reg, whose type is set at the end */
static void branch_value(low *w, const pm_node_t *n, const dest *to, int32_t reg, ev *e)
{
    int32_t line = w->line;
    const pm_statements_node_t *body = NULL;
    if (n && PM_NODE_TYPE_P(n, PM_ELSE_NODE)) body = ((const pm_else_node_t *)n)->statements;
    else if (n && PM_NODE_TYPE_P(n, PM_STATEMENTS_NODE)) body = (const pm_statements_node_t *)n;
    else if (n) {
        expr(w, n, to, e);                       /* elsif */
        put(w, IR_MOV, reg, e->op, 0);
        return;
    }
    if (!body || body->body.size == 0) no(w, "this can be nil: give both branches a value");
    for (size_t i = 0; i + 1 < body->body.size; i++) stmt(w, body->body.nodes[i]);
    expr(w, body->body.nodes[body->body.size - 1], to, e);
    w->line = line;
    if (e->kind == K_NONE || e->kind == K_ARR) NO(w, "a branch here gives %s, not a number", kind_name(w, e));
    put(w, IR_MOV, reg, e->op, 0);
}

static void if_value(low *w, const pm_node_t *pred, bool when, const pm_node_t *then,
                     const pm_node_t *other, const dest *to, ev *out)
{
    int32_t line = w->line;
    int32_t lelse = label(w), lend = label(w);
    int32_t reg = new_reg(w, PAOT_I64, NULL);
    ev a, b;
    cond(w, pred, lelse, !when);
    uint8_t *s = seen_copy(w);
    w->line = line;
    branch_value(w, then, to, reg, &a);
    jump(w, lend);
    put_label(w, lelse);
    uint8_t *t = w->seen;
    w->seen = s;
    w->line = line;
    branch_value(w, other, to, reg, &b);
    seen_join(w, t, false);
    put_label(w, lend);
    w->line = line;
    if (a.kind != b.kind) NO(w, "one branch gives %s and the other %s", kind_name(w, &a), kind_name(w, &b));
    out->kind = a.kind;
    out->op = (paot_opnd)reg;
    out->r = a.r;
    if (a.kind == K_INT) {
        if (b.r.lo < out->r.lo) out->r.lo = b.r.lo;
        if (b.r.hi > out->r.hi) out->r.hi = b.r.hi;
    }
    w->f->regs.v[reg].type = (uint8_t)(a.kind == K_FLT ? PAOT_F32 : a.kind == K_BOOL ? PAOT_BOOL
                                                                                    : paot_r_fit(out->r));
}

static void bool_value(low *w, const pm_node_t *n, ev *out)
{
    int32_t reg = new_reg(w, PAOT_BOOL, NULL), end = label(w);
    ev k;
    kbool(w, false, &k);
    put(w, IR_MOV, reg, k.op, 0);
    cond(w, n, end, false);
    kbool(w, true, &k);
    put(w, IR_MOV, reg, k.op, 0);
    put_label(w, end);
    out->kind = K_BOOL;
    out->op = (paot_opnd)reg;
}

static void self_call(low *w, const pm_call_node_t *n, ev *out)
{
    paot_comp *c = w->c;
    int32_t line = w->line;
    const char *name = paot_id(c, n->name);
    paot_mdef *m = NULL;
    for (int32_t i = 0; i < c->methods.n; i++)
        if (c->methods.v[i].cls == w->f->cls && strcmp(c->methods.v[i].name, name) == 0) m = &c->methods.v[i];
    if (!m || m->state == MS_PLAIN) NO(w, "%s is not a \"# @native\" method of this class", name);
    if (m->state != MS_DONE) NO(w, "it calls %s, which was refused", name);
    paot_func *g = c->u->funcs[m->func];
    size_t argc = n->arguments ? n->arguments->arguments.size : 0;
    if ((int32_t)argc != g->nparams)
        NO(w, "%s takes %d arguments, not %d", name, g->nparams, (int32_t)argc);
    ev *args = paot_new(c, argc * sizeof *args);
    for (size_t i = 0; i < argc; i++) {
        expr(w, n->arguments->arguments.nodes[i], NULL, &args[i]);
        for (size_t j = i + 1; j < argc; j++) keep(w, &args[i], n->arguments->arguments.nodes[j]);
    }
    w->line = line;
    for (size_t i = 0; i < argc; i++) {
        const paot_param *p = &g->params[i];
        if (p->type >= PAOT_AI32) {
            const paot_aref *a = args[i].kind == K_ARR ? &w->f->arefs.v[args[i].aref] : NULL;
            if (!a || a->type != p->type)
                NO(w, "%s: %s is %s, not %s", name, p->name, paot_type_name((paot_type)p->type),
                   a ? paot_type_name((paot_type)a->type) : kind_name(w, &args[i]));
            if (a->kind == AR_CONST) NO(w, "%s is a constant: it cannot be an argument here", a->name);
            if (p->written) w->f->arefs.v[args[i].aref].written = 1;
        } else {
            dest to = { p->name, line, p->type, PAOT_W_ARG };
            put_into(w, &args[i], &to, NULL);
        }
    }
    int32_t first = w->f->args.n;
    for (size_t i = 0; i < argc; i++)
        *PUSH(c, w->f->args) = args[i].kind == K_ARR ? (paot_opnd)args[i].aref : args[i].op;
    paot_ins *p = put(w, IR_CALL, -1, (paot_opnd)first, (paot_opnd)argc);
    p->x = m->func;
    out->kind = K_NONE;
    if (g->ret == PAOT_VOID) return;
    int32_t d = new_reg(w, g->ret, NULL);
    w->f->ins.v[w->f->ins.n - 1].d = d;
    out->op = (paot_opnd)d;
    out->kind = is_int(g->ret) ? K_INT : g->ret == PAOT_F32 ? K_FLT : K_BOOL;
    if (out->kind == K_INT) out->r = paot_r_type(g->ret);
}

static bool is_math(low *w, const pm_node_t *n)
{
    return n && PM_NODE_TYPE_P(n, PM_CONSTANT_READ_NODE) &&
           paot_id_is(w->c, ((const pm_constant_read_node_t *)n)->name, "Math") &&
           !paot_find_const(w->c, w->f->cls, "Math");
}

static void math_call(low *w, const char *name, const pm_node_t *arg, ev *out)
{
    if (strcmp(name, "sqrt") != 0 || !arg) NO(w, "Math.%s is not supported (only Math.sqrt)", name);
    int32_t line = w->line;
    ev a;
    expr(w, arg, NULL, &a);
    w->line = line;
    if (a.kind != K_INT && a.kind != K_FLT) NO(w, "Math.sqrt of %s", kind_name(w, &a));
    to_f32(w, &a);
    int32_t s = site(w, PAOT_E_DOMAIN, 0, NULL, PAOT_W_NONE, line);
    temp(w, IR_SQRT, PAOT_F32, &a, NULL, out, K_FLT)->site = s;
}

static void negate(low *w, const ev *a, const dest *to, ev *out)
{
    if (a->kind == K_FLT) {
        if (a->op & PAOT_K) {
            out->op = konst(w, true, 0, -w->f->consts.v[a->op & ~PAOT_K].v.f);
            out->kind = K_FLT;
        } else {
            temp(w, IR_FNEG, PAOT_F32, a, NULL, out, K_FLT);
        }
        return;
    }
    ev zero;
    kint(w, 0, &zero);
    add_sub_mul(w, IR_SUB, &zero, a, to, out);
}

/* A method without arguments on a value */
static void unary(low *w, const char *name, ev *a, const dest *to, ev *out)
{
    bool num = a->kind == K_INT || a->kind == K_FLT;
    if (a->kind == K_ARR) {
        bool str = w->f->arefs.v[a->aref].type == PAOT_STR;
        if (str ? strcmp(name, "bytesize") != 0 : strcmp(name, "size") != 0 && strcmp(name, "length") != 0)
            NO(w, str ? "String#%s is not supported (only getbyte, setbyte and bytesize)"
                      : "Array#%s is not supported (only [], []=, size and length)", name);
        temp(w, IR_LEN, PAOT_I32, a, NULL, out, K_INT)->x = a->aref;
        w->f->ins.v[w->f->ins.n - 1].a = 0;
        out->r.lo = 0;
        out->r.hi = INT32_MAX;
        out->r.wide = false;
    } else if (num && strcmp(name, "-@") == 0) {
        negate(w, a, to, out);
    } else if (a->kind == K_INT && strcmp(name, "~") == 0) {
        paot_range r = { ~a->r.hi, ~a->r.lo, false };
        if (r.lo == r.hi) {
            kint(w, r.lo, out);
            return;
        }
        temp(w, IR_NOT, paot_r_fit(r), a, NULL, out, K_INT);
        out->r = r;
    } else if (num && strcmp(name, "to_f") == 0) {
        *out = *a;
        to_f32(w, out);
    } else if (a->kind == K_INT && strcmp(name, "to_i") == 0) {
        *out = *a;
    } else if (a->kind == K_FLT && strcmp(name, "to_i") == 0) {
        bool narrow = to && to->type == PAOT_I32;
        int32_t s = site(w, PAOT_E_NAN, 0, NULL, PAOT_W_NONE, w->line);
        site(w, PAOT_E_WIDE, 0, NULL, PAOT_W_NONE, w->line);
        if (narrow) site(w, PAOT_E_RANGE, PAOT_I32, to->name, (paot_where)to->where, to->line);
        temp(w, IR_F2I, narrow ? PAOT_I32 : PAOT_I64, a, NULL, out, K_INT)->site = s;
        out->r = paot_r_type(narrow ? PAOT_I32 : PAOT_I64);
    } else if (a->kind == K_FLT && strcmp(name, "abs") == 0) {
        temp(w, IR_FABS, PAOT_F32, a, NULL, out, K_FLT);
    } else if (a->kind == K_INT && strcmp(name, "abs") == 0) {
        paot_range r = paot_r_abs(a->r);
        if (a->r.lo >= 0) {
            *out = *a;
        } else if (r.wide) {                     /* only INT64_MIN: -x fails for it */
            int32_t past = label(w), reg = new_reg(w, PAOT_I64, NULL);
            ev zero, c, x = *a;
            kint(w, 0, &zero);
            put(w, IR_MOV, reg, x.op, 0);
            compare(w, CC_GE, &x, &zero, &c);
            put(w, IR_BRT, -1, c.op, 0)->x = past;
            add_sub_mul(w, IR_SUB, &zero, &x, NULL, &c);
            put(w, IR_MOV, reg, c.op, 0);
            put_label(w, past);
            r.wide = false;
            int_ev(out, (paot_opnd)reg, r);
        } else {
            int width = op_type(w, a);
            temp(w, IR_ABS, paot_r_fit(r), a, NULL, out, K_INT)->w = (uint8_t)width;
            out->r = r;
        }
    } else {
        NO(w, "%s on %s is not supported", name, kind_name(w, a));
    }
}

static void call(low *w, const pm_call_node_t *n, const dest *to, ev *out)
{
    int32_t line = w->line;
    if (n->block) no(w, "blocks are not supported: use while");
    if (PM_NODE_FLAG_P(n, PM_CALL_NODE_FLAGS_SAFE_NAVIGATION)) no(w, "&. is not supported");
    size_t argc = n->arguments ? n->arguments->arguments.size : 0;
    pm_node_t *const *argv = n->arguments ? n->arguments->arguments.nodes : NULL;
    if (!n->receiver) {
        self_call(w, n, out);
        return;
    }
    if (PM_NODE_TYPE_P(n->receiver, PM_SELF_NODE)) no(w, "self is not supported: call the method without it");
    const char *name = paot_id(w->c, n->name);
    if (is_math(w, n->receiver)) {
        math_call(w, name, argc == 1 ? argv[0] : NULL, out);
        return;
    }
    if (strcmp(name, "!") == 0 && argc == 0) {
        bool_value(w, &n->base, out);
        return;
    }
    ev a, b, v;
    expr(w, n->receiver, NULL, &a);
    w->line = line;
    if (argc == 0) {
        unary(w, name, &a, to, out);
        return;
    }
    if (a.kind == K_ARR) {
        bool str = w->f->arefs.v[a.aref].type == PAOT_STR;
        if (argc == 1 && strcmp(name, str ? "getbyte" : "[]") == 0) {
            index_ev(w, argv[0], &b);
            w->line = line;
            load(w, a.aref, &b, out);
        } else if (argc == 2 && strcmp(name, str ? "setbyte" : "[]=") == 0) {
            index_ev(w, argv[0], &b);
            keep(w, &b, argv[1]);
            w->line = line;
            dest d = elem_dest(w, a.aref);
            expr(w, argv[1], str ? NULL : &d, &v);
            w->line = line;
            store(w, a.aref, &b, &v, false);
            *out = v;
            if (str) out->kind = K_NONE;         /* CRuby and mruby give different values */
        } else {
            NO(w, str ? "String#%s is not supported (only getbyte, setbyte and bytesize)"
                      : "Array#%s is not supported (only [], []=, size and length)", name);
        }
        return;
    }
    if (argc != 1) NO(w, "%s with %d arguments is not supported", name, (int32_t)argc);
    keep(w, &a, argv[0]);
    if (!strchr("+-*/%&|^<>=!", name[0])) NO(w, "%s on %s is not supported", name, kind_name(w, &a));
    expr(w, argv[0], NULL, &b);
    w->line = line;
    binary(w, name, &a, &b, to, out);
}

static void read_const(low *w, pm_constant_id_t id, ev *out)
{
    const char *name = paot_id(w->c, id);
    paot_kdef *k = paot_find_const(w->c, w->f->cls, name);
    if (!k) NO(w, "%s is not a constant of this class (in this file)", name);
    if (!k->value) NO(w, "%s is defined more than once", name);
    if (paot_const_is_array(k)) {
        int32_t i = paot_const_array(w->c, k, w->line);
        out->kind = K_ARR;
        out->aref = aref_of(w, AR_CONST, i, w->c->u->karrays.v[i].type, k->name);
        return;
    }
    paot_kval v;
    k->busy = 1;
    paot_const_number(w->c, w->f->cls, k->value, 0, &v);
    k->busy = 0;
    if (v.is_float) {
        out->kind = K_FLT;
        out->op = konst(w, true, 0, (float)v.f);
    } else {
        kint(w, v.i, out);
    }
}

static _Noreturn void unsupported(low *w, const pm_node_t *n)
{
    const char *why;
    switch (PM_NODE_TYPE(n)) {
    case PM_NIL_NODE: why = "nil is not supported"; break;
    case PM_SELF_NODE: why = "self is not supported"; break;
    case PM_STRING_NODE: case PM_INTERPOLATED_STRING_NODE: why = "a String cannot be made here"; break;
    case PM_SYMBOL_NODE: why = "a Symbol is not supported"; break;
    case PM_ARRAY_NODE: why = "an array cannot be made here: make it outside and pass it in"; break;
    case PM_HASH_NODE: why = "a Hash is not supported"; break;
    case PM_RANGE_NODE: why = "a Range is not supported"; break;
    case PM_MULTI_WRITE_NODE: why = "a, b = ... is not supported: write one assignment per line"; break;
    case PM_LOCAL_VARIABLE_OR_WRITE_NODE: case PM_INSTANCE_VARIABLE_OR_WRITE_NODE:
    case PM_INDEX_OR_WRITE_NODE: why = "||= is not supported"; break;
    case PM_LOCAL_VARIABLE_AND_WRITE_NODE: case PM_INSTANCE_VARIABLE_AND_WRITE_NODE:
    case PM_INDEX_AND_WRITE_NODE: why = "&&= is not supported"; break;
    case PM_CASE_NODE: case PM_CASE_MATCH_NODE: why = "case is not supported: use if and elsif"; break;
    case PM_FOR_NODE: why = "for is not supported: use while"; break;
    case PM_BEGIN_NODE: why = "begin, rescue and ensure are not supported"; break;
    case PM_YIELD_NODE: why = "yield is not supported"; break;
    case PM_GLOBAL_VARIABLE_READ_NODE: case PM_GLOBAL_VARIABLE_WRITE_NODE:
        why = "a global variable is not supported"; break;
    case PM_CONSTANT_PATH_NODE: why = "only constants of this class are supported, without ::"; break;
    case PM_RETURN_NODE: case PM_BREAK_NODE: case PM_NEXT_NODE:
        why = "return, break and next cannot be inside an expression"; break;
    case PM_WHILE_NODE: case PM_UNTIL_NODE: why = "a loop has no value"; break;
    default:
        why = paot_fmt(w->c, "this is not supported (%s)", pm_node_type(PM_NODE_TYPE(n)));
        break;
    }
    no(w, why);
}

static void expr(low *w, const pm_node_t *n, const dest *to, ev *out)
{
    n = unwrap(n);
    w->line = paot_line(w->c, n);
    memset(out, 0, sizeof *out);
    out->aref = -1;
    switch (PM_NODE_TYPE(n)) {
    case PM_INTEGER_NODE: {
        int64_t v;
        if (!paot_int_literal(&((const pm_integer_node_t *)n)->value, &v)) no(w, "the number does not fit 64 bits");
        kint(w, v, out);
        break;
    }
    case PM_FLOAT_NODE:
        out->kind = K_FLT;
        out->op = konst(w, true, 0, (float)((const pm_float_node_t *)n)->value);
        break;
    case PM_TRUE_NODE:
        kbool(w, true, out);
        break;
    case PM_FALSE_NODE:
        kbool(w, false, out);
        break;
    case PM_LOCAL_VARIABLE_READ_NODE:
        read_local(w, ((const pm_local_variable_read_node_t *)n)->name, out);
        break;
    case PM_INSTANCE_VARIABLE_READ_NODE:
        read_ivar(w, ((const pm_instance_variable_read_node_t *)n)->name, out);
        break;
    case PM_CONSTANT_READ_NODE:
        read_const(w, ((const pm_constant_read_node_t *)n)->name, out);
        break;
    case PM_LOCAL_VARIABLE_WRITE_NODE: {
        const pm_local_variable_write_node_t *k = (const pm_local_variable_write_node_t *)n;
        write_local(w, k->name, NULL, k->value, out);
        break;
    }
    case PM_LOCAL_VARIABLE_OPERATOR_WRITE_NODE: {
        const pm_local_variable_operator_write_node_t *k = (const pm_local_variable_operator_write_node_t *)n;
        write_local(w, k->name, paot_id(w->c, k->binary_operator), k->value, out);
        break;
    }
    case PM_INSTANCE_VARIABLE_WRITE_NODE: {
        const pm_instance_variable_write_node_t *k = (const pm_instance_variable_write_node_t *)n;
        write_ivar(w, k->name, NULL, k->value, out);
        break;
    }
    case PM_INSTANCE_VARIABLE_OPERATOR_WRITE_NODE: {
        const pm_instance_variable_operator_write_node_t *k =
            (const pm_instance_variable_operator_write_node_t *)n;
        write_ivar(w, k->name, paot_id(w->c, k->binary_operator), k->value, out);
        break;
    }
    case PM_INDEX_OPERATOR_WRITE_NODE:
        index_op_write(w, (const pm_index_operator_write_node_t *)n, out);
        break;
    case PM_AND_NODE: case PM_OR_NODE:
        bool_value(w, n, out);
        break;
    case PM_IF_NODE: {
        const pm_if_node_t *k = (const pm_if_node_t *)n;
        if_value(w, k->predicate, true, k->statements ? &k->statements->base : NULL, k->subsequent, to, out);
        break;
    }
    case PM_UNLESS_NODE: {
        const pm_unless_node_t *k = (const pm_unless_node_t *)n;
        if_value(w, k->predicate, false, k->statements ? &k->statements->base : NULL,
                 k->else_clause ? &k->else_clause->base : NULL, to, out);
        break;
    }
    case PM_CALL_NODE:
        call(w, (const pm_call_node_t *)n, to, out);
        break;
    default:
        unsupported(w, n);
    }
}

/* ---- statements ---------------------------------------------------------- */

static void ret_value(low *w, ev *e)
{
    paot_func *f = w->f;
    if (f->ret != PAOT_VOID) {
        dest to = { "the return value", w->line, f->ret, PAOT_W_RET };
        if (e->kind == K_ARR) no(w, "an array or a String cannot be returned");
        put_into(w, e, &to, NULL);
        put(w, IR_RET, -1, e->op, 0)->flags = IR_HASV;
    } else {
        put(w, IR_RET, -1, 0, 0);
    }
    w->dead = true;
}

static void ret_expr(low *w, const pm_node_t *n)
{
    ev e;
    dest to = { "the return value", paot_line(w->c, n), w->f->ret, PAOT_W_RET };
    int32_t line = to.line;
    expr(w, n, is_int(w->f->ret) ? &to : NULL, &e);
    w->line = line;
    ret_value(w, &e);
}

static void ret(low *w, const pm_return_node_t *n)
{
    if (!n->arguments) {
        if (w->f->ret != PAOT_VOID)
            NO(w, "return needs a value: the method returns %s", paot_type_name((paot_type)w->f->ret));
        put(w, IR_RET, -1, 0, 0);
        w->dead = true;
        return;
    }
    if (n->arguments->arguments.size != 1) no(w, "return of more than one value is not supported");
    ret_expr(w, n->arguments->arguments.nodes[0]);
}

static bool is_true(const pm_node_t *n, bool v)
{
    return PM_NODE_TYPE_P(unwrap(n), v ? PM_TRUE_NODE : PM_FALSE_NODE);
}

static void loop_stmt(low *w, const pm_node_t *pred, bool when, const pm_statements_node_t *body)
{
    int32_t head = label(w);
    loop l = { label(w), label(w), NULL, false };
    put_label(w, head);
    cond(w, pred, l.brk, !when);
    uint8_t *after = seen_copy(w);
    bool was_dead = w->dead;
    loop *outer = w->loop;
    w->loop = &l;
    stmts(w, body);
    w->loop = outer;
    put_label(w, l.next);
    put(w, IR_POLL, -1, 0, 0);
    jump(w, head);
    put_label(w, l.brk);
    w->seen = after;
    w->dead = was_dead;
    if (is_true(pred, when)) {                   /* only a break gets out */
        w->dead = true;
        if (l.broken) seen_join(w, l.seen, false);
        w->dead = w->dead || was_dead;
    }
}

static void leave(low *w, const pm_arguments_node_t *value, bool brk)
{
    if (value) NO(w, "%s with a value is not supported", brk ? "break" : "next");
    if (!w->loop) NO(w, "%s outside a loop", brk ? "break" : "next");
    if (brk && !w->dead) {
        if (!w->loop->broken) {
            w->loop->seen = seen_copy(w);
            w->loop->broken = true;
        } else {
            for (size_t i = 0; i < w->seen_n; i++) w->loop->seen[i] &= w->seen[i];
        }
    }
    jump(w, brk ? w->loop->brk : w->loop->next);
    w->dead = true;
}

static void tail(low *w, const pm_node_t *n);

/* tails: what the branches end in is what the method returns */
static void if_stmt(low *w, const pm_node_t *pred, bool when, const pm_node_t *then,
                    const pm_node_t *other, bool tails)
{
    int32_t line = w->line;
    int32_t lelse = label(w), lend = label(w);
    cond(w, pred, lelse, !when);
    bool was_dead = w->dead;
    uint8_t *s = seen_copy(w);
    w->line = line;
    if (tails) tail(w, then);
    else if (then) stmt(w, then);
    if (!w->dead && (tails || other)) jump(w, lend);
    uint8_t *t = w->seen;
    bool tdead = w->dead;
    w->seen = s;
    w->dead = was_dead;
    put_label(w, lelse);
    w->line = line;
    if (tails) tail(w, other);
    else if (other) stmt(w, other);
    seen_join(w, t, tdead);
    put_label(w, lend);
}

static void stmts(low *w, const pm_statements_node_t *n)
{
    for (size_t i = 0; n && i < n->body.size; i++) stmt(w, n->body.nodes[i]);
}

/* True when n was one of the statements that hold others */
static bool branch(low *w, const pm_node_t *n, bool tails)
{
    if (PM_NODE_TYPE_P(n, PM_IF_NODE)) {
        const pm_if_node_t *k = (const pm_if_node_t *)n;
        if_stmt(w, k->predicate, true, k->statements ? &k->statements->base : NULL, k->subsequent, tails);
        return true;
    }
    if (PM_NODE_TYPE_P(n, PM_UNLESS_NODE)) {
        const pm_unless_node_t *k = (const pm_unless_node_t *)n;
        if_stmt(w, k->predicate, false, k->statements ? &k->statements->base : NULL,
                k->else_clause ? &k->else_clause->base : NULL, tails);
        return true;
    }
    return false;
}

static void stmt(low *w, const pm_node_t *n)
{
    n = unwrap(n);
    w->line = paot_line(w->c, n);
    if (branch(w, n, false)) return;
    switch (PM_NODE_TYPE(n)) {
    case PM_STATEMENTS_NODE: stmts(w, (const pm_statements_node_t *)n); return;
    case PM_ELSE_NODE: stmts(w, ((const pm_else_node_t *)n)->statements); return;
    case PM_RETURN_NODE: ret(w, (const pm_return_node_t *)n); return;
    case PM_BREAK_NODE: leave(w, ((const pm_break_node_t *)n)->arguments, true); return;
    case PM_NEXT_NODE: leave(w, ((const pm_next_node_t *)n)->arguments, false); return;
    case PM_WHILE_NODE: case PM_UNTIL_NODE: {
        bool is_while = PM_NODE_TYPE_P(n, PM_WHILE_NODE);
        if (PM_NODE_FLAG_P(n, PM_LOOP_FLAGS_BEGIN_MODIFIER))
            no(w, "begin ... end while is not supported: use while with break");
        if (is_while) loop_stmt(w, ((const pm_while_node_t *)n)->predicate, true, ((const pm_while_node_t *)n)->statements);
        else loop_stmt(w, ((const pm_until_node_t *)n)->predicate, false, ((const pm_until_node_t *)n)->statements);
        return;
    }
    default: {
        ev e;
        expr(w, n, NULL, &e);
        return;
    }
    }
}

/* n is the last thing the method does; NULL = nothing, which is nil */
static void tail(low *w, const pm_node_t *n)
{
    int32_t line = w->line;
    if (n && PM_NODE_TYPE_P(n, PM_ELSE_NODE)) {
        const pm_statements_node_t *b = ((const pm_else_node_t *)n)->statements;
        n = b ? &b->base : NULL;
    }
    if (n && PM_NODE_TYPE_P(n, PM_STATEMENTS_NODE)) {
        const pm_node_list_t *l = &((const pm_statements_node_t *)n)->body;
        for (size_t i = 0; i + 1 < l->size; i++) stmt(w, l->nodes[i]);
        n = l->size ? l->nodes[l->size - 1] : NULL;
    }
    if (n) {
        n = unwrap(n);
        w->line = paot_line(w->c, n);
        if (branch(w, n, true)) return;
        switch (PM_NODE_TYPE(n)) {
        case PM_RETURN_NODE: case PM_WHILE_NODE: case PM_UNTIL_NODE:
        case PM_BREAK_NODE: case PM_NEXT_NODE:
            stmt(w, n);
            break;
        default:
            ret_expr(w, n);
            return;
        }
    }
    if (w->dead) return;
    if (!n) w->line = line;
    NO(w, "the method can end here without a value, but returns %s", paot_type_name((paot_type)w->f->ret));
}

/* ---- the method ---------------------------------------------------------- */

typedef struct { low *w; int depth; } scan;

/* Depth, and the "#: type" at the end of assignment lines */
static pm_visit_result_t look_at(const pm_node_t *n, void *data)
{
    scan *s = data;
    low *w = s->w;
    if (++s->depth > PAOT_MAX_DEPTH) {
        w->line = paot_line(w->c, n);
        no(w, "this is nested too deeply: split the expression or the method");
    }
    pm_constant_id_t id = 0;
    if (PM_NODE_TYPE_P(n, PM_LOCAL_VARIABLE_WRITE_NODE))
        id = ((const pm_local_variable_write_node_t *)n)->name;
    else if (PM_NODE_TYPE_P(n, PM_LOCAL_VARIABLE_OPERATOR_WRITE_NODE))
        id = ((const pm_local_variable_operator_write_node_t *)n)->name;
    for (int32_t i = 0; id && i < w->c->comments.n; i++) {
        paot_comment *e = &w->c->comments.v[i];
        w->line = paot_last_line(w->c, n);
        if (e->kind != CM_TYPE || e->alone || e->line != w->line) continue;
        const char *t = paot_dup(w->c, w->c->src + e->start + 2, e->len - 2);
        while (*t == ' ' || *t == '\t') t++;
        int type = paot_parse_type(t, strlen(t));
        if (type < 0 && strcmp(t, "Float") == 0) no(w, "write float32, not Float (it is computed in single precision)");
        if (type < 0 || type > PAOT_BOOL) NO(w, "a variable cannot be declared %s", t);
        local *v = find_local(w, id);
        if (e->claimed && e->claimed != (uint8_t)(1 + (v - w->locals.v) % 255))
            no(w, "one \"#:\" for two variables: write one assignment per line");
        e->claimed = (uint8_t)(1 + (v - w->locals.v) % 255);
        int old = v->is_param ? v->type : v->declared;
        if (old >= 0 && old != type)
            NO(w, "%s is declared %s and %s", v->name, paot_type_name((paot_type)old), t);
        if (!v->is_param) v->declared = (int8_t)type;
    }
    pm_visit_child_nodes(n, look_at, s);
    s->depth--;
    return PM_VISIT_SKIP;
}

static const char *skip(const char *p)
{
    while (*p == ' ' || *p == '\t') p++;
    return p;
}

/* One type in the signature */
static int sig_type(low *w, const char **p)
{
    const char *s = *p = skip(*p);
    while (**p && !strchr(" \t,)", **p)) (*p)++;
    size_t n = (size_t)(*p - s);
    int t = paot_parse_type(s, n);
    if (n == 5 && memcmp(s, "Float", 5) == 0) no(w, "write float32, not Float (it is computed in single precision)");
    if (t < 0) NO(w, "the type %s is not supported", paot_dup(w->c, (const uint8_t *)s, n));
    *p = skip(*p);
    return t;
}

static void signature(low *w)
{
    paot_comp *c = w->c;
    paot_func *f = w->f;
    const pm_parameters_node_t *ps = w->m->def->parameters;
    if (w->m->type_comment < 0) no(w, "no type: write \"#: (int32) -> int32\" between \"# @native\" and def");
    const paot_comment *e = &c->comments.v[w->m->type_comment];
    const char *p = skip(paot_dup(c, c->src + e->start + 2, e->len - 2));
    static const char form[] = "the type must look like \"#: (int32, Array[int32]) -> int32\"";
    if (w->m->def->receiver) no(w, "only instance methods are supported");
    if (ps && (ps->optionals.size || ps->rest || ps->posts.size || ps->keywords.size || ps->keyword_rest || ps->block))
        no(w, "only plain parameters are supported");
    size_t want = ps ? ps->requireds.size : 0;
    f->params = paot_new(c, want * sizeof *f->params);
    if (*p++ != '(') no(w, form);
    p = skip(p);
    while (*p != ')') {
        if (f->nparams == (int32_t)want || f->nparams == 255) no(w, "the type has more parameters than the method");
        const pm_node_t *q = ps->requireds.nodes[f->nparams];
        if (!PM_NODE_TYPE_P(q, PM_REQUIRED_PARAMETER_NODE)) no(w, "only plain parameters are supported");
        int t = sig_type(w, &p);
        if (t == PAOT_VOID) no(w, "a parameter cannot be void");
        if (*p == ',') p++;
        else if (*p != ')') no(w, form);
        local *v = find_local(w, ((const pm_required_parameter_node_t *)q)->name);
        paot_param *a = &f->params[f->nparams];
        a->name = v->name;
        a->type = (uint8_t)t;
        a->reg = a->aref = -1;
        v->type = (int8_t)t;
        v->is_param = 1;
        if (t >= PAOT_AI32) a->aref = v->aref = aref_of(w, AR_PARAM, f->nparams, t, v->name);
        else a->reg = v->reg = new_reg(w, t, v->name);
        set_seen(w, v);
        f->nparams++;
    }
    if (f->nparams != (int32_t)want) no(w, "the type has fewer parameters than the method");
    p = skip(p + 1);
    if (p[0] != '-' || p[1] != '>') no(w, form);
    p += 2;
    int t = sig_type(w, &p);
    if (*p) no(w, form);
    if (t >= PAOT_AI32 && t != PAOT_VOID) no(w, "an array or a String cannot be returned");
    f->ret = (uint8_t)t;
}

/* What the binding must load and store: this function's own and its callees' */
static void uses(low *w)
{
    paot_func *f = w->f;
    const paot_unit *u = w->c->u;
    f->nivar_use = u->classes.v[f->cls].ivars.n;
    f->ivar_use = paot_new(w->c, (size_t)f->nivar_use);
    for (int32_t i = 0; i < f->shadows.n; i++)
        f->ivar_use[f->shadows.v[i].slot] |= (uint8_t)(PAOT_V_READ | (f->shadows.v[i].written ? PAOT_V_WRITE : 0));
    for (int32_t i = 0; i < f->ins.n; i++) {
        if (f->ins.v[i].op != IR_CALL) continue;
        const paot_func *g = u->funcs[f->ins.v[i].x];
        for (int32_t j = 0; j < g->nivar_use; j++) f->ivar_use[j] |= g->ivar_use[j];
    }
    for (int32_t i = 0; i < f->arefs.n; i++) {
        const paot_aref *a = &f->arefs.v[i];
        if (a->kind == AR_IVAR) f->ivar_use[a->index] |= (uint8_t)(PAOT_V_READ | (a->written ? PAOT_V_WRITE : 0));
        if (a->kind == AR_PARAM) f->params[a->index].written = a->written;
    }
}

/* Take out what cannot be reached, and the labels nothing jumps to */
static void drop_dead(low *w)
{
    paot_func *f = w->f;
    int32_t n = f->ins.n, top = 0;
    int32_t *at = paot_new(w->c, (size_t)f->nlabels * sizeof *at);
    int32_t *todo = paot_new(w->c, ((size_t)f->nlabels + 1) * sizeof *todo);
    uint8_t *used = paot_new(w->c, (size_t)f->nlabels);
    uint8_t *live = paot_new(w->c, (size_t)n);
    for (int32_t i = 0; i < n; i++)
        if (f->ins.v[i].op == IR_LABEL) at[f->ins.v[i].x] = i;
    todo[top++] = 0;
    while (top > 0) {
        for (int32_t i = todo[--top]; i < n && !live[i]; i++) {
            const paot_ins *k = &f->ins.v[i];
            live[i] = 1;
            if ((k->op == IR_JMP || k->op == IR_BRT || k->op == IR_BRF) && !used[k->x]) {
                used[k->x] = 1;
                todo[top++] = at[k->x];
            }
            if (k->op == IR_JMP || k->op == IR_RET) break;
        }
    }
    f->ins.n = 0;
    for (int32_t i = 0; i < n; i++)
        if (live[i] && (f->ins.v[i].op != IR_LABEL || used[f->ins.v[i].x])) f->ins.v[f->ins.n++] = f->ins.v[i];
}

paot_func *paot_lower(paot_comp *c, paot_mdef *m)
{
    low *w = paot_new(c, sizeof *w);
    paot_func *f = paot_new(c, sizeof *f);
    w->c = c;
    w->m = m;
    w->f = f;
    w->line = m->line;
    f->name = m->name;
    f->full = m->full;
    f->cls = m->cls;
    f->line = m->line;
    if (m->twice) no(w, "the method is defined more than once in this file");
    const pm_constant_id_list_t *ids = &m->def->locals;
    for (size_t i = 0; i < ids->size; i++) {
        local *v = PUSH(c, w->locals);
        v->id = ids->ids[i];
        v->name = paot_id(c, v->id);
        v->type = v->declared = -1;
        v->reg = v->aref = -1;
    }
    w->seen_n = (ids->size + 7) / 8 + 1;
    w->seen = paot_new(c, w->seen_n);
    signature(w);
    const pm_node_t *body = m->def->body;
    if (body) {
        scan s = { w, 0 };
        look_at(body, &s);
        int32_t last = paot_last_line(c, &m->def->base);
        for (int32_t i = 0; i < c->comments.n; i++) {
            const paot_comment *e = &c->comments.v[i];
            if (e->kind != CM_TYPE || e->claimed || e->line < m->line || e->line > last) continue;
            w->line = e->line;
            no(w, "\"#: type\" goes at the end of a line that assigns a local variable");
        }
        if (PM_NODE_TYPE_P(body, PM_BEGIN_NODE)) no(w, "rescue and ensure are not supported");
    }
    w->line = m->line;
    if (f->ret == PAOT_VOID) {
        if (body) stmt(w, body);
        put(w, IR_RET, -1, 0, 0);
    } else {
        tail(w, body);
    }
    drop_dead(w);
    uses(w);
    return f;
}
