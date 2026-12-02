#include <stdio.h>
#include <stdint.h>
#include "fmrb_hal.h"
#include "fmrb_rtos.h"
#include "fmrb_log.h"
#include "boot.h"
#ifdef FMRB_SERIAL_FS
#include "serial_fs.h"
#endif

static const char *TAG = "app_main";

void app_main(void)
{
    // Initialize Family mruby OS
    fmrb_os_init();

#ifdef FMRB_SERIAL_FS
    // This task only sleeps from here on, so it is the one that listens for a
    // PC on the console line (files over serial, doc/archive/serial_fs): a look at the
    // UART's FIFO every 100 ms, no task or buffer of its own until one asks.
    while (1) {
        serial_fs_poll();
        fmrb_task_delay_ms(100);
    }
#else
    // for linux target
    while (1) {
        FMRB_LOGD(TAG, "app_main keep wakeup");
        FMRB_LOGD("SIG", "app_main tick=%u", (unsigned)fmrb_task_get_tick_count());
        fmrb_task_delay(FMRB_MS_TO_TICKS(100000));
    }
#endif

    fmrb_os_close();
    FMRB_LOGI(TAG, "app_main exited");
    fmrb_task_delete(0);
}
