#pragma once

/**
 * @file stackchan_head.h
 * @brief The head: two servos on UART1, whose power is the body's PY32
 *        (doc/stackchan/plan.md 4.2). Range and speeds: stackchan_motion.h.
 *
 * Nothing turns the servos on but stackchan_head_arm, which a person asks for.
 * The app's functions (look, play) are in fmrb_stackchan.h.
 */

#include <stdbool.h>
#include <stddef.h>

#include "stackchan_motion.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Turn the servos on and hold the head where it is. THE HEAD MAY MOVE
 *         as the power comes on. No move goes faster than dps until the next
 *         arm. NULL when it is on, else why not (and the power is off). Takes
 *         a second or so at most. */
const char *stackchan_head_arm(const sc_centers_t *centers, float dps);

/** @brief Cut the servos' power. False when the PY32 did not say it is off. */
bool stackchan_head_off(void);

/** @brief The servos go limp and stay powered. False when they did not say so
 *         (off is the way then). True with the power off. */
bool stackchan_head_relax(void);

/** @brief A console line: "@head off" or "@head relax". False for another. */
bool stackchan_head_line(const char *line);

/** @brief The angles last read; false while there are none. */
bool stackchan_head_angles(float deg[SC_AXES]);

/** @brief GET /servo: the state and the servos' numbers, as JSON. */
void stackchan_head_json(char *out, size_t cap);

#ifdef __cplusplus
}
#endif
