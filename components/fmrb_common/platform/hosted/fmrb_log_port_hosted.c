/*
 * fmrb_log_port_hosted.c - the logging backend behind fmrb_log_port.h for the
 * hosted builds (wasm and native).
 *
 * The ESP_LOG-compatible surface over printf, with one global runtime level
 * (per-tag levels are not kept: esp_log_level_set("*", ...) sets the global
 * level, any other tag is ignored). Moved verbatim from the interim
 * wasm/stub/esp_stub.c (doc/archive/idf_seam/).
 */

#include "fmrb_log_port.h"
#include "fmrb_printf.h"

#include <stdarg.h>
#include <stdio.h>
#include <time.h>

static esp_log_level_t s_level = ESP_LOG_INFO;

void esp_log_level_set(const char *tag, esp_log_level_t level)
{
    (void)tag; /* only the global "*" level is kept */
    s_level = level;
}

esp_log_level_t esp_log_level_get(const char *tag)
{
    (void)tag;
    return s_level;
}

uint32_t esp_log_timestamp(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
}

void esp_log_write(esp_log_level_t level, const char *tag,
                   const char *format, ...)
{
    if (level > s_level || level == ESP_LOG_NONE) return;
    static const char marks[] = { '?', 'E', 'W', 'I', 'D', 'V' };
    /* One buffered line per call: tasks log concurrently, and stdio's
     * per-call lock is what keeps lines whole. */
    char line[512];
    va_list ap;
    va_start(ap, format);
    vsnprintf(line, sizeof(line), format, ap);
    va_end(ap);
    printf("%c (%u) %s: %s\n", marks[level], (unsigned)esp_log_timestamp(),
           tag, line);
    fflush(stdout);
}

/* The streamed FMRB_LOG* line (fmrb_log.c): the same "%c (%u) %s: %s\n" as
 * esp_log_write above, written under stdout's lock and flushed per line.
 * fmrb_log.c cuts the message at FMRB_LOG_PORT_MSG_MAX like the line buffer
 * above does. */

int fmrb_log_port_enabled(esp_log_level_t level, const char *tag)
{
    (void)tag;
    return !(level > s_level || level == ESP_LOG_NONE);
}

int fmrb_log_port_begin(esp_log_level_t level, const char *tag)
{
    static const char marks[] = { '?', 'E', 'W', 'I', 'D', 'V' };
    char head[64];
    flockfile(stdout);
    int n = fmrb_snprintf(head, sizeof(head), "%c (%u) ", marks[level],
                          (unsigned)esp_log_timestamp());
    fwrite(head, 1, (size_t)n, stdout);
    fputs(tag ? tag : "(null)", stdout);
    fputs(": ", stdout);
    return 1;
}

void fmrb_log_port_write(const char *s, size_t n)
{
    fwrite(s, 1, n, stdout);
}

void fmrb_log_port_vprintf(const char *format, va_list args)
{
    char line[512];
    vsnprintf(line, sizeof(line), format, args);
    fputs(line, stdout);
}

void fmrb_log_port_end(esp_log_level_t level)
{
    (void)level;
    fputc('\n', stdout);
    funlockfile(stdout);
    fflush(stdout);
}

void fmrb_log_port_vwrite(esp_log_level_t level, const char *tag,
                          const char *format, va_list args)
{
    /* begin never refuses here */
    fmrb_log_port_begin(level, tag);
    fmrb_log_port_vprintf(format, args);
    fmrb_log_port_end(level);
}
