#pragma once

// The link to the wireless chip (ESP32-C6 on esp-hosted) as the rest of the
// firmware sees it: whether it came up, which version the C6 runs, and
// whether it may be used (doc/wifi_latency, c6_judge.h). P4 boards only.
//
// The version is asked for once, by c6_link_up() on the task that brings
// the link up. Everything else reads memory and never waits.

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "fmrb_err.h"
#include "c6_judge.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Connects over SDIO and asks for the version. Blocks: about 20 s without a
 *  C6 on esp-hosted 2.x, much longer on 1.4.0. No RPC goes out before the
 *  link is up. FMRB_ERR_FAILED without a link, FMRB_ERR_NOT_SUPPORTED for a
 *  C6 of another line. Done already, it only gives the answer again. */
fmrb_err_t c6_link_up(void);

/** One task at a time talks to the C6 by RPC: esp-hosted hands answers out by
 *  order of arrival, not by request. The Wi-Fi manager while the station runs
 *  (wifi_run_on_manager), whoever holds this lock before and without it.
 *  c6_link_up() comes first. esp-hosted 2.x only. */
void c6_link_lock(void);
void c6_link_unlock(void);

/** The C6 is known not to fit: do not start a radio. */
bool c6_link_blocked(void);

/* What WiFi saw (wifi_task.c). */
void c6_link_wifi_refused(void);
void c6_link_wifi_starting(void);
void c6_link_wifi_started(void);
void c6_link_scan_failed(void);
void c6_link_connect_failed(void);
void c6_link_wifi_alive(void);

/* For the desktop (FmrbSystem.c6_*). */
int c6_link_state(void);                       /**< c6_state_t */
int c6_link_line(void);                        /**< the major number needed: 1 or 2 */
void c6_link_version(char *buf, size_t cap);   /**< "2.12.1", "" when it did not say */
/** The state to tell the user about, once per boot; 0 when there is none. */
int c6_link_take_notice(void);

#ifdef __cplusplus
}
#endif
