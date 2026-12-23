/* RV32IM and single precision F as words. test/rv32_asm.c compares each with as. */
#ifndef PAOT_RV32_ASM_H
#define PAOT_RV32_ASM_H

#include <stdbool.h>
#include <stdint.h>

static inline uint32_t rv_r(uint32_t f7, int rs2, int rs1, uint32_t f3, int rd, uint32_t op)
{
    return f7 << 25 | (uint32_t)rs2 << 20 | (uint32_t)rs1 << 15 | f3 << 12 | (uint32_t)rd << 7 | op;
}

static inline uint32_t rv_i(int32_t imm, int rs1, uint32_t f3, int rd, uint32_t op)
{
    return ((uint32_t)imm & 0xfff) << 20 | (uint32_t)rs1 << 15 | f3 << 12 | (uint32_t)rd << 7 | op;
}

static inline bool rv_fits12(int64_t v) { return v >= -2048 && v <= 2047; }

/* rd = rs1 op rs2: X(name, funct7, funct3) */
#define RV_REG(X) \
    X(add, 0, 0) X(sub, 32, 0) X(sll, 0, 1) X(slt, 0, 2) X(sltu, 0, 3) X(xor, 0, 4) X(srl, 0, 5) X(sra, 32, 5) \
    X(or, 0, 6) X(and, 0, 7) X(mul, 1, 0) X(mulh, 1, 1) X(mulhsu, 1, 2) X(mulhu, 1, 3) \
    X(div, 1, 4) X(divu, 1, 5) X(rem, 1, 6) X(remu, 1, 7)
/* rd = rs1 op a constant within -2048..2047: X(name, funct3) */
#define RV_IMM(X) X(addi, 0) X(slti, 2) X(sltiu, 3) X(xori, 4) X(ori, 6) X(andi, 7)
/* rd = rs1 shifted by 0..31: X(name, funct7, funct3) */
#define RV_SHIFT(X) X(slli, 0, 1) X(srli, 0, 5) X(srai, 32, 5)
/* rd = memory at rs1 + offset: X(name, funct3) */
#define RV_LOAD(X) X(lb, 0) X(lh, 1) X(lw, 2) X(lbu, 4) X(lhu, 5)
/* memory at rs1 + offset = rs2 */
#define RV_STORE(X) X(sb, 0) X(sh, 1) X(sw, 2)
/* to pc + offset, even and within -4096..4094, when rs1 op rs2 */
#define RV_BRANCH(X) X(beq, 0) X(bne, 1) X(blt, 4) X(bge, 5) X(bltu, 6) X(bgeu, 7)

#define X(name, f7, f3) static inline uint32_t rv_##name(int rd, int rs1, int rs2) { return rv_r(f7, rs2, rs1, f3, rd, 0x33); }
RV_REG(X)
#undef X
#define X(name, f3) static inline uint32_t rv_##name(int rd, int rs1, int32_t imm) { return rv_i(imm, rs1, f3, rd, 0x13); }
RV_IMM(X)
#undef X
#define X(name, f7, f3) static inline uint32_t rv_##name(int rd, int rs1, int n) { return rv_r(f7, n, rs1, f3, rd, 0x13); }
RV_SHIFT(X)
#undef X
#define X(name, f3) static inline uint32_t rv_##name(int rd, int32_t off, int rs1) { return rv_i(off, rs1, f3, rd, 0x03); }
RV_LOAD(X)
#undef X
#define X(name, f3) static inline uint32_t rv_##name(int rs2, int32_t off, int rs1) \
    { return rv_r(((uint32_t)off >> 5) & 0x7f, rs2, rs1, f3, off & 31, 0x23); }
RV_STORE(X)
#undef X

static inline uint32_t rv_branch(uint32_t f3, int rs1, int rs2, int32_t off)
{
    uint32_t o = (uint32_t)off;
    return rv_r((o >> 12 & 1) << 6 | (o >> 5 & 0x3f), rs2, rs1, f3, (int)((o & 0x1e) | (o >> 11 & 1)), 0x63);
}
#define X(name, f3) static inline uint32_t rv_##name(int rs1, int rs2, int32_t off) { return rv_branch(f3, rs1, rs2, off); }
RV_BRANCH(X)
#undef X

/* the upper 20 bits, as a number whose lower 12 are ignored */
static inline uint32_t rv_lui(int rd, uint32_t v) { return (v & 0xfffff000u) | (uint32_t)rd << 7 | 0x37; }
static inline uint32_t rv_auipc(int rd, uint32_t v) { return (v & 0xfffff000u) | (uint32_t)rd << 7 | 0x17; }
/* even, within -1048576..1048574 */
static inline uint32_t rv_jal(int rd, int32_t off)
{
    uint32_t o = (uint32_t)off;
    return (o >> 20 & 1) << 31 | (o >> 1 & 0x3ff) << 21 | (o >> 11 & 1) << 20 | (o & 0xff000) | (uint32_t)rd << 7 | 0x6f;
}
static inline uint32_t rv_jalr(int rd, int32_t off, int rs1) { return rv_i(off, rs1, 0, rd, 0x67); }

/* float registers; rm: dynamic (to the nearest, even, unless someone changed it) */
#define RV_DYN 7
#define RV_RTZ 1
/* fd = fs1 op fs2: X(name, funct7, rm or funct3) */
#define RV_FREG(X) \
    X(fadd_s, 0x00, RV_DYN) X(fsub_s, 0x04, RV_DYN) X(fmul_s, 0x08, RV_DYN) X(fdiv_s, 0x0c, RV_DYN) \
    X(fsgnj_s, 0x10, 0) X(fsgnjn_s, 0x10, 1) X(fsgnjx_s, 0x10, 2)
/* rd = fs1 op fs2: X(name, funct3) */
#define RV_FCMP(X) X(fle_s, 0) X(flt_s, 1) X(feq_s, 2)
/* from one register to another: X(name, funct7, rs2, rm, "x" or "f", "x" or "f") */
#define RV_FONE(X) \
    X(fsqrt_s, 0x2c, 0, RV_DYN, "f", "f") X(fcvt_w_s, 0x60, 0, RV_RTZ, "x", "f") X(fmv_x_w, 0x70, 0, 0, "x", "f") \
    X(fclass_s, 0x70, 0, 1, "x", "f") X(fcvt_s_w, 0x68, 0, RV_DYN, "f", "x") X(fcvt_s_wu, 0x68, 1, RV_DYN, "f", "x") \
    X(fmv_w_x, 0x78, 0, 0, "f", "x")

#define X(name, f7, f3) static inline uint32_t rv_##name(int fd, int fs1, int fs2) { return rv_r(f7, fs2, fs1, f3, fd, 0x53); }
RV_FREG(X)
#undef X
#define X(name, f3) static inline uint32_t rv_##name(int rd, int fs1, int fs2) { return rv_r(0x50, fs2, fs1, f3, rd, 0x53); }
RV_FCMP(X)
#undef X
#define X(name, f7, rs2, rm, d, s) static inline uint32_t rv_##name(int rd, int rs1) { return rv_r(f7, rs2, rs1, rm, rd, 0x53); }
RV_FONE(X)
#undef X
static inline uint32_t rv_flw(int fd, int32_t off, int rs1) { return rv_i(off, rs1, 2, fd, 0x07); }
static inline uint32_t rv_fsw(int fs2, int32_t off, int rs1) { return rv_r(((uint32_t)off >> 5) & 0x7f, fs2, rs1, 2, off & 31, 0x27); }

#endif
