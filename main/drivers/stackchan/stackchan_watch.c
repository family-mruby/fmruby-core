// The watch over the StackChan's app and HTTP server (stackchan_watch.h). The
// rules are stackchan_rules.c's; here are what it looks at and the restart.
//
// Hanging: only an app that called StackChan.serve is watched, and only while
// that very app runs. Gone: no app at all for 30 seconds on a boot that is to
// run one, whether it died or never came up (the kernel has started it
// startup_app_retries times by then and shows why). An app that was asked to
// end is not missed, nor is any once a developer has started or stopped one
// over HTTP, so nothing restarts under a developer who stops the app, sends a
// new one and starts it.
//
// Its task has its stack in external RAM and looks once a second.

#include "stackchan_watch.h"
#include "stackchan_rules.h"

#include "fmrb_attr.h"
#include "fmrb_hal_time.h"
#include "fmrb_kernel.h"
#include "fmrb_log.h"
#include "fmrb_rtos.h"
#include "fmrb_task_config.h"

#include "esp_attr.h"
#include "esp_http_server.h"
#include "esp_rom_sys.h"
#include "esp_system.h"
#include "esp_timer.h"

#include <stdio.h>

static const char *TAG = "stackchan";

#define WATCH_PERIOD_MS   1000
// A restart lets WiFi stop first; stuck in that, the chip is reset anyway.
#define RESTART_GRACE_US  (5 * 1000 * 1000)

// Kept over a restart, not over a power cycle.
RTC_NOINIT_ATTR static sc_boots_t s_boots;

// The app that serves: a slot of the app framework's static table, read
// without the table's lock (fmrb_app_any_user_app likewise). The watch must not wait for a lock a stuck task holds.
FMRB_EXT_RAM_BSS_ATTR static fmrb_app_task_context_t *volatile s_ctx;
FMRB_EXT_RAM_BSS_ATTR static volatile uint32_t s_gen;
FMRB_EXT_RAM_BSS_ATTR static volatile uint32_t s_beat_ms;
FMRB_EXT_RAM_BSS_ATTR static volatile httpd_handle_t s_server;
FMRB_EXT_RAM_BSS_ATTR static volatile uint32_t s_httpd_ok_ms;
FMRB_EXT_RAM_BSS_ATTR static volatile bool s_ping_out;   // a ping the server has not run yet
FMRB_EXT_RAM_BSS_ATTR static volatile bool s_hands_on;
FMRB_EXT_RAM_BSS_ATTR static fmrb_task_handle_t s_task;

static uint32_t now_ms(void) { return (uint32_t)fmrb_hal_time_get_ms(); }

static void ping(void *arg)
{
    (void)arg;
    s_httpd_ok_ms = now_ms();
    s_ping_out = false;
}

static void reset_now(void *arg)
{
    (void)arg;
    esp_rom_software_reset_system();
}

void stackchan_watch_restart(void)
{
    esp_timer_handle_t t;
    const esp_timer_create_args_t args = { .callback = reset_now, .name = "sc_reset" };
    if (esp_timer_create(&args, &t) == ESP_OK) esp_timer_start_once(t, RESTART_GRACE_US);
    esp_restart();
}

// The kernel's halt screen, from this task: a drawing command goes out in an
// app's name, and this task has none, so it borrows the kernel's for the call.
// (The kernel itself draws that screen only when its app has ended, and then
// this is not called.)
static void show_halt(const char *text)
{
    fmrb_task_set_tls(NULL, FMRB_APP_TLS_INDEX, fmrb_app_get_context_by_id(PROC_ID_KERNEL));
    if (fmrb_kernel_show_halt(text) != FMRB_OK) FMRB_LOGE(TAG, "the screen could not say so");
    fmrb_task_set_tls(NULL, FMRB_APP_TLS_INDEX, NULL);
}

static void act(sc_watch_t why)
{
    char text[200];
    const char *what = why == SC_WATCH_HTTPD_HUNG ? "The HTTP server stopped answering."
                     : why == SC_WATCH_APP_HUNG   ? "The app stopped answering."
                                                  : "No app is running.";
    if (sc_boots_take(&s_boots)) {
        FMRB_LOGE(TAG, "%s Restarting the board (%u of %d in a row)", what,
                  (unsigned)s_boots.count, SC_RESTARTS_MAX);
        fmrb_task_delay_ms(100);   // let the line out
        stackchan_watch_restart();
    }
    FMRB_LOGE(TAG, "%s Restarted %d times in a row already: staying here", what, SC_RESTARTS_MAX);
    if (why == SC_WATCH_APP_GONE) return;   // the kernel's screen says what the error was
    snprintf(text, sizeof(text), "STOPPED\n\n%s\nThe board restarted %d times in a row and it "
             "happened again.\n\nReset to try again.", what, SC_RESTARTS_MAX);
    show_halt(text);
}

static void watch_task(void *arg)
{
    (void)arg;
    sc_watch_state_t st = { 0 };
    bool acted = false;
    uint32_t well_ms = 0;   // when it began to be well
    uint32_t seen_gen = 0;
    bool meant = false;
    while (1) {
        fmrb_task_delay_ms(WATCH_PERIOD_MS);
        const uint32_t now = now_ms();

        httpd_handle_t server = s_server;
        if (server && !s_ping_out) {
            s_ping_out = true;
            if (httpd_queue_work(server, ping, NULL) != ESP_OK) s_ping_out = false;
        }

        const fmrb_app_task_context_t *ctx = s_ctx;
        const uint32_t gen = s_gen;
        if (gen != seen_gen) {
            seen_gen = gen;
            meant = false;
        }
        // Not the same: the slot went on to the app the kernel started again.
        const bool same = ctx && ctx->gen == gen;
        const fmrb_proc_state_t state = same ? ctx->state : PROC_STATE_FREE;
        if (same && state == PROC_STATE_SUSPENDED) s_beat_ms = now;   // parked: not its fault
        if (same && ctx->expected_stop) meant = true;

        const sc_watch_in_t in = {
            .app_serves = state == PROC_STATE_RUNNING || state == PROC_STATE_SUSPENDED,
            .app_there = fmrb_app_any_user_app() || meant || s_hands_on,
            .app_beat_ms = s_beat_ms,
            .httpd_on = server != NULL,
            .httpd_ok_ms = s_httpd_ok_ms,
        };
        // Taken after the times above, which other tasks move on.
        const uint32_t late = now_ms();
        const sc_watch_t w = sc_watch_step(&st, late, &in);
        if (w != SC_WATCH_OK) {
            if (!acted) act(w);   // comes back only when no restart is left
            acted = true;
            well_ms = late;
        } else {
            acted = false;
            if (s_boots.count && late - well_ms >= SC_SETTLED_MS) sc_boots_settle(&s_boots);
        }
    }
}

static void start(void)
{
    if (s_task || fmrb_kernel_get_config()->boot_mode != FMRB_BOOT_MODE_APP) return;
    const esp_reset_reason_t r = esp_reset_reason();
    const bool crashed = r == ESP_RST_PANIC || r == ESP_RST_INT_WDT || r == ESP_RST_TASK_WDT || r == ESP_RST_WDT;
    const uint32_t n = sc_boots_begin(&s_boots, crashed);
    if (n) FMRB_LOGW(TAG, "the watch has restarted the board %u time(s) in a row", (unsigned)n);
    if (fmrb_task_create_psram(watch_task, "sc_watch", FMRB_STACKCHAN_WATCH_TASK_STACK_SIZE, NULL,
                               FMRB_STACKCHAN_WATCH_TASK_PRIORITY, &s_task) != FMRB_PASS) {
        s_task = NULL;
        FMRB_LOGE(TAG, "no watch: its task could not be made");
    }
}

void stackchan_watch_app(fmrb_app_task_context_t *ctx)
{
    s_beat_ms = now_ms();
    s_ctx = ctx;
    s_gen = ctx->gen;
}

void stackchan_watch_beat(void) { s_beat_ms = now_ms(); }

int stackchan_watch_app_id(void)
{
    const fmrb_app_task_context_t *ctx = s_ctx;
    if (!ctx || ctx->gen != s_gen || ctx->state != PROC_STATE_RUNNING) return -1;
    return ctx->app_id;
}

bool stackchan_watch_app_answers(uint32_t ms)
{
    const uint32_t beat = s_beat_ms;   // before the clock: the app moves it on
    return stackchan_watch_app_id() >= 0 && now_ms() - beat < ms;
}

void stackchan_watch_server(void *server)
{
    s_httpd_ok_ms = now_ms();
    s_ping_out = false;
    s_server = server;
    if (server) start();
}

void stackchan_watch_hands_on(void) { s_hands_on = true; }
