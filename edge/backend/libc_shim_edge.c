/*
 * libc_shim_edge.c - the libc calls that wait or read the clock, for a
 * machine whose tasks share one thread and whose clock may stand still while
 * it runs (hosted/port/port_fiber.h).
 *
 * Emscripten's own nanosleep() without threads turns in a loop until the
 * clock has moved, which stops every task and may never end. Its clock calls
 * are fine by themselves, but a loop around one ("until this time") is the
 * same trap; here every read goes through the port, which hands the CPU to the
 * host when a pump has used its time or the clock does not move.
 *
 * These take the place of libc's by name at link time (libc is an archive).
 */

#include <errno.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#include <emscripten/html5.h>  /* emscripten_date_now */

#include "FreeRTOS.h"
#include "task.h"

#include "port_fiber.h"
#include "port_hosted.h"

int clock_gettime(clockid_t clock, struct timespec *ts)
{
    double ms = dPortFiberPollClockMs();
    /* One source for every clock: Date.now(), as the kernel's tick. The
     * monotonic ones take the port's, which is held when it is set back and
     * leaves out the time the machine was put away. */
    if (clock == CLOCK_REALTIME) ms = emscripten_date_now();
    ts->tv_sec = (time_t)(ms / 1000.0);
    ts->tv_nsec = (long)((ms - (double)ts->tv_sec * 1000.0) * 1.0e6);
    return 0;
}

int gettimeofday(struct timeval *restrict tv, void *restrict tz)
{
    struct timespec ts;
    (void)tz;
    clock_gettime(CLOCK_REALTIME, &ts);
    tv->tv_sec = ts.tv_sec;
    tv->tv_usec = ts.tv_nsec / 1000;
    return 0;
}

time_t time(time_t *t)
{
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    if (t) *t = ts.tv_sec;
    return ts.tv_sec;
}

/* A task sleeps on the kernel's tick. Less than a tick is not waited for:
 * there is no hardware here to give time to. */
static void sleep_us(int64_t us)
{
    if (us < 1000) return;
    if (xPortHostedTaskMayBlock() == pdFALSE) return;
    vTaskDelay(pdMS_TO_TICKS((TickType_t)((us + 999) / 1000)));
}

int nanosleep(const struct timespec *req, struct timespec *rem)
{
    if (req->tv_sec < 0 || req->tv_nsec < 0 || req->tv_nsec >= 1000000000L) {
        errno = EINVAL;
        return -1;
    }
    sleep_us((int64_t)req->tv_sec * 1000000 + req->tv_nsec / 1000);
    if (rem) *rem = (struct timespec){0};
    return 0;
}

int usleep(unsigned us)
{
    sleep_us(us);
    return 0;
}

unsigned sleep(unsigned seconds)
{
    sleep_us((int64_t)seconds * 1000000);
    return 0;
}
