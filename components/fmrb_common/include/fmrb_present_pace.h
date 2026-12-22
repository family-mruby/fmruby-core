#pragma once

// A present waits while the display side is behind (doc/present_pacing).
//
// Drawing is sent without waiting for it to be done, so an app that draws
// more than the display side keeps up with would queue seconds of frames.
// The rule, the same on every machine: at most FMRB_PRESENT_PACE_MAX presents
// of one canvas may be unfinished; the next one sleeps until one is done.
//
// The display side counts the PUSH_CANVAS messages it has handled and reports
// the running total (8 bits, all canvases together). It handles them in the
// order they were sent, so the total alone tells which are done, and a lost
// report is made good by the next one.
//
// A display side that never reports (the SPI link) is not waited for.

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FMRB_PRESENT_PACE_MAX 2

// Longest sleep of one present. After it the unfinished ones are written off,
// so a display side that stopped (or restarted) does not hold an app.
#define FMRB_PRESENT_PACE_TIMEOUT_MS 1000

/** @brief An app is about to queue a present of canvas_id: sleeps if it must. */
void fmrb_present_pace_begin(uint16_t canvas_id);

/** @brief The present announced with begin was not queued after all. */
void fmrb_present_pace_cancel(uint16_t canvas_id);

/** @brief A PUSH_CANVAS is about to go to the display side, whoever asked for it. */
void fmrb_present_pace_sent(uint16_t canvas_id);

/** @brief count PUSH_CANVAS given to sent did not leave after all. */
void fmrb_present_pace_unsent(uint32_t count);

/** @brief The display side's total of handled PUSH_CANVAS, as it reported it. */
void fmrb_present_pace_done(uint8_t total);

/** @brief How often and how long (ms) presents slept, and how often they gave up. */
void fmrb_present_pace_stats(uint32_t *waits, uint32_t *wait_ms, uint32_t *timeouts);

#ifdef __cplusplus
}
#endif
