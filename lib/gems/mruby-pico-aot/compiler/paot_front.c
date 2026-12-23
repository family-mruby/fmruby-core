/* From source to a unit: comments, classes, constants, and the order in which
 * the methods are compiled. */
#include "paot_int.h"

static bool blank(uint8_t ch) { return ch == ' ' || ch == '\t' || ch == '\r'; }

/* ---- comments ------------------------------------------------------------ */

static paot_ckind comment_kind(const uint8_t *s, size_t n)
{
    size_t i = 1;
    if (n > 1 && s[1] == ':') return CM_TYPE;
    while (i < n && blank(s[i])) i++;
    if (n - i >= 7 && memcmp(s + i, "@native", 7) == 0) return CM_NATIVE;
    if (n - i >= 6 && memcmp(s + i, "@rbs @", 6) == 0) return CM_RBS;
    return CM_OTHER;
}

static void read_comments(paot_comp *c)
{
    for (const pm_comment_t *m = pm_parser_comments_first(c->parser); m; m = pm_comment_next(m)) {
        if (pm_comment_type(m) != PM_COMMENT_INLINE) continue;
        pm_location_t loc = pm_comment_location(m);
        paot_ckind k = comment_kind(c->src + loc.start, loc.length);
        if (k == CM_OTHER) continue;
        paot_comment *e = PUSH(c, c->comments);
        e->start = loc.start;
        e->len = loc.length;
        while (e->len > 1 && blank(c->src[e->start + e->len - 1])) e->len--;
        e->line = paot_line_at(c, loc.start);
        e->kind = (uint8_t)k;
        uint32_t p = loc.start;
        while (p > 0 && blank(c->src[p - 1])) p--;
        e->alone = p == 0 || c->src[p - 1] == '\n';
    }
}

static int32_t comment_on(paot_comp *c, int32_t line, paot_ckind k)
{
    for (int32_t i = 0; i < c->comments.n; i++) {
        const paot_comment *e = &c->comments.v[i];
        if (e->line == line && e->kind == k && e->alone) return i;
    }
    return -1;
}

/* ---- classes ------------------------------------------------------------- */

static int32_t class_named(paot_comp *c, const char *name)
{
    for (int32_t i = 0; i < c->u->classes.n; i++)
        if (strcmp(c->u->classes.v[i].name, name) == 0) return i;
    PUSH(c, c->u->classes)->name = name;
    return c->u->classes.n - 1;
}

/* The "# @rbs @name: type" lines inside `whole` that no inner class took */
static void read_ivars(paot_comp *c, int32_t cls, const pm_node_t *whole)
{
    uint32_t from = whole->location.start, to = from + whole->location.length;
    for (int32_t i = 0; i < c->comments.n; i++) {
        paot_comment *e = &c->comments.v[i];
        if (e->kind != CM_RBS || e->claimed || !e->alone) continue;
        if (cls != 0 && (e->start < from || e->start >= to)) continue;
        const char *s = paot_dup(c, c->src + e->start, e->len);
        const char *at = strchr(s, '@') + 1;
        at = strchr(at, '@');
        size_t n = 1;
        while (at[n] && at[n] != ':' && !blank((uint8_t)at[n])) n++;
        const char *t = at + n;
        while (blank((uint8_t)*t)) t++;
        if (*t != ':') continue;
        t++;
        while (blank((uint8_t)*t)) t++;
        e->claimed = 1;
        paot_ivdef *d = PUSH(c, c->ivars);
        d->cls = cls;
        d->name = paot_dup(c, (const uint8_t *)at, n);
        d->text = t;
        d->line = e->line;
        d->slot = -1;
    }
}

static void add_method(paot_comp *c, int32_t scope, const pm_def_node_t *def)
{
    int32_t cls = c->scopes.v[scope].cls;
    paot_mdef m;
    memset(&m, 0, sizeof m);
    m.def = def;
    m.cls = cls;
    m.scope = scope;
    m.name = paot_id(c, def->name);
    m.full = paot_fmt(c, "%s#%s", c->u->classes.v[cls].name, m.name);
    m.line = paot_line(c, &def->base);
    m.func = -1;
    m.type_comment = comment_on(c, m.line - 1, CM_TYPE);
    int32_t mark = comment_on(c, m.line - (m.type_comment >= 0 ? 2 : 1), CM_NATIVE);
    if (mark >= 0) {
        c->comments.v[mark].claimed = 1;
        m.state = MS_WAIT;
    }
    if (m.type_comment >= 0) c->comments.v[m.type_comment].claimed = 1;
    for (int32_t i = 0; i < c->methods.n; i++) {
        paot_mdef *o = &c->methods.v[i];
        if (o->cls == cls && strcmp(o->name, m.name) == 0) o->twice = m.twice = 1;
    }
    *PUSH(c, c->methods) = m;
}

static void add_const(paot_comp *c, int32_t scope, const pm_constant_write_node_t *w)
{
    int32_t cls = c->scopes.v[scope].cls;
    const char *name = paot_id(c, w->name);
    paot_kdef *k = paot_find_const(c, cls, name);
    if (k) {
        k->value = NULL;
        return;
    }
    k = PUSH(c, c->consts);
    k->cls = cls;
    k->scope = scope;
    k->name = name;
    k->value = w->value;
    k->karray = -1;
}

static void read_body(paot_comp *c, int32_t scope, const pm_node_t *body, int depth);

static void read_class(paot_comp *c, int32_t scope, const pm_node_t *whole, const pm_node_t *path,
                       const pm_node_t *body, int depth)
{
    const char *name = paot_dup(c, c->src + path->location.start, path->location.length);
    int32_t outer = c->scopes.v[scope].cls;
    if (outer != 0) name = paot_fmt(c, "%s::%s", c->u->classes.v[outer].name, name);
    int32_t cls = class_named(c, name);
    paot_scope *s = PUSH(c, c->scopes);
    s->cls = cls;
    s->outer = outer != 0 ? scope : -1;
    read_body(c, c->scopes.n - 1, body, depth + 1);      /* inner classes take their comments first */
    read_ivars(c, cls, whole);
}

static void read_body(paot_comp *c, int32_t scope, const pm_node_t *body, int depth)
{
    if (!body || !PM_NODE_TYPE_P(body, PM_STATEMENTS_NODE) || depth > PAOT_MAX_NESTING) return;
    const pm_node_list_t *l = &((const pm_statements_node_t *)body)->body;
    for (size_t i = 0; i < l->size; i++) {
        const pm_node_t *n = l->nodes[i];
        switch (PM_NODE_TYPE(n)) {
        case PM_CLASS_NODE: {
            const pm_class_node_t *k = (const pm_class_node_t *)n;
            read_class(c, scope, n, k->constant_path, k->body, depth);
            break;
        }
        case PM_MODULE_NODE: {
            const pm_module_node_t *k = (const pm_module_node_t *)n;
            read_class(c, scope, n, k->constant_path, k->body, depth);
            break;
        }
        case PM_DEF_NODE:
            add_method(c, scope, (const pm_def_node_t *)n);
            break;
        case PM_CONSTANT_WRITE_NODE:
            add_const(c, scope, (const pm_constant_write_node_t *)n);
            break;
        default:
            break;
        }
    }
}

/* ---- constants ----------------------------------------------------------- */

paot_kdef *paot_find_const(paot_comp *c, int32_t cls, const char *name)
{
    for (int32_t i = 0; i < c->consts.n; i++) {
        paot_kdef *k = &c->consts.v[i];
        if (k->cls == cls && strcmp(k->name, name) == 0) return k;
    }
    return NULL;
}

bool paot_int_literal(const pm_integer_t *v, int64_t *out)
{
    uint64_t u = v->value;
    if (v->length > 2) return false;
    if (v->length > 0) u = v->values[0];
    if (v->length > 1) u |= (uint64_t)v->values[1] << 32;
    if (v->negative ? u > (uint64_t)1 << 63 : u > (uint64_t)INT64_MAX) return false;
    *out = (int64_t)(v->negative ? 0 - u : u);
    return true;
}

/* X.freeze is X */
static const pm_node_t *unfrozen(paot_comp *c, const pm_node_t *n)
{
    if (PM_NODE_TYPE_P(n, PM_CALL_NODE)) {
        const pm_call_node_t *k = (const pm_call_node_t *)n;
        if (k->receiver && !k->arguments && !k->block && paot_id_is(c, k->name, "freeze"))
            return k->receiver;
    }
    return n;
}

bool paot_const_is_array(const paot_kdef *k)
{
    const pm_node_t *n = k->value;
    if (n && PM_NODE_TYPE_P(n, PM_CALL_NODE) && ((const pm_call_node_t *)n)->receiver)
        n = ((const pm_call_node_t *)n)->receiver;
    return n && PM_NODE_TYPE_P(n, PM_ARRAY_NODE);
}

static _Noreturn void bad_const(paot_comp *c, const pm_node_t *n)
{
    paot_refuse(c, paot_line(c, n),
                "a constant must be made of number literals, other constants of the class, "
                "and + - * / % << >> & | ^ ~");
}

/* Integers as mruby computes them (64 bits), floats in double */
static void const_op(paot_comp *c, const pm_call_node_t *k, const paot_number *a, const paot_number *b,
                     paot_number *out)
{
    const pm_constant_t *id = pm_parser_constant(c->parser, k->name);
    const char *op = (const char *)pm_constant_start(id);
    size_t n = pm_constant_length(id);
    out->is_float = a->is_float || b->is_float;
    if (out->is_float) {
        double x = a->is_float ? a->f : (double)a->i, y = b->is_float ? b->f : (double)b->i;
        if (n != 1) bad_const(c, &k->base);
        switch (op[0]) {
        case '+': out->f = x + y; return;
        case '-': out->f = x - y; return;
        case '*': out->f = x * y; return;
        case '/': if (y == 0) break; out->f = x / y; return;
        default: break;
        }
        bad_const(c, &k->base);
    }
    int64_t x = a->i, y = b->i;
    bool wide = false;
    if (n == 2 && op[0] == '<' && op[1] == '<') wide = !paot_shift_left(x, y, &out->i);
    else if (n == 2 && op[0] == '>' && op[1] == '>') wide = !paot_shift_right(x, y, &out->i);
    else if (n == 1 && op[0] == '+') wide = __builtin_add_overflow(x, y, &out->i);
    else if (n == 1 && op[0] == '-') wide = __builtin_sub_overflow(x, y, &out->i);
    else if (n == 1 && op[0] == '*') wide = __builtin_mul_overflow(x, y, &out->i);
    else if (n == 1 && op[0] == '&') out->i = x & y;
    else if (n == 1 && op[0] == '|') out->i = x | y;
    else if (n == 1 && op[0] == '^') out->i = x ^ y;
    else if (n == 1 && (op[0] == '/' || op[0] == '%') && y != 0 && !paot_div64_wide(x, y))
        out->i = op[0] == '/' ? paot_div64(x, y) : paot_mod64(x, y);
    else bad_const(c, &k->base);
    if (wide) paot_refuse(c, paot_line(c, &k->base), "the constant needs more than 64 bits");
}

void paot_const_number(paot_comp *c, int32_t scope, const pm_node_t *n, int depth, paot_number *out)
{
    if (depth > PAOT_MAX_NESTING) paot_refuse(c, paot_line(c, n), "the constant is nested too deeply");
    memset(out, 0, sizeof *out);
    switch (PM_NODE_TYPE(n)) {
    case PM_INTEGER_NODE:
        if (!paot_int_literal(&((const pm_integer_node_t *)n)->value, &out->i))
            paot_refuse(c, paot_line(c, n), "the number does not fit 64 bits");
        return;
    case PM_FLOAT_NODE:
        out->is_float = true;
        out->f = ((const pm_float_node_t *)n)->value;
        return;
    case PM_PARENTHESES_NODE: {
        const pm_node_t *b = ((const pm_parentheses_node_t *)n)->body;
        if (!b || !PM_NODE_TYPE_P(b, PM_STATEMENTS_NODE)) break;
        const pm_node_list_t *l = &((const pm_statements_node_t *)b)->body;
        if (l->size != 1) break;
        paot_const_number(c, scope, l->nodes[0], depth + 1, out);
        return;
    }
    case PM_CONSTANT_READ_NODE: {
        const char *name = paot_id(c, ((const pm_constant_read_node_t *)n)->name);
        paot_kdef *k = paot_find_const(c, c->scopes.v[scope].cls, name);
        if (!k && c->outside) {
            if (paot_const_outside(c, scope, n, paot_line(c, n), out, NULL)) return;
            break;
        }
        if (!k || !k->value || k->busy || paot_const_is_array(k)) break;
        k->busy = 1;
        paot_const_number(c, k->scope, k->value, depth + 1, out);
        k->busy = 0;
        return;
    }
    case PM_CONSTANT_PATH_NODE:
        if (c->outside && paot_const_outside(c, scope, n, paot_line(c, n), out, NULL)) return;
        break;
    case PM_CALL_NODE: {
        const pm_call_node_t *k = (const pm_call_node_t *)n;
        if (!k->receiver || k->block) break;
        paot_number a, b;
        paot_const_number(c, scope, k->receiver, depth + 1, &a);
        if (!k->arguments) {
            if (paot_id_is(c, k->name, "-@")) {
                if (!a.is_float && a.i == INT64_MIN) break;
                *out = a;
                out->i = a.is_float ? 0 : -a.i;
                out->f = -a.f;
                return;
            }
            if (paot_id_is(c, k->name, "~") && !a.is_float) {
                out->i = ~a.i;
                return;
            }
            break;
        }
        if (k->arguments->arguments.size != 1) break;
        paot_const_number(c, scope, k->arguments->arguments.nodes[0], depth + 1, &b);
        const_op(c, k, &a, &b, out);
        return;
    }
    default:
        break;
    }
    bad_const(c, n);
}

/* From n numbers. share: the same numbers from outside are one array */
static int32_t new_karray(paot_comp *c, const char *name, const paot_number *ks, size_t n, bool share)
{
    paot_karray a;
    memset(&a, 0, sizeof a);
    a.name = name;
    a.type = PAOT_AI32;
    a.n = (int32_t)n;
    for (size_t i = 0; i < n; i++) {
        if (ks[i].is_float) a.type = PAOT_AF32;
        else if (a.type == PAOT_AI32 && !paot_fits(ks[i].i, PAOT_I32)) a.type = PAOT_AI64;
    }
    bool was = paot_keep(c);
    a.v = paot_new(c, n * sizeof *a.v);
    paot_keep_end(c, was);
    for (size_t i = 0; i < n; i++) {
        if (a.type != PAOT_AF32) a.v[i].i = ks[i].i;
        else a.v[i].f = ks[i].is_float ? (float)ks[i].f : (float)ks[i].i;
    }
    for (int32_t i = 0; share && i < c->shared.n; i++) {
        const paot_karray *o = &c->u->karrays.v[c->shared.v[i]];
        if (o->type != a.type || o->n != a.n || memcmp(o->v, a.v, n * sizeof *a.v) != 0) continue;
        was = paot_keep(c);
        paot_drop(c, a.v);
        paot_keep_end(c, was);
        return c->shared.v[i];
    }
    *PUSH_KEPT(c, c->u->karrays) = a;
    if (share) *PUSH_KEPT(c, c->shared) = c->u->karrays.n - 1;
    return c->u->karrays.n - 1;
}

int32_t paot_const_array(paot_comp *c, paot_kdef *k, int32_t line)
{
    if (k->karray >= 0) return k->karray;
    const pm_node_t *v = unfrozen(c, k->value);
    if (!PM_NODE_TYPE_P(v, PM_ARRAY_NODE)) bad_const(c, v);
    const pm_node_list_t *l = &((const pm_array_node_t *)v)->elements;
    if (l->size == 0) paot_refuse(c, line, paot_fmt(c, "%s is an empty array", k->name));
    paot_number *ks = paot_new(c, l->size * sizeof *ks);
    for (size_t i = 0; i < l->size; i++) paot_const_number(c, k->scope, l->nodes[i], 0, &ks[i]);
    return k->karray = new_karray(c, k->name, ks, l->size, false);
}

/* ---- constants from outside ---------------------------------------------- */

/* "Mod::X" as written, without the blanks; *last: X */
static const char *path_text(paot_comp *c, const pm_node_t *n, int32_t line, int depth, const char **last)
{
    if (PM_NODE_TYPE_P(n, PM_CONSTANT_READ_NODE))
        return *last = paot_id(c, ((const pm_constant_read_node_t *)n)->name);
    if (!PM_NODE_TYPE_P(n, PM_CONSTANT_PATH_NODE) || depth > PAOT_MAX_NESTING)
        paot_refuse(c, line, "only names can be in front of ::");
    const pm_constant_path_node_t *p = (const pm_constant_path_node_t *)n;
    const char *before = p->parent ? path_text(c, p->parent, line, depth + 1, last) : "";
    *last = paot_id(c, p->name);
    return paot_fmt(c, "%s::%s", before, *last);
}

static bool finite_number(const paot_number *v) { return !v->is_float || v->f - v->f == 0; }

bool paot_const_outside(paot_comp *c, int32_t scope, const pm_node_t *n, int32_t line, paot_number *out, int32_t *karray)
{
    const paot_consts *o = c->outside;
    const char *last, *path = path_text(c, n, line, 0, &last), *scopes[PAOT_MAX_NESTING + 2];
    int32_t ns = 0;
    for (int32_t s = scope; s >= 0 && ns < PAOT_MAX_NESTING + 2; s = c->scopes.v[s].outer)
        scopes[ns++] = c->u->classes.v[c->scopes.v[s].cls].name;
    /* Whatever has the name now, the file may give it another value or put a
     * nearer one in front of it */
    for (int32_t i = 0; !o->ran && i < c->consts.n; i++)
        if (strcmp(c->consts.v[i].name, last) == 0)
            paot_refuse(c, line, paot_fmt(c, "%s is not a constant of this class, and this file, which defines a %s, has not run yet", path, last));
    paot_const_value v;
    memset(&v, 0, sizeof v);
    switch (o->find(o->ud, scopes, ns, path, &v)) {
    case PAOT_CONST_OK: break;
    case PAOT_CONST_NONE: paot_refuse(c, line, paot_fmt(c, "%s is not a constant of this class, and not defined elsewhere yet", path));
    case PAOT_CONST_NO_CLASS: paot_refuse(c, line, paot_fmt(c, "%s is not a constant of this class (in this file), and %s does not exist yet", path, scopes[0]));
    default: paot_refuse(c, line, paot_fmt(c, "%s is neither a number nor an array of numbers", path));
    }
    if (!v.array) {
        if (!finite_number(&v.v)) paot_refuse(c, line, paot_fmt(c, "%s is not a finite number", path));
        *out = v.v;
        return true;
    }
    if (!karray) paot_refuse(c, line, paot_fmt(c, "%s is an array", path));
    if (v.n <= 0) paot_refuse(c, line, paot_fmt(c, "%s is an empty array", path));
    paot_number *ks = paot_new(c, (size_t)v.n * sizeof *ks);
    for (int32_t i = 0; i < v.n; i++)
        if (!o->at(o->ud, v.array, i, &ks[i]) || !finite_number(&ks[i]))
            paot_refuse(c, line, paot_fmt(c, "%s[%d] is not a finite number", path, i));
    *karray = new_karray(c, path, ks, (size_t)v.n, true);
    paot_drop(c, ks);
    return false;
}

/* ---- the order of the methods -------------------------------------------- */

typedef struct { paot_comp *c; int32_t self; uint8_t *row; int depth; } calls_walk;

static pm_visit_result_t find_calls(const pm_node_t *n, void *data)
{
    calls_walk *w = data;
    if (PM_NODE_TYPE_P(n, PM_CALL_NODE)) {
        const pm_call_node_t *k = (const pm_call_node_t *)n;
        const paot_mdef *me = &w->c->methods.v[w->self];
        for (int32_t i = 0; !k->receiver && i < w->c->methods.n; i++) {
            const paot_mdef *m = &w->c->methods.v[i];
            if (m->cls == me->cls && m->state == MS_WAIT && paot_id_is(w->c, k->name, m->name))
                w->row[i / 8] |= (uint8_t)(1u << (i % 8));
        }
    }
    if (++w->depth <= PAOT_MAX_DEPTH) pm_visit_child_nodes(n, find_calls, w);
    w->depth--;
    return PM_VISIT_SKIP;
}

static bool bit(const uint8_t *row, int32_t i) { return row[i / 8] >> (i % 8) & 1; }

static void *kept(paot_comp *c, const void *v, int32_t n, size_t size)
{
    void *w = n ? paot_new(c, (size_t)n * size) : NULL;
    if (n) memcpy(w, v, (size_t)n * size);
    return w;
}

#define KEEP(vec) ((vec).v = kept(c, (vec).v, (vec).n, sizeof *(vec).v), (vec).cap = (vec).n)

/* f with all it points to, out of the memory of the work on it */
static paot_func *keep_function(paot_comp *c, const paot_func *from)
{
    paot_func *f = kept(c, from, 1, sizeof *f);
    f->params = kept(c, f->params, f->nparams, sizeof *f->params);
    f->ivar_use = kept(c, f->ivar_use, f->nivar_use, 1);
    KEEP(f->regs);
    KEEP(f->ins);
    KEEP(f->consts);
    KEEP(f->arefs);
    KEEP(f->shadows);
    KEEP(f->args);
    return f;
}

/* setjmp is here alone, so no local of the loops is alive across it */
static bool try_lower(paot_comp *c, paot_mdef *m, paot_func **out)
{
    if (setjmp(c->refuse)) return false;
    *out = paot_lower(c, m);
    return true;
}

static void compile_methods(paot_comp *c)
{
    int32_t n = c->methods.n;
    size_t rb = (size_t)(n + 7) / 8;
    uint8_t *calls = paot_new(c, (size_t)n * rb);
    c->u->funcs = paot_new(c, (size_t)n * sizeof *c->u->funcs);
    for (int32_t i = 0; i < n; i++) {
        if (c->methods.v[i].state != MS_WAIT) continue;
        calls_walk w = { c, i, calls + (size_t)i * rb, 0 };
        pm_visit_child_nodes(&c->methods.v[i].def->base, find_calls, &w);
    }
    for (bool more = true; more;) {
        more = false;
        for (int32_t i = 0; i < n; i++) {
            paot_mdef *m = &c->methods.v[i];
            if (m->state != MS_WAIT) continue;
            bool ready = true;
            for (int32_t j = 0; j < n && ready; j++)
                ready = !bit(calls + (size_t)i * rb, j) || c->methods.v[j].state != MS_WAIT;
            if (!ready) continue;
            more = true;
            paot_func *f = NULL;
            int32_t nk = c->u->sites.n;
            c->working = true;
            bool made = try_lower(c, m, &f);
            c->working = false;
            if (made) f = keep_function(c, f);
            paot_work_done(c);
            if (made) {
                m->state = MS_DONE;
                m->func = c->u->nfuncs;
                c->u->funcs[c->u->nfuncs++] = f;
            } else {
                for (int32_t j = 0; j < c->consts.n; j++) c->consts.v[j].busy = 0;
                m->state = MS_REFUSED;
                c->u->sites.n = nk;
                paot_add_note(c, c->why_line, m->full, c->why);
            }
        }
    }
    /* What is left calls itself, or calls something that does */
    for (int32_t i = 0; i < n; i++) {
        if (c->methods.v[i].state == MS_WAIT)
            paot_add_note(c, c->methods.v[i].line, c->methods.v[i].full,
                          "it calls itself, or a method that does: recursion is not supported");
    }
}

/* Notes in the order of the file (few of them) */
void paot_sort_notes(paot_unit *u)
{
    for (int32_t i = 1; i < u->notes.n; i++) {
        paot_note t = u->notes.v[i];
        int32_t j = i;
        for (; j > 0 && u->notes.v[j - 1].line > t.line; j--) u->notes.v[j] = u->notes.v[j - 1];
        u->notes.v[j] = t;
    }
}

static void used_karrays(paot_unit *u)
{
    for (int32_t i = 0; i < u->nfuncs; i++) {
        const paot_func *f = u->funcs[i];
        for (int32_t j = 0; j < f->arefs.n; j++)
            if (f->arefs.v[j].kind == AR_CONST) u->karrays.v[f->arefs.v[j].index].used = 1;
    }
}

static paot_status run(paot_comp *c, pm_parser_t *parser)
{
    const pm_node_t *root = pm_parse(parser);
    if (c->parsed) c->parsed(c->parsed_ud);
    c->lines = pm_parser_line_offsets(parser);
    if (pm_parser_errors_size(parser) > 0) {
        for (const pm_diagnostic_t *d = pm_parser_errors_first(parser); d; d = pm_diagnostic_next(d)) {
            const char *m = pm_diagnostic_message(d);
            paot_add_note(c, paot_line_at(c, pm_diagnostic_location(d).start), NULL,
                          paot_dup(c, (const uint8_t *)m, strlen(m)));
        }
        return PAOT_C_SYNTAX;
    }
    PUSH(c, c->u->sites);        /* 0 is "no error" */
    class_named(c, "Object");
    PUSH(c, c->scopes)->outer = -1;
    read_comments(c);
    read_body(c, 0, &((const pm_program_node_t *)root)->statements->base, 0);
    read_ivars(c, 0, root);
    compile_methods(c);
    for (int32_t i = 0; i < c->comments.n; i++) {
        const paot_comment *e = &c->comments.v[i];
        if (e->kind == CM_NATIVE && !e->claimed)
            paot_add_note(c, e->line, NULL,
                          "\"# @native\" and its \"#:\" line must be right above a def in a class body");
    }
    paot_sort_notes(c->u);
    used_karrays(c->u);
    return PAOT_C_OK;
}

static paot_status guarded(paot_comp *c, pm_parser_t *parser)
{
    if (setjmp(c->oom)) {
        paot_work_done(c);
        return PAOT_C_NOMEM;
    }
    return run(c, parser);
}

paot_status paot_compile_with(const paot_alloc *a, const uint8_t *src, size_t len, unsigned flags,
                              const paot_consts *consts, void (*parsed)(void *ud), void *ud, paot_unit **out)
{
    *out = NULL;
    paot_unit *u = a->fn(a->ud, NULL, sizeof *u);
    if (!u) return PAOT_C_NOMEM;
    memset(u, 0, sizeof *u);
    u->alloc = *a;
    paot_comp *c = a->fn(a->ud, NULL, sizeof *c);
    if (!c) {
        paot_unit_free(u);
        return PAOT_C_NOMEM;
    }
    memset(c, 0, sizeof *c);
    c->u = u;
    c->src = src;
    c->len = len;
    c->flags = flags;
    c->outside = consts;
    c->parsed = parsed;
    c->parsed_ud = ud;
    pm_arena_t *arena = pm_arena_new();
    pm_parser_t *parser = pm_parser_new(arena, src, len, NULL);
    c->parser = parser;
    paot_status s = guarded(c, parser);
    pm_parser_free(parser);
    pm_arena_free(arena);
    a->fn(a->ud, c, 0);
    if (s == PAOT_C_NOMEM) paot_unit_free(u);
    else *out = u;
    return s;
}

paot_status paot_compile(const paot_alloc *a, const uint8_t *src, size_t len, unsigned flags, paot_unit **out)
{
    return paot_compile_with(a, src, len, flags, NULL, NULL, NULL, out);
}

int32_t paot_unit_methods(const paot_unit *u) { return u->nfuncs; }

const paot_note *paot_unit_notes(const paot_unit *u, int32_t *n)
{
    *n = u->notes.n;
    return u->notes.v;
}

void paot_unit_free(paot_unit *u)
{
    if (!u) return;
    paot_alloc a = u->alloc;
    for (paot_chunk *k = u->chunks, *next; k; k = next) {
        next = k->next;
        a.fn(a.ud, k, 0);
    }
    a.fn(a.ud, u, 0);
}
