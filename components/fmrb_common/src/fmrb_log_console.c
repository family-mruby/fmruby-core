// A console-only log line, as ESP_LOGx prints it, formatted by fmrb_printf
// (doc/archive/lean_printf/ L3). For the places that log through ESP_LOGx on purpose
// (no copy in the log buffer) but run on a task with little stack to spare:
// ESP_LOGx formats with the C library's vprintf, about 1 KB of stack.
// Formats fmrb_printf does not support (floating point) still go through
// the C library, as fmrb_log.c does.

#include "fmrb_log_port.h"
#include "fmrb_printf.h"

#include <stdarg.h>

#define CHUNK 48

typedef struct {
    size_t count;       // message characters given to the console (when limited)
    size_t used;        // characters waiting in chunk
    char chunk[CHUNK];
} console_sink_t;

static void console_flush(console_sink_t *s)
{
    if (s->used) {
        fmrb_log_port_write(s->chunk, s->used);
        s->used = 0;
    }
}

static void console_sink(char c, void *ctx)
{
    console_sink_t *s = (console_sink_t *)ctx;
#if FMRB_LOG_PORT_MSG_MAX > 0
    if (s->count >= FMRB_LOG_PORT_MSG_MAX) return;
    s->count++;
#endif
    s->chunk[s->used++] = c;
    if (s->used == CHUNK) console_flush(s);
}

void fmrb_log_console_write(esp_log_level_t level, const char *tag, const char *format, ...)
{
    if (!fmrb_log_port_enabled(level, tag)) return;
    va_list ap;
    va_start(ap, format);
    if (!fmrb_log_port_begin(level, tag)) {
        fmrb_log_port_vwrite(level, tag, format, ap);
    } else {
        if (fmrb_printf_supported(format)) {
            console_sink_t s;
            s.count = 0;
            s.used = 0;
            fmrb_vcbprintf(console_sink, &s, format, ap);
            console_flush(&s);
        } else {
            fmrb_log_port_vprintf(format, ap);
        }
        fmrb_log_port_end(level);
    }
    va_end(ap);
}
