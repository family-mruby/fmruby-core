/* Prints "instruction ; bytes" for every encoder of paot_xtensa_asm.h, with
 * registers of both halves and constants at both ends of their ranges */
#include <stdio.h>

#include "paot_xtensa_asm.h"

static const int R[] = { 0, 1, 7, 8, 15 };
#define EACH(i, a) for (unsigned i = 0; i < sizeof a / sizeof *a; i++)

/* as writes the short form only where it is asked for: with ".n" */
static void end(uint32_t w)
{
    printf(" ; %0*x\n", 2 * xt_size(w), (unsigned)w);
}

/* the name has dots for its underlines */
static void name(const char *s, const char *e)
{
    for (; *s; s++) putchar(*s == '_' ? '.' : *s);
    fputs(e, stdout);
}

static void both(uint32_t w, const char *s, const char *rest)
{
    name(s, rest);
    end(w);
    uint32_t n = xt_short(w);
    if (n == w || (n & 15) == 13) return;           /* mov.n is in the list by its own name */
    name(s, ".n");
    fputs(rest, stdout);
    end(n);
}

int main(void)
{
    char t[64];
#define ALL3 EACH(d, R) EACH(a, R) EACH(b, R)
#define ALL2 EACH(d, R) EACH(a, R)
#define THREE(name, x) ALL3 { snprintf(t, sizeof t, " " x "%d," x "%d," x "%d", R[d], R[a], R[b]); both(xt_##name(R[d], R[a], R[b]), #name, t); }
#define X(name, op2, op1) THREE(name, "a")
    XT_REG(X)
#undef X
    ALL2 { snprintf(t, sizeof t, ".n a%d,a%d", R[d], R[a]); name("mov", t); end(xt_short(xt_or(R[d], R[a], R[a]))); }
#define X(name, op2, op1, s) ALL2 { snprintf(t, sizeof t, " a%d,a%d", R[d], R[a]); both(xt_##name(R[d], R[a]), #name, t); }
    XT_ONE(X)
#undef X
    static const int O[] = { 0, 1, 15, 16, 128, 255 };
#define X(name, r, log) ALL2 EACH(i, O) { snprintf(t, sizeof t, " a%d,a%d,%d", R[d], R[a], O[i] << log); both(xt_##name(R[d], R[a], O[i] << log), #name, t); }
    XT_MEM(X)
#undef X
    static const int B[] = { -128, -127, -4, 0, 1, 126, 127 };
#define X(name, r) ALL2 EACH(i, B) { snprintf(t, sizeof t, " a%d,a%d,.%+d", R[d], R[a], B[i] + 4); both(xt_##name(R[d], R[a], B[i]), #name, t); }
    XT_BRANCH(X)
#undef X
    static const int32_t S[] = XT_B4, U[] = XT_B4U;
#define X(name, n, m) EACH(d, R) for (int k = 0; k < 16; k++) EACH(i, B) { \
        snprintf(t, sizeof t, " a%d,%d,.%+d", R[d], (int)(n == 3 && k < 2 ? U[k] : S[k]), B[i] + 4); both(xt_##name(R[d], k, B[i]), #name, t); }
    XT_BRANCHI(X)
#undef X
    static const int Z[] = { -2048, -2047, -129, 0, 1, 127, 2046, 2047 };
#define X(name, m) EACH(d, R) EACH(i, Z) { snprintf(t, sizeof t, " a%d,.%+d", R[d], Z[i] + 4); both(xt_##name(R[d], Z[i]), #name, t); }
    XT_BRANCHZ(X)
#undef X
    /* every branch the other way round is an instruction of its own */
#define X(name, r) if (xt_opposite(xt_opposite(xt_##name(3, 5, 7))) != xt_##name(3, 5, 7)) puts("opposite " #name " ; 0");
    XT_BRANCH(X)
#undef X
    printf("bge a3,a5,.+6"); end(xt_opposite(xt_blt(3, 5, 0)) | 2u << 16);
    printf("beq a3,a5,.+6"); end(xt_opposite(xt_bne(3, 5, 0)) | 2u << 16);
    printf("bltu a3,a5,.+6"); end(xt_opposite(xt_bgeu(3, 5, 0)) | 2u << 16);
    printf("bnei a3,7,.+6"); end(xt_opposite(xt_beqi(3, 7, 0)) | 2u << 16);
    printf("bgei a3,7,.+6"); end(xt_opposite(xt_blti(3, 7, 0)) | 2u << 16);
    printf("bltui a3,7,.+6"); end(xt_opposite(xt_bgeui(3, 7, 0)) | 2u << 16);
    printf("beqz a3,.+6"); end(xt_opposite(xt_bnez(3, 0)) | 2u << 12);
    printf("bgez a3,.+6"); end(xt_opposite(xt_bltz(3, 0)) | 2u << 12);
    printf("bf b0,.+6"); end(xt_opposite(xt_bt(0, 0)) | 2u << 16);
    ALL2 { printf("sll a%d,a%d", R[d], R[a]); end(xt_sll(R[d], R[a])); }
    ALL2 { printf("nsau a%d,a%d", R[d], R[a]); end(xt_nsau(R[d], R[a])); }
    EACH(a, R) { printf("ssr a%d", R[a]); end(xt_ssr(R[a])); printf("ssl a%d", R[a]); end(xt_ssl(R[a])); }
    for (int n = 0; n < 32; n++) {
        printf("ssai %d", n); end(xt_ssai(n));
        ALL2 { printf("srai a%d,a%d,%d", R[d], R[a], n); end(xt_srai(R[d], R[a], n)); }
        if (n) ALL2 { printf("slli a%d,a%d,%d", R[d], R[a], n); end(xt_slli(R[d], R[a], n)); }
        for (int k = 1; k <= 16 && k <= 32 - n; k++) { printf("extui a%d,a%d,%d,%d", n % 16, k - 1, n, k); end(xt_extui(n % 16, k - 1, n, k)); }
    }
    static const int A[] = { -128, -2, -1, 0, 1, 2, 15, 16, 127 };
    ALL2 EACH(i, A) { snprintf(t, sizeof t, " a%d,a%d,%d", R[d], R[a], A[i]); both(xt_addi(R[d], R[a], A[i]), "addi", t); }
    static const int M[] = { -32768, -256, 0, 256, 32512 };
    ALL2 EACH(i, M) { printf("addmi a%d,a%d,%d", R[d], R[a], M[i]); end(xt_addmi(R[d], R[a], M[i])); }
    static const int V[] = { -2048, -256, -33, -32, -1, 0, 15, 16, 95, 96, 255, 256, 2047 };
    EACH(d, R) EACH(i, V) { snprintf(t, sizeof t, " a%d,%d", R[d], V[i]); both(xt_movi(R[d], V[i]), "movi", t); }
    static const int J[] = { -131072, -2049, -4, 0, 1, 2048, 131071 };
    EACH(i, J) { printf("j .%+d", J[i] + 4); end(xt_j(J[i])); }
    EACH(d, R) { printf("callx8 a%d", R[d]); end(xt_callx8(R[d])); }
    for (int f = 16; f <= 32760; f = f * 2 + 8) { printf("entry a1,%d", f); end(xt_entry(f)); }
#define X(name, op2) THREE(name, "f")
    XT_FREG(X)
#undef X
#define X(n, op, d_, s_) ALL2 { snprintf(t, sizeof t, " " d_ "%d," s_ "%d", R[d], R[a]); name(#n, t); end(xt_##n(R[d], R[a])); }
    XT_FONE(X)
#undef X
#define X(n, op2) ALL3 { snprintf(t, sizeof t, " b%d,f%d,f%d", R[d], R[a], R[b]); name(#n, t); end(xt_##n(R[d], R[a], R[b])); }
    XT_FCMP(X)
#undef X
    EACH(d, R) for (int k = 0; k < 4; k++) { printf("const.s f%d,%d", R[d], k); end(xt_const_s(R[d], k)); }
    ALL2 { printf("trunc.s a%d,f%d,0", R[d], R[a]); end(xt_trunc_s(R[d], R[a])); }
    ALL2 { printf("float.s f%d,a%d,0", R[d], R[a]); end(xt_float_s(R[d], R[a])); }
    ALL2 { printf("ufloat.s f%d,a%d,0", R[d], R[a]); end(xt_ufloat_s(R[d], R[a])); }
    ALL2 EACH(i, O) { printf("lsi f%d,a%d,%d", R[d], R[a], 4 * O[i]); end(xt_lsi(R[d], R[a], 4 * O[i])); }
    ALL2 EACH(i, O) { printf("ssi f%d,a%d,%d", R[d], R[a], 4 * O[i]); end(xt_ssi(R[d], R[a], 4 * O[i])); }
    EACH(d, R) EACH(i, B) { printf("bf b%d,.%+d", R[d], B[i] + 4); end(xt_bf(R[d], B[i])); printf("bt b%d,.%+d", R[d], B[i] + 4); end(xt_bt(R[d], B[i])); }
    printf("retw.n"); end(XT_RETW);
    printf("nop.n"); end(XT_NOP);
    return 0;
}
