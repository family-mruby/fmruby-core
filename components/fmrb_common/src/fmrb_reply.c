// Answers that may come after their waiter has given up (fmrb_reply.h).

#include "fmrb_reply.h"

#include <string.h>

#include "fmrb_app.h"
#include "fmrb_mem.h"

enum { REPLY_WAITING = 0, REPLY_ANSWERED, REPLY_ABANDONED };

// One lock for all: it only covers reading and setting the state.
static fmrb_spinlock_t s_lock = FMRB_SPINLOCK_INITIALIZER;

// Move from WAITING to next. False when the other side has moved first.
static bool settle(fmrb_reply_t *r, uint8_t next)
{
    fmrb_enter_critical(&s_lock);
    bool first = (r->state == REPLY_WAITING);
    if (first) r->state = next;
    fmrb_exit_critical(&s_lock);
    return first;
}

void *fmrb_reply_new(size_t size)
{
    fmrb_reply_t *r = (fmrb_reply_t *)fmrb_sys_malloc(size);
    if (!r) return NULL;
    memset(r, 0, size);
    r->done = fmrb_semaphore_create_binary();
    if (!r->done) {
        fmrb_sys_free(r);
        return NULL;
    }
    return r;
}

void fmrb_reply_discard(void *block)
{
    fmrb_reply_t *r = (fmrb_reply_t *)block;
    if (!r) return;
    fmrb_semaphore_delete(r->done);
    fmrb_sys_free(r);
}

bool fmrb_reply_wait(void *block, uint32_t timeout_ms)
{
    fmrb_reply_t *r = (fmrb_reply_t *)block;
    fmrb_tick_t ticks = (timeout_ms == UINT32_MAX) ? FMRB_TICK_MAX : FMRB_MS_TO_TICKS(timeout_ms);
    // A task deleted by force in here would leave the block to nobody.
    fmrb_app_sync_io_begin();
    bool answered = (fmrb_semaphore_take(r->done, ticks) == FMRB_TRUE);
    if (!answered && !settle(r, REPLY_ABANDONED)) {
        // The answer came just as the time ran out: its give is on the way.
        fmrb_semaphore_take(r->done, FMRB_TICK_MAX);
        answered = true;
    }
    fmrb_app_sync_io_end();
    return answered;
}

bool fmrb_reply_done(void *block)
{
    fmrb_reply_t *r = (fmrb_reply_t *)block;
    if (!settle(r, REPLY_ANSWERED)) {
        fmrb_reply_discard(r);
        return false;
    }
    fmrb_semaphore_give(r->done);
    return true;
}

bool fmrb_reply_abandoned(void *block)
{
    fmrb_reply_t *r = (fmrb_reply_t *)block;
    fmrb_enter_critical(&s_lock);
    bool gone = (r->state == REPLY_ABANDONED);
    fmrb_exit_critical(&s_lock);
    return gone;
}
