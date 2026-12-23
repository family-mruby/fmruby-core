/*
 * What the backends that write machine code instruction by instruction share
 * (paot_gen.c): where an operand is, labels, distances to fill in, and the
 * stubs: what a check does when it fails, and other ways seldom taken, which
 * stand behind the method. A backend has its own files for all that names an
 * instruction.
 */
#ifndef PAOT_GEN_H
#define PAOT_GEN_H

#include "paot_mach.h"

/* A place is a register: 0..31, a float register + 32, or in the frame */
#define PG_FLOAT 32

/* A word that can be read: a constant, a register or a word of the frame, or
 * the sign of one of these (0 or -1) */
typedef struct { uint8_t kind, reg, sign; int32_t v; } word;
enum { W_CONST, W_REG, W_FRAME };

/* An instruction whose distance is filled in when the method is whole. kind and
 * what label is, but for a jump and a branch, are the backend's own */
typedef struct { int32_t at, label; uint8_t kind, far; } fix;

typedef enum {
    S_VALUE,                     /* fails: value = a + off */
    S_ZERO,                      /* fails: value = 0 */
    S_PAIR,                      /* fails: value = registers lo, hi */
    S_OVER,                      /* fails: value = lo, which has the wrong sign */
    S_SUM,                       /* CHK.SUM: a may be the marker b */
    S_STOP,
    /* these come back */
    S_WRAP,                      /* a negative index */
    S_WIDE,                      /* the int64 way of an instruction, when int32 is not enough */
    S_ELEM                       /* an Integer in an Array[float32] */
} skind;

typedef struct {
    int32_t label, back;
    int32_t ins;
    int32_t site;
    paot_opnd a;
    int16_t off;
    uint8_t kind, lo, hi;
} stub;

typedef struct {
    paot_img *g;
    paot_mach *m;
    paot_comp *c;
    paot_func *f;
    int32_t i;                   /* the instruction being written */
    uint64_t used;               /* registers written, as places */
    int32_t area;                /* the frame up to the cells */
    int32_t epilogue, fail, fail32;      /* labels */
    int32_t placed;              /* where the last label is: what stands before may not have run */
    PAOT_VEC(uint32_t) code;
    PAOT_VEC(int32_t) labels;    /* where they are, or -1. The first ins.n are the instructions */
    PAOT_VEC(fix) fixes;
    PAOT_VEC(stub) stubs;
} gen;

void pg_ins(gen *o, uint32_t w);
/* What a register is written with goes through these: the registers to save
 * follow from it. They return it. */
int pg_to(gen *o, int r);
int pg_fto(gen *o, int r);

word pg_cell(const gen *o, int32_t c);
word pg_low(const gen *o, paot_opnd a);
word pg_high(const gen *o, paot_opnd a);

int32_t pg_label(gen *o);
void pg_fix(gen *o, int kind, int32_t label);        /* of the instruction that comes next */
int32_t pg_stub(gen *o, skind kind, int32_t site, paot_opnd a, int off, int lo, int hi);
int32_t pg_stub_back(gen *o, skind kind, int32_t site, paot_opnd a);
void pg_back_here(gen *o, int32_t l);        /* where that stub goes on */

/* Registers a call may lose that are needed after this instruction, but d's */
uint64_t pg_in_danger(const gen *o, bool floats);
int pg_save_words(gen *o);

bool pg_is_float(const gen *o, paot_opnd a);
/* What fits one word: 1 signed, 2 unsigned, 0 neither */
int pg_one_word(const gen *o, paot_opnd a);
paot_cc pg_opposite(paot_cc cc);
/* Is instruction k the next one that does something? */
bool pg_is_next(const gen *o, int32_t k);
/* For a jump back to label x where a branch out of the loop stands: that
 * branch, and *in = the instruction after it. NULL: jump */
const paot_ins *pg_loop_test(const gen *o, int32_t x, int32_t *in);

static inline word pg_k(int32_t v)
{
    word w = { W_CONST, 0, 0, v };
    return w;
}
static inline int32_t pg_frame_at(const gen *o, int place) { return o->area + 4 * (place - PAOT_IN_FRAME); }
static inline bool pg_is_const(paot_opnd a) { return (a & PAOT_K) != 0; }
static inline int64_t pg_const_of(const gen *o, paot_opnd a) { return o->f->consts.v[a & ~PAOT_K].v.i; }
static inline int pg_type(const gen *o, paot_opnd a) { return (a & PAOT_K) ? PAOT_I64 : o->f->regs.v[a].type; }
/* The registers these words are in: not to be written yet */
static inline uint32_t pg_busy(word w) { return w.kind == W_REG ? 1u << w.reg : 0; }
static inline bool pg_need(const gen *o, int32_t d, int part) { return paot_needed(o->m, d, part, o->i); }
static inline void pg_place(gen *o, int32_t l) { o->placed = o->labels.v[l] = o->code.n; }
static inline int32_t pg_fail_zero(gen *o, int32_t site) { return pg_stub(o, S_ZERO, site, 0, 0, 0, 0); }
static inline int32_t pg_fail_value(gen *o, int32_t site, paot_opnd a, int off) { return pg_stub(o, S_VALUE, site, a, off, 0, 0); }

#endif
