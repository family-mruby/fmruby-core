// A printf-family formatter with a small stack frame (doc/archive/lean_printf/).
// See fmrb_printf.h for what it supports. The rules follow C11 7.21.6.1 and,
// where the standard leaves room, newlib (the ESP32 C library): %p always
// carries "0x", a NULL %s is "(null)" cut by the precision, and the '0' flag
// pads %s and %c with zeros.

#include "fmrb_printf.h"

#include <stdint.h>

#define FL_LEFT  0x01
#define FL_PLUS  0x02
#define FL_SPACE 0x04
#define FL_ZERO  0x08
#define FL_ALT   0x10

typedef enum {
    LEN_NONE, LEN_HH, LEN_H, LEN_L, LEN_LL, LEN_Z, LEN_J, LEN_T
} len_mod_t;

static inline __attribute__((always_inline)) void emit_rep(fmrb_printf_sink_t sink, void *ctx, char c, int n)
{
    while (n-- > 0) sink(c, ctx);
}

// Digits of v in the given base, least significant first, into out (24 bytes
// hold a 64-bit value in octal). Returns the count. The 32-bit loop keeps the
// common case off the 64-bit division helper on 32-bit chips.
static int to_digits(unsigned long long v, unsigned base, bool upper, char *out)
{
    const char *xd = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    int n = 0;
    while (v > 0xFFFFFFFFull) {
        out[n++] = xd[v % base];
        v /= base;
    }
    unsigned long w = (unsigned long)v;
    while (w) {
        out[n++] = xd[w % base];
        w /= base;
    }
    return n;
}

// Pads and emits a converted field: [spaces][prefix][zeros][body][spaces].
// body is either the reversed digit string (rev = true) or plain text.
static inline __attribute__((always_inline)) int emit_field(fmrb_printf_sink_t sink, void *ctx, int flags, int width,
                      const char *prefix, int plen, int zeros,
                      const char *body, int blen, bool rev)
{
    int len = plen + zeros + blen;
    int pad = width > len ? width - len : 0;
    if (!(flags & FL_LEFT) && !(flags & FL_ZERO)) emit_rep(sink, ctx, ' ', pad);
    for (int i = 0; i < plen; i++) sink(prefix[i], ctx);
    if (!(flags & FL_LEFT) && (flags & FL_ZERO)) emit_rep(sink, ctx, '0', pad);
    emit_rep(sink, ctx, '0', zeros);
    if (rev) {
        for (int i = blen - 1; i >= 0; i--) sink(body[i], ctx);
    } else {
        for (int i = 0; i < blen; i++) sink(body[i], ctx);
    }
    if (flags & FL_LEFT) emit_rep(sink, ctx, ' ', pad);
    return len + pad;
}

int fmrb_vcbprintf(fmrb_printf_sink_t sink, void *ctx, const char *fmt, va_list ap)
{
    int total = 0;
    while (*fmt) {
        if (*fmt != '%') {
            sink(*fmt++, ctx);
            total++;
            continue;
        }
        fmt++;

        int flags = 0;
        for (;; fmt++) {
            if (*fmt == '-') flags |= FL_LEFT;
            else if (*fmt == '+') flags |= FL_PLUS;
            else if (*fmt == ' ') flags |= FL_SPACE;
            else if (*fmt == '0') flags |= FL_ZERO;
            else if (*fmt == '#') flags |= FL_ALT;
            else break;
        }

        int width = 0;
        if (*fmt == '*') {
            width = va_arg(ap, int);
            if (width < 0) {
                flags |= FL_LEFT;
                width = -width;
            }
            fmt++;
        } else {
            while (*fmt >= '0' && *fmt <= '9') width = width * 10 + (*fmt++ - '0');
        }

        int prec = -1;
        if (*fmt == '.') {
            fmt++;
            if (*fmt == '*') {
                prec = va_arg(ap, int);
                if (prec < 0) prec = -1;
                fmt++;
            } else {
                prec = 0;
                while (*fmt >= '0' && *fmt <= '9') prec = prec * 10 + (*fmt++ - '0');
            }
        }

        len_mod_t len = LEN_NONE;
        switch (*fmt) {
        case 'h':
            fmt++;
            if (*fmt == 'h') { fmt++; len = LEN_HH; } else len = LEN_H;
            break;
        case 'l':
            fmt++;
            if (*fmt == 'l') { fmt++; len = LEN_LL; } else len = LEN_L;
            break;
        case 'z': fmt++; len = LEN_Z; break;
        case 'j': fmt++; len = LEN_J; break;
        case 't': fmt++; len = LEN_T; break;
        default: break;
        }

        char conv = *fmt;
        if (conv == '\0') return -1;
        fmt++;
        if (flags & FL_LEFT) flags &= ~FL_ZERO;

        switch (conv) {
        case '%':
            sink('%', ctx);
            total++;
            break;

        case 'c': {
            if (len != LEN_NONE) return -1;
            char c = (char)va_arg(ap, int);
            total += emit_field(sink, ctx, flags, width, 0, 0, 0, &c, 1, false);
            break;
        }

        case 's': {
            if (len != LEN_NONE) return -1;
            const char *s = va_arg(ap, const char *);
            int n = 0;
            if (!s) {
                s = "(null)";
                n = (prec < 0 || prec > 6) ? 6 : prec;
            } else {
                while ((prec < 0 || n < prec) && s[n]) n++;
            }
            total += emit_field(sink, ctx, flags, width, 0, 0, 0, s, n, false);
            break;
        }

        case 'd': case 'i':
        case 'u': case 'x': case 'X': case 'o': case 'p': {
            unsigned long long mag;
            bool neg = false;
            unsigned base = 10;
            if (conv == 'p') {
                if (len != LEN_NONE) return -1;
                mag = (uintptr_t)va_arg(ap, void *);
                base = 16;
                flags |= FL_ALT;
            } else if (conv == 'd' || conv == 'i') {
                long long v;
                switch (len) {
                case LEN_HH: v = (signed char)va_arg(ap, int); break;
                case LEN_H:  v = (short)va_arg(ap, int); break;
                case LEN_L:  v = va_arg(ap, long); break;
                case LEN_LL: v = va_arg(ap, long long); break;
                case LEN_Z:  v = (ptrdiff_t)va_arg(ap, size_t); break;
                case LEN_J:  v = va_arg(ap, intmax_t); break;
                case LEN_T:  v = va_arg(ap, ptrdiff_t); break;
                default:     v = va_arg(ap, int); break;
                }
                neg = v < 0;
                mag = neg ? 0ull - (unsigned long long)v : (unsigned long long)v;
            } else {
                switch (len) {
                case LEN_HH: mag = (unsigned char)va_arg(ap, unsigned int); break;
                case LEN_H:  mag = (unsigned short)va_arg(ap, unsigned int); break;
                case LEN_L:  mag = va_arg(ap, unsigned long); break;
                case LEN_LL: mag = va_arg(ap, unsigned long long); break;
                case LEN_Z:  mag = va_arg(ap, size_t); break;
                case LEN_J:  mag = va_arg(ap, uintmax_t); break;
                case LEN_T:  mag = (size_t)va_arg(ap, ptrdiff_t); break;
                default:     mag = va_arg(ap, unsigned int); break;
                }
                if (conv == 'x' || conv == 'X') base = 16;
                else if (conv == 'o') base = 8;
            }

            char digits[24];
            int nd = to_digits(mag, base, conv == 'X', digits);
            // A zero prints as "0" unless the precision is explicitly 0.
            if (mag == 0 && prec != 0) digits[nd++] = '0';

            char prefix[2];
            int plen = 0;
            if (conv == 'd' || conv == 'i') {
                if (neg) prefix[plen++] = '-';
                else if (flags & FL_PLUS) prefix[plen++] = '+';
                else if (flags & FL_SPACE) prefix[plen++] = ' ';
            } else if (base == 16 && (flags & FL_ALT) && (mag != 0 || conv == 'p')) {
                prefix[plen++] = '0';
                prefix[plen++] = conv == 'X' ? 'X' : 'x';
            }

            int zeros = prec > nd ? prec - nd : 0;
            // '#' with %o makes the first digit a zero.
            if (base == 8 && (flags & FL_ALT) && zeros == 0 && (nd == 0 || digits[nd - 1] != '0')) {
                zeros = 1;
            }
            // A precision turns the '0' flag off for integers.
            if (prec >= 0) flags &= ~FL_ZERO;
            total += emit_field(sink, ctx, flags, width, prefix, plen, zeros, digits, nd, true);
            break;
        }

        default:
            // Floating point, %n, and anything unknown.
            return -1;
        }
    }
    return total;
}

typedef struct {
    char *buf;
    size_t size;
    size_t pos;
} snbuf_t;

static void snbuf_sink(char c, void *ctx)
{
    snbuf_t *b = (snbuf_t *)ctx;
    if (b->pos + 1 < b->size) b->buf[b->pos] = c;
    b->pos++;
}

int fmrb_vsnprintf(char *buf, size_t size, const char *fmt, va_list ap)
{
    snbuf_t b = { buf, size, 0 };
    int n = fmrb_vcbprintf(snbuf_sink, &b, fmt, ap);
    if (size > 0) {
        size_t end = b.pos < size - 1 ? b.pos : size - 1;
        buf[end] = '\0';
    }
    return n;
}

int fmrb_snprintf(char *buf, size_t size, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int n = fmrb_vsnprintf(buf, size, fmt, ap);
    va_end(ap);
    return n;
}

bool fmrb_printf_supported(const char *fmt)
{
    while (*fmt) {
        if (*fmt++ != '%') continue;
        while (*fmt == '-' || *fmt == '+' || *fmt == ' ' || *fmt == '0' || *fmt == '#') fmt++;
        if (*fmt == '*') fmt++;
        else while (*fmt >= '0' && *fmt <= '9') fmt++;
        if (*fmt == '.') {
            fmt++;
            if (*fmt == '*') fmt++;
            else while (*fmt >= '0' && *fmt <= '9') fmt++;
        }
        bool has_len = false;
        while (*fmt == 'h' || *fmt == 'l' || *fmt == 'z' || *fmt == 'j' || *fmt == 't') {
            has_len = true;
            fmt++;
        }
        switch (*fmt) {
        case '%': case 'd': case 'i': case 'u': case 'x': case 'X': case 'o':
            break;
        case 'c': case 's': case 'p':
            if (has_len) return false;
            break;
        default:
            return false;
        }
        fmt++;
    }
    return true;
}
