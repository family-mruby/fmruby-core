// Host test of FMRB_CONSOLE_LOGx (doc/archive/lean_printf/ L3): with the hosted log
// port, each case is logged once through esp_log_write (what ESP_LOGx is
// there) and once through fmrb_log_console_write, between marker lines.
// run.rb compares the two lines with the timestamps masked.

#include <stdio.h>
#include <string.h>

#include "fmrb_log_port.h"

#define BOTH(level, ...) do { \
    printf("=== A\n"); fflush(stdout); \
    esp_log_write(level, "fmrb_task", __VA_ARGS__); \
    printf("=== B\n"); fflush(stdout); \
    fmrb_log_console_write(level, "fmrb_task", __VA_ARGS__); \
} while (0)

int main(void)
{
    static char longmsg[700];
    memset(longmsg, 'x', sizeof longmsg - 1);

    BOTH(ESP_LOG_INFO, "--- Task Status (%d tracked) ---", 23);
    BOTH(ESP_LOG_INFO, "%-16s %s %4s %5s %5s %-5s %s", "Name", "Act", "Core", "Stack", "Free", "Mem", "Pin");
    BOTH(ESP_LOG_INFO, "%-16s %3s %4s %5u %5u %-5s %s", "status_led", "Y", "1", 4096u, 1780u, "IRAM", "PIN1");
    BOTH(ESP_LOG_WARN, "Task monitor full, cannot register '%s'", "usb_host_lib");
    BOTH(ESP_LOG_ERROR, "%s", "error line");
    // Floating point goes through the C library.
    BOTH(ESP_LOG_INFO, "load %.2f", 0.125);
    // Both cut the message at 511 characters.
    BOTH(ESP_LOG_INFO, "%s", longmsg);
    // Below the runtime level: neither prints.
    BOTH(ESP_LOG_DEBUG, "hidden %d", 1);
    esp_log_level_set("*", ESP_LOG_DEBUG);
    BOTH(ESP_LOG_DEBUG, "shown %d", 2);
    printf("=== END\n");
    return 0;
}
