/* The instructions of the ESP32-S3's CPU (Xtensa LX7) that paot_xtensa.c
 * writes, as numbers of three bytes, or two for the short forms. Operands are
 * in the order of the assembler. test/xtensa_asm.c compares each with as. */
#ifndef PAOT_XTENSA_ASM_H
#define PAOT_XTENSA_ASM_H

#include <stdbool.h>
#include <stdint.h>

/* op2, op1, r, s, t, op0: four bits each, op0 lowest */
static inline uint32_t xt_rrr(uint32_t op2, uint32_t op1, int r, int s, int t, uint32_t op0)
{
    return op2 << 20 | op1 << 16 | (uint32_t)r << 12 | (uint32_t)s << 8 | (uint32_t)t << 4 | op0;
}

static inline int xt_size(uint32_t w) { return (w & 8) ? 2 : 3; }

/* r = s op t: X(name, op2, op1) */
#define XT_REG(X) \
    X(and, 1, 0) X(or, 2, 0) X(xor, 3, 0) X(add, 8, 0) X(addx2, 9, 0) X(addx4, 10, 0) X(addx8, 11, 0) X(sub, 12, 0) \
    X(src, 8, 1) X(mull, 8, 2) X(muluh, 10, 2) X(mulsh, 11, 2) X(quou, 12, 2) X(quos, 13, 2) X(remu, 14, 2) X(rems, 15, 2)
/* r = op of t: X(name, op2, op1, s) */
#define XT_ONE(X) X(neg, 6, 0, 0) X(abs, 6, 0, 1) X(srl, 9, 1, 0) X(sra, 11, 1, 0)
/* t = memory at s + offset, a multiple of the size up to 255 times it: X(name, r, log2 of the size) */
#define XT_MEM(X) X(l8ui, 0, 0) X(l32i, 2, 2) X(s8i, 4, 0) X(s32i, 6, 2)
/* to pc + 4 + offset within -128..127 when s op t: X(name, r) */
#define XT_BRANCH(X) X(beq, 1) X(blt, 2) X(bltu, 3) X(bne, 9) X(bge, 10) X(bgeu, 11)
/* the same with a constant of xt_b4 (xt_b4u): X(name, n, m) */
#define XT_BRANCHI(X) X(beqi, 2, 0) X(bnei, 2, 1) X(blti, 2, 2) X(bgei, 2, 3) X(bltui, 3, 2) X(bgeui, 3, 3)
/* to pc + 4 + offset within -2048..2047 when s op 0: X(name, m) */
#define XT_BRANCHZ(X) X(beqz, 0) X(bnez, 1) X(bltz, 2) X(bgez, 3)

#define X(name, op2, op1) static inline uint32_t xt_##name(int r, int s, int t) { return xt_rrr(op2, op1, r, s, t, 0); }
XT_REG(X)
#undef X
#define X(name, op2, op1, s) static inline uint32_t xt_##name(int r, int t) { return xt_rrr(op2, op1, r, s, t, 0); }
XT_ONE(X)
#undef X
#define X(name, r, log) static inline uint32_t xt_##name(int t, int s, int32_t off) \
    { return (uint32_t)(off >> log) << 16 | xt_rrr(0, 0, r, s, t, 2); }
XT_MEM(X)
#undef X
#define X(name, r) static inline uint32_t xt_##name(int s, int t, int32_t off) \
    { return ((uint32_t)off & 0xff) << 16 | xt_rrr(0, 0, r, s, t, 7); }
XT_BRANCH(X)
#undef X
#define X(name, n, m) static inline uint32_t xt_##name(int s, int code, int32_t off) \
    { return ((uint32_t)off & 0xff) << 16 | xt_rrr(0, 0, code, s, m << 2 | n, 6); }
XT_BRANCHI(X)
#undef X
#define X(name, m) static inline uint32_t xt_##name(int s, int32_t off) \
    { return ((uint32_t)off & 0xfff) << 12 | xt_rrr(0, 0, 0, s, m << 2 | 1, 6); }
XT_BRANCHZ(X)
#undef X

/* what the four bits of beqi.. and of bltui, bgeui mean, but the first two of the latter */
#define XT_B4 { -1, 1, 2, 3, 4, 5, 6, 7, 8, 10, 12, 16, 32, 64, 128, 256 }
#define XT_B4U { 32768, 65536 }

static inline uint32_t xt_sll(int r, int s) { return xt_rrr(10, 1, r, s, 0, 0); }
static inline uint32_t xt_ssr(int s) { return xt_rrr(4, 0, 0, s, 0, 0); }       /* before srl, sra, src */
static inline uint32_t xt_ssl(int s) { return xt_rrr(4, 0, 1, s, 0, 0); }       /* before sll, src */
static inline uint32_t xt_ssai(int n) { return xt_rrr(4, 0, 4, n & 15, n >> 4, 0); }
static inline uint32_t xt_slli(int r, int s, int n) { return xt_rrr((uint32_t)(32 - n) >> 4, 1, r, s, (32 - n) & 15, 0); }   /* 1..31 */
static inline uint32_t xt_srai(int r, int t, int n) { return xt_rrr(2u | (uint32_t)n >> 4, 1, r, n & 15, t, 0); }            /* 0..31 */
/* bits of t from n on, k of them (1..16) */
static inline uint32_t xt_extui(int r, int t, int n, int k) { return xt_rrr((uint32_t)k - 1, 4u | (uint32_t)n >> 4, r, n & 15, t, 0); }
static inline uint32_t xt_nsau(int t, int s) { return xt_rrr(4, 0, 15, s, t, 0); }
static inline uint32_t xt_addi(int t, int s, int32_t v) { return ((uint32_t)v & 0xff) << 16 | xt_rrr(0, 0, 12, s, t, 2); }
/* a multiple of 256 within -32768..32512 */
static inline uint32_t xt_addmi(int t, int s, int32_t v) { return ((uint32_t)(v >> 8) & 0xff) << 16 | xt_rrr(0, 0, 13, s, t, 2); }
static inline uint32_t xt_movi(int t, int32_t v) { return ((uint32_t)v & 0xff) << 16 | xt_rrr(0, 0, 10, (int)((uint32_t)v >> 8 & 15), t, 2); }
static inline bool xt_movi_fits(int64_t v) { return v >= -2048 && v <= 2047; }
/* the word at (pc + 3 & ~3) + off, off within -262144..-4 */
static inline uint32_t xt_l32r(int t, int32_t off) { return ((uint32_t)off >> 2 & 0xffff) << 8 | (uint32_t)t << 4 | 1; }
/* to pc + 4 + off within -131072..131071 */
static inline uint32_t xt_j(int32_t off) { return ((uint32_t)off & 0x3ffff) << 6 | 6; }
/* to (pc & ~3) + 4 + off, a multiple of 4 within -524288..524284; the callee's a0 is this method's a8 */
static inline uint32_t xt_call8(int32_t off) { return ((uint32_t)off >> 2 & 0x3ffff) << 6 | 0x25; }
static inline uint32_t xt_callx8(int s) { return xt_rrr(0, 0, 0, s, 14, 0); }
static inline uint32_t xt_entry(int32_t frame) { return (uint32_t)frame >> 3 << 12 | 0x136; }      /* a multiple of 8 */

/* float registers. r = s op t: X(name, op2) */
#define XT_FREG(X) X(add_s, 0) X(sub_s, 1) X(mul_s, 2)
/* r = op of s: X(name, t, "f" or "a", "f" or "a") */
#define XT_FONE(X) X(mov_s, 0, "f", "f") X(abs_s, 1, "f", "f") X(rfr, 4, "a", "f") X(wfr, 5, "f", "a") X(neg_s, 6, "f", "f")
/* boolean register r = s op t; false with NaN: X(name, op2) */
#define XT_FCMP(X) X(oeq_s, 2) X(olt_s, 4) X(ole_s, 6)

#define X(name, op2) static inline uint32_t xt_##name(int r, int s, int t) { return xt_rrr(op2, 10, r, s, t, 0); }
XT_FREG(X)
#undef X
#define X(name, t, d, a) static inline uint32_t xt_##name(int r, int s) { return xt_rrr(15, 10, r, s, t, 0); }
XT_FONE(X)
#undef X
#define X(name, op2) static inline uint32_t xt_##name(int r, int s, int t) { return xt_rrr(op2, 11, r, s, t, 0); }
XT_FCMP(X)
#undef X
static inline uint32_t xt_const_s(int r, int n) { return xt_rrr(15, 10, r, n, 3, 0); }     /* 0, 1, 2 and for 3: 0.5 */
static inline uint32_t xt_trunc_s(int r, int s) { return xt_rrr(9, 10, r, s, 0, 0); }      /* to int32, the nearest one for others */
static inline uint32_t xt_float_s(int r, int s) { return xt_rrr(12, 10, r, s, 0, 0); }
static inline uint32_t xt_ufloat_s(int r, int s) { return xt_rrr(13, 10, r, s, 0, 0); }
static inline uint32_t xt_lsi(int t, int s, int32_t off) { return (uint32_t)(off >> 2) << 16 | xt_rrr(0, 0, 0, s, t, 3); }
static inline uint32_t xt_ssi(int t, int s, int32_t off) { return (uint32_t)(off >> 2) << 16 | xt_rrr(0, 0, 4, s, t, 3); }
static inline uint32_t xt_bf(int b, int32_t off) { return ((uint32_t)off & 0xff) << 16 | xt_rrr(0, 0, 0, b, 7, 6); }
static inline uint32_t xt_bt(int b, int32_t off) { return ((uint32_t)off & 0xff) << 16 | xt_rrr(0, 0, 1, b, 7, 6); }

#define XT_RETW 0xf01du          /* retw.n */
#define XT_NOP 0xf03du           /* nop.n */

/* The form of two bytes that does the same, or w */
static inline uint32_t xt_short(uint32_t w)
{
    uint32_t r = w >> 12 & 15, s = w >> 8 & 15, t = w >> 4 & 15, imm = w >> 16 & 0xff;
    if ((w & 0xff000f) == 0x800000) return r << 12 | s << 8 | t << 4 | 10;                    /* add */
    if ((w & 0xff000f) == 0x200000 && s == t) return s << 8 | r << 4 | 13;                    /* or: mov */
    if ((w & 15) != 2) return w;
    if (r == 12 && ((imm >= 1 && imm <= 15) || imm == 0xff)) return t << 12 | s << 8 | (imm == 0xff ? 0 : imm) << 4 | 11;
    if ((r == 2 || r == 6) && imm <= 15) return imm << 12 | s << 8 | t << 4 | (r == 2 ? 8u : 9u);
    if (r == 10) {
        int32_t v = (int32_t)((s << 8 | imm) << 20) >> 20;
        if (v >= -32 && v <= 95) return ((uint32_t)v & 15) << 12 | t << 8 | ((uint32_t)v >> 4 & 7) << 4 | 12;
    }
    return w;
}

/* A branch on the opposite condition */
static inline uint32_t xt_opposite(uint32_t w)
{
    return w ^ ((w & 15) == 7 ? 0x8000u : (w & 0xff) == 0x76 ? 0x1000u : 0x40u);
}

#endif
