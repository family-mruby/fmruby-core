// Host test of fmrb_printf (doc/lean_printf): every combination of the
// supported flags, widths, precisions, length modifiers and conversions over a
// set of values, against the host C library's snprintf -- same text, same
// return value, and the same truncation at every buffer size from 0 up.
//
// Built and run by test/lean_printf/run.rb (rake lean_printf:test).

#include <limits.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stddef.h>

#include "fmrb_printf.h"

#pragma GCC diagnostic ignored "-Wformat-nonliteral"
#pragma GCC diagnostic ignored "-Wformat-security"
#pragma GCC diagnostic ignored "-Wformat"

static long g_checks, g_fail;

#define BIG 256

// Compare one call at every buffer size. The arguments are passed twice
// through va_copy so each side gets a fresh list.
static void check_v(const char *fmt, va_list ap)
{
    char want[BIG], got[BIG];
    va_list a1;
    va_copy(a1, ap);
    int wn = vsnprintf(want, sizeof want, fmt, a1);
    va_end(a1);
    for (int size = 0; size <= wn + 2 && size < BIG; size++) {
        char w[BIG], g[BIG];
        memset(w, 'Z', sizeof w);
        memset(g, 'Z', sizeof g);
        va_list a2, a3;
        va_copy(a2, ap);
        va_copy(a3, ap);
        int rw = vsnprintf(w, (size_t)size, fmt, a2);
        int rg = fmrb_vsnprintf(g, (size_t)size, fmt, a3);
        va_end(a2);
        va_end(a3);
        g_checks++;
        if (rw != rg || memcmp(w, g, sizeof w) != 0) {
            if (g_fail++ < 30) {
                va_list a4;
                va_copy(a4, ap);
                fmrb_vsnprintf(got, sizeof got, fmt, a4);
                va_end(a4);
                printf("FAIL fmt=\"%s\" size=%d: libc %d \"%s\", fmrb %d \"%s\"\n",
                       fmt, size, rw, want, rg, got);
            }
            return;
        }
    }
}

static void check(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    check_v(fmt, ap);
    va_end(ap);
}

static void expect(const char *want, int want_n, const char *fmt, ...)
{
    char got[BIG];
    va_list ap;
    va_start(ap, fmt);
    int n = fmrb_vsnprintf(got, sizeof got, fmt, ap);
    va_end(ap);
    g_checks++;
    if (n != want_n || (want && strcmp(got, want) != 0)) {
        g_fail++;
        printf("FAIL fmt=\"%s\": want %d \"%s\", got %d \"%s\"\n", fmt, want_n, want ? want : "", n, got);
    }
}

static const char *FLAGS[] = { "", "-", "+", " ", "0", "#", "-+", "0+", "0 ", "-#", "0#", "-0" };
static const char *WIDTHS[] = { "", "1", "5", "12", "*" };
static const char *PRECS[] = { "", ".", ".0", ".1", ".3", ".10", ".*" };
static const int STARS[] = { 0, 3, 7, -4, -1 };

static const long long SVALS[] = {
    0, 1, -1, 7, -7, 42, -42, 255, 256, 1000, -1000, 65535, 65536, 123456789,
    INT_MAX, INT_MIN, (long long)INT_MAX + 1, LLONG_MAX, LLONG_MIN, -123456789012LL,
};

static int needs_star(const char *s) { return strchr(s, '*') != NULL; }

// Build "%<flags><width><prec><len><conv>" and check it over the values with
// every '*' argument combination.
static void run_int(const char *len, char conv)
{
    int is_signed = (conv == 'd' || conv == 'i');
    for (size_t f = 0; f < sizeof FLAGS / sizeof *FLAGS; f++) {
        // '#' is undefined for d i u.
        if (strchr(FLAGS[f], '#') && (is_signed || conv == 'u')) continue;
        for (size_t w = 0; w < sizeof WIDTHS / sizeof *WIDTHS; w++) {
            for (size_t p = 0; p < sizeof PRECS / sizeof *PRECS; p++) {
                char fmt[32];
                snprintf(fmt, sizeof fmt, "<%%%s%s%s%s%c>", FLAGS[f], WIDTHS[w], PRECS[p], len, conv);
                int ws = needs_star(WIDTHS[w]), ps = needs_star(PRECS[p]);
                for (size_t v = 0; v < sizeof SVALS / sizeof *SVALS; v++) {
                    long long x = SVALS[v];
                    for (size_t a = 0; a < (ws ? 5u : 1u); a++) {
                        for (size_t b = 0; b < (ps ? 5u : 1u); b++) {
                            int sw = STARS[a], sp = STARS[b];
#define CALL(T) do { T y = (T)x; \
    if (ws && ps) check(fmt, sw, sp, y); \
    else if (ws) check(fmt, sw, y); \
    else if (ps) check(fmt, sp, y); \
    else check(fmt, y); } while (0)
                            if (!strcmp(len, "hh") || !strcmp(len, "h") || !strcmp(len, "")) {
                                if (!strcmp(len, "hh")) x = is_signed ? (signed char)x : (unsigned char)x;
                                if (!strcmp(len, "h")) x = is_signed ? (short)x : (unsigned short)x;
                                if (is_signed) CALL(int); else CALL(unsigned int);
                            } else if (!strcmp(len, "l")) {
                                if (is_signed) CALL(long); else CALL(unsigned long);
                            } else if (!strcmp(len, "ll")) {
                                if (is_signed) CALL(long long); else CALL(unsigned long long);
                            } else if (!strcmp(len, "z")) {
                                if (is_signed) CALL(ptrdiff_t); else CALL(size_t);
                            } else if (!strcmp(len, "j")) {
                                if (is_signed) CALL(intmax_t); else CALL(uintmax_t);
                            } else if (!strcmp(len, "t")) {
                                if (is_signed) CALL(ptrdiff_t); else CALL(size_t);
                            }
#undef CALL
                        }
                    }
                }
            }
        }
    }
}

static void run_text(void)
{
    static const char *STRS[] = { "", "a", "hello", "Family mruby", "\xe3\x81\x82\xe3\x81\x84" };
    // '0' and '#' are undefined for s and c; a precision is undefined for c.
    static const char *TFLAGS[] = { "", "-", "+", " " };
    for (size_t f = 0; f < 4; f++) {
        for (size_t w = 0; w < sizeof WIDTHS / sizeof *WIDTHS; w++) {
            for (size_t p = 0; p < sizeof PRECS / sizeof *PRECS; p++) {
                char fmt[32];
                int ws = needs_star(WIDTHS[w]), ps = needs_star(PRECS[p]);
                snprintf(fmt, sizeof fmt, "[%%%s%s%ss]", TFLAGS[f], WIDTHS[w], PRECS[p]);
                for (size_t s = 0; s < sizeof STRS / sizeof *STRS; s++) {
                    for (size_t a = 0; a < (ws ? 5u : 1u); a++) {
                        for (size_t b = 0; b < (ps ? 5u : 1u); b++) {
                            if (ws && ps) check(fmt, STARS[a], STARS[b], STRS[s]);
                            else if (ws) check(fmt, STARS[a], STRS[s]);
                            else if (ps) check(fmt, STARS[b], STRS[s]);
                            else check(fmt, STRS[s]);
                        }
                    }
                }
                if (p == 0) {
                    snprintf(fmt, sizeof fmt, "[%%%s%sc]", TFLAGS[f], WIDTHS[w]);
                    static const char CHARS[] = { 'a', 'Z', ' ', '%', '\x7f' };
                    for (size_t c = 0; c < sizeof CHARS; c++) {
                        if (ws) for (size_t a = 0; a < 5; a++) check(fmt, STARS[a], CHARS[c]);
                        else check(fmt, CHARS[c]);
                    }
                }
            }
        }
    }
    // %p: newlib's form, which glibc shares for non-NULL pointers.
    static const char *PFLAGS[] = { "%p", "%20p", "%-20p|", "%1p" };
    void *ptrs[] = { (void *)1, (void *)0xdeadbeef, (void *)&g_checks, (void *)UINTPTR_MAX };
    for (size_t f = 0; f < 4; f++)
        for (size_t v = 0; v < 4; v++) check(PFLAGS[f], ptrs[v]);
}

// Formats taken from the code base's log lines and snprintf calls.
static void run_real(void)
{
    check("[%s] ci=%p (using %zu/%zu frames, %d%%, offset=%td bytes)", "app", (void *)0x3fc80000, (size_t)12, (size_t)64, 18, (ptrdiff_t)-480);
    check("%-12s %6u %5lu%% %08lX", "status_led", 4096u, 87ul, 0x3fceUL);
    check("M1|%s|internal=%lu|largest=%lu|psram=%llu", "spawn:wifi", 123456ul, 65536ul, 8388608ull);
    check("%.*s", 3, "abcdef");
    check("%02X:%02X:%02X:%02X:%02X:%02X", 0xde, 0xad, 0xbe, 0xef, 0, 1);
    check("%lld %llx %llu", -9007199254740993LL, 0x123456789abcdefULL, 18446744073709551615ULL);
    check("%c%c%c", 'O', 'K', '!');
    check("%%d literal %5% end");
    check("no conversions at all");
    check("%hhd %hhu %hd %hu", 300, 300, 70000, 70000);
}

static void run_edges(void)
{
    // What newlib prints where glibc differs.
    expect("0x0", 3, "%p", (void *)0);
    expect("(null)", 6, "%s", (const char *)0);
    expect("(nu", 3, "%.3s", (const char *)0);
    expect("  (null)", 8, "%8s", (const char *)0);
    // Unsupported conversions.
    expect(0, -1, "%f", 1.5);
    expect(0, -1, "%e", 1.5);
    expect(0, -1, "%g", 1.5);
    expect(0, -1, "%n", (int *)0);
    expect(0, -1, "%ls", (void *)0);
    expect(0, -1, "trailing %");

    struct { const char *fmt; int ok; } sup[] = {
        { "plain", 1 }, { "%d %s %%", 1 }, { "%-08.3llx", 1 }, { "%zu %td %p %c", 1 },
        { "%*.*s", 1 }, { "%f", 0 }, { "x=%.2f", 0 }, { "%g", 0 }, { "%e", 0 },
        { "%n", 0 }, { "%lc", 0 }, { "%a", 0 }, { "%", 0 }, { "%5", 0 }, { "%Lf", 0 },
    };
    for (size_t i = 0; i < sizeof sup / sizeof *sup; i++) {
        g_checks++;
        if ((int)fmrb_printf_supported(sup[i].fmt) != sup[i].ok) {
            g_fail++;
            printf("FAIL fmrb_printf_supported(\"%s\") != %d\n", sup[i].fmt, sup[i].ok);
        }
    }
    // A zero size writes nothing, not even the NUL.
    char b[4] = "xyz";
    g_checks++;
    if (fmrb_snprintf(b, 0, "%d", 12345) != 5 || strcmp(b, "xyz") != 0) {
        g_fail++;
        printf("FAIL size 0 wrote into the buffer\n");
    }
}

int main(void)
{
    static const char *LENS[] = { "", "hh", "h", "l", "ll", "z", "j", "t" };
    static const char CONVS[] = { 'd', 'i', 'u', 'x', 'X', 'o' };
    for (size_t l = 0; l < sizeof LENS / sizeof *LENS; l++)
        for (size_t c = 0; c < sizeof CONVS; c++) run_int(LENS[l], CONVS[c]);
    run_text();
    run_real();
    run_edges();
    printf("lean_printf: %ld checks, %ld failures\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
