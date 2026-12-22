#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Whether the periodic statistics are logged.
 *
 * Mirrors `uart_stats` in /etc/system_conf.toml (default false): the task and
 * VM pool tables, the display's frame statistics, GFX and transport rates.
 * Off, the figures are only kept; GET /sys/info and /app/list read them. The
 * tables are still logged once after boot (status_led.c).
 */
bool fmrb_uart_stats_enabled(void);

/** @brief Set by the kernel once system_conf.toml is read. */
void fmrb_uart_stats_set(bool enabled);

#ifdef __cplusplus
}
#endif
