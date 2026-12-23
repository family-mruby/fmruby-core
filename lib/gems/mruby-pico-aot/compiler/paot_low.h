/* What lowering a method shares between its two files: paot_expr.c has the
 * values, the operations and every check of a type, paot_lower.c the
 * statements, the signature and the method as a whole. */
#ifndef PAOT_LOW_H
#define PAOT_LOW_H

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

/* ---- paot_expr.c ---- */
_Noreturn void paot_no(low *w, const char *why);
#define NO(w, ...) paot_no((w), paot_fmt((w)->c, __VA_ARGS__))
paot_ins *paot_put(low *w, paot_op op, int32_t d, paot_opnd a, paot_opnd b);
int32_t paot_new_reg(low *w, int type, const char *name);
paot_opnd paot_konst_int(low *w, int64_t v);
int32_t paot_label(low *w);
void paot_put_label(low *w, int32_t l);
void paot_jump(low *w, int32_t l);
void paot_put_into(low *w, ev *e, const dest *to, int32_t *reg);
uint8_t *paot_seen_copy(low *w);
void paot_seen_join(low *w, const uint8_t *seen, bool dead);
local *paot_find_local(low *w, pm_constant_id_t id);
void paot_set_seen(low *w, const local *v);
int32_t paot_aref_of(low *w, paot_akind kind, int32_t index, int type, const char *name);
const pm_node_t *paot_unwrap(const pm_node_t *n);
void paot_cond(low *w, const pm_node_t *n, int32_t l, bool when);
void paot_expr(low *w, const pm_node_t *n, const dest *to, ev *out);
static inline bool is_int(int t) { return t <= PAOT_I64; }

/* ---- paot_lower.c ---- */
void paot_stmt(low *w, const pm_node_t *n);

#endif
