#pragma once
#include <stdint.h>
#include "fmrb_err.h"

/**
 * @brief Ask for the C6's firmware to be rewritten over SDIO with a file on
 *        this board (builds with FMRB_C6_UPDATE=1 only, doc/wifi_latency).
 *
 * Returns at once; the work runs in the WiFi manager task and reports to the
 * log. The C6 restarts on the new firmware when it succeeds, and this board
 * needs the firmware of the matching esp-hosted line from then on.
 * @param path   virtual path of the C6 app image
 * @param size   its size in bytes
 * @param sha256 its SHA-256, 64 hex digits
 */
fmrb_err_t c6_update_request(const char *path, uint32_t size, const char *sha256);

/** @brief Do the update asked for. WiFi manager task only. */
void c6_update_run(void);
