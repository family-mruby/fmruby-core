// Files over the serial console, the board's side (doc/archive/serial_fs/plan.md):
// the console's port for the line protocol in serial_fs_proto.c. Two kinds of
// console line, whichever the board has (both on some):
// - a UART (CONFIG_ESP_CONSOLE_UART): the NARYA v3's S3 (CH340), the P4-Nano
//   (CH343);
// - the chip's own USB-Serial-JTAG, as the console or the second console
//   (CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG_ENABLED): the Tab5, the AtomS3R, the
//   StickS3. Not on an S3 with a USB host (the NARYA v3): there the one USB
//   PHY belongs to the keyboard's port. It has no speed to change (USB full
//   speed whatever the PC sets), so a hello there says baud=0 and the PC
//   does not ask for another.
//
// Nothing runs for it while no PC asks. app_main's task, which only sleeps
// once the OS is up, looks at each line's receive FIFO every 100 ms
// (serial_fs_poll) without a driver; the only state it keeps is the line it is
// collecting on each (40 bytes apiece, static). When a well-formed hello
// arrives on one, it starts a session task on that line, which for as long as
// the session lasts:
// - installs that line's driver (receive ring 4 KB for the UART; 4 KB in and
//   2 KB out for USB-Serial-JTAG) and points stdout at it, so writing a line blocks on the
//   driver instead of spinning on the FIFO, and the log keeps going between
//   our lines (both go through stdout's lock);
// - takes the session state (about 11 KB) from the system pool (PSRAM);
// - runs at priority 4 so a busy app does not let the receive ring overflow.
// A faster UART speed the PC asked for goes back to the console's own after
// 5 s without a command, so a PC that lost the session finds the board again
// at 115200. When the session ends (bye, reboot, 15 s without a command) all
// of it is given back and the console is as it was: same speed, no driver.

#include "serial_fs.h"
#include "serial_fs_proto.h"
#if defined(FMRB_HW_STACKCHAN)
#include "stackchan_head.h"
#endif

#include "fmrb.h"
#include "fmrb_log.h"
#include "fmrb_mem.h"
#include "fmrb_platform_sys.h"
#include "fmrb_printf.h"
#include "fmrb_rtos.h"
#include "fmrb_hal_time.h"

#include "sdkconfig.h"

#define SERIAL_FS_ON_UART CONFIG_ESP_CONSOLE_UART
#if CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG_ENABLED && !(CONFIG_IDF_TARGET_ESP32S3 && defined(FMRB_HAS_USB_HOST))
#define SERIAL_FS_ON_USJ 1
#else
#define SERIAL_FS_ON_USJ 0
#endif

#if SERIAL_FS_ON_UART || SERIAL_FS_ON_USJ

#if SERIAL_FS_ON_UART
#include "driver/uart.h"
#include "driver/uart_vfs.h"
#include "hal/uart_ll.h"
#endif
#if SERIAL_FS_ON_USJ
#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#include "hal/usb_serial_jtag_ll.h"
#endif
#include "esp_mac.h"
#if defined(FMRB_HAS_WIFI)
#include "wifi_task.h"
#endif
#include "esp_rom_md5.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <string.h>

static const char *TAG = "serial_fs";

#if SERIAL_FS_ON_UART
#define SERIAL_FS_UART          CONFIG_ESP_CONSOLE_UART_NUM
#define SERIAL_FS_DEFAULT_BAUD  CONFIG_ESP_CONSOLE_UART_BAUDRATE
#define SERIAL_FS_UART_RX_RING  4096
#endif
#define SERIAL_FS_USJ_RX_RING   4096
#define SERIAL_FS_USJ_TX_RING   2048
#define SERIAL_FS_TASK_STACK    (6 * 1024)
#define SERIAL_FS_TASK_PRIO     4
#define SERIAL_FS_WAKE_MAX      40  /* "@fs <seq> hello #<crc>" is 26 at most */

typedef enum { LINE_UART = 0, LINE_USJ = 1, LINE_COUNT } serial_line_t;

typedef struct {
    char buf[SERIAL_FS_WAKE_MAX];
    uint8_t len;
    bool over;
} wake_t;

static volatile bool s_active;
static serial_line_t s_line;              /* the session's line */
static wake_t s_wake[LINE_COUNT];
static char s_hello[SERIAL_FS_WAKE_MAX];  /* the hello that started it */

static uint32_t now_ms(void)
{
    return (uint32_t)(fmrb_hal_time_get_us() / 1000);
}

void serial_fs_port_write(const char *s, size_t n)
{
    flockfile(stdout);
#if SERIAL_FS_ON_USJ
    if (s_line == LINE_USJ) {
        // Straight to the USB line, under stdout's lock so no log line lands
        // inside ours. Not through stdout: where USB-Serial-JTAG is the
        // second console (Tab5, P4-Nano) stdout also writes every byte to
        // the UART at 115200, which held the whole transfer to ~8 KB/s.
        fflush(stdout);
        usb_serial_jtag_write_bytes(s, n, pdMS_TO_TICKS(1000));
        funlockfile(stdout);
        return;
    }
#endif
    fwrite(s, 1, n, stdout);
    fflush(stdout);
    funlockfile(stdout);
}

bool serial_fs_port_has_baud(void)
{
    return s_line == LINE_UART;
}

bool serial_fs_port_set_baud(uint32_t baud)
{
#if SERIAL_FS_ON_UART
    if (s_line != LINE_UART) return false;
    uart_wait_tx_done(SERIAL_FS_UART, pdMS_TO_TICKS(1000));
    return uart_set_baudrate(SERIAL_FS_UART, baud) == ESP_OK;
#else
    (void)baud;
    return false;
#endif
}

size_t serial_fs_port_ident(char *out, size_t cap)
{
    // FmrbConst::BOARD's spelling, as devctl's /status says it.
#if defined(FMRB_HW_TAB5)
    const char *board = "tab5";
#elif defined(FMRB_HW_NARYAV4)
    const char *board = "naryav4";
#elif defined(FMRB_HW_COREP4X)
    const char *board = "corep4x";
#elif defined(FMRB_HW_ATOM_DISPLAY)
    const char *board = "atom_display";
#elif defined(FMRB_HW_ATOMS3R)
    const char *board = "atoms3r";
#elif defined(FMRB_HW_STICKS3)
    const char *board = "sticks3";
#elif defined(FMRB_HW_STOPWATCH)
    const char *board = "stopwatch";
#elif defined(FMRB_HW_STACKCHAN)
    const char *board = "stackchan";
#else
    const char *board = "narya_v3";
#endif
    // The board's name as /status says it (wifi_task.c: the configured one,
    // else fmruby-<the WiFi MAC's last 3 bytes>) and those 3 bytes (mac=),
    // so a serial backup lands in the same
    // ~/asterism_keys/devices/<machine>-<mac>/ as a WiFi one. Before WiFi
    // is up the bytes come from what the WiFi task kept the last time it was
    // (wifi_last_mac6), else, on an S3, from its eFuse (its WiFi MAC is its
    // own). A P4's WiFi is the C6's, so a P4 whose WiFi never came up says
    // mac= (empty) and the PC asks which board it is.
    char host[32] = "";
    char mac6[8] = "";
#if defined(FMRB_HAS_WIFI)
    wifi_get_hostname(host, sizeof(host));
#endif
    size_t hl = strlen(host);
    if (hl > 7 && host[hl - 7] == '-' && strspn(host + hl - 6, "0123456789abcdef") == 6) {
        memcpy(mac6, host + hl - 6, 7);
    }
#if defined(FMRB_HAS_WIFI)
    if (mac6[0] == '\0' && !wifi_last_mac6(mac6, sizeof(mac6))) mac6[0] = '\0';
#endif
#if !CONFIG_IDF_TARGET_ESP32P4
    if (mac6[0] == '\0') {
        uint8_t mac[6] = {0};
        if (esp_read_mac(mac, ESP_MAC_WIFI_STA) == ESP_OK) {
            fmrb_snprintf(mac6, sizeof(mac6), "%02x%02x%02x", mac[3], mac[4], mac[5]);
        }
    }
#endif
    if (host[0] == '\0' || strcmp(host, "fmruby") == 0) {
        if (mac6[0]) {
            fmrb_snprintf(host, sizeof(host), "fmruby-%s", mac6);
        } else {
            strcpy(host, "fmruby");
        }
    }
    int n = fmrb_snprintf(out, cap, " board=%s host=%s mac=%s fw=%s line=%s",
                          board, host, mac6, FMRB_OS_VERSION,
                          s_line == LINE_UART ? "uart" : "usb");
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

/* ---- the session's line: open, read, close ---- */

static bool own_driver;

static bool line_open(void)
{
#if SERIAL_FS_ON_UART
    if (s_line == LINE_UART) {
        own_driver = !uart_is_driver_installed(SERIAL_FS_UART);
        if (own_driver &&
            uart_driver_install(SERIAL_FS_UART, SERIAL_FS_UART_RX_RING, 0, 0, NULL, 0) != ESP_OK) {
            return false;
        }
        uart_vfs_dev_use_driver(SERIAL_FS_UART);
        return true;
    }
#endif
#if SERIAL_FS_ON_USJ
    if (s_line == LINE_USJ) {
        own_driver = !usb_serial_jtag_is_driver_installed();
        usb_serial_jtag_driver_config_t cfg = {
            .tx_buffer_size = SERIAL_FS_USJ_TX_RING,
            .rx_buffer_size = SERIAL_FS_USJ_RX_RING,
        };
        if (own_driver && usb_serial_jtag_driver_install(&cfg) != ESP_OK) return false;
        usb_serial_jtag_vfs_use_driver();
        return true;
    }
#endif
    return false;
}

static int line_read(uint8_t *buf, size_t cap)
{
#if SERIAL_FS_ON_UART
    if (s_line == LINE_UART) {
        // What has come, at once; wait (20 ms at most) only when nothing has.
        size_t avail = 0;
        uart_get_buffered_data_len(SERIAL_FS_UART, &avail);
        return avail == 0
            ? uart_read_bytes(SERIAL_FS_UART, buf, 1, pdMS_TO_TICKS(20))
            : uart_read_bytes(SERIAL_FS_UART, buf, avail < cap ? avail : cap, 0);
    }
#endif
#if SERIAL_FS_ON_USJ
    if (s_line == LINE_USJ) {
        // Returns what the ring holds, up to cap, or waits 20 ms for some.
        return usb_serial_jtag_read_bytes(buf, cap, pdMS_TO_TICKS(20));
    }
#endif
    return 0;
}

static void line_close(void)
{
#if SERIAL_FS_ON_UART
    if (s_line == LINE_UART) {
        uart_wait_tx_done(SERIAL_FS_UART, pdMS_TO_TICKS(1000));
        uart_set_baudrate(SERIAL_FS_UART, SERIAL_FS_DEFAULT_BAUD);
        uart_vfs_dev_use_nonblocking(SERIAL_FS_UART);
        if (own_driver) uart_driver_delete(SERIAL_FS_UART);
        return;
    }
#endif
#if SERIAL_FS_ON_USJ
    if (s_line == LINE_USJ) {
        usb_serial_jtag_wait_tx_done(pdMS_TO_TICKS(500));
        usb_serial_jtag_vfs_use_nonblocking();
        if (own_driver) usb_serial_jtag_driver_uninstall();
    }
#endif
}

static uint32_t line_start_baud(void)
{
#if SERIAL_FS_ON_UART
    if (s_line == LINE_UART) return SERIAL_FS_DEFAULT_BAUD;
#endif
    return 0;  /* USB: no speed */
}

static void session_task(void *arg)
{
    (void)arg;
    bool reboot = false;
    if (!line_open()) {
        FMRB_LOGW(TAG, "no driver for the line (internal RAM?); session refused");
        s_active = false;
        fmrb_task_delete(NULL);
        return;
    }
    serial_fs_t *s = (serial_fs_t *)fmrb_sys_malloc(sizeof(serial_fs_t));
    if (!s) {
        FMRB_LOGW(TAG, "no memory for a session (%u bytes)", (unsigned)sizeof(serial_fs_t));
    } else {
        FMRB_LOGI(TAG, "session start on %s", s_line == LINE_UART ? "the UART" : "USB-Serial-JTAG");
        serial_fs_init(s, line_start_baud(), now_ms());
        serial_fs_line(s, s_hello, now_ms());
        uint8_t rx[128];
        uint32_t backs = 0;
        while (!s->end) {
            int n = line_read(rx, sizeof(rx));
            if (n > 0) serial_fs_feed(s, rx, (size_t)n, now_ms());
            serial_fs_tick(s, now_ms());
            if (s->baud_backs != backs) {
                backs = s->baud_backs;
                FMRB_LOGW(TAG, "no command for %d s at the faster speed: back to %u baud",
                          SERIAL_FS_BAUD_IDLE_MS / 1000, (unsigned)s->baud_start);
            }
        }
        static const char *const why[] = { "?", "bye", "reboot", "no command for 15 s" };
        FMRB_LOGI(TAG, "session end (%s) at %u baud; back to %u",
                  why[s->end_why >= 0 && s->end_why <= SERIAL_FS_END_IDLE ? s->end_why : 0],
                  (unsigned)s->baud, (unsigned)s->baud_start);
        serial_fs_finish(s);
        reboot = s->reboot;
        fmrb_sys_free(s);
    }
    line_close();
    // The task's worst stack depth, for doc/archive/serial_fs (6 KB was the guess).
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

/* One byte from a line while no session runs: a whole hello starts one. */
static void wake_byte(serial_line_t line, uint8_t b)
{
    wake_t *w = &s_wake[line];
    if (b != '\n') {
        if (w->len + 1 < sizeof(w->buf)) {
            w->buf[w->len++] = (char)b;
        } else {
            w->over = true;
        }
        return;
    }
    bool whole = !w->over && w->len > 0;
    size_t len = w->len;
    w->len = 0;
    w->over = false;
    if (!whole) return;
    if (w->buf[len - 1] == '\r') len--;
    w->buf[len] = '\0';
#if defined(FMRB_HW_STACKCHAN)
    // The head's stop, for when WiFi is gone ("@head off", "@head relax").
    if (stackchan_head_line(w->buf)) return;
#endif
    if (!serial_fs_is_hello(w->buf)) return;
    memcpy(s_hello, w->buf, len + 1);
    s_line = line;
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
    uint8_t b[32];
#if SERIAL_FS_ON_UART
    uart_dev_t *hw = UART_LL_GET_HW(SERIAL_FS_UART);
    uint32_t n;
    while (!s_active && (n = uart_ll_get_rxfifo_len(hw)) > 0) {
        if (n > sizeof(b)) n = sizeof(b);
        uart_ll_read_rxfifo(hw, b, n);
        for (uint32_t i = 0; i < n && !s_active; i++) wake_byte(LINE_UART, b[i]);
    }
#endif
#if SERIAL_FS_ON_USJ
    while (!s_active && usb_serial_jtag_ll_rxfifo_data_available()) {
        int got = usb_serial_jtag_ll_read_rxfifo(b, sizeof(b));
        if (got <= 0) break;
        for (int i = 0; i < got && !s_active; i++) wake_byte(LINE_USJ, b[i]);
    }
#endif
}

#else  /* no console line this board can listen on */

void serial_fs_poll(void)
{
}

#endif
