/*
 * fmrb_log_port_idf.c - the console side of FMRB_LOG* on the ESP-IDF targets
 * (the boards and the Linux simulator), for the streamed lines of fmrb_log.c
 * (doc/archive/lean_printf/).
 *
 * ESP_LOGx (log V1) prints LOG_FORMAT / LOG_SYSTEM_TIME_FORMAT through
 * esp_log_vprint_func (vprintf unless someone installs another). This file
 * writes the same characters -- colour, level letter, timestamp, tag, the
 * message, reset colour, newline -- straight to stdout under its FILE lock,
 * so a line costs no printf frame. The timestamp is composed here from the
 * same source with the same digits as esp_log_system_timestamp() /
 * esp_log_timestamp(), without its snprintf.
 *
 * When the output function is not vprintf (nor the simulator's guard that
 * registered itself with fmrb_log_port_set_guard), lines go through that
 * function instead, so whatever it does with them still happens.
 */

#include "fmrb_log_port.h"

#include <stdio.h>
#include <sys/time.h>
#include <time.h>

#include "esp_private/log_level.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"

#if ESP_LOG_VERSION != 1
#error "fmrb_log_port_idf.c composes the log V1 line format; CONFIG_LOG_VERSION_2 needs a new port"
#endif
#if !CONFIG_LOG_TIMESTAMP_SOURCE_SYSTEM && !CONFIG_LOG_TIMESTAMP_SOURCE_RTOS
#error "fmrb_log_port_idf.c knows the SYSTEM and RTOS log timestamps only"
#endif

/* esp_log's output function (components/log/src/os/log_write.c). */
extern vprintf_like_t esp_log_vprint_func;

static vprintf_like_t s_guard_owner;
static void (*s_guard_enter)(void);
static void (*s_guard_exit)(void);
/* Whether the line being written is inside the guard; only the holder of
 * the stdout lock touches it. */
static int s_line_guarded;

static const char *const s_color[] = {
    "", LOG_COLOR_E, LOG_COLOR_W, LOG_COLOR_I, LOG_COLOR_D, LOG_COLOR_V,
};
static const char s_letter[] = { '?', 'E', 'W', 'I', 'D', 'V' };

void fmrb_log_port_set_guard(vprintf_like_t owner, void (*enter)(void), void (*exit)(void))
{
    s_guard_enter = enter;
    s_guard_exit = exit;
    s_guard_owner = owner;
}

int fmrb_log_port_enabled(esp_log_level_t level, const char *tag)
{
    return level != ESP_LOG_NONE && esp_log_is_tag_loggable(level, tag);
}

/* Decimal digits of v, at least min_digits (zero-padded); returns the end. */
static char *put_dec(char *p, unsigned long v, int min_digits)
{
    char tmp[10];
    int n = 0;
    do {
        tmp[n++] = (char)('0' + v % 10);
        v /= 10;
    } while (v);
    while (n < min_digits) tmp[n++] = '0';
    while (n) *p++ = tmp[--n];
    return p;
}

/* The timestamp text exactly as LOG_FORMAT ("%" PRIu32) or
 * LOG_SYSTEM_TIME_FORMAT (esp_log_system_timestamp: the early millisecond
 * count, else "%02d:%02d:%02d.%03d") shows it. buf holds at least 16 bytes. */
static void format_timestamp(char *buf)
{
    char *p = buf;
#if CONFIG_LOG_TIMESTAMP_SOURCE_SYSTEM
#if CONFIG_IDF_TARGET_LINUX
    const int early = 0;
#else
    const int early = xTaskGetSchedulerState() == taskSCHEDULER_NOT_STARTED;
#endif
    if (early) {
        p = put_dec(p, esp_log_early_timestamp(), 1);
    } else {
        struct timeval tv;
        struct tm tm;
        gettimeofday(&tv, NULL);
        localtime_r(&tv.tv_sec, &tm);
        p = put_dec(p, (unsigned long)tm.tm_hour, 2);
        *p++ = ':';
        p = put_dec(p, (unsigned long)tm.tm_min, 2);
        *p++ = ':';
        p = put_dec(p, (unsigned long)tm.tm_sec, 2);
        *p++ = '.';
        p = put_dec(p, (unsigned long)(tv.tv_usec / 1000), 3);
    }
#else
    p = put_dec(p, esp_log_timestamp(), 1);
#endif
    *p = '\0';
}

static int streamable(void)
{
    vprintf_like_t f = esp_log_vprint_func;
    return f == &vprintf || (s_guard_owner != NULL && f == s_guard_owner);
}

int fmrb_log_port_begin(esp_log_level_t level, const char *tag)
{
    if (!streamable()) return 0;
    int guarded = s_guard_owner != NULL && esp_log_vprint_func == s_guard_owner;
    if (guarded) s_guard_enter();
    flockfile(stdout);
    s_line_guarded = guarded;

    char ts[24];
    format_timestamp(ts);
    fputs(s_color[level], stdout);
    fputc(s_letter[level], stdout);
    fputs(" (", stdout);
    fputs(ts, stdout);
    fputs(") ", stdout);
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
    vfprintf(stdout, format, args);
}

void fmrb_log_port_end(esp_log_level_t level)
{
    (void)level;
    fputs(LOG_RESET_COLOR "\n", stdout);
    int guarded = s_line_guarded; /* read while stdout is still ours */
    funlockfile(stdout);
    if (guarded) {
        fflush(stdout);
        s_guard_exit();
    }
}

static void call_vprint(const char *format, ...)
{
    va_list ap;
    va_start(ap, format);
    esp_log_vprint_func(format, ap);
    va_end(ap);
}

void fmrb_log_port_vwrite(esp_log_level_t level, const char *tag, const char *format, va_list args)
{
    char ts[24];
    format_timestamp(ts);
    call_vprint("%s%c (%s) %s: ", s_color[level], s_letter[level], ts, tag);
    esp_log_vprint_func(format, args);
    call_vprint("%s", LOG_RESET_COLOR "\n");
}
