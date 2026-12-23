/*
 * Running both and comparing: the native method on copies of what it writes,
 * then the Ruby method on the real things, whose result the caller gets. A
 * method that differs is logged once and is Ruby from then on.
 *
 * Integers, booleans and bytes must be equal. A float32 result may be off by
 * the rounding of single precision: |native - Ruby| <= L / 65536, where L is
 * the largest magnitude among the floats that went in or came out. One
 * rounding is L / 2^24 at most, so this allows 256 of them in a row; a sum
 * that cancels is judged by the size of what was added, not of what is left.
 *
 * Ruby is called from C here, which takes a VM's frame of C stack.
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "paot_bind_int.h"

typedef struct {
    void *obj;                   /* RArray or RString */
    void *copy;                  /* of its elements; NULL: only read, not copied */
    int32_t len;
    bool str;
    uint8_t elem;                /* paot_type of the array */
} buffer;

typedef struct {
    paot_state *u;
    paot_bound *b;
    mrb_value self;
    const mrb_value *argv;
    double largest;
    int32_t err;                 /* of the native method */
    paot_err kind;
    paot_slot ret;
    paot_slot *iv;               /* after the native method */
    buffer *bufs;
    int32_t nbufs;
    char text[200];              /* the native exception */
    char where[80], what[96];    /* the difference */
} record;

static const paot_var *ivar(const paot_bound *b, int32_t j) { return &b->k->d->ivars[b->used[j]]; }

static void grow(record *r, double x)
{
    x = fabs(x);
    if (x > r->largest && !isinf(x)) r->largest = x;
}

static bool near(const record *r, double native, double ruby)
{
    if (isnan(native) || isnan(ruby)) return isnan(native) && isnan(ruby);
    if (native == ruby || native == (double)(float)ruby) return true;
    return !isinf(native) && !isinf(ruby) && fabs(native - ruby) <= r->largest / 65536;
}

static void show(char *s, size_t n, const paot_val *v)
{
    if (v->tt == PAOT_TT_INTEGER) snprintf(s, n, "%lld", (long long)v->v.i);
    else if (v->tt == PAOT_TT_FLOAT) snprintf(s, n, "%.9g", v->v.f);
    else if (v->tt == PAOT_TT_TRUE) snprintf(s, n, "true");
    else if (v->tt == PAOT_TT_FALSE) snprintf(s, n, v->v.i ? "false" : "nil");
    else snprintf(s, n, "another object");
}

/* A native value against Ruby's. Notes the first difference. */
static bool differs(record *r, const paot_val *n, const paot_val *y, const char *name, int32_t index)
{
    bool same;
    bool num = (n->tt == PAOT_TT_FLOAT || n->tt == PAOT_TT_INTEGER) && (y->tt == PAOT_TT_FLOAT || y->tt == PAOT_TT_INTEGER);
    if (num && (n->tt == PAOT_TT_FLOAT || y->tt == PAOT_TT_FLOAT))
        same = near(r, n->tt == PAOT_TT_FLOAT ? n->v.f : (double)n->v.i, y->tt == PAOT_TT_FLOAT ? y->v.f : (double)y->v.i);
    else if (n->tt == PAOT_TT_TRUE) same = y->tt == PAOT_TT_TRUE;
    else same = n->tt == y->tt && n->v.i == y->v.i;
    if (same) return false;
    char a[32], b[32];
    show(a, sizeof a, n);
    show(b, sizeof b, y);
    if (index >= 0) snprintf(r->where, sizeof r->where, "%.60s[%ld]", name, (long)index);
    else snprintf(r->where, sizeof r->where, "%.60s", name);
    snprintf(r->what, sizeof r->what, ": native %s, Ruby %s", a, b);
    return true;
}

/* The k-th array or String of the call: its value, slot, declaration. The
 * parameters come first. */
static bool object(const record *r, int32_t k, mrb_value *v, paot_slot **s, const paot_var **var, bool *write)
{
    const paot_bound *b = r->b;
    int32_t n = b->d->nparams;
    if (k < n) {
        *var = &b->d->params[k];
        *v = r->argv[k];
        *s = &r->u->args[k];
        *write = b->d->params[k].use & PAOT_V_WRITE;
    } else {
        int i = b->used[k - n];
        *var = ivar(b, k - n);
        *v = r->u->ivv[i];
        *s = &r->u->ctx.iv[i];
        *write = b->d->ivar_use[i] & PAOT_V_WRITE;
    }
    return (*var)->type >= PAOT_AI32;
}

static size_t bytes_of(mrb_value v)
{
    return mrb_type(v) == MRB_TT_STRING ? (size_t)RSTRING_LEN(v) : (size_t)RARRAY_LEN(v) * sizeof(paot_val);
}

static buffer *find(record *r, void *obj)
{
    for (int32_t i = 0; i < r->nbufs; i++) if (r->bufs[i].obj == obj) return &r->bufs[i];
    return NULL;
}

static record *copy_all(mrb_state *mrb, paot_bound *b, mrb_value self, const mrb_value *argv)
{
    paot_state *u = b->u;
    record t = { .u = u, .b = b, .self = self, .argv = argv };
    int32_t n = b->d->nparams + b->nused;
    size_t size = sizeof(record) + (size_t)n * sizeof(buffer) + (size_t)b->k->d->nivars * sizeof(paot_slot) + 16;
    mrb_value v;
    paot_slot *s;
    const paot_var *var;
    bool write;
    for (int32_t k = 0; k < n; k++)
        if (object(&t, k, &v, &s, &var, &write) && write) size += bytes_of(v) + 16;
    uint8_t *p = mrb_malloc_simple(mrb, size);
    if (!p) return NULL;
    record *r = (record *)(void *)p;
    *r = t;
    p += (sizeof(record) + 7) & ~(size_t)7;
    r->iv = (paot_slot *)(void *)p;
    p += (size_t)b->k->d->nivars * sizeof(paot_slot);
    r->bufs = (buffer *)(void *)p;
    p += ((size_t)n * sizeof(buffer) + 7) & ~(size_t)7;
    /* the written ones first: a variable that only reads may name one too */
    for (int32_t k = 0; k < n; k++) {
        if (!object(r, k, &v, &s, &var, &write) || !write || find(r, mrb_ptr(v))) continue;
        bool str = mrb_type(v) == MRB_TT_STRING;
        buffer *q = &r->bufs[r->nbufs++];
        *q = (buffer){ mrb_ptr(v), p, str ? (int32_t)RSTRING_LEN(v) : (int32_t)RARRAY_LEN(v), str, var->type };
        memcpy(p, str ? (void *)RSTRING_PTR(v) : (void *)RARRAY_PTR(v), bytes_of(v));
        p += (bytes_of(v) + 7) & ~(size_t)7;
    }
    for (int32_t k = 0; k < n; k++) {
        if (!object(r, k, &v, &s, &var, &write)) {
            if (var->type == PAOT_F32) grow(r, s->f);
            continue;
        }
        buffer *q = find(r, mrb_ptr(v));
        bool str = mrb_type(v) == MRB_TT_STRING;
        s->b.p = q ? q->copy : str ? (void *)RSTRING_PTR(v) : (void *)RARRAY_PTR(v);
        s->b.len = str ? (int32_t)RSTRING_LEN(v) : (int32_t)RARRAY_LEN(v);
        if (var->type != PAOT_AF32) continue;
        const paot_val *e = s->b.p;
        for (int32_t i = 0; i < s->b.len; i++)
            grow(r, e[i].tt == PAOT_TT_FLOAT ? e[i].v.f : e[i].tt == PAOT_TT_INTEGER ? (double)e[i].v.i : 0);
    }
    return r;
}

static mrb_value run_ruby(mrb_state *mrb, void *p)
{
    record *r = p;
    const paot_bound *b = r->b;
    return mrb_yield_with_class(mrb, mrb_obj_value((void *)MRB_METHOD_PROC(b->ruby)), b->d->nparams, r->argv, r->self, b->k->cls);
}

/* Is Ruby's outcome another one? */
static bool compare(mrb_state *mrb, record *r, mrb_value y, bool raised)
{
    const paot_bound *b = r->b;
    if (r->err || raised) {
        if (r->err && raised && mrb_obj_is_kind_of(mrb, y, paot_exception(mrb, r->kind))) return false;
        snprintf(r->where, sizeof r->where, "%s", r->err ? "native raised, Ruby " : "native ended, Ruby raised ");
        snprintf(r->what, sizeof r->what, "%.80s", !raised ? "did not" : mrb_obj_classname(mrb, y));
        return true;
    }
    for (int32_t i = 0; i < r->nbufs; i++) {
        const buffer *q = &r->bufs[i];
        if (q->elem != PAOT_AF32) continue;
        const paot_val *e = q->copy;
        for (int32_t j = 0; j < q->len; j++) if (e[j].tt == PAOT_TT_FLOAT) grow(r, e[j].v.f);
    }
    for (int32_t j = 0; j < b->nused; j++) if (ivar(b, j)->type == PAOT_F32) grow(r, r->iv[b->used[j]].f);
    if (b->d->ret == PAOT_F32) grow(r, r->ret.f);

    paot_val n;
    if (b->d->ret < PAOT_AI32) {
        paot_store(&n, &r->ret, (paot_type)b->d->ret);
        if (differs(r, &n, paot_vals(&y), "the result", -1)) return true;
    } else if (b->d->ret != PAOT_VOID) {
        mrb_value o = r->ret.i >= 0 ? r->argv[r->ret.i] : r->u->ivv[-1 - r->ret.i];
        if (!mrb_obj_eq(mrb, o, y)) {
            snprintf(r->where, sizeof r->where, "the result");
            snprintf(r->what, sizeof r->what, ": another object");
            return true;
        }
    }
    for (int32_t j = 0; j < b->nused; j++) {
        int i = b->used[j];
        const paot_var *var = ivar(b, j);
        if (var->type >= PAOT_AI32 || !(b->d->ivar_use[i] & PAOT_V_WRITE)) continue;
        paot_store(&n, &r->iv[i], (paot_type)var->type);
        mrb_value v = mrb_iv_get(mrb, r->self, b->k->iv[i]);
        if (differs(r, &n, paot_vals(&v), var->name, -1)) return true;
    }
    int32_t all = b->d->nparams + b->nused;
    for (int32_t k = 0; k < all; k++) {
        mrb_value v;
        paot_slot *s;
        const paot_var *var;
        bool write;
        if (!object(r, k, &v, &s, &var, &write) || !write) continue;
        const buffer *q = find(r, mrb_ptr(v));
        mrb_int len = q->str ? RSTRING_LEN(v) : RARRAY_LEN(v);
        if (len != q->len) {
            snprintf(r->where, sizeof r->where, "%.60s", var->name);
            snprintf(r->what, sizeof r->what, ": Ruby made it %ld long", (long)len);
            return true;
        }
        for (int32_t i = 0; i < q->len; i++) {
            paot_val a, c;
            if (q->str) {
                a = c = (paot_val){ .tt = PAOT_TT_INTEGER };
                a.v.i = ((uint8_t *)q->copy)[i];
                c.v.i = (uint8_t)RSTRING_PTR(v)[i];
            } else {
                a = ((paot_val *)q->copy)[i];
                c = ((paot_val *)(void *)RARRAY_PTR(v))[i];
            }
            if (differs(r, &a, &c, var->name, i)) return true;
        }
    }
    return false;
}

bool paot_verify(mrb_state *mrb, paot_bound *b, mrb_value self, const mrb_value *argv, mrb_value *result)
{
    paot_state *u = b->u;
    record *r = copy_all(mrb, b, self, argv);
    if (!r) {
        paot_log(u, b->k->d->name, "#", b->d->name, ": no memory to verify this call");
        return false;
    }
    r->err = b->d->entry(&u->ctx, u->args);
    b->calls++;
    if (r->err == PAOT_STOPPED) {
        mrb_free(mrb, r);
        *result = mrb_nil_value();
        return true;
    }
    if (r->err > 0) {
        r->kind = (paot_err)u->d->sites[r->err].err;
        paot_message(u->d, r->err, &u->ctx, r->text, sizeof r->text);
    }
    r->ret = u->ctx.ret;
    memcpy(r->iv, u->ctx.iv, (size_t)b->k->d->nivars * sizeof(paot_slot));
    /* What the native method was given as an ivar must not move meanwhile:
     * u->ivv is used by nothing but native calls, and there are none below. */

    /* All of the unit is Ruby while Ruby runs, so that it is Ruby's answer
     * and there is one VM on the C stack, not one per call inside. */
    for (int32_t i = 0; i < u->nbounds; i++) {
        paot_bound *o = &u->bounds[i];
        if (!o->in) continue;
        if (paot_is_in(mrb, o)) paot_put_method(mrb, o, false);
        else o->in = false;      /* the program has defined it anew */
    }
    mrb_bool raised = FALSE;
    mrb_value y = mrb_protect_error(mrb, run_ruby, r, &raised);
    int ai = mrb_gc_arena_save(mrb);
    mrb_gc_protect(mrb, y);
    if (compare(mrb, r, y, raised)) {
        b->in = false;
        char head[120];
        snprintf(head, sizeof head, "%.60s#%.50s: ", b->k->d->name, b->d->name);
        paot_log(u, "verify: ", head, r->where, r->what);
        if (r->err > 0) paot_log(u, "verify: ", r->text, "", "");
    }
    for (int32_t i = 0; i < u->nbounds; i++) {
        paot_bound *o = &u->bounds[i];
        struct RClass *c = o->k->cls;
        if (!o->in) continue;
        mrb_method_t m = mrb_method_search_vm(mrb, &c, o->mid);
        if (!MRB_METHOD_UNDEF_P(m) && MRB_METHOD_PROC_P(m) && MRB_METHOD_PROC(m) == MRB_METHOD_PROC(o->ruby))
            paot_put_method(mrb, o, true);
        else o->in = false;
    }
    mrb_gc_arena_restore(mrb, ai);
    mrb_free(mrb, r);
    if (raised) mrb_exc_raise(mrb, y);
    *result = y;
    return true;
}
