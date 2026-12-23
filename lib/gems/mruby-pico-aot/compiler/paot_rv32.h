/*
 * Shared by the files that write RV32IMF for the ESP32-P4:
 *   paot_rv32.c        a method as a whole: entry, arrays, calls, distances
 *   paot_rv32_reg.c    registers, the frame, labels, the firmware's functions
 *   paot_rv32_int.c    integers and branches
 *   paot_rv32_float.c  float32
 *
 * One IR instruction after the other, each on the places paot_allocate() gave;
 * what a check does when it fails, and other ways seldom taken, stand behind
 * the method (the stubs), so that the usual way runs straight.
 *
 * A method's code is int32_t f(paot_ctx *c, const paot_slot *args), like a
 * paot_entry, and methods call each other the same way: arguments go through
 * the caller's frame, the result through c->ret.
 *
 * The frame: 0..area: arguments of a call; where one of the firmware's
 * functions is called, 16 bytes and the registers it may not lose; then the
 * cells that got no register; then the saved registers.
 *
 * T0..T3 and FT0, FT1 never hold a cell. An instruction that writes a part of
 * d before it has read all its operands looks at whether they share a register
 * (busy).
 */
#ifndef PAOT_RV32_H
#define PAOT_RV32_H

#include "paot_gen.h"
#include "paot_rv32_asm.h"

enum { ZERO = 0, RA = 1, SP = 2, A0 = 10, A1, A2, A3, A4, A5, A6, A7, T0 = 5, T1 = 6, T2 = 7, T3 = RA };
enum { FT0 = 0, FT1 = 1, FA0 = 10, FA1 = 11 };

/* paot_ctx, paot_val and paot_fns on a 32-bit CPU (test/board_run.c looks) */
enum { CTX_STOP = 0, CTX_IV = 4, CTX_RET = 8, CTX_VALUE = 16, CTX_FNS = 24 };
enum { VAL_TT = 8 };
enum { FN_DIV64, FN_MOD64, FN_FMOD32, FN_I64_TO_F32, FN_F32_TO_I64, FN_F64_TO_F32, FN_F32_TO_F64 };

typedef enum { FIX_JUMP, FIX_BRANCH, FIX_CALL, FIX_ADDRESS } fixkind;    /* label of the last two: the offset in the image */

/* ---- paot_rv32_reg.c ---- */
extern const paot_regset paot_rv32_regs;

void pg_const(gen *o, int r, int32_t v);
void pg_move(gen *o, int d, int s);
void pg_fmove(gen *o, int d, int s);

/* The register that holds w (float32 a), or t after loading it there. A float
 * constant takes T3 */
int pg_rd(gen *o, word w, int t);
int pg_frd(gen *o, paot_opnd a, int t);
/* The register to make this part of d in: its own, unless it is busy or it has
 * none; then t, and pg_keep() brings it home */
int pg_dest(gen *o, int32_t d, int part, uint32_t not_yet, int t);
void pg_keep(gen *o, int32_t d, int part, int r);
int pg_fdest(gen *o, int32_t d, int t);
void pg_fkeep(gen *o, int32_t d, int r);
/* d = the low word in r and its sign, or 0 */
void pg_keep_int(gen *o, int32_t d, int r, bool sign);

void pg_jump(gen *o, int32_t label);
void pg_branch(gen *o, uint32_t f3, int a, int b, int32_t label);

/* In front of what loses the registers a call may lose: those needed after
 * this instruction (but d) go to the frame, and come back from there. Nothing
 * to do where paot_calls() is PAOT_CALLS: the allocator left them free. */
void pg_save(gen *o, bool floats, bool back);
/* T3 = the function; its arguments can be put in place after that */
void pg_find_fn(gen *o, int fn);
void pg_call_fn(gen *o);
/* a0..a3 = a, b as int64, by the frame */
void pg_two_wide(gen *o, paot_opnd a, paot_opnd b);

enum { BEQ = 0, BNE = 1, BLT = 4, BGE = 5, BLTU = 6, BGEU = 7 };

/* ---- paot_rv32_int.c ---- */
/* to label when (a cc b) == when, compared at w (float32 too) */
void pg_branch_if(gen *o, bool when, paot_cc cc, int w, paot_opnd a, paot_opnd b, int32_t label);
void pg_compare(gen *o, const paot_ins *i);
void pg_bits(gen *o, const paot_ins *i);
void pg_add_sub(gen *o, const paot_ins *i);
void pg_multiply(gen *o, const paot_ins *i);
void pg_add_sub_trap(gen *o, const paot_ins *i);
void pg_multiply_trap(gen *o, const paot_ins *i);
void pg_shift_left(gen *o, const paot_ins *i);
void pg_shift_right(gen *o, const paot_ins *i);
void pg_shift_trap(gen *o, const paot_ins *i);
void pg_divide(gen *o, const paot_ins *i);
void pg_absolute(gen *o, const paot_ins *i);
void pg_check_fit(gen *o, const paot_ins *i);
/* The S_WIDE stubs of DIV, DIVT, MOD, MULT, SHLT, SHRT */
void pg_wide(gen *o, const paot_ins *i, int32_t back);

/* ---- paot_rv32_float.c ---- */
int pg_fcompare(gen *o, paot_cc cc, paot_opnd a, paot_opnd b, int d, bool *negated);
void pg_float(gen *o, const paot_ins *i);
void pg_int_to_float(gen *o, const paot_ins *i);
void pg_float_to_int(gen *o, const paot_ins *i);
void pg_load_float(gen *o, const paot_ins *i);
void pg_store_float(gen *o, const paot_ins *i);
/* The stubs of I2F, F2I and LD */
void pg_float_stub(gen *o, const paot_ins *i, const stub *t);

#endif
