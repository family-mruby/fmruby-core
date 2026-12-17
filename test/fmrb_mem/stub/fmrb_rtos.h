/* Host stand-in for fmrb_rtos.h: the pool allocator only needs a mutex, and
   the test is single threaded. */
#pragma once
#include <stdint.h>
typedef void *fmrb_semaphore_t;
#define FMRB_TICK_MAX 0xffffffffu
static inline fmrb_semaphore_t fmrb_semaphore_create_mutex(void) { return (fmrb_semaphore_t)1; }
static inline int fmrb_semaphore_take(fmrb_semaphore_t s, uint32_t t) { (void)s; (void)t; return 1; }
static inline int fmrb_semaphore_give(fmrb_semaphore_t s) { (void)s; return 1; }
static inline void fmrb_semaphore_delete(fmrb_semaphore_t s) { (void)s; }
