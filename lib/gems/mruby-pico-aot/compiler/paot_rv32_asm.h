/* RV32IM instructions as words. test/rv32_asm.c compares each with as. */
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

#endif
