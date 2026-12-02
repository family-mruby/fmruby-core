#pragma once

// The logging backend seam (doc/archive/idf_seam/). This is the ONE header that knows
// where log lines go; it lives in fmrb_common, the bottom layer, so both
// fmrb_log (the FMRB_LOG* convention macros) and fmrb_common's own sources
// can use it without a dependency cycle.
//
//   ESP-IDF targets (esp32* and the linux simulation): esp_log.h, as always.
//   hosted (wasm, native): the same ESP_LOG-compatible surface over printf,
//         implemented in platform/hosted/fmrb_log_port_hosted.c.
//
// The ESP_LOG* names stay visible on every platform on purpose: several
// shared files and the posix HAL log through them without the log-buffer
// copy FMRB_LOG* adds, and changing that routing would be a behavior change.
//
// FMRB_LOG* itself (fmrb_log.c) formats each line once and streams the
// characters to the console through the fmrb_log_port_* functions below and
// to the log buffer, so the console line looks exactly as ESP_LOGx prints it
// (doc/archive/lean_printf/).

#include <stdarg.h>
#include <stddef.h>

#ifndef FMRB_PLATFORM_HOSTED

#include "esp_log.h"

// The call site's compile-time level filter (LOG_LOCAL_LEVEL), as ESP_LOGx.
#define FMRB_LOG_PORT_LOCAL_ON(level) (_ESP_LOG_ENABLED(level) ? 1 : 0)
// ESP_LOGx has no printf format check on ESP-IDF; FMRB_LOG* keeps it so.
#define FMRB_LOG_PORT_FORMAT_ATTR(f, a)
// No limit on the message length of a console line.
#define FMRB_LOG_PORT_MSG_MAX 0

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Run the console output of FMRB_LOG* lines inside enter()/exit() when the
 * ESP log output function is owner (the Linux simulator's log guard, which
 * installs owner with esp_log_set_vprintf). The output is flushed before
 * exit().
 */
void fmrb_log_port_set_guard(vprintf_like_t owner, void (*enter)(void), void (*exit)(void));

#ifdef __cplusplus
}
#endif

#else /* FMRB_PLATFORM_HOSTED */

#include <stdint.h>
#include <stdio.h>

#define FMRB_LOG_PORT_LOCAL_ON(level) 1
#define FMRB_LOG_PORT_FORMAT_ATTR(f, a) __attribute__((format(printf, f, a)))
// esp_log_write below cuts the message at 511 characters.
#define FMRB_LOG_PORT_MSG_MAX 511

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    ESP_LOG_NONE = 0,
    ESP_LOG_ERROR,
    ESP_LOG_WARN,
    ESP_LOG_INFO,
    ESP_LOG_DEBUG,
    ESP_LOG_VERBOSE,
} esp_log_level_t;

void esp_log_level_set(const char *tag, esp_log_level_t level);
esp_log_level_t esp_log_level_get(const char *tag);
uint32_t esp_log_timestamp(void);
void esp_log_write(esp_log_level_t level, const char *tag,
                   const char *format, ...) __attribute__((format(printf, 3, 4)));

#define ESP_LOG_LEVEL(level, tag, format, ...) \
    esp_log_write(level, tag, format, ##__VA_ARGS__)

#define ESP_LOGE(tag, format, ...) ESP_LOG_LEVEL(ESP_LOG_ERROR,   tag, format, ##__VA_ARGS__)
#define ESP_LOGW(tag, format, ...) ESP_LOG_LEVEL(ESP_LOG_WARN,    tag, format, ##__VA_ARGS__)
#define ESP_LOGI(tag, format, ...) ESP_LOG_LEVEL(ESP_LOG_INFO,    tag, format, ##__VA_ARGS__)
#define ESP_LOGD(tag, format, ...) ESP_LOG_LEVEL(ESP_LOG_DEBUG,   tag, format, ##__VA_ARGS__)
#define ESP_LOGV(tag, format, ...) ESP_LOG_LEVEL(ESP_LOG_VERBOSE, tag, format, ##__VA_ARGS__)

/* Buffer-dump variants some drivers use; reduced to a one-line notice. */
#define ESP_LOG_BUFFER_HEX(tag, buffer, buff_len) \
    ESP_LOGI(tag, "[hex buffer %u bytes]", (unsigned)(buff_len))
#define ESP_LOG_BUFFER_HEX_LEVEL(tag, buffer, buff_len, level) \
    ESP_LOG_LEVEL(level, tag, "[hex buffer %u bytes]", (unsigned)(buff_len))

#ifdef __cplusplus
}
#endif

#endif /* FMRB_PLATFORM_HOSTED */

#ifdef __cplusplus
extern "C" {
#endif

/** True when the console prints a line of this level and tag (the runtime level filter). */
int fmrb_log_port_enabled(esp_log_level_t level, const char *tag);

/**
 * Start a console line: lock the output and write the prefix. Returns 0 when
 * the console cannot take a streamed line (an output function installed by
 * someone else); the caller then uses fmrb_log_port_vwrite instead.
 */
int fmrb_log_port_begin(esp_log_level_t level, const char *tag);

/** Write message characters between begin and end. */
void fmrb_log_port_write(const char *s, size_t n);

/** Write a message formatted by the C library (formats fmrb_printf does not support) between begin and end. */
void fmrb_log_port_vprintf(const char *format, va_list args);

/** End the line: suffix, newline, unlock. */
void fmrb_log_port_end(esp_log_level_t level);

/** A whole line through the installed output function, when begin returned 0. */
void fmrb_log_port_vwrite(esp_log_level_t level, const char *tag, const char *format, va_list args);

/**
 * A console-only line, the same as ESP_LOGx prints (no copy in the log
 * buffer), formatted by fmrb_printf with a few hundred bytes of stack
 * instead of the C library's vprintf (doc/archive/lean_printf/). Floating point
 * formats still go through the C library. Use the FMRB_CONSOLE_LOGx macros.
 */
void fmrb_log_console_write(esp_log_level_t level, const char *tag,
                            const char *format, ...) FMRB_LOG_PORT_FORMAT_ATTR(3, 4);

// The compile-time level filter is checked here, as ESP_LOGx does, so a
// disabled level costs nothing at the call site.
#define FMRB_CONSOLE_LOG_LEVEL(level, tag, format, ...) do { \
    if (FMRB_LOG_PORT_LOCAL_ON(level)) fmrb_log_console_write(level, tag, format, ##__VA_ARGS__); \
} while (0)
#define FMRB_CONSOLE_LOGE(tag, format, ...) FMRB_CONSOLE_LOG_LEVEL(ESP_LOG_ERROR, tag, format, ##__VA_ARGS__)
#define FMRB_CONSOLE_LOGW(tag, format, ...) FMRB_CONSOLE_LOG_LEVEL(ESP_LOG_WARN,  tag, format, ##__VA_ARGS__)
#define FMRB_CONSOLE_LOGI(tag, format, ...) FMRB_CONSOLE_LOG_LEVEL(ESP_LOG_INFO,  tag, format, ##__VA_ARGS__)
#define FMRB_CONSOLE_LOGD(tag, format, ...) FMRB_CONSOLE_LOG_LEVEL(ESP_LOG_DEBUG, tag, format, ##__VA_ARGS__)

#ifdef __cplusplus
}
#endif
