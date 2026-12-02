// Files over the serial console, the board's side (doc/serial_fs/plan.md):
// the console UART's port for the line protocol in serial_fs_proto.c.
//
// Nothing runs for it while no PC asks. app_main's task, which only sleeps
// once the OS is up, looks at the UART's receive FIFO every 100 ms
// (serial_fs_poll) without a driver; the only state it keeps is the line it is
// collecting (a static 40 bytes). When a well-formed hello arrives it starts a
// session task, which for as long as the session lasts:
// - installs the UART driver (4 KB receive ring) and points stdout at it, so
//   writing a line blocks on the driver instead of spinning on the FIFO, and
//   the log keeps going between our lines (both go through stdout's lock);
// - takes the session state (about 11 KB) from the system pool (PSRAM);
// - runs at priority 4 so a busy app does not let the receive ring overflow.
// A faster speed the PC asked for goes back to the console's own after 5 s
// without a command, so a PC that lost the session finds the board again at
// 115200. When the session ends (bye, reboot, 15 s without a command) all of it
// is given back and the console is as it was: same speed, no driver.
//
// The console must be a UART (CONFIG_ESP_CONSOLE_UART): the NARYA v3's S3
// (CH340) and the P4-Nano (CH343) are. The boards whose console is the chip's
// own USB (Tab5, AtomS3R, StickS3) are a later step; on them this file
// compiles to an empty poll.

#include "serial_fs.h"
#include "serial_fs_proto.h"

#include "fmrb.h"
#include "fmrb_log.h"
#include "fmrb_mem.h"
#include "fmrb_platform_sys.h"
#include "fmrb_printf.h"
#include "fmrb_rtos.h"
#include "fmrb_hal_time.h"

#include "sdkconfig.h"

#if CONFIG_ESP_CONSOLE_UART

#include "driver/uart.h"
#include "driver/uart_vfs.h"
#include "hal/uart_ll.h"
#include "esp_mac.h"
#include "esp_rom_md5.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <string.h>

static const char *TAG = "serial_fs";

#define SERIAL_FS_UART          CONFIG_ESP_CONSOLE_UART_NUM
#define SERIAL_FS_DEFAULT_BAUD  CONFIG_ESP_CONSOLE_UART_BAUDRATE
#define SERIAL_FS_RX_RING       4096
#define SERIAL_FS_TASK_STACK    (6 * 1024)
#define SERIAL_FS_TASK_PRIO     4
#define SERIAL_FS_WAKE_MAX      40  /* "@fs <seq> hello #<crc>" is 26 at most */

static volatile bool s_active;
static char s_wake[SERIAL_FS_WAKE_MAX];
static size_t s_wake_len;
static bool s_wake_over;

static uint32_t now_ms(void)
{
    return (uint32_t)(fmrb_hal_time_get_us() / 1000);
}

void serial_fs_port_write(const char *s, size_t n)
{
    flockfile(stdout);
    fwrite(s, 1, n, stdout);
    fflush(stdout);
    funlockfile(stdout);
}

bool serial_fs_port_set_baud(uint32_t baud)
{
    uart_wait_tx_done(SERIAL_FS_UART, pdMS_TO_TICKS(1000));
    return uart_set_baudrate(SERIAL_FS_UART, baud) == ESP_OK;
}

size_t serial_fs_port_ident(char *out, size_t cap)
{
    // FmrbConst::BOARD's spelling, as devctl's /status says it.
#if defined(FMRB_HW_TAB5)
    const char *board = "tab5";
#elif defined(FMRB_HW_NARYAV4)
    const char *board = "naryav4";
#elif defined(FMRB_HW_ATOM_DISPLAY)
    const char *board = "atom_display";
#elif defined(FMRB_HW_ATOMS3R)
    const char *board = "atoms3r";
#elif defined(FMRB_HW_STICKS3)
    const char *board = "sticks3";
#else
    const char *board = "narya_v3";
#endif
    // The WiFi station MAC's last three bytes, as the board's mDNS name has
    // them (wifi_task.c), read from eFuse so WiFi need not be up.
    uint8_t mac[6] = {0};
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    int n = fmrb_snprintf(out, cap, " board=%s host=fmruby-%02x%02x%02x fw=%s",
                          board, mac[3], mac[4], mac[5], FMRB_OS_VERSION);
    return n < 0 ? 0 : (size_t)n;
}

uint32_t serial_fs_port_md5(FILE *f, uint8_t *buf, size_t cap, uint8_t out[16])
{
    md5_context_t ctx;
    esp_rom_md5_init(&ctx);
    uint32_t total = 0;
    size_t n;
    while ((n = fread(buf, 1, cap, f)) > 0) {
        esp_rom_md5_update(&ctx, buf, (uint32_t)n);
        total += (uint32_t)n;
    }
    esp_rom_md5_final(out, &ctx);
    return total;
}

static void session_task(void *arg)
{
    (void)arg;
    bool reboot = false;
    bool own_driver = !uart_is_driver_installed(SERIAL_FS_UART);
    if (own_driver &&
        uart_driver_install(SERIAL_FS_UART, SERIAL_FS_RX_RING, 0, 0, NULL, 0) != ESP_OK) {
        FMRB_LOGW(TAG, "no UART driver (internal RAM?); session refused");
        s_active = false;
        fmrb_task_delete(NULL);
        return;
    }
    uart_vfs_dev_use_driver(SERIAL_FS_UART);
    serial_fs_t *s = (serial_fs_t *)fmrb_sys_malloc(sizeof(serial_fs_t));
    if (!s) {
        FMRB_LOGW(TAG, "no memory for a session (%u bytes)", (unsigned)sizeof(serial_fs_t));
    } else {
        FMRB_LOGI(TAG, "session start");
        serial_fs_init(s, SERIAL_FS_DEFAULT_BAUD, now_ms());
        serial_fs_line(s, s_wake, now_ms());
        uint8_t rx[128];
        uint32_t backs = 0;
        while (!s->end) {
            // What has come, at once; wait (20 ms at most) only when nothing has.
            size_t avail = 0;
            uart_get_buffered_data_len(SERIAL_FS_UART, &avail);
            int n = avail == 0
                ? uart_read_bytes(SERIAL_FS_UART, rx, 1, pdMS_TO_TICKS(20))
                : uart_read_bytes(SERIAL_FS_UART, rx, avail < sizeof(rx) ? avail : sizeof(rx), 0);
            if (n > 0) serial_fs_feed(s, rx, (size_t)n, now_ms());
            serial_fs_tick(s, now_ms());
            if (s->baud_backs != backs) {
                backs = s->baud_backs;
                FMRB_LOGW(TAG, "no command for %d s at the faster speed: back to %u baud",
                          SERIAL_FS_BAUD_IDLE_MS / 1000, (unsigned)SERIAL_FS_DEFAULT_BAUD);
            }
        }
        static const char *const why[] = { "?", "bye", "reboot", "no command for 15 s" };
        FMRB_LOGI(TAG, "session end (%s) at %u baud; back to %u",
                  why[s->end_why >= 0 && s->end_why <= SERIAL_FS_END_IDLE ? s->end_why : 0],
                  (unsigned)s->baud, (unsigned)SERIAL_FS_DEFAULT_BAUD);
        serial_fs_finish(s);
        reboot = s->reboot;
        fmrb_sys_free(s);
    }
    uart_wait_tx_done(SERIAL_FS_UART, pdMS_TO_TICKS(1000));
    uart_set_baudrate(SERIAL_FS_UART, SERIAL_FS_DEFAULT_BAUD);
    uart_vfs_dev_use_nonblocking(SERIAL_FS_UART);
    if (own_driver) uart_driver_delete(SERIAL_FS_UART);
    // The task's worst stack depth, for doc/serial_fs (6 KB was the guess).
    FMRB_LOGI(TAG, "session end: stack free %u of %u bytes",
              (unsigned)(fmrb_task_get_stack_high_water_mark(NULL) * sizeof(StackType_t)),
              (unsigned)SERIAL_FS_TASK_STACK);
    if (reboot) {
        FMRB_LOGW(TAG, "reboot requested over serial");
        fmrb_task_delay_ms(100);
        fmrb_platform_sys_power(FMRB_SYS_POWER_RESET);
    }
    s_active = false;
    fmrb_task_delete(NULL);
}

static void wake_line_done(void)
{
    if (s_wake_over || s_wake_len == 0) return;
    if (s_wake[s_wake_len - 1] == '\r') s_wake_len--;
    s_wake[s_wake_len] = '\0';
    if (!serial_fs_is_hello(s_wake)) return;
    s_active = true;
    fmrb_task_handle_t h;
    if (fmrb_task_create(session_task, "serial_fs", SERIAL_FS_TASK_STACK, NULL,
                         SERIAL_FS_TASK_PRIO, &h) != pdPASS) {
        FMRB_LOGW(TAG, "no session task (internal RAM?)");
        s_active = false;
    }
}

void serial_fs_poll(void)
{
    if (s_active) return;
    uart_dev_t *hw = UART_LL_GET_HW(SERIAL_FS_UART);
    uint8_t b[32];
    uint32_t n;
    while (!s_active && (n = uart_ll_get_rxfifo_len(hw)) > 0) {
        if (n > sizeof(b)) n = sizeof(b);
        uart_ll_read_rxfifo(hw, b, n);
        for (uint32_t i = 0; i < n && !s_active; i++) {
            if (b[i] == '\n') {
                wake_line_done();
                s_wake_len = 0;
                s_wake_over = false;
            } else if (s_wake_len + 1 < sizeof(s_wake)) {
                s_wake[s_wake_len++] = (char)b[i];
            } else {
                s_wake_over = true;
            }
        }
    }
}

#else  /* the console is the chip's USB: a later step (doc/serial_fs/plan.md) */

void serial_fs_poll(void)
{
}

#endif
