#pragma once

/**
 * @file stackchan_touch.h
 * @brief The touch sensor on the StackChan's head (Si12T). The app looks at it
 *        at every update; the server answers GET /touch and GET /events from
 *        what was seen. What it means: stackchan_events.h.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "fmrb_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Before anything else here; the app's first serve does it. */
fmrb_err_t stackchan_touch_init(void);

/** @brief Read the three zones, front, middle, back: 0-3 each. False when the
 *         sensor does not answer. The app's task only. */
bool stackchan_touch_look(uint8_t level[3]);

/** @brief The answers. 0 when there is none: *why says it then. */
size_t stackchan_touch_answer(char *out, size_t cap, const char **why);
size_t stackchan_touch_events(uint32_t since, char *out, size_t cap);

#ifdef __cplusplus
}
#endif
