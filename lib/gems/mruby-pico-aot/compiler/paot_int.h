/* Shared by the compiler's own files: memory, text, the class table, ranges. */
#ifndef PAOT_INT_H
#define PAOT_INT_H

#include <setjmp.h>
#include <string.h>

#include "prism.h"

#include "paot_ir.h"

/* Nodes from the method down. A frame of the walk is well under 200 bytes. */
#ifndef PAOT_MAX_DEPTH
#define PAOT_MAX_DEPTH 100
#endif
#define PAOT_MAX_NESTING 16      /* classes in classes */
/* Kept a function of its own: smaller frames in the walks, less code for the backend */
#define APART __attribute__((noinline))

typedef struct paot_chunk {
    struct paot_chunk *next;
    size_t used, cap;
    bool alone;                  /* one block, which paot_drop can free */
} paot_chunk;

typedef enum { CM_OTHER, CM_NATIVE, CM_TYPE, CM_RBS } paot_ckind;

typedef struct {
    uint32_t start, len;
    int32_t line;
    uint8_t kind;
    uint8_t alone;               /* nothing but blanks before it */
    uint8_t claimed;
} paot_comment;

/* A class body: what `cls` is in, for the lookup of constants */
typedef struct {
    int32_t cls;
    int32_t outer;               /* -1: none */
} paot_scope;

typedef struct {
    int32_t cls;
    int32_t scope;
    const char *name;
    const pm_node_t *value;      /* NULL: defined more than once */
    int32_t karray;              /* -1 until used as an array */
    uint8_t busy;
} paot_kdef;

typedef struct {
    int32_t cls;
    const char *name;
    const char *text;            /* as written */
    int32_t line;
    int32_t slot;                /* in the class's ivars, -1 until a method uses it */
} paot_ivdef;

typedef enum { MS_PLAIN, MS_WAIT, MS_DONE, MS_REFUSED } paot_mstate;

typedef struct {
    const pm_def_node_t *def;
    const char *name;
    const char *full;
    int32_t cls;
    int32_t scope;
    int32_t line;
    int32_t type_comment;
    int32_t func;                /* index into unit->funcs when MS_DONE */
    uint8_t state;
    uint8_t twice;
} paot_mdef;

typedef struct {
    paot_unit *u;
    const pm_parser_t *parser;
    const uint8_t *src;
    size_t len;
    unsigned flags;
    const pm_line_offset_list_t *lines;
    jmp_buf oom;                 /* this struct is in the arena, not on the stack */
    jmp_buf refuse;
    paot_chunk *work;            /* what paot_new gives while `working`: freed by paot_work_done */
    bool working;
    void (*parsed)(void *ud);
    void *parsed_ud;
    const paot_consts *outside;
    const char *why;
    int32_t why_line;
    PAOT_VEC(paot_comment) comments;
    PAOT_VEC(paot_scope) scopes;
    PAOT_VEC(paot_kdef) consts;
    PAOT_VEC(int32_t) shared;    /* karrays that came from outside */
    PAOT_VEC(paot_ivdef) ivars;
    PAOT_VEC(paot_mdef) methods;
} paot_comp;

/* ---- memory (paot_util.c) ---- */
void *paot_new(paot_comp *c, size_t n);          /* zeroed; does not return on failure */
void paot_drop(paot_comp *c, const void *v);     /* frees a big block early; others stay until the end */
void paot_work_done(paot_comp *c);
void *paot_grow(paot_comp *c, void *v, int32_t n, int32_t *cap, size_t size);
void *paot_grow_kept(paot_comp *c, void *v, int32_t n, int32_t *cap, size_t size);
/* For what outlives a method while one is worked on: what is allocated until
 * paot_keep_end(c, the result) is kept */
static inline bool paot_keep(paot_comp *c)
{
    bool was = c->working;
    c->working = false;
    return was;
}
static inline void paot_keep_end(paot_comp *c, bool was) { c->working = was; }
#define PUSH(c, vec) (((vec).n == (vec).cap ? \
    (void)((vec).v = paot_grow((c), (vec).v, (vec).n, &(vec).cap, sizeof *(vec).v)) : (void)0), \
    &(vec).v[(vec).n++])
/* The same for a vector that outlives the method worked on */
#define PUSH_KEPT(c, vec) (((vec).n == (vec).cap ? \
    (void)((vec).v = paot_grow_kept((c), (vec).v, (vec).n, &(vec).cap, sizeof *(vec).v)) : (void)0), \
    &(vec).v[(vec).n++])

/* ---- text ---- */
/* %s string, %d int32_t, %l int64_t. The result is in the arena. */
const char *paot_fmt(paot_comp *c, const char *f, ...);
const char *paot_dup(paot_comp *c, const uint8_t *s, size_t n);
const char *paot_id(paot_comp *c, pm_constant_id_t id);
bool paot_id_is(paot_comp *c, pm_constant_id_t id, const char *s);
int32_t paot_line_at(paot_comp *c, uint32_t offset);
int32_t paot_line(paot_comp *c, const pm_node_t *n);
int32_t paot_last_line(paot_comp *c, const pm_node_t *n);

_Noreturn void paot_refuse(paot_comp *c, int32_t line, const char *why);
void paot_add_note(paot_comp *c, int32_t line, const char *method, const char *text);
void paot_sort_notes(paot_unit *u);

/* A type's name: its paot_type, or -1. "Float" is -1. */
int paot_parse_type(const char *s, size_t n);

/* ---- constants (paot_front.c) ---- */
paot_kdef *paot_find_const(paot_comp *c, int32_t cls, const char *name);
bool paot_const_is_array(const paot_kdef *k);
void paot_const_number(paot_comp *c, int32_t scope, const pm_node_t *n, int depth, paot_number *out);
int32_t paot_const_array(paot_comp *c, paot_kdef *k, int32_t line);
/* The same for a constant this file does not have in the class: n is its name
 * or its path. True: a number; false: *karray. Refuses what is neither. */
bool paot_const_outside(paot_comp *c, int32_t scope, const pm_node_t *n, int32_t line, paot_number *out, int32_t *karray);
bool paot_int_literal(const pm_integer_t *v, int64_t *out);

/* ---- a method (paot_lower.c) ---- */
paot_func *paot_lower(paot_comp *c, paot_mdef *m);

/* ---- fewer checks (paot_opt.c) ---- */
void paot_optimize(paot_comp *c, paot_func *f);

/* ---- ranges of integers (paot_range.c) ---- */
/* lo..hi of a result; wide: it can need more than 64 bits (lo and hi are then
 * those of the results that do fit) */
typedef struct { int64_t lo, hi; bool wide; } paot_range;
paot_range paot_r_add(paot_range a, paot_range b);
paot_range paot_r_sub(paot_range a, paot_range b);
paot_range paot_r_mul(paot_range a, paot_range b);
paot_range paot_r_div(paot_range a, paot_range b);     /* b without 0 */
paot_range paot_r_mod(paot_range a, paot_range b);     /* b without 0 */
paot_range paot_r_and(paot_range a, paot_range b);
paot_range paot_r_or(paot_range a, paot_range b);
paot_range paot_r_xor(paot_range a, paot_range b);
paot_range paot_r_shl(paot_range a, paot_range n);     /* n within 0..62 */
paot_range paot_r_shr(paot_range a, paot_range n);     /* n within 0..63 */
paot_range paot_r_abs(paot_range a);
paot_range paot_r_type(int type);
int paot_r_fit(paot_range r);                          /* I32, else U32, else I64 */
bool paot_r_in(paot_range r, int type);

#endif
