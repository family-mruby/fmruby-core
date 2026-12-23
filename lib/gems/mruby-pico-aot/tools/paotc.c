/* The PC command: paotc in.rb [-o out] [-n symbol] [--consts file] [--ir | --rv32 | --xtensa [--sizes]] [--no-opt] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "paot.h"
#include "consts.h"

static void *host_realloc(void *ud, void *p, size_t n)
{
    (void)ud;
    if (n) return realloc(p, n);
    free(p);
    return NULL;
}

static void to_file(void *ud, const char *p, size_t n) { fwrite(p, 1, n, ud); }

static uint8_t *slurp(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    size_t cap = 65536;
    uint8_t *b = malloc(cap + 1);
    *len = 0;
    for (size_t n; b && (n = fread(b + *len, 1, cap - *len, f)) > 0;) {
        *len += n;
        if (*len == cap) b = realloc(b, (cap *= 2) + 1);
    }
    fclose(f);
    if (b) b[*len] = 0;
    return b;
}

static int usage(void)
{
    fputs("usage: paotc in.rb [-o out.c] [-n symbol] [--consts file] [--ir | --rv32 | --xtensa [--sizes]] [--no-opt]\n"
          "  --consts: the constants of other files, written by tools/paotconsts\n"
          "  --rv32 writes P4 machine code for tools/paotblob, --xtensa the S3's; --sizes lists its methods,\n"
          "  --few-regs and --far are for the tests\n"
          "  0: every marked method was compiled; 1: some were refused (the rest is written);\n"
          "  2: nothing was written\n", stderr);
    return 2;
}

int main(int argc, char **argv)
{
    const char *in = NULL, *out = NULL, *symbol = "paot_unit", *consts = NULL;
    int ir = 0, rv32 = 0, xtensa = 0, sizes = 0;
    unsigned flags = 0, test = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-o") && i + 1 < argc) out = argv[++i];
        else if (!strcmp(argv[i], "-n") && i + 1 < argc) symbol = argv[++i];
        else if (!strcmp(argv[i], "--consts") && i + 1 < argc) consts = argv[++i];
        else if (!strcmp(argv[i], "--ir")) ir = 1;
        else if (!strcmp(argv[i], "--rv32")) rv32 = 1;
        else if (!strcmp(argv[i], "--xtensa")) xtensa = 1;
        else if (!strcmp(argv[i], "--sizes")) sizes = 1;
        else if (!strcmp(argv[i], "--few-regs")) test |= PAOT_FEW_REGS;
        else if (!strcmp(argv[i], "--far")) test |= PAOT_FAR;
        else if (!strcmp(argv[i], "--no-opt")) flags |= PAOT_NO_OPT;
        else if (argv[i][0] != '-' && !in) in = argv[i];
        else return usage();
    }
    if (!in) return usage();
    size_t len;
    uint8_t *src = slurp(in, &len);
    if (!src) {
        fprintf(stderr, "paotc: cannot read %s\n", in);
        return 2;
    }
    paot_consts outside;
    size_t text_len;
    char *text = consts ? (char *)slurp(consts, &text_len) : NULL;
    if (consts && (!text || !text_consts(text, &outside))) {
        fprintf(stderr, "paotc: cannot read %s\n", consts);
        return 2;
    }
    paot_alloc a = { host_realloc, NULL };
    paot_unit *u;
    paot_status s = paot_compile_with(&a, src, len, flags, consts ? &outside : NULL, NULL, NULL, &u);
    if (s == PAOT_C_NOMEM) {
        fputs("paotc: out of memory\n", stderr);
        free(src);
        return 2;
    }
    /* before the notes: it may refuse some more */
    FILE *f = NULL;
    int bad = 0;
    if (s == PAOT_C_OK) {
        f = out ? fopen(out, "wb") : stdout;
        if (!f) {
            fprintf(stderr, "paotc: cannot write %s\n", out);
            bad = 1;
        } else {
            if (ir) paot_emit_ir(u, to_file, f);
            else if (rv32) bad = paot_emit_rv32(u, test, to_file, f) != PAOT_C_OK;
            else if (xtensa) bad = paot_emit_xtensa(u, test, to_file, f) != PAOT_C_OK;
            else paot_emit_c(u, symbol, to_file, f);
            if (f != stdout && fclose(f) != 0) bad = 1;
        }
    }
    for (int32_t i = 0; sizes && (rv32 || xtensa) && i < paot_unit_methods(u); i++) {
        int32_t code, stack;
        const char *name = paot_unit_method(u, i, &code, &stack);
        if (name) printf("%s: %d bytes, stack %d\n", name, (int)code, (int)stack);
    }
    int32_t n;
    const paot_note *notes = paot_unit_notes(u, &n);
    for (int32_t i = 0; i < n; i++) {
        fprintf(stderr, "%s:%d: ", in, (int)notes[i].line);
        if (notes[i].method) fprintf(stderr, "%s: ", notes[i].method);
        fprintf(stderr, "%s\n", notes[i].text);
    }
    int status = s != PAOT_C_OK || bad ? 2 : n > 0;
    paot_unit_free(u);
    free(src);
    return status;
}
