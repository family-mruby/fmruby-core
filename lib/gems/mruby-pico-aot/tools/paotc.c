/* The PC command: paotc in.rb [-o out.c] [-n symbol] [--ir] [--no-opt] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "paot.h"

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
    fputs("usage: paotc in.rb [-o out.c] [-n symbol] [--ir] [--no-opt]\n"
          "  0: every marked method was compiled; 1: some were refused (the rest is written);\n"
          "  2: nothing was written\n", stderr);
    return 2;
}

int main(int argc, char **argv)
{
    const char *in = NULL, *out = NULL, *symbol = "paot_unit";
    int ir = 0;
    unsigned flags = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-o") && i + 1 < argc) out = argv[++i];
        else if (!strcmp(argv[i], "-n") && i + 1 < argc) symbol = argv[++i];
        else if (!strcmp(argv[i], "--ir")) ir = 1;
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
    paot_alloc a = { host_realloc, NULL };
    paot_unit *u;
    paot_status s = paot_compile(&a, src, len, flags, &u);
    if (s == PAOT_C_NOMEM) {
        fputs("paotc: out of memory\n", stderr);
        free(src);
        return 2;
    }
    int32_t n;
    const paot_note *notes = paot_unit_notes(u, &n);
    for (int32_t i = 0; i < n; i++) {
        fprintf(stderr, "%s:%d: ", in, (int)notes[i].line);
        if (notes[i].method) fprintf(stderr, "%s: ", notes[i].method);
        fprintf(stderr, "%s\n", notes[i].text);
    }
    int status = s != PAOT_C_OK ? 2 : n > 0;
    if (s == PAOT_C_OK) {
        FILE *f = out ? fopen(out, "wb") : stdout;
        if (!f) {
            fprintf(stderr, "paotc: cannot write %s\n", out);
            status = 2;
        } else {
            if (ir) paot_emit_ir(u, to_file, f);
            else paot_emit_c(u, symbol, to_file, f);
            if (f != stdout && fclose(f) != 0) status = 2;
        }
    }
    paot_unit_free(u);
    free(src);
    return status;
}
