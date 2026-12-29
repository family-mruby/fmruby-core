#pragma once

/**
 * @file stackchan_head.h
 * @brief The head: two servos on UART1, whose power is the body's PY32
 *        (doc/stackchan/plan.md 4.2). Range and speeds: stackchan_motion.h.
 *
 * The app's first look or play turns the servos on (fmrb_stackchan.h), unless
 * a person has turned them off. Booting does not.
 */

#include <stdbool.h>
#include <stddef.h>

#include "stackchan_motion.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Turn the servos on, limp, also after off, and wait until they say
 *         where they are (about 1.3 seconds). No move goes faster than dps
 *         until the next arm. NULL when they are on, else why not (and the
 *         power is off). */
const char *stackchan_head_arm(float dps);

/** @brief Cut the servos' power, and let nothing but arm (or a restart) turn
 *         them on again. False when the PY32 did not say it is off. */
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
