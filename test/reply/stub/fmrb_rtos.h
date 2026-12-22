// The few RTOS calls fmrb_reply.c uses, on pthreads.
#pragma once
#include <errno.h>
#include <pthread.h>
#include <semaphore.h>
#include <stdint.h>
#include <stdlib.h>
#include <time.h>

typedef sem_t *fmrb_semaphore_t;
typedef uint32_t fmrb_tick_t;
typedef pthread_mutex_t fmrb_spinlock_t;
#define FMRB_SPINLOCK_INITIALIZER PTHREAD_MUTEX_INITIALIZER
#define fmrb_enter_critical(l) pthread_mutex_lock(l)
#define fmrb_exit_critical(l) pthread_mutex_unlock(l)
#define FMRB_TRUE 1
#define FMRB_TICK_MAX UINT32_MAX
#define FMRB_MS_TO_TICKS(ms) (ms)

static inline fmrb_semaphore_t fmrb_semaphore_create_binary(void)
{
    sem_t *s = malloc(sizeof(*s));
    sem_init(s, 0, 0);
    return s;
}
static inline void fmrb_semaphore_delete(fmrb_semaphore_t s) { sem_destroy(s); free(s); }
static inline void fmrb_semaphore_give(fmrb_semaphore_t s) { sem_post(s); }
static inline int fmrb_semaphore_take(fmrb_semaphore_t s, fmrb_tick_t ticks)
{
    if (ticks == FMRB_TICK_MAX) {
        while (sem_wait(s) != 0) { }
        return 1;
    }
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    t.tv_nsec += (long)ticks * 1000000L;
    t.tv_sec += t.tv_nsec / 1000000000L;
    t.tv_nsec %= 1000000000L;
    while (sem_timedwait(s, &t) != 0) {
        if (errno != EINTR) return 0;
    }
    return 1;
}
