/*
 * mruby-pico-aot: what a generated function and its caller agree on.
 *
 * This is the only place that knows how mruby lays out a value. It needs
 * nothing but libc, and libm for float32 `%` and Math.sqrt.
 *
 * How a caller (the binding) runs one method:
 *
 *  1. For every array or String the method writes to (PAOT_V_WRITE in params
 *     and in ivar_use), refuse a frozen one, then un-share it
 *     (mrb_ary_modify / mrb_str_modify). An object whose numeric instance
 *     variables are written must not be frozen either.
 *  2. Only after all of them are un-shared, take pointers and lengths: two
 *     variables may name one array. Fill ctx.iv[] for each ivar with
 *     ivar_use != 0, and args[]; ctx.fns is paot_functions(). paot_load() converts and checks the numbers;
 *     nothing has been written when it refuses one.
 *  3. Call entry(). PAOT_DONE: ctx.ret holds the result; store back each
 *     numeric ivar with PAOT_V_WRITE whose slot changed (paot_slot_same).
 *     PAOT_STOPPED: the stop flag was seen. Otherwise the number is an index
 *     into unit->sites: paot_message() makes the text of the exception.
 *     Numeric ivars are stored back only after PAOT_DONE.
 *
 * A generated function never allocates, raises, or calls into mruby, so the
 * pointers stay good for the whole call.
 */
#ifndef PAOT_RT_H
#define PAOT_RT_H

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Changes with anything in this file that a compiled file depends on */
#define PAOT_ABI 3

/* ---- mrb_value under MRB_NO_BOXING + MRB_INT64 --------------------------- */

typedef struct {
    union {
        int64_t i;
        double f;
        void *p;
    } v;
    uint32_t tt;
    uint32_t pad;
} paot_val;

/* enum mrb_vtype; test/abi_check.c compares these with mruby's headers */
enum {
    PAOT_TT_FALSE = 0,           /* nil too: nil has v.i == 0, false 1 */
    PAOT_TT_TRUE = 1,
    PAOT_TT_FLOAT = 5,
    PAOT_TT_INTEGER = 6
};

/* ---- types --------------------------------------------------------------- */

/* The language's types. The first five are also the types of the IR. */
typedef enum {
    PAOT_I32, PAOT_U32, PAOT_I64, PAOT_F32, PAOT_BOOL,
    PAOT_AI32, PAOT_AI64, PAOT_AF32, PAOT_ABOOL, PAOT_STR, PAOT_VOID
} paot_type;

typedef struct {
    void *p;                     /* paot_val * of an Array, uint8_t * of a String */
    int32_t len;
} paot_buf;

/* I32, U32, I64 and BOOL are in i, F32 in f, arrays and String in b. A result
 * that is an array or a String is in i, as which one of those given: parameter
 * number i, or the ivar -1 - i. */
typedef union {
    int64_t i;
    float f;
    paot_buf b;
} paot_slot;

/* What compiled code has no short instructions for: functions of the firmware,
 * found through ctx.fns. They only compute. A compiled file knows each by its
 * place: a new one goes to the end, and none is ever moved. */
typedef struct {
    int64_t (*div64)(int64_t a, int64_t b);      /* paot_div64: b is not 0 */
    int64_t (*mod64)(int64_t a, int64_t b);      /* paot_mod64: b is not 0 */
    float (*fmod32)(float a, float b);           /* paot_fmod: b is not 0 */
    float (*i64_to_f32)(int64_t v);
    int64_t (*f32_to_i64)(float v);              /* -2^63 <= v < 2^63 */
    float (*f64_to_f32)(double v);
    double (*f32_to_f64)(float v);
#ifdef __XTENSA__                /* the ESP32-S3 has no such instructions */
    float (*div32f)(float a, float b);
    float (*sqrt32)(float v);
    /* these return 0 when the result needs more than 64 bits */
    int32_t (*mult64)(int64_t a, int64_t b, int64_t *r);
    int32_t (*shift_left)(int64_t x, int64_t n, int64_t *r);
    int32_t (*shift_right)(int64_t x, int64_t n, int64_t *r);
#endif
} paot_fns;

typedef struct {
    const volatile uint8_t *stop; /* read at every loop's back edge */
    paot_slot *iv;               /* one per ivar of the class */
    paot_slot ret;
    int64_t value;               /* the value that failed */
    const paot_fns *fns;         /* paot_functions() */
} paot_ctx;

enum { PAOT_DONE = 0, PAOT_STOPPED = -1 };   /* > 0: index into sites */

typedef int32_t (*paot_entry)(paot_ctx *c, const paot_slot *args);

/* ---- what a compiled file contains --------------------------------------- */

enum { PAOT_V_READ = 1, PAOT_V_WRITE = 2 };  /* WRITE of an array: its elements */

typedef struct {
    const char *name;
    uint8_t type;                /* paot_type */
    uint8_t use;                 /* PAOT_V_*; params only */
} paot_var;

typedef struct {
    const char *name;
    paot_entry entry;
    const paot_var *params;
    const uint8_t *ivar_use;     /* PAOT_V_* per ivar of the class, callees included */
    uint8_t nparams;
    uint8_t ret;                 /* paot_type */
} paot_method_desc;

typedef struct {
    const char *name;            /* "Ship", "Game::Ship", "Object" for the top level */
    const paot_var *ivars;
    const paot_method_desc *methods;
    int32_t nivars;
    int32_t nmethods;
} paot_class_desc;

typedef enum {
    PAOT_E_NONE,
    PAOT_E_RANGE,                /* RangeError: value does not fit `type` */
    PAOT_E_WIDE,                 /* RangeError: the result needs more than 64 bits */
    PAOT_E_ZERO,                 /* ZeroDivisionError */
    PAOT_E_INDEX,                /* IndexError: value is the index */
    PAOT_E_ELEM,                 /* TypeError: value is the index of the element */
    PAOT_E_NAN,                  /* FloatDomainError: to_i of NaN or Infinity */
    PAOT_E_DOMAIN,               /* Math::DomainError */
    PAOT_E_TYPE                  /* TypeError; from paot_load only */
} paot_err;

/* What `name` is, for the advice in the message */
typedef enum {
    PAOT_W_NONE, PAOT_W_LOCAL, PAOT_W_PARAM, PAOT_W_IVAR, PAOT_W_ELEM,
    PAOT_W_RET, PAOT_W_ARG
} paot_where;

typedef struct {
    const char *method;          /* "Ship#step" */
    const char *name;            /* the variable, or NULL */
    int32_t line;
    uint8_t err;                 /* paot_err */
    uint8_t type;                /* paot_type, of PAOT_E_RANGE and PAOT_E_ELEM */
    uint8_t where;               /* paot_where */
} paot_site;

typedef struct {
    const paot_class_desc *classes;
    const paot_site *sites;      /* [0] is not used */
    int32_t nclasses;
    int32_t nsites;
} paot_unit_desc;

/* ---- for the binding ----------------------------------------------------- */

static inline bool paot_fits(int64_t v, paot_type t)
{
    return t == PAOT_I32 ? v == (int32_t)v : t == PAOT_U32 ? v == (int64_t)(uint32_t)v : true;
}

/* true and false, also where nil would pass for false */
static inline bool paot_is_bool(const paot_val *v)
{
    return v->tt == PAOT_TT_TRUE || (v->tt == PAOT_TT_FALSE && v->v.i != 0);
}

/* A Ruby value into a number slot: PAOT_E_NONE, PAOT_E_TYPE or PAOT_E_RANGE.
 * An Integer is taken where float32 is declared, never the other way. */
static inline paot_err paot_load(paot_slot *s, const paot_val *v, paot_type t)
{
    s->i = 0;
    switch (t) {
    case PAOT_I32: case PAOT_U32: case PAOT_I64:
        if (v->tt != PAOT_TT_INTEGER) return PAOT_E_TYPE;
        s->i = v->v.i;
        return paot_fits(v->v.i, t) ? PAOT_E_NONE : PAOT_E_RANGE;
    case PAOT_F32:
        if (v->tt == PAOT_TT_FLOAT) s->f = (float)v->v.f;
        else if (v->tt == PAOT_TT_INTEGER) s->f = (float)v->v.i;
        else return PAOT_E_TYPE;
        return PAOT_E_NONE;
    case PAOT_BOOL:
        if (!paot_is_bool(v)) return PAOT_E_TYPE;
        s->i = v->tt == PAOT_TT_TRUE;
        return PAOT_E_NONE;
    default:
        return PAOT_E_TYPE;
    }
}

static inline void paot_store(paot_val *v, const paot_slot *s, paot_type t)
{
    v->pad = 0;
    switch (t) {
    case PAOT_I32: case PAOT_U32: case PAOT_I64:
        v->v.i = s->i;
        v->tt = PAOT_TT_INTEGER;
        break;
    case PAOT_F32:
        v->v.f = s->f;
        v->tt = PAOT_TT_FLOAT;
        break;
    case PAOT_BOOL:
        v->v.i = 1;
        v->tt = s->i ? PAOT_TT_TRUE : PAOT_TT_FALSE;
        break;
    default:                     /* nil */
        v->v.i = 0;
        v->tt = PAOT_TT_FALSE;
        break;
    }
}

/* True when a number slot still holds what was loaded. A float32 ivar the
 * method did not change then keeps its double (or its Integer). */
static inline bool paot_slot_same(const paot_slot *a, const paot_slot *b, paot_type t)
{
    if (t != PAOT_F32) return a->i == b->i;
    union { float f; uint32_t u; } x, y;
    x.f = a->f;
    y.f = b->f;
    return x.u == y.u;
}

static inline const char *paot_type_name(paot_type t)
{
    static const char *const names[] = {
        "int32", "uint32", "int64", "float32", "bool",
        "Array[int32]", "Array[int64]", "Array[float32]", "Array[bool]", "String", "void"
    };
    return names[t];
}

/* The exception class of an error */
static inline const char *paot_error_class(paot_err e)
{
    static const char *const names[] = {
        "", "RangeError", "RangeError", "ZeroDivisionError", "IndexError",
        "TypeError", "FloatDomainError", "Math::DomainError", "TypeError"
    };
    return names[e];
}

typedef struct { char *p; size_t n, cap; } paot_text;

static inline void paot_puts(paot_text *t, const char *s)
{
    while (*s && t->n + 1 < t->cap) t->p[t->n++] = *s++;
    if (t->cap) t->p[t->n] = '\0';
}

static inline void paot_puti(paot_text *t, int64_t v)
{
    char d[24];
    int i = (int)sizeof d - 1;
    uint64_t u = v < 0 ? 0 - (uint64_t)v : (uint64_t)v;
    d[i] = '\0';
    do { d[--i] = (char)('0' + u % 10); u /= 10; } while (u);
    if (v < 0) d[--i] = '-';
    paot_puts(t, d + i);
}

/* The exception's text for a number > 0 returned by entry() */
static inline void paot_message(const paot_unit_desc *u, int32_t site, const paot_ctx *c,
                                char *buf, size_t cap)
{
    const paot_site *s = &u->sites[site];
    const char *name = s->name ? s->name : "";
    paot_text t = { buf, 0, cap };
    paot_puts(&t, s->method);
    if (s->line) {               /* 0: a value the call brought */
        paot_puts(&t, " line ");
        paot_puti(&t, s->line);
    }
    paot_puts(&t, ": ");
    switch ((paot_err)s->err) {
    case PAOT_E_RANGE:
        paot_puti(&t, c->value);
        paot_puts(&t, " does not fit ");
        paot_puts(&t, paot_type_name((paot_type)s->type));
        paot_puts(&t, " (");
        paot_puts(&t, name);
        paot_puts(&t, ").");
        switch ((paot_where)s->where) {
        case PAOT_W_LOCAL: paot_puts(&t, " Declare it \"#: int64\""); break;
        case PAOT_W_IVAR: paot_puts(&t, " Declare it int64 in its \"# @rbs\" line"); break;
        case PAOT_W_ELEM: paot_puts(&t, " Make it an Array[int64]"); break;
        case PAOT_W_RET: paot_puts(&t, " Return int64 in the \"#:\" line"); break;
        default: paot_puts(&t, " Make the parameter int64 in the \"#:\" line"); break;
        }
        paot_puts(&t, ", or mask it with & 0xffffffff");
        break;
    case PAOT_E_WIDE:
        paot_puts(&t, "the result needs more than 64 bits. Shift or divide before multiplying");
        break;
    case PAOT_E_ZERO:
        paot_puts(&t, "divided by 0");
        break;
    case PAOT_E_INDEX:
        paot_puts(&t, "index ");
        paot_puti(&t, c->value);
        paot_puts(&t, " is outside ");
        paot_puts(&t, name);
        break;
    case PAOT_E_ELEM:
        paot_puts(&t, name);
        paot_puts(&t, "[");
        paot_puti(&t, c->value);
        paot_puts(&t, "] is not ");
        paot_puts(&t, s->type == PAOT_F32 ? "a number" : s->type == PAOT_BOOL ? "true or false" : "an Integer");
        break;
    case PAOT_E_NAN:
        paot_puts(&t, "to_i of NaN or Infinity");
        break;
    case PAOT_E_DOMAIN:
        paot_puts(&t, "Math.sqrt of a negative number");
        break;
    default:
        break;
    }
}

/* ---- for the generated code ---------------------------------------------- */

#define PAOT_UNLIKELY(x) __builtin_expect(!!(x), 0)
#define PAOT_FAIL(site, val) do { c->value = (val); return (site); } while (0)
#define PAOT_POLL() do { if (PAOT_UNLIKELY(*c->stop)) return PAOT_STOPPED; } while (0)

static inline int32_t paot_all_int32(const paot_val *a, int32_t n)
{
    for (int32_t i = 0; i < n; i++)
        if (a[i].tt != PAOT_TT_INTEGER || (int32_t)(a[i].v.i >> 32) != (int32_t)a[i].v.i >> 31) return 0;
    return 1;
}

/* Ruby's / and % round toward minus infinity. b is not 0. */
static inline int64_t paot_div32(int32_t a, int32_t b)
{
    if (b == -1) return -(int64_t)a;
    int32_t q = a / b;
    return q - ((a % b != 0) & ((a ^ b) < 0));
}

static inline int32_t paot_mod32(int32_t a, int32_t b)
{
    if (b == -1) return 0;
    int32_t r = a % b;
    return r != 0 && (r ^ b) < 0 ? r + b : r;
}

/* Not for INT64_MIN / -1: see paot_div64_wide */
static inline int64_t paot_div64(int64_t a, int64_t b)
{
    int64_t q = a / b;
    return q - ((a % b != 0) & ((a ^ b) < 0));
}

static inline bool paot_div64_wide(int64_t a, int64_t b)
{
    return b == -1 && a == INT64_MIN;
}

static inline int64_t paot_mod64(int64_t a, int64_t b)
{
    if (b == -1) return 0;
    int64_t r = a % b;
    return r != 0 && (r ^ b) < 0 ? r + b : r;
}

/* x << n and x >> n for any n: a negative n shifts the other way. False when
 * the result needs more than 64 bits. */
static inline bool paot_shift_left(int64_t x, int64_t n, int64_t *r)
{
    if (n < 0) {
        *r = x >> (n <= -63 ? 63 : -n);
        return true;
    }
    *r = 0;
    if (x == 0) return true;
    if (n > 63) return false;
    *r = (int64_t)((uint64_t)x << n);
    return *r >> n == x;
}

static inline bool paot_shift_right(int64_t x, int64_t n, int64_t *r)
{
    if (n >= 0) {
        *r = x >> (n >= 63 ? 63 : n);
        return true;
    }
    return paot_shift_left(x, n == INT64_MIN ? INT64_MAX : -n, r);
}

/* As mruby's Float#%: the sign of b, and never -0.0. b is not 0. */
static inline float paot_fmod(float a, float b)
{
    float r = isinf(b) && !isinf(a) ? a : fmodf(a, b);
    if (r == 0) return 0.0f;
    return (r < 0 && b > 0) || (r > 0 && b < 0) ? r + b : r;
}

/* to_i: 0, or which of three consecutive sites (NAN, WIDE, RANGE) + 1 */
static inline int paot_f2i(const paot_fns *t, float x, int64_t *r)
{
    *r = 0;
    if (isnan(x) || isinf(x)) return 1;
    if (!(x >= -9223372036854775808.0f && x < 9223372036854775808.0f)) return 2;
    *r = t->f32_to_i64(x);
    return 0;
}

/* ---- the table ----------------------------------------------------------- */

static inline float paot_i64_to_f32(int64_t v) { return (float)v; }
static inline int64_t paot_f32_to_i64(float v) { return (int64_t)v; }
static inline float paot_f64_to_f32(double v) { return (float)v; }
static inline double paot_f32_to_f64(float v) { return v; }
#ifdef __XTENSA__
static inline float paot_div32f(float a, float b) { return a / b; }
static inline float paot_sqrt32(float v) { return sqrtf(v); }
static inline int32_t paot_mult64(int64_t a, int64_t b, int64_t *r) { return !__builtin_mul_overflow(a, b, r); }
static inline int32_t paot_shl64(int64_t x, int64_t n, int64_t *r) { return paot_shift_left(x, n, r); }
static inline int32_t paot_shr64(int64_t x, int64_t n, int64_t *r) { return paot_shift_right(x, n, r); }
#define PAOT_FNS_MORE , paot_div32f, paot_sqrt32, paot_mult64, paot_shl64, paot_shr64
#else
#define PAOT_FNS_MORE
#endif

static inline const paot_fns *paot_functions(void)
{
    static const paot_fns t = {
        paot_div64, paot_mod64, paot_fmod, paot_i64_to_f32, paot_f32_to_i64, paot_f64_to_f32, paot_f32_to_f64 PAOT_FNS_MORE
    };
    return &t;
}

#endif
