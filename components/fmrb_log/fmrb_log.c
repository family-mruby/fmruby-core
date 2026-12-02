// FMRB_LOG*: one formatting pass per line (doc/archive/lean_printf/). The message is
// formatted by fmrb_vcbprintf, which needs a few dozen bytes of stack, and
// each character goes both to the console (fmrb_log_port_*, the same line
// ESP_LOGx prints) and to the log buffer. Formats fmrb_printf does not
// support (floating point) are formatted by the C library, as before.

#include "fmrb_log.h"
#include "fmrb_printf.h"

#include <stdarg.h>

#define CHUNK 48

typedef struct {
    int out;            // the console takes the message
    int buf;            // the log buffer takes the message
    size_t out_count;   // message characters given to the console (when limited)
    size_t used;        // characters waiting in chunk
    char chunk[CHUNK];  // console characters, written a chunk at a time
} log_tee_t;

static void tee_flush(log_tee_t *t)
{
    if (t->used) {
        fmrb_log_port_write(t->chunk, t->used);
        t->used = 0;
    }
}

static void tee_sink(char c, void *ctx)
{
    log_tee_t *t = (log_tee_t *)ctx;
#if FMRB_LOG_PORT_MSG_MAX > 0
    if (t->out && t->out_count < FMRB_LOG_PORT_MSG_MAX) {
        t->out_count++;
#else
    if (t->out) {
#endif
        t->chunk[t->used++] = c;
        if (t->used == CHUNK) tee_flush(t);
    }
    if (t->buf) fmrb_log_buffer_putc(c);
}

void fmrb_log_write(esp_log_level_t level, int local_on, const char *tag, const char *format, ...)
{
    static const char letters[] = { '?', 'E', 'W', 'I', 'D', 'V' };
    char letter = letters[level];
    int out = local_on && fmrb_log_port_enabled(level, tag);
    // The buffer keeps E, W and I always and D at its D level, as before.
    int buf = letter == 'D' ? fmrb_log_buffer_level_enabled('D') : (letter != 'V' && letter != '?');
    if (!out && !buf) return;

    va_list ap;
    va_start(ap, format);
    if (fmrb_printf_supported(format)) {
        log_tee_t t;
        t.out_count = 0;
        t.used = 0;
        // Buffer lock first, then the console's (always in this order).
        t.buf = buf && fmrb_log_buffer_begin(letter, tag);
        t.out = out && fmrb_log_port_begin(level, tag);
        if (out && !t.out) {
            va_list cp;
            va_copy(cp, ap);
            fmrb_log_port_vwrite(level, tag, format, cp);
            va_end(cp);
        }
        if (t.out || t.buf) fmrb_vcbprintf(tee_sink, &t, format, ap);
        if (t.out) {
            tee_flush(&t);
            fmrb_log_port_end(level);
        }
        if (t.buf) fmrb_log_buffer_end();
    } else {
        if (out) {
            va_list cp;
            va_copy(cp, ap);
            if (fmrb_log_port_begin(level, tag)) {
                fmrb_log_port_vprintf(format, cp);
                fmrb_log_port_end(level);
            } else {
                fmrb_log_port_vwrite(level, tag, format, cp);
            }
            va_end(cp);
        }
        if (buf) fmrb_log_buffer_vprintf(tag, letter, format, ap);
    }
    va_end(ap);
}
