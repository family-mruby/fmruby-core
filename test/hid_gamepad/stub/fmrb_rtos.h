#pragma once
// A lock that notices a second take and a give without a take.
#include <assert.h>
typedef int fmrb_static_semaphore_t;
typedef int *fmrb_semaphore_t;
#define FMRB_MAX_DELAY 0
static inline fmrb_semaphore_t fmrb_semaphore_create_mutex_static(fmrb_static_semaphore_t *block)
{
    *block = 0;
    return block;
}
static inline int fmrb_semaphore_take(fmrb_semaphore_t s, int ticks)
{
    (void)ticks;
    assert(*s == 0);
    *s = 1;
    return 1;
}
static inline int fmrb_semaphore_give(fmrb_semaphore_t s)
{
    assert(*s == 1);
    *s = 0;
    return 1;
}
