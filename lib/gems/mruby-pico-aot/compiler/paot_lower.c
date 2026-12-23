/* One method: statements, the signature, and what the binding must know. */
#include "paot_low.h"

static void stmts(low *w, const pm_statements_node_t *n);

/* ---- statements ---------------------------------------------------------- */

static void ret_value(low *w, ev *e)
{
    paot_func *f = w->f;
    if (f->ret != PAOT_VOID) {
        dest to = { "the return value", w->line, f->ret, PAOT_W_RET };
        int32_t aref = -1;
        if (f->ret >= PAOT_AI32) {
            const paot_aref *a = e->kind == K_ARR ? &f->arefs.v[e->aref] : NULL;
            if (!a || a->type != f->ret)
                NO(w, "the method returns %s, and this is %s", paot_type_name((paot_type)f->ret),
                   a ? paot_type_name((paot_type)a->type) : "not one of its arrays or Strings");
            if (a->kind == AR_CONST)
                NO(w, "%s is a constant: only a parameter or an instance variable can be returned", a->name);
            aref = e->aref;
            f->ret_aref = f->ret_aref == -1 || f->ret_aref == aref ? aref : -2;
            e->op = paot_konst_int(w, a->kind == AR_PARAM ? a->index : -1 - a->index);
        } else {
            paot_put_into(w, e, &to, NULL);
        }
        paot_ins *i = paot_put(w, IR_RET, -1, e->op, 0);
        i->flags = IR_HASV;
        i->x = aref;
    } else {
        paot_put(w, IR_RET, -1, 0, 0);
    }
    w->dead = true;
}

static void ret_expr(low *w, const pm_node_t *n)
{
    ev e;
    dest to = { "the return value", paot_line(w->c, n), w->f->ret, PAOT_W_RET };
    int32_t line = to.line;
    paot_expr(w, n, is_int(w->f->ret) ? &to : NULL, &e);
    w->line = line;
    ret_value(w, &e);
}

/* The nil a void method may give */
static bool is_nil(low *w, const pm_node_t *n)
{
    return w->f->ret == PAOT_VOID && PM_NODE_TYPE_P(paot_unwrap(n), PM_NIL_NODE);
}

static void ret(low *w, const pm_return_node_t *n)
{
    if (!n->arguments) {
        if (w->f->ret != PAOT_VOID)
            NO(w, "return needs a value: the method returns %s", paot_type_name((paot_type)w->f->ret));
        paot_put(w, IR_RET, -1, 0, 0);
        w->dead = true;
        return;
    }
    if (n->arguments->arguments.size != 1) paot_no(w, "return of more than one value is not supported");
    if (is_nil(w, n->arguments->arguments.nodes[0])) {
        paot_put(w, IR_RET, -1, 0, 0);
        w->dead = true;
        return;
    }
    ret_expr(w, n->arguments->arguments.nodes[0]);
}

static bool is_true(const pm_node_t *n, bool v)
{
    return PM_NODE_TYPE_P(paot_unwrap(n), v ? PM_TRUE_NODE : PM_FALSE_NODE);
}

static void loop_stmt(low *w, const pm_node_t *pred, bool when, const pm_statements_node_t *body)
{
    int32_t head = paot_label(w);
    loop l = { paot_label(w), paot_label(w), NULL, false };
    paot_put_label(w, head);
    paot_cond(w, pred, l.brk, !when);
    uint8_t *after = paot_seen_copy(w);
    bool was_dead = w->dead;
    loop *outer = w->loop;
    w->loop = &l;
    stmts(w, body);
    w->loop = outer;
    paot_put_label(w, l.next);
    paot_put(w, IR_POLL, -1, 0, 0);
    paot_jump(w, head);
    paot_put_label(w, l.brk);
    w->seen = after;
    w->dead = was_dead;
    if (is_true(pred, when)) {                   /* only a break gets out */
        w->dead = true;
        if (l.broken) paot_seen_join(w, l.seen, false);
        w->dead = w->dead || was_dead;
    }
}

static void leave(low *w, const pm_arguments_node_t *value, bool brk)
{
    if (value) NO(w, "%s with a value is not supported", brk ? "break" : "next");
    if (!w->loop) NO(w, "%s outside a loop", brk ? "break" : "next");
    if (brk && !w->dead) {
        if (!w->loop->broken) {
            w->loop->seen = paot_seen_copy(w);
            w->loop->broken = true;
        } else {
            for (size_t i = 0; i < w->seen_n; i++) w->loop->seen[i] &= w->seen[i];
        }
    }
    paot_jump(w, brk ? w->loop->brk : w->loop->next);
    w->dead = true;
}

static void tail(low *w, const pm_node_t *n);

/* tails: what the branches end in is what the method returns */
static void if_stmt(low *w, const pm_node_t *pred, bool when, const pm_node_t *then,
                    const pm_node_t *other, bool tails)
{
    int32_t line = w->line;
    int32_t lelse = paot_label(w), lend = paot_label(w);
    paot_cond(w, pred, lelse, !when);
    bool was_dead = w->dead;
    uint8_t *s = paot_seen_copy(w);
    w->line = line;
    if (tails) tail(w, then);
    else if (then) paot_stmt(w, then);
    if (!w->dead && (tails || other)) paot_jump(w, lend);
    uint8_t *t = w->seen;
    bool tdead = w->dead;
    w->seen = s;
    w->dead = was_dead;
    paot_put_label(w, lelse);
    w->line = line;
    if (tails) tail(w, other);
    else if (other) paot_stmt(w, other);
    paot_seen_join(w, t, tdead);
    paot_put_label(w, lend);
}

static void stmts(low *w, const pm_statements_node_t *n)
{
    for (size_t i = 0; n && i < n->body.size; i++) paot_stmt(w, n->body.nodes[i]);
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

void paot_stmt(low *w, const pm_node_t *n)
{
    n = paot_unwrap(n);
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
            paot_no(w, "begin ... end while is not supported: use while with break");
        if (is_while) loop_stmt(w, ((const pm_while_node_t *)n)->predicate, true, ((const pm_while_node_t *)n)->statements);
        else loop_stmt(w, ((const pm_until_node_t *)n)->predicate, false, ((const pm_until_node_t *)n)->statements);
        return;
    }
    default: {
        ev e;
        paot_expr(w, n, NULL, &e);
        return;
    }
    }
}

/* n is the last thing the method does; NULL = nothing, which is nil. A void
 * method goes on to the end of its code, so nothing is returned here. */
static void tail(low *w, const pm_node_t *n)
{
    int32_t line = w->line;
    if (n && PM_NODE_TYPE_P(n, PM_ELSE_NODE)) {
        const pm_statements_node_t *b = ((const pm_else_node_t *)n)->statements;
        n = b ? &b->base : NULL;
    }
    if (n && PM_NODE_TYPE_P(n, PM_STATEMENTS_NODE)) {
        const pm_node_list_t *l = &((const pm_statements_node_t *)n)->body;
        for (size_t i = 0; i + 1 < l->size; i++) paot_stmt(w, l->nodes[i]);
        n = l->size ? l->nodes[l->size - 1] : NULL;
    }
    if (n) {
        n = paot_unwrap(n);
        w->line = paot_line(w->c, n);
        if (branch(w, n, true)) return;
        switch (PM_NODE_TYPE(n)) {
        case PM_RETURN_NODE: case PM_WHILE_NODE: case PM_UNTIL_NODE:
        case PM_BREAK_NODE: case PM_NEXT_NODE:
            paot_stmt(w, n);
            break;
        default:
            if (is_nil(w, n)) return;
            if (w->f->ret == PAOT_VOID) paot_stmt(w, n);
            else ret_expr(w, n);
            return;
        }
    }
    if (w->dead || w->f->ret == PAOT_VOID) return;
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
        paot_no(w, "this is nested too deeply: split the expression or the method");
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
        if (type < 0 && strcmp(t, "Float") == 0) paot_no(w, "write float32, not Float (it is computed in single precision)");
        if (type < 0 || type > PAOT_BOOL) NO(w, "a variable cannot be declared %s", t);
        local *v = paot_find_local(w, id);
        if (e->claimed && e->claimed != (uint8_t)(1 + (v - w->locals.v) % 255))
            paot_no(w, "one \"#:\" for two variables: write one assignment per line");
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
    if (n == 5 && memcmp(s, "Float", 5) == 0) paot_no(w, "write float32, not Float (it is computed in single precision)");
    if (t < 0) NO(w, "the type %s is not supported", paot_dup(w->c, (const uint8_t *)s, n));
    *p = skip(*p);
    return t;
}

static void signature(low *w)
{
    paot_comp *c = w->c;
    paot_func *f = w->f;
    const pm_parameters_node_t *ps = w->m->def->parameters;
    if (w->m->type_comment < 0) paot_no(w, "no type: write \"#: (int32) -> int32\" between \"# @native\" and def");
    const paot_comment *e = &c->comments.v[w->m->type_comment];
    const char *p = skip(paot_dup(c, c->src + e->start + 2, e->len - 2));
    static const char form[] = "the type must look like \"#: (int32, Array[int32]) -> int32\"";
    if (w->m->def->receiver) paot_no(w, "only instance methods are supported");
    if (ps && (ps->optionals.size || ps->rest || ps->posts.size || ps->keywords.size || ps->keyword_rest || ps->block))
        paot_no(w, "only plain parameters are supported");
    size_t want = ps ? ps->requireds.size : 0;
    f->params = paot_new(c, want * sizeof *f->params);
    if (*p++ != '(') paot_no(w, form);
    p = skip(p);
    while (*p != ')') {
        if (f->nparams == (int32_t)want || f->nparams == 255) paot_no(w, "the type has more parameters than the method");
        const pm_node_t *q = ps->requireds.nodes[f->nparams];
        if (!PM_NODE_TYPE_P(q, PM_REQUIRED_PARAMETER_NODE)) paot_no(w, "only plain parameters are supported");
        int t = sig_type(w, &p);
        if (t == PAOT_VOID) paot_no(w, "a parameter cannot be void");
        if (*p == ',') p++;
        else if (*p != ')') paot_no(w, form);
        local *v = paot_find_local(w, ((const pm_required_parameter_node_t *)q)->name);
        paot_param *a = &f->params[f->nparams];
        a->name = v->name;
        a->type = (uint8_t)t;
        a->reg = a->aref = -1;
        v->type = (int8_t)t;
        v->is_param = 1;
        if (t >= PAOT_AI32) a->aref = v->aref = paot_aref_of(w, AR_PARAM, f->nparams, t, v->name);
        else a->reg = v->reg = paot_new_reg(w, t, v->name);
        paot_set_seen(w, v);
        f->nparams++;
    }
    if (f->nparams != (int32_t)want) paot_no(w, "the type has fewer parameters than the method");
    p = skip(p + 1);
    if (p[0] != '-' || p[1] != '>') paot_no(w, form);
    p += 2;
    int t = sig_type(w, &p);
    if (*p) paot_no(w, form);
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
    f->ret_aref = -1;
    if (m->twice) paot_no(w, "the method is defined more than once in this file");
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
            paot_no(w, "\"#: type\" goes at the end of a line that assigns a local variable");
        }
        if (PM_NODE_TYPE_P(body, PM_BEGIN_NODE)) paot_no(w, "rescue and ensure are not supported");
    }
    w->line = m->line;
    if (f->ret == PAOT_VOID) {
        tail(w, body);
        paot_put(w, IR_RET, -1, 0, 0);
    } else {
        tail(w, body);
    }
    drop_dead(w);
    if (!(c->flags & PAOT_NO_OPT)) paot_optimize(c, f);
    uses(w);
    return f;
}
