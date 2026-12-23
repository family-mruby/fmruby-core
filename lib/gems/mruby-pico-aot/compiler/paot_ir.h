/*
 * The IR between the checks and a backend.
 *
 * A function is a flat list of instructions over virtual registers. A
 * register has one type (I32, U32, I64, F32, BOOL) and may be written many
 * times; before that it is 0. An operand is a register or an index into the constants. Nothing
 * here knows a CPU: a backend picks registers and instructions, and must do
 * exactly what the table says.
 *
 * d = target register, a and b = operands, x = see the table, w = the type a
 * and b are converted to before the operation (their values are known to
 * fit). "mod" = computed modulo 2^width of d's type, a and b too. "fails S" = store the value in ctx->value and
 * return the number S. The checks are made in the order they are written, and
 * before d is written: d may be the register of a or b.
 */
#ifndef PAOT_IR_H
#define PAOT_IR_H

#include "paot.h"
#include "paot_rt.h"

typedef enum {
    IR_MOV,     /* d = a, mod. Integers to integers, F32 to F32, BOOL to BOOL */
    IR_CHK,     /* d = a; fails site RANGE when a does not fit d. SUM: when it does not
                   and b == INT64_MIN, fails x WIDE instead */
    IR_ADD, IR_SUB, IR_MUL,          /* d = a op b, mod */
    IR_ADDT, IR_SUBT, IR_MULT,       /* d and w both I32 or both I64; fails site when the
                                        result does not fit (RANGE with the exact value, WIDE) */
    IR_ZCK,     /* fails site ZERO when a == 0; w = type of a, F32 too */
    IR_DIV,     /* d = floor(a / b), b != 0. NN: a >= 0 and b > 0. w I32: d may be I64 and
                   INT32_MIN / -1 is 2^31. w I64: never INT64_MIN / -1 */
    IR_DIVT,    /* the same with w = d = I64; fails site WIDE for INT64_MIN / -1 */
    IR_MOD,     /* d = a - b * floor(a / b), b != 0; NN as above. INT_MIN % -1 is 0 */
    IR_AND, IR_OR, IR_XOR,           /* mod */
    IR_NOT,     /* d = ~a, mod */
    IR_SHL,     /* d = a << b, mod; 0 <= b < width of d */
    IR_SHR,     /* d = a >> b at w (arithmetic, logical for U32); 0 <= b < width of w */
    IR_SHLT, IR_SHRT,                /* any b, I64; paot_shift_left/right; fails site WIDE */
    IR_ABS,     /* d = |a|, fits d */
    IR_CMP,     /* d (BOOL) = a cc b at w, F32 and BOOL too */
    IR_LNOT,    /* d = !a */
    IR_FADD, IR_FSUB, IR_FMUL, IR_FDIV,   /* each rounded to F32: no fused multiply-add */
    IR_FMOD,    /* paot_fmod, b != 0 */
    IR_FNEG, IR_FABS,
    IR_SQRT,    /* fails site DOMAIN when a < 0 */
    IR_I2F,     /* d (F32) = a at w, rounded once */
    IR_F2I,     /* d (I32 or I64) = to_i of a; fails site NAN, site+1 WIDE, site+2 RANGE */
    IR_LEN,     /* d (I32) = length of array x */
    IR_LD,      /* d = array x [a]; index at w. NN: a >= 0, else a negative one counts from
                   the end. fails site INDEX, site+1 ELEM, site+2 RANGE (I32 elements).
                   INB: 0 <= a < length is known, no check.
                   ELEM: every element is known to be an int32, no check of it.
                   A constant array has only site. A String: d = the byte */
    IR_ST,      /* array x [a] = b, already of the element's type; fails site INDEX, INB
                   as above. ELEM: the type in array x is right already. A String takes b & 0xff */
    IR_SCAN,    /* d (BOOL) = every element of array x, an Array[int32], is an int32 */
    IR_CALL,    /* d (or -1) = function x with args[a .. a+b-1]; an argument is an operand
                   or, for an array parameter, an array number. Before it, write to the slots
                   the ivars paot_call_flush() names; after it, read those paot_call_reload()
                   names. A non-zero return is returned at once */
    IR_LABEL,   /* label x */
    IR_JMP,     /* to label x */
    IR_BRT, IR_BRF,                  /* to label x when a is true / false. COLD: seldom */
    IR_POLL,    /* return PAOT_STOPPED when *ctx->stop */
    IR_RET,     /* write the ivars this function wrote to their slots; return PAOT_DONE.
                   HASV: a is the result, of the function's type; an
                   array or a String as paot_slot says, and x is its array number */
    /* Made by paot_share.c, for the backends that write machine code */
    IR_NOP,
    IR_IDX,     /* the check of an index: 0 <= a < b, a at w and b the length of array x.
                   d (or -1 with NN) = a, or a + b when a is negative. fails site INDEX */
    IR_BCT, IR_BCF                   /* to label x when a cc b (at w) is true / false. COLD */
} paot_op;

/* flags. AT, of LD and ST: a is an address, off is added to it. An element that
 * is not right is reported as index b + voff (LD; a constant 0 when none is) */
enum { IR_NN = 1, IR_INB = 2, IR_HASV = 4, IR_COLD = 8, IR_SUM = 16, IR_ELEM = 32, IR_AT = 64 };
typedef enum { CC_EQ, CC_NE, CC_LT, CC_LE, CC_GT, CC_GE } paot_cc;

typedef uint32_t paot_opnd;
#define PAOT_K 0x80000000u       /* | index into consts */

typedef struct {
    uint8_t op, w, cc, flags;
    int32_t d;
    paot_opnd a, b;
    int32_t x;
    int32_t site;
    int16_t off, voff;
} paot_ins;

typedef struct {
    union { int64_t i; float f; } v;
    uint8_t is_float;
} paot_const;

typedef struct {
    const char *name;            /* a local, a param or an ivar; NULL for a temporary */
    uint8_t type;
} paot_reg;

/* The type of an array's elements as a register holds them */
static inline int paot_elem_type(int array)
{
    switch (array) {
    case PAOT_AI64: return PAOT_I64;
    case PAOT_AF32: return PAOT_F32;
    case PAOT_ABOOL: return PAOT_BOOL;
    default: return PAOT_I32;    /* a String's bytes too */
    }
}

typedef enum { AR_PARAM, AR_IVAR, AR_CONST } paot_akind;

/* An array or a String a function touches. It cannot move or change its
 * length during a call, so pointer and length may stay in registers. */
typedef struct {
    const char *name;
    int32_t index;               /* of the parameter, ivar slot, or unit const array */
    uint8_t kind;                /* paot_akind */
    uint8_t type;                /* PAOT_AI32 .. PAOT_STR */
    uint8_t written;
} paot_aref;

/* A number ivar kept in a register: read from its slot at entry */
typedef struct {
    int32_t slot;
    int32_t reg;
    uint8_t written;             /* by this function itself */
} paot_shadow;

typedef struct {
    const char *name;
    uint8_t type;
    int32_t reg;                 /* number parameters, else -1 */
    int32_t aref;                /* array parameters, else -1 */
    uint8_t written;             /* array parameters: elements, callees included */
} paot_param;

/* A growing array in the arena */
#define PAOT_VEC(T) struct { T *v; int32_t n, cap; }

typedef struct {
    const char *name;            /* "step" */
    const char *full;            /* "Ship#step" */
    int32_t cls;
    int32_t line;
    uint8_t ret;
    int32_t ret_aref;            /* the one array every return gives; -1 none yet, -2 not one */
    int32_t nparams;
    paot_param *params;
    int32_t nlabels;
    uint8_t *ivar_use;           /* per slot of the class, callees included; padded with 0 */
    int32_t nivar_use;
    PAOT_VEC(paot_reg) regs;
    PAOT_VEC(paot_ins) ins;
    PAOT_VEC(paot_const) consts;
    PAOT_VEC(paot_aref) arefs;
    PAOT_VEC(paot_shadow) shadows;
    PAOT_VEC(paot_opnd) args;
    /* what a machine code backend tells about it */
    int32_t code_at, code_size;  /* in the image */
    int32_t frame, stack;        /* bytes; stack: with the methods it calls */
    uint8_t refused;             /* by that backend */
} paot_func;

typedef struct {
    const char *name;
    uint8_t type;                /* PAOT_AI32, PAOT_AI64, PAOT_AF32; elements are packed */
    uint8_t used;
    int32_t n;
    paot_slot *v;
} paot_karray;

typedef struct {
    const char *name;
    PAOT_VEC(paot_var) ivars;
} paot_cls;

struct paot_unit {
    paot_alloc alloc;
    struct paot_chunk *chunks;
    int32_t nfuncs;
    paot_func **funcs;           /* callees first */
    PAOT_VEC(paot_cls) classes;
    PAOT_VEC(paot_karray) karrays;
    PAOT_VEC(paot_site) sites;
    PAOT_VEC(paot_note) notes;
};

/* Does function f write shadow s to its slot before calling g / read it back? */
static inline int paot_call_flush(const paot_func *g, const paot_shadow *s)
{
    return s->written && s->slot < g->nivar_use && g->ivar_use[s->slot] != 0;
}

static inline int paot_call_reload(const paot_func *g, const paot_shadow *s)
{
    return s->slot < g->nivar_use && (g->ivar_use[s->slot] & PAOT_V_WRITE) != 0;
}

#endif
