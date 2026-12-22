// The few RTOS calls fmrb_present_pace.c uses, on pthreads.
#pragma once
#include <pthread.h>
#include <stdint.h>
#include <time.h>
#include <unistd.h>

typedef pthread_mutex_t fmrb_spinlock_t;
#define FMRB_SPINLOCK_INITIALIZER PTHREAD_MUTEX_INITIALIZER
#define fmrb_enter_critical(l) pthread_mutex_lock(l)
#define fmrb_exit_critical(l) pthread_mutex_unlock(l)
#define FMRB_TICKS_TO_MS(t) (t)
#define fmrb_task_delay_ms(ms) usleep((ms) * 1000)

static inline uint32_t fmrb_task_get_tick_count(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint32_t)(t.tv_sec * 1000 + t.tv_nsec / 1000000);
}
