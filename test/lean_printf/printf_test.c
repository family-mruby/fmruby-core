// Host test of fmrb_printf (doc/archive/lean_printf): every combination of the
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

// The formats of the calls moved to fmrb_snprintf / FMRB_CONSOLE_LOGx
// (doc/archive/lean_printf/report/l3b.md), with the values they see.
static void run_real_l3(void)
{
    // usb_task.c: the raw report dump, "%02X " for every byte value.
    for (int b = 0; b < 256; b++) check("%02X ", (unsigned)(uint8_t)b);
    // fmrb_boundary_gfx.c: the wallclock (in and out of range) and free IRAM.
    check("%02d/%02d %02d:%02d:%02d", 1, 2, 3, 4, 5);
    check("%02d/%02d %02d:%02d:%02d", 12, 31, 23, 59, 59);
    check("%02d/%02d %02d:%02d:%02d", -1, 100, -99, 0, 255);
    check("---KB");
    unsigned kbs[] = { 0, 7, 42, 187, 999 };
    for (size_t i = 0; i < sizeof kbs / sizeof *kbs; i++) check("%3uKB", kbs[i]);
    // fmrb_hal_file_esp32.c: names and paths.
    check("%s", "launcher.app.rb");
    check("/%s", "home");
    check("%s/%s", "/flash/app", "a_rather_long_file_name.app.toml");
    // fmrb_kernel.c: config values and a conf line.
    long long ints[] = { 0, -1, 426, 2147483648LL, -9223372036854775807LL - 1 };
    for (size_t i = 0; i < sizeof ints / sizeof *ints; i++) check("%lld", ints[i]);
    check("%s = %s", "audio_volume", "12");
    // fmrb_app.c: the VM pool rows, spawn label, last error and its backtrace.
    check("%s", "system_desktop");
    check("%d/%d", 3, 12);
    check("%d/%d", -1, 0);
    check("spawn:%s", "wifi");
    check("\n%s", "/flash/app/foo.app.rb:12:in 'bar'");
    check("%s is already running.\nOnly one \"%s\" app can run at a time.", "mahjong", "table");
    check("%-16s %4s %8u %8u %8u %8u %8u %4d%% %6s",
          "a_name_longer_than_16", "spx", 1234u, 56789u, 65536u, 60000u, 4096u, 37, "3/12");
    // wifi_task.c: IPSTR.
    check("%d.%d.%d.%d", 192, 0, 2, 255);
    // host_task.c: the volume.
    check("%u", 15u);
    // fmrb_task.c: the task table (console only).
    check("--- Task Status (%d tracked) ---", 23);
    check("%-16s %s %4s %5s %5s %-5s %s", "Name", "Act", "Core", "Stack", "Free", "Mem", "Pin");
    check("%-16s %3s %4s %5u %5u %-5s %s", "status_led", "Y", "1", 4096u, 1780u, "IRAM", "PIN1");
    check("%-16s %3s %4s %5u %5u %-5s %s", "a_task_name_over_16", "N", "-", 131072u, 0u, "PSRAM", "ANY");
    check("IRAM free: %u bytes, PSRAM free: %u bytes", 123456u, 31457280u);
    check("Task monitor full, cannot register '%s'", "usb_host_lib");
    // fmrb_gfx.c and fmrb_audio.c (console only).
    check("Graphics initialized: %dx%d, %d bpp", 426, 240, 8);
    check("init: g_gfx_context=%p, initialized=%d", (void *)0x4ff12340, 1);
    check("Sprite image created: id=%u, %ux%u", 17u, 16u, 16u);
    check("define_prog: payload %zu bytes exceeds single-frame limit %d", (size_t)70000, 4096);
    check("Audio command 0x%02x sent", 0x0a);
    check("Loading music binary: ID=%u, size=%zu bytes", 3u, (size_t)12345);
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
    run_real_l3();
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
