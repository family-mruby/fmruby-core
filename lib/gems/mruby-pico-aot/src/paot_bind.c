/* Attaching a unit, and the call of a native method from mruby. */
#include <string.h>

#include "paot_bind_int.h"
#include <mruby/internal.h>

_Static_assert(sizeof(mrb_value) == sizeof(paot_val) && offsetof(mrb_value, tt) == offsetof(paot_val, tt) &&
               sizeof(mrb_int) == 8 && sizeof(mrb_float) == 8, "MRB_NO_BOXING and MRB_INT64");
_Static_assert(PAOT_TT_FALSE == (int)MRB_TT_FALSE && PAOT_TT_TRUE == (int)MRB_TT_TRUE &&
               PAOT_TT_FLOAT == (int)MRB_TT_FLOAT && PAOT_TT_INTEGER == (int)MRB_TT_INTEGER, "the types");

/* ---- the call ------------------------------------------------------------ */

struct RClass *paot_exception(mrb_state *mrb, paot_err e)
{
    switch (e) {
    case PAOT_E_RANGE: case PAOT_E_WIDE: return E_RANGE_ERROR;
    case PAOT_E_ZERO: return E_ZERODIV_ERROR;
    case PAOT_E_INDEX: return E_INDEX_ERROR;
    case PAOT_E_NAN: return mrb_exc_get(mrb, "FloatDomainError");
    case PAOT_E_DOMAIN:
        if (mrb_class_defined(mrb, "Math")) {
            struct RClass *m = mrb_module_get(mrb, "Math");
            if (mrb_class_defined_under(mrb, m, "DomainError")) return mrb_class_get_under(mrb, m, "DomainError");
        }
        return E_ARGUMENT_ERROR;     /* what Math::DomainError is */
    default: return E_TYPE_ERROR;
    }
}

/* The ways out by an exception are functions of their own: their frames are
 * not part of a call that ends well. */
static __attribute__((noinline, noreturn)) void raise_text(mrb_state *mrb, struct RClass *c, const char *text)
{
    mrb_exc_raise(mrb, mrb_exc_new_str(mrb, c, mrb_str_new_cstr(mrb, text)));
}

static __attribute__((noinline, noreturn)) void
refuse_value(mrb_state *mrb, const paot_bound *b, const paot_var *var, int where, mrb_value v, paot_err e)
{
    char name[80];
    paot_text n = { name, 0, sizeof name };
    paot_puts(&n, b->k->d->name);
    paot_puts(&n, "#");
    paot_puts(&n, b->d->name);
    char *text = b->u->text;
    if (e == PAOT_E_RANGE) {
        const paot_site s = { name, var->name, 0, PAOT_E_RANGE, var->type, (uint8_t)where };
        const paot_unit_desc u = { NULL, &s, 0, 0 };
        b->u->ctx.value = paot_vals(&v)->v.i;
        paot_message(&u, 0, &b->u->ctx, text, sizeof b->u->text);
    } else {
        paot_text t = { text, 0, sizeof b->u->text };
        paot_puts(&t, name);
        paot_puts(&t, ": ");
        paot_puts(&t, var->name);
        paot_puts(&t, " is not ");
        paot_puts(&t, paot_type_name((paot_type)var->type));
        paot_puts(&t, " (");
        paot_puts(&t, mrb_nil_p(v) ? "nil" : mrb_obj_classname(mrb, v));
        paot_puts(&t, ")");
    }
    raise_text(mrb, paot_exception(mrb, e), text);
}

static __attribute__((noinline, noreturn)) void fail(mrb_state *mrb, const paot_state *u, int32_t site)
{
    char *text = (char *)u->text;
    paot_message(u->d, site, &u->ctx, text, sizeof u->text);
    raise_text(mrb, paot_exception(mrb, (paot_err)u->d->sites[site].err), text);
}

static inline void check(mrb_state *mrb, const paot_bound *b, paot_slot *s, const paot_var *var,
                         int where, bool write, mrb_value v)
{
    if (var->type < PAOT_AI32) {
        paot_err e = paot_load(s, paot_vals(&v), (paot_type)var->type);
        if (PAOT_UNLIKELY(e)) refuse_value(mrb, b, var, where, v, e);
        return;
    }
    if (PAOT_UNLIKELY(mrb_type(v) != (var->type == PAOT_STR ? MRB_TT_STRING : MRB_TT_ARRAY)))
        refuse_value(mrb, b, var, where, v, PAOT_E_TYPE);
    if (write) mrb_check_frozen(mrb, mrb_ptr(v));
}

static inline void unshare(mrb_state *mrb, mrb_value v)
{
    if (mrb_type(v) == MRB_TT_ARRAY) mrb_ary_modify(mrb, mrb_ary_ptr(v));
    else mrb_str_modify(mrb, mrb_str_ptr(v));
}

static inline void point(paot_slot *s, mrb_value v)
{
    if (mrb_type(v) == MRB_TT_ARRAY) {
        s->b.p = RARRAY_PTR(v);
        s->b.len = (int32_t)RARRAY_LEN(v);
    } else {
        s->b.p = RSTRING_PTR(v);
        s->b.len = (int32_t)RSTRING_LEN(v);
    }
}

static mrb_value call(mrb_state *mrb, mrb_value self)
{
    paot_bound *b = (paot_bound *)mrb_cptr(mrb_proc_cfunc_env_get(mrb, 0));
    paot_state *u = b->u;
    const paot_method_desc *d = b->d;
    const paot_var *ivars = b->k->d->ivars;
    mrb_int argc = mrb_get_argc(mrb);
    if (PAOT_UNLIKELY(argc != d->nparams || mrb->c->ci->kw))
        mrb_argnum_error(mrb, argc + (mrb->c->ci->kw != 0), d->nparams, d->nparams);
    const mrb_value *argv = mrb_get_argv(mrb);
    paot_slot *iv = u->ctx.iv, *args = u->args;

    /* 1: every value is what it was declared to be, nothing written is frozen */
    for (int32_t i = 0; i < argc; i++)
        check(mrb, b, &args[i], &d->params[i], PAOT_W_PARAM, d->params[i].use & PAOT_V_WRITE, argv[i]);
    for (int32_t j = 0; j < b->nused; j++) {
        int i = b->used[j];
        mrb_value v = mrb_iv_get(mrb, self, b->k->iv[i]);
        u->ivv[i] = v;
        check(mrb, b, &iv[i], &ivars[i], PAOT_W_IVAR, d->ivar_use[i] & PAOT_V_WRITE, v);
        u->old[i] = iv[i];
    }
    if (b->writes_iv) mrb_check_frozen(mrb, mrb_ptr(self));

    if (PAOT_UNLIKELY(u->port.verify)) {
        mrb_value r;
        if (paot_verify(mrb, b, self, argv, &r)) return r;
    }

    /* 2: un-share all that is written, and only then take pointers */
    for (int32_t i = 0; i < argc; i++)
        if (d->params[i].type >= PAOT_AI32 && (d->params[i].use & PAOT_V_WRITE)) unshare(mrb, argv[i]);
    for (int32_t j = 0; j < b->nused; j++) {
        int i = b->used[j];
        if (ivars[i].type >= PAOT_AI32 && (d->ivar_use[i] & PAOT_V_WRITE)) unshare(mrb, u->ivv[i]);
    }
    for (int32_t i = 0; i < argc; i++)
        if (d->params[i].type >= PAOT_AI32) point(&args[i], argv[i]);
    for (int32_t j = 0; j < b->nused; j++)
        if (ivars[b->used[j]].type >= PAOT_AI32) point(&iv[b->used[j]], u->ivv[b->used[j]]);

    /* 3 */
    int32_t e;
    if (PAOT_UNLIKELY(u->port.count)) {
        int64_t t = u->port.now_us ? u->port.now_us() : 0;
        e = d->entry(&u->ctx, args);
        if (u->port.now_us) b->us += u->port.now_us() - t;
        b->calls++;
    } else {
        e = d->entry(&u->ctx, args);
    }
    if (PAOT_UNLIKELY(e)) {
        if (e == PAOT_STOPPED) return mrb_nil_value();
        fail(mrb, u, e);
    }
    if (b->writes_iv) {
        for (int32_t j = 0; j < b->nused; j++) {
            int i = b->used[j];
            paot_type t = (paot_type)ivars[i].type;
            if (t >= PAOT_AI32 || !(d->ivar_use[i] & PAOT_V_WRITE) || paot_slot_same(&u->old[i], &iv[i], t)) continue;
            mrb_value v;
            paot_store(paot_vals(&v), &iv[i], t);
            mrb_iv_set(mrb, self, b->k->iv[i], v);
        }
    }
    if (d->ret >= PAOT_AI32 && d->ret != PAOT_VOID) {
        int64_t i = u->ctx.ret.i;
        return i >= 0 ? argv[i] : u->ivv[-1 - i];
    }
    mrb_value r;
    paot_store(paot_vals(&r), &u->ctx.ret, (paot_type)d->ret);
    return r;
}

/* ---- putting methods in and back ----------------------------------------- */

bool paot_is_in(mrb_state *mrb, const paot_bound *b)
{
    struct RClass *c = b->k->cls;
    mrb_method_t m = mrb_method_search_vm(mrb, &c, b->mid);
    if (MRB_METHOD_UNDEF_P(m) || !MRB_METHOD_PROC_P(m)) return false;
    const struct RProc *p = MRB_METHOD_PROC(m);
    if (!MRB_PROC_CFUNC_P(p) || MRB_PROC_CFUNC(p) != call) return false;
    return mrb_cptr(MRB_PROC_ENV(p)->stack[0]) == (const void *)b;
}

void paot_put_method(mrb_state *mrb, const paot_bound *b, bool native)
{
    mrb_define_method_raw(mrb, b->k->cls, b->mid, native ? b->native : b->ruby);
}

void paot_log(paot_state *u, const char *a, const char *b, const char *c, const char *d)
{
    if (!u->port.log) return;
    char line[240];
    paot_text t = { line, 0, sizeof line };
    paot_puts(&t, a);
    paot_puts(&t, b);
    paot_puts(&t, c);
    paot_puts(&t, d);
    u->port.log(line);
}

/* "Game::Ship", or NULL */
static struct RClass *find_class(mrb_state *mrb, const char *path)
{
    struct RClass *c = mrb->object_class;
    for (;;) {
        const char *end = strstr(path, "::");
        size_t n = end ? (size_t)(end - path) : strlen(path);
        mrb_sym s = mrb_intern(mrb, path, n);
        mrb_value outer = mrb_obj_value(c);
        if (!mrb_const_defined_at(mrb, outer, s)) return NULL;
        mrb_value v = mrb_const_get(mrb, outer, s);
        if (mrb_type(v) != MRB_TT_CLASS && mrb_type(v) != MRB_TT_MODULE) return NULL;
        c = mrb_class_ptr(v);
        if (!end) return c;
        path = end + 2;
    }
}

/* NULL when it was replaced, else why not */
static const char *replace(mrb_state *mrb, paot_bound *b, mrb_value keep)
{
    struct RClass *own = b->k->cls;
    if (!own) return "the class does not exist";
    struct RClass *c = own;
    b->mid = mrb_intern_cstr(mrb, b->d->name);
    mrb_method_t m = mrb_method_search_vm(mrb, &c, b->mid);
    if (MRB_METHOD_UNDEF_P(m)) return "the class has no such method";
    MRB_CLASS_ORIGIN(own);
    if (c != own) return "the method is not the class's own";
    if (MRB_METHOD_CFUNC_P(m)) return "the method is not Ruby";
    if (mrb_proc_arity(MRB_METHOD_PROC(m)) != b->d->nparams) return "it takes another number of arguments";
    mrb_value env[2] = { mrb_cptr_value(mrb, b), mrb_obj_value((void *)MRB_METHOD_PROC(m)) };
    b->ruby = m;
    MRB_METHOD_FROM_PROC(b->native, mrb_proc_new_cfunc_with_env(mrb, call, 2, env));
    MRB_METHOD_SET_VISIBILITY(b->native, MRB_METHOD_VISIBILITY(m));
    mrb_ary_push(mrb, keep, mrb_obj_value((void *)MRB_METHOD_PROC(b->native)));
    paot_put_method(mrb, b, true);
    b->in = true;
    return NULL;
}

static void state_free(mrb_state *mrb, void *p)
{
    paot_state *u = p;
    if (!u) return;
    mrb_free(mrb, u->code);
    mrb_free(mrb, u);
}

static const struct mrb_data_type state_type = { "PicoAOT", state_free };

/* ---- PicoAOT ------------------------------------------------------------- */

#define UNITS mrb_intern_lit(mrb, "__paot_units__")

static mrb_value units(mrb_state *mrb) { return mrb_iv_get(mrb, mrb_obj_value(mrb->object_class), UNITS); }

/* PicoAOT.stats -> [["Ship#step", calls, microseconds], ...], those called
 * while counting */
static mrb_value m_stats(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value r = mrb_ary_new(mrb), us = units(mrb);
    for (mrb_int i = 0; i < RARRAY_LEN(us); i++) {
        paot_state *u = DATA_PTR(RARRAY_PTR(us)[i]);
        for (int32_t j = 0; j < u->nbounds; j++) {
            const paot_bound *b = &u->bounds[j];
            if (!b->calls) continue;
            int ai = mrb_gc_arena_save(mrb);
            mrb_value name = mrb_str_new_cstr(mrb, b->k->d->name);
            mrb_str_cat_lit(mrb, name, "#");
            mrb_str_cat_cstr(mrb, name, b->d->name);
            mrb_value v[3] = { name, mrb_int_value(mrb, b->calls), mrb_int_value(mrb, b->us) };
            mrb_ary_push(mrb, r, mrb_ary_new_from_values(mrb, 3, v));
            mrb_gc_arena_restore(mrb, ai);
        }
    }
    return r;
}

/* PicoAOT.count(on): start counting from 0, or stop (stats stay readable) */
static mrb_value m_count(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_bool on;
    mrb_get_args(mrb, "b", &on);
    mrb_value us = units(mrb);
    for (mrb_int i = 0; i < RARRAY_LEN(us); i++) {
        paot_state *u = DATA_PTR(RARRAY_PTR(us)[i]);
        u->port.count = on;
        for (int32_t j = 0; on && j < u->nbounds; j++) u->bounds[j].calls = 0, u->bounds[j].us = 0;
    }
    return mrb_nil_value();
}

/* PicoAOT.verify(on): run both and compare */
static mrb_value m_verify(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_bool on;
    mrb_get_args(mrb, "b", &on);
    mrb_value us = units(mrb);
    for (mrb_int i = 0; i < RARRAY_LEN(us); i++) ((paot_state *)DATA_PTR(RARRAY_PTR(us)[i]))->port.verify = on;
    return mrb_nil_value();
}

/* ---- attaching ----------------------------------------------------------- */

static const volatile uint8_t never;

static void *take(uint8_t **p, size_t n)
{
    void *r = *p;
    *p += (n + 7) & ~(size_t)7;
    return r;
}

/* One block: the state, and all it points to but the code */
static paot_state *state_new(mrb_state *mrb, const paot_unit_desc *d)
{
    size_t n = sizeof(paot_state) + (size_t)d->nclasses * sizeof(paot_class) + 64;
    int32_t bounds = 0, args = 0, ivs = 0;
    for (int32_t i = 0; i < d->nclasses; i++) {
        const paot_class_desc *k = &d->classes[i];
        bounds += k->nmethods;
        if (k->nivars > ivs) ivs = k->nivars;
        n += (size_t)k->nivars * sizeof(mrb_sym) + 8;
        for (int32_t j = 0; j < k->nmethods; j++) {
            if (k->methods[j].nparams > args) args = k->methods[j].nparams;
            n += (size_t)k->nivars * sizeof(uint16_t) + 8;
        }
    }
    n += (size_t)bounds * sizeof(paot_bound) + (size_t)(args + 2 * ivs) * sizeof(paot_slot) + (size_t)ivs * sizeof(mrb_value);
    uint8_t *p = mrb_calloc(mrb, 1, n);
    paot_state *u = take(&p, sizeof *u);
    u->d = d;
    u->nbounds = bounds;
    u->classes = take(&p, (size_t)d->nclasses * sizeof(paot_class));
    u->bounds = take(&p, (size_t)bounds * sizeof(paot_bound));
    u->args = take(&p, (size_t)args * sizeof(paot_slot));
    u->ctx.iv = take(&p, (size_t)ivs * sizeof(paot_slot));
    u->old = take(&p, (size_t)ivs * sizeof(paot_slot));
    u->ivv = take(&p, (size_t)ivs * sizeof(mrb_value));
    paot_bound *b = u->bounds;
    for (int32_t i = 0; i < d->nclasses; i++) {
        const paot_class_desc *k = &d->classes[i];
        u->classes[i].d = k;
        u->classes[i].iv = take(&p, (size_t)k->nivars * sizeof(mrb_sym));
        for (int32_t j = 0; j < k->nmethods; j++, b++) {
            b->u = u;
            b->k = &u->classes[i];
            b->d = &k->methods[j];
            b->used = take(&p, (size_t)k->nivars * sizeof(uint16_t));
            for (int32_t v = 0; v < k->nivars; v++) {
                if (!b->d->ivar_use[v]) continue;
                b->used[b->nused++] = (uint16_t)v;
                if (k->ivars[v].type < PAOT_AI32 && (b->d->ivar_use[v] & PAOT_V_WRITE)) b->writes_iv = true;
            }
        }
    }
    return u;
}

int paot_attach_code(mrb_state *mrb, const paot_unit_desc *unit, const paot_port *port, void *code)
{
    int ai = mrb_gc_arena_save(mrb);
    mrb_value us = units(mrb);
    if (mrb_nil_p(us)) {
        us = mrb_ary_new(mrb);
        mrb_iv_set(mrb, mrb_obj_value(mrb->object_class), UNITS, us);
        struct RClass *m = mrb_define_module(mrb, "PicoAOT");
        mrb_define_module_function(mrb, m, "stats", m_stats, MRB_ARGS_NONE());
        mrb_define_module_function(mrb, m, "count", m_count, MRB_ARGS_REQ(1));
        mrb_define_module_function(mrb, m, "verify", m_verify, MRB_ARGS_REQ(1));
    }
    /* From here on the state is freed by the GC, that is with the VM: the list
     * holds it, whatever becomes of the methods. */
    struct RData *data = mrb_data_object_alloc(mrb, mrb->object_class, NULL, &state_type);
    paot_state *u = state_new(mrb, unit);
    data->data = u;
    u->code = code;
    u->port = *port;
    u->ctx.fns = paot_functions();
    u->ctx.stop = port->stop ? port->stop : &never;
    mrb_ary_push(mrb, us, mrb_obj_value(data));
    /* the native procs, for while verifying has them out of the class */
    mrb_value keep = mrb_ary_new(mrb);
    mrb_iv_set(mrb, mrb_obj_value(data), mrb_intern_lit(mrb, "@methods"), keep);

    for (int32_t i = 0; i < unit->nclasses; i++) {
        paot_class *k = &u->classes[i];
        k->cls = find_class(mrb, k->d->name);
        for (int32_t j = 0; j < k->d->nivars; j++) k->iv[j] = mrb_intern_cstr(mrb, k->d->ivars[j].name);
    }
    int n = 0;
    for (int32_t i = 0; i < u->nbounds; i++) {
        int each = mrb_gc_arena_save(mrb);
        const char *why = replace(mrb, &u->bounds[i], keep);
        mrb_gc_arena_restore(mrb, each);
        if (!why) {
            n++;
            continue;
        }
        char name[120];
        paot_text t = { name, 0, sizeof name };
        paot_puts(&t, u->bounds[i].k->d->name);
        paot_puts(&t, "#");
        paot_puts(&t, u->bounds[i].d->name);
        paot_log(u, name, " stays Ruby: ", why, "");
    }
    mrb_gc_arena_restore(mrb, ai);
    return n;
}

int paot_attach(mrb_state *mrb, const paot_unit_desc *unit, const paot_port *port)
{
    return paot_attach_code(mrb, unit, port, NULL);
}
