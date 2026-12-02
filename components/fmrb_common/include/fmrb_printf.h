#pragma once

// A printf-family formatter that needs only a few dozen bytes of stack
// (doc/archive/lean_printf/). newlib's printf family takes about 1 KB per call, which
// overflows tasks with little stack headroom (an app task after a deep mruby
// call, status_led, ...). This one formats the conversions the code base
// uses and produces the same text and return value as the C library.
//
// Supported: %d %i %u %x %X %o %c %s %p %%; flags '-' '+' ' ' '0' '#';
// width and precision (numbers or '*'); length modifiers hh h l ll z j t.
// Not supported: floating point (%f %e %g %a), %n, wide characters (%lc
// %ls). A format with an unsupported conversion makes the functions return
// -1 (fmrb_printf_supported() tells beforehand).
//
// %p prints like newlib (the ESP32 C library): "0x" and lowercase hex, and
// "0x0" for NULL (glibc prints "(nil)"). %s with NULL prints "(null)",
// shortened by a precision as newlib does.
//
// Pure C, no platform headers: built on every target (ESP32, the Linux sim,
// the native and the browser builds) and in the host tests.

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Receives the formatted text one character at a time. */
typedef void (*fmrb_printf_sink_t)(char c, void *ctx);

/**
 * Format to a sink. Returns the number of characters produced, or -1 when
 * the format has an unsupported conversion (characters before it have
 * already been sent to the sink).
 */
int fmrb_vcbprintf(fmrb_printf_sink_t sink, void *ctx, const char *fmt, va_list ap);

/** Same as vsnprintf: at most size-1 characters and a NUL (nothing when size is 0); returns the full length. */
int fmrb_vsnprintf(char *buf, size_t size, const char *fmt, va_list ap);

/** Same as snprintf. */
int fmrb_snprintf(char *buf, size_t size, const char *fmt, ...)
    __attribute__((format(printf, 3, 4)));

/** True when every conversion in fmt is one this formatter supports. */
bool fmrb_printf_supported(const char *fmt);

#ifdef __cplusplus
}
#endif
