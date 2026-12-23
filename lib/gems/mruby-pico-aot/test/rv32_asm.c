/* Prints "instruction ; word" for every encoder of paot_rv32_asm.h, with
 * registers of both halves and constants at both ends of their ranges */
#include <stdio.h>

#include "paot_rv32_asm.h"

static const int R[] = { 0, 1, 2, 15, 16, 31 };
static const int32_t I[] = { -2048, -2047, -1, 0, 1, 5, 31, 32, 2046, 2047 };
static const int32_t B[] = { -4096, -4094, -2050, -2048, -34, -32, -2, 2, 30, 32, 2046, 2048, 4094 };
static const int32_t J[] = { -1048576, -1048574, -524290, -4098, -2050, -2048, -2, 2, 2046, 2048, 4094, 4096, 524288, 1048574 };
#define EACH(i, a) for (unsigned i = 0; i < sizeof a / sizeof *a; i++)

/* the name has dots for its underlines */
static void fp(const char *name, uint32_t w, const char *form, int a, int b, int c)
{
    for (; *name; name++) putchar(*name == '_' ? '.' : *name);
    printf(form, a, b, c);
    printf(" ; %08x\n", w);
}

int main(void)
{
#define X(name, f7, f3) EACH(d, R) EACH(a, R) EACH(b, R) \
    printf(#name " x%d,x%d,x%d ; %08x\n", R[d], R[a], R[b], rv_##name(R[d], R[a], R[b]));
    RV_REG(X)
#undef X
#define X(name, f3) EACH(d, R) EACH(a, R) EACH(i, I) \
    printf(#name " x%d,x%d,%d ; %08x\n", R[d], R[a], (int)I[i], rv_##name(R[d], R[a], I[i]));
    RV_IMM(X)
#undef X
#define X(name, f7, f3) EACH(d, R) EACH(a, R) for (int n = 0; n < 32; n += n % 15 ? 14 : 1) \
    printf(#name " x%d,x%d,%d ; %08x\n", R[d], R[a], n, rv_##name(R[d], R[a], n));
    RV_SHIFT(X)
#undef X
#define X(name, f3) EACH(d, R) EACH(a, R) EACH(i, I) \
    printf(#name " x%d,%d(x%d) ; %08x\n", R[d], (int)I[i], R[a], rv_##name(R[d], I[i], R[a]));
    RV_LOAD(X)
    RV_STORE(X)
#undef X
#define X(name, f3) EACH(a, R) EACH(b, R) EACH(i, B) \
    printf(#name " x%d,x%d,.%+d ; %08x\n", R[a], R[b], (int)B[i], rv_##name(R[a], R[b], B[i]));
    RV_BRANCH(X)
#undef X
    EACH(d, R) EACH(i, J) printf("jal x%d,.%+d ; %08x\n", R[d], (int)J[i], rv_jal(R[d], J[i]));
    EACH(d, R) EACH(a, R) EACH(i, I) printf("jalr x%d,%d(x%d) ; %08x\n", R[d], (int)I[i], R[a], rv_jalr(R[d], I[i], R[a]));
#define X(name, f7, f3) EACH(d, R) EACH(a, R) EACH(b, R) \
    fp(#name, rv_##name(R[d], R[a], R[b]), " f%d,f%d,f%d", R[d], R[a], R[b]);
    RV_FREG(X)
#undef X
#define X(name, f3) EACH(d, R) EACH(a, R) EACH(b, R) \
    fp(#name, rv_##name(R[d], R[a], R[b]), " x%d,f%d,f%d", R[d], R[a], R[b]);
    RV_FCMP(X)
#undef X
#define X(name, f7, rs2, rm, to, from) EACH(d, R) EACH(a, R) \
    fp(#name, rv_##name(R[d], R[a]), rm == RV_RTZ && f7 == 0x60 ? " " to "%d," from "%d,rtz" : " " to "%d," from "%d", R[d], R[a], 0);
    RV_FONE(X)
#undef X
    EACH(d, R) EACH(a, R) EACH(i, I) printf("flw f%d,%d(x%d) ; %08x\n", R[d], (int)I[i], R[a], rv_flw(R[d], I[i], R[a]));
    EACH(d, R) EACH(a, R) EACH(i, I) printf("fsw f%d,%d(x%d) ; %08x\n", R[d], (int)I[i], R[a], rv_fsw(R[d], I[i], R[a]));
    static const uint32_t U[] = { 0, 1, 0x7ffff, 0x80000, 0xfffff };
    EACH(d, R) EACH(i, U) {
        printf("lui x%d,%u ; %08x\n", R[d], (unsigned)U[i], rv_lui(R[d], U[i] << 12 | 0xabc));
        printf("auipc x%d,%u ; %08x\n", R[d], (unsigned)U[i], rv_auipc(R[d], U[i] << 12 | 0xabc));
    }
    return 0;
}
