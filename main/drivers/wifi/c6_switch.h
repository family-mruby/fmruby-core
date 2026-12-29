#pragma once

// How the C6 comes to boot the firmware it was sent, and what the answers of
// its last two calls ("end", "activate") tell: the rules alone, for the host
// tests (test/c6_link/); c6_update.c makes the calls.
//
// Before esp-hosted 2.6 "end" sets what is booted and the C6 restarts by itself
// 5 s later; it has no "activate" and leaves that call without an answer. From
// 2.6 "end" only checks what came, and nothing changes until "activate".
// So a C6 whose version is not known is always asked to activate: the newer
// one needs it, and the older one has done its part before it is asked.

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    C6_SWITCH_AT_END = 0,   /* before 2.6 */
    C6_SWITCH_WHEN_TOLD,    /* from 2.6 */
    C6_SWITCH_UNKNOWN,      /* the C6 gives no version (or 0.x) */
} c6_switch_t;

/** running: the version the C6 gives, "" when it gives none. */
c6_switch_t c6_switch_of(const char *running);

/** "activate" is to be called after "end". */
bool c6_switch_activates(c6_switch_t how);

/** "end" may already change what the C6 boots: when it fails, the C6 may have
 *  done it all the same (its answer lost). */
bool c6_switch_may_be_at_end(c6_switch_t how);

/** What "activate" answered is good enough to restart on. For a C6 of unknown
 *  version that is also no answer (-1) and "no such call" (0x106,
 *  ESP_ERR_NOT_SUPPORTED): an older one says nothing else. The boot after it
 *  tells which it was. */
bool c6_switch_done(c6_switch_t how, int activate_rc);

#ifdef __cplusplus
}
#endif
