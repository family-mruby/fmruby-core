/* The C backend, and the IR as text. */
#include <stdarg.h>

#include "paot_int.h"

typedef struct {
    const paot_unit *u;
    const paot_func *f;
    paot_write w;
    void *ud;
} out;

static void s(out *o, const char *p) { o->w(o->ud, p, strlen(p)); }

static void num(out *o, int64_t v)
{
    char d[24];
    paot_text t = { d, 0, sizeof d };
    paot_puti(&t, v);
    s(o, d);
}

/* %s string, %d int32_t */
static void pf(out *o, const char *f, ...) __attribute__((format(printf, 2, 3)));
static void pf(out *o, const char *f, ...)
{
    va_list ap;
    va_start(ap, f);
    while (*f) {
        size_t n = strcspn(f, "%");
        if (n) o->w(o->ud, f, n);
        f += n;
        if (!*f) break;
        if (f[1] == 's') s(o, va_arg(ap, const char *));
        else num(o, va_arg(ap, int));
        f += 2;
    }
    va_end(ap);
}

/* The exact value, as a hexadecimal float constant */
static void float_const(out *o, float v)
{
    union { float f; uint32_t u; } b;
    b.f = v;
    uint32_t e = b.u >> 23 & 255, m = b.u & 0x7fffff;
    if (b.u >> 31) s(o, "-");
    if (e == 255) {
        s(o, m ? "NAN" : "INFINITY");
        return;
    }
    static const char hex[] = "0123456789abcdef";
    char d[7];
    for (int i = 0; i < 6; i++) d[i] = hex[m << 1 >> (20 - 4 * i) & 15];
    d[6] = '\0';
    pf(o, "0x%s.%sp%df", e ? "1" : "0", d, e ? (int)e - 127 : m ? -126 : 0);
}

static void int_const(out *o, int64_t v, int type)
{
    if (type == PAOT_U32) {
        s(o, "UINT32_C(");
        num(o, v & 0xffffffff);
        s(o, ")");
    } else if (type == PAOT_I64) {
        if (v == INT64_MIN) {
            s(o, "INT64_MIN");
            return;
        }
        s(o, "INT64_C(");
        num(o, v);
        s(o, ")");
    } else if ((v = (int32_t)v) == INT32_MIN) {
        s(o, "INT32_MIN");
    } else {
        if (v < 0) s(o, "(");
        num(o, v);
        if (v < 0) s(o, ")");
    }
}

static const char *ctype(int t)
{
    static const char *const n[] = { "int32_t", "uint32_t", "int64_t", "float", "int32_t" };
    return n[t];
}

/* An array or a String is returned as its number (paot_slot) */
static int ret_type(const paot_func *f) { return f->ret >= PAOT_AI32 ? PAOT_I32 : f->ret; }

static int reg_type(const paot_func *f, paot_opnd a)
{
    return (a & PAOT_K) ? -1 : f->regs.v[a].type;
}

/* a, converted to type (modulo 2^32 where it does not fit) */
static void opnd(out *o, paot_opnd a, int type)
{
    if (a & PAOT_K) {
        const paot_const *k = &o->f->consts.v[a & ~PAOT_K];
        if (k->is_float) float_const(o, k->v.f);
        else int_const(o, k->v.i, type);
        return;
    }
    int t = o->f->regs.v[a].type;
    if (t != type && ctype(t) != ctype(type)) pf(o, "(%s)", ctype(type));
    pf(o, "v%d", (int)a);
}

/* The value of a as int64_t, for ctx->value */
static void opnd64(out *o, paot_opnd a)
{
    if (!(a & PAOT_K) && o->f->regs.v[a].type != PAOT_I64) s(o, "(int64_t)");
    opnd(o, a, (a & PAOT_K) ? PAOT_I64 : o->f->regs.v[a].type);
}

/* d = (type)((uint)a op (uint)b): exact, and no signed overflow in C */
static void arith(out *o, const paot_ins *i, const char *op)
{
    int t = o->f->regs.v[i->d].type;
    bool wide = t == PAOT_I64;
    pf(o, "    v%d = (%s)(", i->d, ctype(t));
    for (int k = 0; k < 2; k++) {
        paot_opnd a = k ? i->b : i->a;
        s(o, wide ? "(uint64_t)" : "(uint32_t)");
        opnd(o, a, wide ? PAOT_I64 : reg_type(o->f, a) >= 0 ? reg_type(o->f, a) : PAOT_U32);
        if (!k) pf(o, " %s ", op);
    }
    s(o, ");\n");
}

/* d may be a or b: it is written only when the result fits */
static void arith_trap(out *o, const paot_ins *i, const char *name, const char *op)
{
    int t = i->w;
    pf(o, "    {\n        %s r;\n        if (PAOT_UNLIKELY(__builtin_%s_overflow(", ctype(t), name);
    opnd(o, i->a, t);
    s(o, ", ");
    opnd(o, i->b, t);
    pf(o, ", &r))) PAOT_FAIL(%d, ", i->site);
    if (t == PAOT_I64) {
        s(o, "0");
    } else {
        s(o, "(int64_t)");
        opnd(o, i->a, t);
        pf(o, " %s ", op);
        opnd(o, i->b, t);
    }
    pf(o, ");\n        v%d = r;\n    }\n", i->d);
}

static void infix(out *o, const paot_ins *i, const char *op, int width)
{
    pf(o, "    v%d = ", i->d);
    opnd(o, i->a, width);
    pf(o, " %s ", op);
    opnd(o, i->b, width);
    s(o, ";\n");
}

static void fn2(out *o, const paot_ins *i, const char *name, int width)
{
    int t = o->f->regs.v[i->d].type;
    pf(o, "    v%d = (%s)%s(", i->d, ctype(t), name);
    opnd(o, i->a, width);
    s(o, ", ");
    opnd(o, i->b, width);
    s(o, ");\n");
}

/* `x` = the index, checked; a negative one counts from the end (unsigned, so it wraps) */
static void index_of(out *o, const paot_ins *i)
{
    const char *type = i->w == PAOT_I64 ? "uint64_t" : "uint32_t";
    pf(o, "        %s x = (%s)", type, type);
    opnd(o, i->a, i->w);
    s(o, ";\n");
    if (i->flags & IR_INB) return;
    pf(o, "        if (PAOT_UNLIKELY(x >= (%s)n%d)", type, i->x);
    if (!(i->flags & IR_NN)) pf(o, " && (x += (%s)n%d) >= (%s)n%d", type, i->x, type, i->x);
    pf(o, ") PAOT_FAIL(%d, ", i->site);
    opnd64(o, i->a);
    s(o, ");\n");
}

static void load(out *o, const paot_ins *i)
{
    const paot_aref *a = &o->f->arefs.v[i->x];
    s(o, "    {\n");
    index_of(o, i);
    if (a->kind == AR_CONST || a->type == PAOT_STR) {
        pf(o, "        v%d = a%d[x];\n    }\n", i->d, i->x);
        return;
    }
    if (i->flags & IR_ELEM) {
        pf(o, "        v%d = (int32_t)a%d[x].v.i;\n    }\n", i->d, i->x);
        return;
    }
    pf(o, "        const paot_val *e = &a%d[x];\n", i->x);
    if (a->type == PAOT_AF32) {
        pf(o, "        if (e->tt == PAOT_TT_FLOAT) v%d = c->fns->f64_to_f32(e->v.f);\n", i->d);
        pf(o, "        else if (e->tt == PAOT_TT_INTEGER) v%d = c->fns->i64_to_f32(e->v.i);\n", i->d);
        pf(o, "        else PAOT_FAIL(%d, ", i->site + 1);
    } else if (a->type == PAOT_ABOOL) {
        pf(o, "        if (PAOT_UNLIKELY(!paot_is_bool(e))) PAOT_FAIL(%d, ", i->site + 1);
    } else {
        pf(o, "        if (PAOT_UNLIKELY(e->tt != PAOT_TT_INTEGER)) PAOT_FAIL(%d, ", i->site + 1);
    }
    opnd64(o, i->a);
    s(o, ");\n");
    if (a->type == PAOT_ABOOL) pf(o, "        v%d = e->tt == PAOT_TT_TRUE;\n", i->d);
    if (a->type == PAOT_AI64) pf(o, "        v%d = e->v.i;\n", i->d);
    if (a->type == PAOT_AI32) {
        /* two words, so that a 32-bit compiler does not go on with a 64-bit value */
        pf(o, "        v%d = (int32_t)e->v.i;\n", i->d);
        pf(o, "        if (PAOT_UNLIKELY((int32_t)(e->v.i >> 32) != v%d >> 31)) PAOT_FAIL(%d, e->v.i);\n", i->d, i->site + 2);
    }
    s(o, "    }\n");
}

static void store(out *o, const paot_ins *i)
{
    const paot_aref *a = &o->f->arefs.v[i->x];
    s(o, "    {\n");
    index_of(o, i);
    if (a->type == PAOT_STR) {
        pf(o, "        a%d[x] = (uint8_t)", i->x);
        opnd(o, i->b, (i->b & PAOT_K) ? PAOT_I64 : reg_type(o->f, i->b));
        s(o, ";\n    }\n");
        return;
    }
    if (a->type == PAOT_ABOOL) {
        pf(o, "        a%d[x].v.i = 1;\n        a%d[x].tt = ", i->x, i->x);
        opnd(o, i->b, PAOT_BOOL);
        s(o, " ? PAOT_TT_TRUE : PAOT_TT_FALSE;\n    }\n");
        return;
    }
    bool flt = a->type == PAOT_AF32;
    pf(o, "        a%d[x].v.%s = ", i->x, flt ? "f" : "i");
    if (flt) {
        s(o, "c->fns->f32_to_f64(");
        opnd(o, i->b, PAOT_F32);
        s(o, ")");
    } else {
        opnd(o, i->b, (i->b & PAOT_K) ? PAOT_I64 : reg_type(o->f, i->b));
    }
    s(o, ";\n");
    if (!(i->flags & IR_ELEM)) pf(o, "        a%d[x].tt = %s;\n", i->x, flt ? "PAOT_TT_FLOAT" : "PAOT_TT_INTEGER");
    s(o, "    }\n");
}

static void to_slot(out *o, const paot_shadow *h)
{
    pf(o, "    c->iv[%d].%s = v%d;\n", h->slot, o->f->regs.v[h->reg].type == PAOT_F32 ? "f" : "i", h->reg);
}

static void from_slot(out *o, const paot_shadow *h)
{
    int t = o->f->regs.v[h->reg].type;
    pf(o, "    v%d = ", h->reg);
    if (t != PAOT_F32 && t != PAOT_I64) pf(o, "(%s)", ctype(t));
    pf(o, "c->iv[%d].%s;\n", h->slot, t == PAOT_F32 ? "f" : "i");
}

static void func_name(out *o, int32_t i)
{
    pf(o, "f%d_", i);
    for (const char *p = o->u->funcs[i]->name; *p; p++) {
        char ch = *p;
        bool ok = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9');
        o->w(o->ud, ok ? &ch : "_", 1);
    }
}

static void call(out *o, const paot_ins *i)
{
    const paot_func *f = o->f, *g = o->u->funcs[i->x];
    for (int32_t k = 0; k < f->shadows.n; k++)
        if (paot_call_flush(g, &f->shadows.v[k])) to_slot(o, &f->shadows.v[k]);
    s(o, "    {\n        int32_t e = ");
    func_name(o, i->x);
    s(o, "(c");
    for (uint32_t k = 0; k < i->b; k++) {
        paot_opnd a = f->args.v[i->a + k];
        s(o, ", ");
        if (g->params[k].type >= PAOT_AI32) pf(o, "a%d, n%d", (int)a, (int)a);
        else opnd(o, a, g->params[k].type);
    }
    if (g->ret != PAOT_VOID) pf(o, ", &v%d", i->d);
    s(o, ");\n        if (PAOT_UNLIKELY(e)) return e;\n    }\n");
    for (int32_t k = 0; k < f->shadows.n; k++)
        if (paot_call_reload(g, &f->shadows.v[k])) from_slot(o, &f->shadows.v[k]);
}

static void instruction(out *o, const paot_ins *i)
{
    static const char *const cc[] = { "==", "!=", "<", "<=", ">", ">=" };
    const paot_func *f = o->f;
    int t = i->d >= 0 ? f->regs.v[i->d].type : PAOT_I32;
    switch ((paot_op)i->op) {
    case IR_MOV:
        pf(o, "    v%d = ", i->d);
        opnd(o, i->a, t);
        s(o, ";\n");
        break;
    case IR_CHK:
        s(o, "    if (PAOT_UNLIKELY(!paot_fits(");
        opnd64(o, i->a);
        pf(o, ", %s))) {\n", t == PAOT_I32 ? "PAOT_I32" : "PAOT_U32");
        if (i->flags & IR_SUM) pf(o, "        if (v%d == INT64_MIN) PAOT_FAIL(%d, 0);\n", (int)i->b, i->x);
        pf(o, "        PAOT_FAIL(%d, ", i->site);
        opnd64(o, i->a);
        pf(o, ");\n    }\n    v%d = ", i->d);
        opnd(o, i->a, t);
        s(o, ";\n");
        break;
    case IR_ADD: arith(o, i, "+"); break;
    case IR_SUB: arith(o, i, "-"); break;
    case IR_MUL: arith(o, i, "*"); break;
    case IR_AND: arith(o, i, "&"); break;
    case IR_OR: arith(o, i, "|"); break;
    case IR_XOR: arith(o, i, "^"); break;
    case IR_SHL: arith(o, i, "<<"); break;
    case IR_ADDT: arith_trap(o, i, "add", "+"); break;
    case IR_SUBT: arith_trap(o, i, "sub", "-"); break;
    case IR_MULT: arith_trap(o, i, "mul", "*"); break;
    case IR_ZCK:
        s(o, "    if (PAOT_UNLIKELY(");
        opnd(o, i->a, i->w);
        pf(o, " == 0)) PAOT_FAIL(%d, 0);\n", i->site);
        break;
    case IR_DIV: case IR_MOD:
        if ((i->flags & IR_NN) && i->w != PAOT_I64) {
            pf(o, "    v%d = (%s)(", i->d, ctype(t));
            opnd(o, i->a, i->w);
            s(o, i->op == IR_DIV ? " / " : " % ");
            opnd(o, i->b, i->w);
            s(o, ");\n");
        } else {
            bool w64 = i->w == PAOT_I64;
            fn2(o, i, i->op == IR_DIV ? (w64 ? "c->fns->div64" : "paot_div32") : (w64 ? "c->fns->mod64" : "paot_mod32"),
                i->w);
        }
        break;
    case IR_DIVT:
        s(o, "    if (PAOT_UNLIKELY(paot_div64_wide(");
        opnd(o, i->a, PAOT_I64);
        s(o, ", ");
        opnd(o, i->b, PAOT_I64);
        pf(o, "))) PAOT_FAIL(%d, 0);\n", i->site);
        fn2(o, i, "c->fns->div64", PAOT_I64);
        break;
    case IR_NOT:
        pf(o, "    v%d = (%s)~", i->d, ctype(t));
        opnd(o, i->a, t);
        s(o, ";\n");
        break;
    case IR_SHR:
        pf(o, "    v%d = (%s)(", i->d, ctype(t));
        opnd(o, i->a, i->w);
        s(o, " >> ");
        opnd(o, i->b, PAOT_I32);
        s(o, ");\n");
        break;
    case IR_SHLT: case IR_SHRT:
        pf(o, "    {\n        int64_t r;\n        if (PAOT_UNLIKELY(!paot_shift_%s(", i->op == IR_SHLT ? "left" : "right");
        opnd(o, i->a, PAOT_I64);
        s(o, ", ");
        opnd(o, i->b, PAOT_I64);
        pf(o, ", &r))) PAOT_FAIL(%d, 0);\n        v%d = r;\n    }\n", i->site, i->d);
        break;
    case IR_ABS: {
        const char *cast = i->w == PAOT_I64 ? "uint64_t" : "uint32_t";
        pf(o, "    v%d = (%s)(", i->d, ctype(t));
        opnd(o, i->a, i->w);
        pf(o, " < 0 ? 0 - (%s)", cast);
        opnd(o, i->a, i->w);
        pf(o, " : (%s)", cast);
        opnd(o, i->a, i->w);
        s(o, ");\n");
        break;
    }
    case IR_CMP: infix(o, i, cc[i->cc], i->w); break;
    case IR_FADD: infix(o, i, "+", PAOT_F32); break;
    case IR_FSUB: infix(o, i, "-", PAOT_F32); break;
    case IR_FMUL: infix(o, i, "*", PAOT_F32); break;
    case IR_FDIV: infix(o, i, "/", PAOT_F32); break;
    case IR_FMOD: fn2(o, i, "c->fns->fmod32", PAOT_F32); break;
    case IR_FNEG: case IR_FABS: case IR_SQRT:
        if (i->op == IR_SQRT) {
            s(o, "    if (PAOT_UNLIKELY(");
            opnd(o, i->a, PAOT_F32);
            pf(o, " < 0)) PAOT_FAIL(%d, 0);\n", i->site);
        }
        pf(o, "    v%d = %s(", i->d, i->op == IR_FNEG ? "-" : i->op == IR_FABS ? "__builtin_fabsf" : "__builtin_sqrtf");
        opnd(o, i->a, PAOT_F32);
        s(o, ");\n");
        break;
    case IR_I2F:
        pf(o, "    v%d = %s(", i->d, i->w == PAOT_I64 ? "c->fns->i64_to_f32" : "(float)");
        opnd(o, i->a, i->w);
        s(o, ");\n");
        break;
    case IR_F2I:
        s(o, "    {\n        int64_t r;\n        int e = paot_f2i(c->fns, ");
        opnd(o, i->a, PAOT_F32);
        pf(o, ", &r);\n        if (PAOT_UNLIKELY(e)) PAOT_FAIL(%d + e, 0);\n", i->site - 1);
        if (t == PAOT_I32) pf(o, "        if (PAOT_UNLIKELY(!paot_fits(r, PAOT_I32))) PAOT_FAIL(%d, r);\n", i->site + 2);
        pf(o, "        v%d = (%s)r;\n    }\n", i->d, ctype(t));
        break;
    case IR_LEN: pf(o, "    v%d = n%d;\n", i->d, i->x); break;
    case IR_LD: load(o, i); break;
    case IR_ST: store(o, i); break;
    case IR_SCAN: pf(o, "    v%d = paot_all_int32(a%d, n%d);\n", i->d, i->x, i->x); break;
    case IR_CALL: call(o, i); break;
    case IR_LABEL: pf(o, "L%d:;\n", i->x); break;
    case IR_JMP: pf(o, "    goto L%d;\n", i->x); break;
    case IR_BRT: case IR_BRF:
        pf(o, "    if (%s%s", i->flags & IR_COLD ? "PAOT_UNLIKELY(" : "", i->op == IR_BRF ? "!" : "");
        opnd(o, i->a, PAOT_BOOL);
        pf(o, "%s) goto L%d;\n", i->flags & IR_COLD ? ")" : "", i->x);
        break;
    case IR_POLL: s(o, "    PAOT_POLL();\n"); break;
    case IR_RET:
        for (int32_t k = 0; k < f->shadows.n; k++)
            if (f->shadows.v[k].written) to_slot(o, &f->shadows.v[k]);
        if (i->flags & IR_HASV) {
            s(o, "    *ret = ");
            opnd(o, i->a, ret_type(f));
            s(o, ";\n");
        }
        s(o, "    return PAOT_DONE;\n");
        break;
    case IR_NOP: case IR_IDX: case IR_BCT: case IR_BCF: break;     /* not in what it is given */
    }
}

static void function(out *o, int32_t index)
{
    const paot_func *f = o->f = o->u->funcs[index];
    pf(o, "\n/* %s, line %d */\nstatic int32_t ", f->full, f->line);
    func_name(o, index);
    s(o, "(paot_ctx *c");
    for (int32_t i = 0; i < f->nparams; i++) {
        const paot_param *p = &f->params[i];
        if (p->type == PAOT_STR) pf(o, ", uint8_t *a%d, int32_t n%d", p->aref, p->aref);
        else if (p->type >= PAOT_AI32) pf(o, ", paot_val *a%d, int32_t n%d", p->aref, p->aref);
        else pf(o, ", %s v%d", ctype(p->type), p->reg);
    }
    if (f->ret != PAOT_VOID) pf(o, ", %s *ret", ctype(ret_type(f)));
    s(o, ")\n{\n    (void)c;\n");
    if (f->ret != PAOT_VOID) s(o, "    (void)ret;\n");
    for (int32_t i = 0; i < f->arefs.n; i++) {
        const paot_aref *a = &f->arefs.v[i];
        if (a->kind == AR_IVAR) {
            pf(o, "    %s *const a%d = c->iv[%d].b.p;", a->type == PAOT_STR ? "uint8_t" : "paot_val", i, a->index);
            pf(o, "    /* %s */\n    const int32_t n%d = c->iv[%d].b.len;\n", a->name, i, a->index);
        } else if (a->kind == AR_CONST) {
            const paot_karray *k = &o->u->karrays.v[a->index];
            pf(o, "    const %s *const a%d = k%d;    /* %s */\n", ctype(paot_elem_type(k->type)), i, a->index, a->name);
            pf(o, "    const int32_t n%d = %d;\n", i, k->n);
        }
        pf(o, "    (void)a%d; (void)n%d;\n", i, i);
    }
    for (int32_t i = 0; i < f->regs.n; i++) {
        const paot_reg *r = &f->regs.v[i];
        bool param = false;
        for (int32_t k = 0; k < f->nparams; k++) param |= f->params[k].reg == i;
        if (!param) pf(o, "    %s v%d = 0;", ctype(r->type), i);
        else s(o, "   ");
        pf(o, " (void)v%d;", i);
        if (r->name) pf(o, "    /* %s */", r->name);
        s(o, "\n");
    }
    for (int32_t i = 0; i < f->shadows.n; i++) from_slot(o, &f->shadows.v[i]);
    for (int32_t i = 0; i < f->ins.n; i++) instruction(o, &f->ins.v[i]);
    s(o, "}\n\nstatic int32_t e_");
    func_name(o, index);
    s(o, "(paot_ctx *c, const paot_slot *p)\n{\n    (void)p;\n");
    if (f->ret != PAOT_VOID) pf(o, "    %s r = 0;\n", ctype(ret_type(f)));
    s(o, "    int32_t e = ");
    func_name(o, index);
    s(o, "(c");
    for (int32_t i = 0; i < f->nparams; i++) {
        int t = f->params[i].type;
        if (t >= PAOT_AI32) pf(o, ", p[%d].b.p, p[%d].b.len", i, i);
        else if (t == PAOT_F32) pf(o, ", p[%d].f", i);
        else pf(o, ", (%s)p[%d].i", ctype(t), i);
    }
    s(o, f->ret != PAOT_VOID ? ", &r);\n" : ");\n");
    if (f->ret == PAOT_F32) s(o, "    c->ret.f = r;\n");
    else if (f->ret != PAOT_VOID) s(o, "    c->ret.i = r;\n");
    s(o, "    return e;\n}\n");
}

static void constant_array(out *o, int32_t i)
{
    const paot_karray *k = &o->u->karrays.v[i];
    int t = paot_elem_type(k->type);
    pf(o, "\nstatic const %s k%d[%d] = {    /* %s */", ctype(t), i, k->n, k->name);
    for (int32_t j = 0; j < k->n; j++) {
        s(o, j % 8 ? " " : "\n    ");
        if (t == PAOT_F32) float_const(o, k->v[j].f);
        else int_const(o, k->v[j].i, t);
        s(o, ",");
    }
    s(o, "\n};\n");
}

/* The tables the binding reads */
static void class_tables(out *o, int32_t cls)
{
    const paot_cls *k = &o->u->classes.v[cls];
    if (k->ivars.n) {
        pf(o, "\nstatic const paot_var iv%d[] = {\n", cls);
        for (int32_t i = 0; i < k->ivars.n; i++)
            pf(o, "    { \"%s\", %d, 0 },\n", k->ivars.v[i].name, k->ivars.v[i].type);
        s(o, "};\n");
    }
    int32_t n = 0;
    for (int32_t i = 0; i < o->u->nfuncs; i++) {
        const paot_func *f = o->u->funcs[i];
        if (f->cls != cls) continue;
        n++;
        pf(o, "static const uint8_t u%d[] = {", i);
        for (int32_t j = 0; j < k->ivars.n; j++) pf(o, " %d,", j < f->nivar_use ? f->ivar_use[j] : 0);
        s(o, " 0 };\n");
        if (!f->nparams) continue;
        pf(o, "static const paot_var p%d[] = {\n", i);
        for (int32_t j = 0; j < f->nparams; j++)
            pf(o, "    { \"%s\", %d, %d },\n", f->params[j].name, f->params[j].type,
               PAOT_V_READ | (f->params[j].written ? PAOT_V_WRITE : 0));
        s(o, "};\n");
    }
    if (!n) return;
    pf(o, "static const paot_method_desc m%d[] = {\n", cls);
    for (int32_t i = 0; i < o->u->nfuncs; i++) {
        const paot_func *f = o->u->funcs[i];
        if (f->cls != cls) continue;
        pf(o, "    { \"%s\", e_", f->name);
        func_name(o, i);
        if (f->nparams) pf(o, ", p%d", i);
        else s(o, ", NULL");
        pf(o, ", u%d, %d, %d },\n", i, f->nparams, f->ret);
    }
    s(o, "};\n");
}

static int32_t count(const paot_unit *u, int32_t cls)
{
    int32_t n = 0;
    for (int32_t i = 0; i < u->nfuncs; i++) n += u->funcs[i]->cls == cls;
    return n;
}

void paot_emit_c(const paot_unit *u, const char *symbol, paot_write w, void *ud)
{
    out ob = { u, NULL, w, ud }, *o = &ob;
    s(o, "/* Made by paotc (mruby-pico-aot). Compile with -ffp-contract=off. */\n#include \"paot_rt.h\"\n");
    pf(o, "\nextern const paot_unit_desc %s;\n", symbol);
    for (int32_t i = 0; i < u->karrays.n; i++)
        if (u->karrays.v[i].used) constant_array(o, i);
    for (int32_t i = 0; i < u->nfuncs; i++) function(o, i);
    for (int32_t i = 0; i < u->classes.n; i++) class_tables(o, i);
    s(o, "\nstatic const paot_site sites[] = {\n");
    for (int32_t i = 0; i < u->sites.n; i++) {
        const paot_site *t = &u->sites.v[i];
        pf(o, "    { \"%s\", ", t->method ? t->method : "");
        if (t->name) pf(o, "\"%s\"", t->name);
        else s(o, "NULL");
        pf(o, ", %d, %d, %d, %d },\n", t->line, t->err, t->type, t->where);
    }
    s(o, "};\n\nstatic const paot_class_desc classes[] = {\n");
    for (int32_t i = 0; i < u->classes.n; i++) {
        const paot_cls *k = &u->classes.v[i];
        pf(o, "    { \"%s\", ", k->name);
        if (k->ivars.n) pf(o, "iv%d, ", i);
        else s(o, "NULL, ");
        if (count(u, i)) pf(o, "m%d, ", i);
        else s(o, "NULL, ");
        pf(o, "%d, %d },\n", k->ivars.n, count(u, i));
    }
    pf(o, "};\n\nconst paot_unit_desc %s = { classes, sites, %d, %d };\n", symbol, u->classes.n, u->sites.n);
}

/* ---- the IR as text ------------------------------------------------------ */

static void ir_opnd(out *o, paot_opnd a)
{
    if (!(a & PAOT_K)) pf(o, " v%d", (int)a);
    else if (o->f->consts.v[a & ~PAOT_K].is_float) s(o, " "), float_const(o, o->f->consts.v[a & ~PAOT_K].v.f);
    else s(o, " "), num(o, o->f->consts.v[a & ~PAOT_K].v.i);
}

void paot_emit_ir(const paot_unit *u, paot_write w, void *ud)
{
    static const char *const names[] = {
        "mov", "chk", "add", "sub", "mul", "addt", "subt", "mult", "zck", "div", "divt", "mod",
        "and", "or", "xor", "not", "shl", "shr", "shlt", "shrt", "abs", "cmp",
        "fadd", "fsub", "fmul", "fdiv", "fmod", "fneg", "fabs", "sqrt", "i2f", "f2i",
        "len", "ld", "st", "scan", "call", "label", "jmp", "brt", "brf", "poll", "ret"
    };
    static const char *const cc[] = { ".eq", ".ne", ".lt", ".le", ".gt", ".ge" };
    out ob = { u, NULL, w, ud }, *o = &ob;
    for (int32_t k = 0; k < u->nfuncs; k++) {
        const paot_func *f = o->f = u->funcs[k];
        pf(o, "%s -> %s\n", f->full, paot_type_name((paot_type)f->ret));
        for (int32_t i = 0; i < f->regs.n; i++) {
            if (f->regs.v[i].name)
                pf(o, "  v%d: %s %s\n", i, paot_type_name((paot_type)f->regs.v[i].type), f->regs.v[i].name);
        }
        for (int32_t i = 0; i < f->arefs.n; i++)
            pf(o, "  a%d: %s %s\n", i, paot_type_name((paot_type)f->arefs.v[i].type), f->arefs.v[i].name);
        for (int32_t i = 0; i < f->ins.n; i++) {
            const paot_ins *p = &f->ins.v[i];
            pf(o, p->op == IR_LABEL ? "  %s" : "    %s", names[p->op]);
            if (p->op == IR_CMP) s(o, cc[p->cc]);
            if (p->flags & IR_INB) s(o, p->flags & IR_ELEM ? ".in.elem" : ".in");
            if (p->op == IR_CMP || (p->op >= IR_ADDT && p->op <= IR_MOD) || p->op == IR_SHR || p->op == IR_ABS)
                pf(o, ".%s", paot_type_name((paot_type)p->w));
            if (p->d >= 0) pf(o, " v%d:%s =", p->d, paot_type_name((paot_type)f->regs.v[p->d].type));
            switch ((paot_op)p->op) {
            case IR_LABEL: case IR_JMP: pf(o, " L%d", p->x); break;
            case IR_BRT: case IR_BRF: ir_opnd(o, p->a); pf(o, " L%d", p->x); break;
            case IR_LEN: case IR_SCAN: pf(o, " a%d", p->x); break;
            case IR_LD: pf(o, " a%d", p->x); ir_opnd(o, p->a); break;
            case IR_ST: pf(o, " a%d", p->x); ir_opnd(o, p->a); ir_opnd(o, p->b); break;
            case IR_CALL:
                pf(o, " %s", u->funcs[p->x]->name);
                for (uint32_t j = 0; j < p->b; j++) {
                    paot_opnd a = f->args.v[p->a + j];
                    if (u->funcs[p->x]->params[j].type >= PAOT_AI32) pf(o, " a%d", (int)a);
                    else ir_opnd(o, a);
                }
                break;
            case IR_POLL: break;
            case IR_RET: if (p->flags & IR_HASV) ir_opnd(o, p->a); break;
            case IR_CHK: ir_opnd(o, p->a); if (p->flags & IR_SUM) ir_opnd(o, p->b), pf(o, " (fails %d)", p->x); break;
            case IR_MOV: case IR_ZCK: case IR_NOT: case IR_ABS: case IR_FNEG:
            case IR_FABS: case IR_SQRT: case IR_I2F: case IR_F2I: ir_opnd(o, p->a); break;
            default: ir_opnd(o, p->a); ir_opnd(o, p->b); break;
            }
            if (p->site > 0) pf(o, "  ; fails %d", p->site);
            s(o, "\n");
        }
    }
}
