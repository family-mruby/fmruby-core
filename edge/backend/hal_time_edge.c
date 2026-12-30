/*
 * hal_time_edge.c - the time HAL on the machine's own clock.
 *
 * The other hosted builds count from boot on gettimeofday()
 * (fmrb_hal_time_posix.c). Here that would jump by the time the machine was
 * put away; the port's clock leaves it out (port_fiber.h).
 */

#include <stdbool.h>
#include <unistd.h>

#include "fmrb_hal_time.h"
#include "port_fiber.h"

fmrb_time_t fmrb_hal_time_get_us(void)
{
    static double base_ms;
    static bool have_base;
    double now = dPortFiberPollClockMs();
    if (!have_base) {
        base_ms = now;
        have_base = true;
    }
    return (fmrb_time_t)((now - base_ms) * 1000.0);
}

void fmrb_hal_time_delay_us(uint32_t us)
{
    usleep(us);
}
