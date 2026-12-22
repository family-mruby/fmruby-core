#pragma once

// An answer one task waits for and another one gives (a canvas's id from the
// display, a file's status from the host task).
//
// The waiting side has a time limit, and the answer can come after it: with a
// long backlog of drawing the display is seconds behind. So the answer never
// goes to the waiter's stack. It goes to a heap block that starts with an
// fmrb_reply_t, and whichever of the two lets go last frees it:
//
//     my_answer_t *a = fmrb_reply_new(sizeof(*a));   // a->reply is its head
//     ... hand a to the other task; not handed over: fmrb_reply_discard(a)
//     if (fmrb_reply_wait(a, ms)) { read a; fmrb_reply_discard(a); }
//     else                        { a is not ours any more }
//
//     the other task:  fill in a, then fmrb_reply_done(a), exactly once.

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "fmrb_rtos.h"

#ifdef __cplusplus
extern "C" {
#endif

// First member of every block given to these functions.
typedef struct {
    fmrb_semaphore_t done;
    uint8_t state;
} fmrb_reply_t;

/** @brief A zeroed block of size bytes that starts with an fmrb_reply_t, or NULL. */
void *fmrb_reply_new(size_t size);

/**
 * @brief Wait for the answer.
 * @param timeout_ms UINT32_MAX waits for ever.
 * @return true: answered, the block is the caller's to read and discard.
 *         false: the time is over and the block belongs to the answering side.
 */
bool fmrb_reply_wait(void *block, uint32_t timeout_ms);

/** @brief Free a block that was never handed over, or that was answered. */
void fmrb_reply_discard(void *block);

/**
 * @brief The answering side: the block is filled in. Not to be touched after.
 * @return false when nobody waits any more (the block is freed): what was made
 *         for the waiter has no owner.
 */
bool fmrb_reply_done(void *block);

/** @brief The answering side, before starting: has the waiter given up already? */
bool fmrb_reply_abandoned(void *block);

#ifdef __cplusplus
}
#endif
