/*
 * Shared by the files that write machine code for the ESP32-S3 (Xtensa LX7
 * with windowed registers):
 *   paot_xtensa.c        a method as a whole: entry, arrays, calls, distances
 *   paot_xtensa_reg.c    registers, the frame, branches, the firmware's functions
 *   paot_xtensa_int.c    integers
 *   paot_xtensa_float.c  float32
 *
 * It works like the one for the P4 (paot_rv32.h): one IR instruction after the
 * other on the places paot_allocate() gave, the stubs behind the method.
 *
 * Registers: a call8 leaves a2..a7 as they are and loses a8..a15, all float
 * registers and the booleans. A method gets ctx and args in a2 and a3 and
 * returns in a2; what it calls gets its arguments in a10.. and returns in a10.
 * T0..T3 are a9, a10, a11, a8 and FT0, FT1 are f14, f15: they never hold a
 * cell. So arguments in a10 and a11 overwrite nothing; what goes to a12..a15
 * has to be read before. No register reads as 0.
 *
 * The frame, from a1: arguments of a call; where one of the firmware's
 * functions is called, 16 bytes and the registers it may lose; then the cells
 * that got no register; then the 32 bytes the exceptions of the register
 * windows write to. There is nothing to save at entry.
 *
 * Code can only be read by whole words, at the address it runs at: the words
 * of l32r stand in front of the method, everything else is behind the code of
 * all methods, where the loader gives pointers the address data is read at.
 */
#ifndef PAOT_XTENSA_H
#define PAOT_XTENSA_H

#include "paot_gen.h"
#include "paot_xtensa_asm.h"

enum { SP = 1, A2 = 2, A3 = 3, A12 = 12, A13, A14, A15, T0 = 9, T1 = 10, T2 = 11, T3 = 8 };
enum { FT0 = 14, FT1 = 15 };

/* paot_ctx, paot_val and paot_fns on a 32-bit CPU (test/board_run.c looks) */
enum { CTX_STOP = 0, CTX_IV = 4, CTX_RET = 8, CTX_VALUE = 16, CTX_FNS = 24 };
enum { VAL_TT = 8 };
enum { FN_DIV64, FN_MOD64, FN_FMOD32, FN_I64_TO_F32, FN_F32_TO_I64, FN_F64_TO_F32, FN_F32_TO_F64,
       FN_DIV32F, FN_SQRT32, FN_MULT64, FN_SHIFT_LEFT, FN_SHIFT_RIGHT };

/* fix.kind. NEAR and ZERO: a branch that reaches 127 and 2047 bytes; farther
 * away it is turned round, over a jump. CALL: label is an offset in the image.
 * WORD: l32r of the number label; ARRAY: of the address of constant array label */
enum { FIX_JUMP, FIX_NEAR, FIX_ZERO, FIX_CALL, FIX_WORD, FIX_ARRAY };

/* ---- paot_xtensa_reg.c ---- */
extern const paot_regset paot_xtensa_regs;

void xg_ins(gen *o, uint32_t w);             /* in its short form when it has one */
void xg_const(gen *o, int r, int32_t v);
void xg_move(gen *o, int d, int s);
void xg_fmove(gen *o, int d, int s);
void xg_add(gen *o, int d, int s, int32_t v);        /* d = s + v; v within -32768..32639 */
/* The register that holds w (float32 a), or t after loading it there. A float
 * constant takes T3 */
int xg_rd(gen *o, word w, int t);
int xg_frd(gen *o, paot_opnd a, int t);
/* As pg_dest and the others of paot_rv32_reg.c */
int xg_dest(gen *o, int32_t d, int part, uint32_t not_yet, int t);
void xg_keep(gen *o, int32_t d, int part, int r);
void xg_keep_const(gen *o, int32_t d, int part, int32_t v, int t);
int xg_fdest(gen *o, int32_t d, int t);
void xg_fkeep(gen *o, int32_t d, int r);
void xg_keep_int(gen *o, int32_t d, int r, bool sign);
/* Loads and stores reach 0..1020 bytes: the register to do it from and, in
 * *off, the rest, so that *off + last is within reach. p, or t */
int xg_base(gen *o, int p, int32_t *off, int last, int t);

void xg_jump(gen *o, int32_t label);
void xg_near(gen *o, uint32_t w, int32_t label);     /* w: xt_beq(..., 0) and its like */
void xg_zero(gen *o, uint32_t w, int32_t label);     /* w: xt_beqz(..., 0) and its like */
/* To a stub, when a != b. t is lost: this form reaches it more often */
void xg_unless_same(gen *o, int a, int b, int t, int32_t label);
/* To a stub, when r != v */
void xg_unless(gen *o, int r, int32_t v, int t, int32_t label);

void xg_save(gen *o, bool floats, bool back);
void xg_find_fn(gen *o, int fn);             /* T3 = the function */
void xg_call_fn(gen *o);
void xg_two_wide(gen *o, paot_opnd a, paot_opnd b);  /* a10..a13 = a, b as int64, by the frame */

/* ---- paot_xtensa_int.c ---- */
void xg_branch_if(gen *o, bool when, paot_cc cc, int w, paot_opnd a, paot_opnd b, int32_t label);
void xg_compare(gen *o, const paot_ins *i);
void xg_bits(gen *o, const paot_ins *i);
void xg_add_sub(gen *o, const paot_ins *i);
void xg_multiply(gen *o, const paot_ins *i);
void xg_add_sub_trap(gen *o, const paot_ins *i);
void xg_multiply_trap(gen *o, const paot_ins *i);
void xg_shift_left(gen *o, const paot_ins *i);
void xg_shift_right(gen *o, const paot_ins *i);
void xg_shift_trap(gen *o, const paot_ins *i);
void xg_divide(gen *o, const paot_ins *i);
void xg_absolute(gen *o, const paot_ins *i);
void xg_check_fit(gen *o, const paot_ins *i);
/* The S_WIDE stubs of DIV, DIVT, MOD, MULT, SHLT, SHRT */
void xg_wide(gen *o, const paot_ins *i, int32_t back);

/* ---- paot_xtensa_float.c ---- */
/* b0 = a cc b, or the opposite of it (the result) */
bool xg_fcompare(gen *o, paot_cc cc, paot_opnd a, paot_opnd b);
void xg_float(gen *o, const paot_ins *i);
void xg_int_to_float(gen *o, const paot_ins *i);
void xg_float_to_int(gen *o, const paot_ins *i);
void xg_load_float(gen *o, const paot_ins *i);
void xg_store_float(gen *o, const paot_ins *i);
/* The stubs of I2F, F2I and LD */
void xg_float_stub(gen *o, const paot_ins *i, const stub *t);

#endif
