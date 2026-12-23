/*
 * What the machine code backends share. Nothing here knows a CPU beyond
 * "32-bit words, two of them for an int64".
 *
 *   paot_share()     the IR with addresses and lengths in registers of their
 *                    own, and nothing computed twice
 *   paot_allocate()  a place, a CPU register or a word of the frame, for every
 *                    IR register
 *   paot_image()     tables, text and constant arrays around the code
 */
#ifndef PAOT_MACH_H
#define PAOT_MACH_H

#include "paot_int.h"

#define PAOT_MAX_STACK 1024      /* bytes, of a method with those it calls */

/* An IR register is one cell, an int64 two (low, high). Each has one place
 * for the whole method; cells that are never needed at once share it. */
enum { PAOT_LO = 1, PAOT_HI = 2, PAOT_RARE = 4 };     /* RARE: only read when a check fails */
#define PAOT_IN_FRAME 64         /* place: >= this is word (place - this) of the frame */
#define PAOT_NO_PLACE (-1)       /* never needed */

typedef struct { int32_t reg; uint8_t parts; } paot_use;

typedef struct {
    const uint8_t *order;        /* the CPU's registers, the first choice first */
    int32_t n;
    uint64_t kept;               /* those a call keeps */
} paot_regset;

typedef struct {
    paot_comp *c;
    paot_unit *u;
    paot_func *f;                /* a copy: ins, regs, consts and arefs are ours */
    int32_t ctx, stop;           /* registers of paot_ctx * and of its stop flag's address */
    int32_t *ptr;                /* per array: the register of its address */
    paot_opnd *len;              /* and of its length, or a constant */
    int32_t *at;                 /* per label: its instruction */
    /* the places */
    int32_t *cell;               /* per register: its first cell */
    int32_t ncells;
    int16_t *place;              /* per cell */
    uint32_t *live;              /* per cell: needed after instruction i; bit ins.n: at the start */
    int32_t row;                 /* words of live per cell */
    int32_t frame_words;
    uint32_t *freq;              /* per instruction, how often it seems to run */
    paot_use *uses;              /* of the instruction looked at */
    int32_t nuses;
} paot_mach;

void paot_share(paot_mach *m);
void paot_allocate(paot_mach *m, const paot_regset *set);

static inline bool paot_live_at(const paot_mach *m, int32_t cell, int32_t i)
{
    return m->live[cell * m->row + (i >> 5)] >> (i & 31) & 1;
}

/* Is this part of register r needed after instruction i? */
static inline bool paot_needed(const paot_mach *m, int32_t r, int part, int32_t i)
{
    if (r < 0 || (part == PAOT_HI && m->f->regs.v[r].type != PAOT_I64)) return false;
    return paot_live_at(m, m->cell[r] + (part == PAOT_HI), i);
}

/* ---- the image ----------------------------------------------------------- */

typedef struct {
    paot_comp *c;
    paot_unit *u;
    PAOT_VEC(uint32_t) words;
    PAOT_VEC(uint32_t) relocs;   /* offsets of words the image's address is added to */
    int32_t *karray;             /* offsets of the constant arrays */
    int32_t divide_at;           /* for the backend: a routine methods share */
} paot_img;

/* A backend: the code of m->f at the end of the image. Refuses with
 * paot_refuse(); then what it added is cut off. */
typedef struct {
    void (*start)(paot_img *g);                        /* what methods share; may be NULL */
    void (*function)(paot_img *g, paot_mach *m);
} paot_backend;

extern const paot_backend paot_rv32;

#endif
