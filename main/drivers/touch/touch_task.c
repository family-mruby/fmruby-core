// Touch input driver (trackpad mode): the Tab5's GT911 / ST7123 and the
// CoreP4X's CST3530, both read through display_local_get_touch().
// Touch movement is relative: finger displacement is added to the current
// cursor position, like a laptop trackpad or remote desktop touchpad.
//
// Gestures:
//   move          finger moves right away -> cursor movement only,
//                 no button events (does not grab whatever is under
//                 the cursor)
//   tap           quick stationary touch -> click (button down + up)
//                 at the cursor position on release
//   hold + move   finger stays put for TOUCH_HOLD_MS -> button down at
//                 the cursor position; subsequent movement drags,
//                 release sends button up
//   two-finger tap  a second finger lands before any button action ->
//                 right click (button 3 down + up) at the cursor position
//                 on release. Long-press cannot mean right click here
//                 because hold already starts a drag.
//
// Button down must not fire on plain touch: the cursor stays where a
// drag ended (e.g. on a window title bar), so an immediate down would
// re-grab the window on the next touch and make it impossible to move
// the cursor away.

#include "touch_task.h"
#include "display_local_task.h"
#include "host/host_task.h"
#include "fmrb_kernel.h"
#include "fmrb_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include "fmrb_task_config.h"
#include "fmrb_attr.h"

static const char *TAG = "touch";

#define TOUCH_POLL_MS        33   // ~30 Hz
#define TOUCH_READY_POLL_MS  200  // Poll for display ready at startup

// Virtual display bounds before the screen size is known. The screen size
// itself (sync_screen_size) is whichever resolution Config chose, or the
// fullscreen high-resolution mode; this is only the start.
#define TOUCH_VIRTUAL_W   FMRB_MODERN_DEFAULT_W
#define TOUCH_VIRTUAL_H   FMRB_MODERN_DEFAULT_H

// The panel's short side, which the virtual screen is scaled up to: panel
// pixels per virtual pixel = TOUCH_PANEL_SHORT / virtual height (3 on the
// 426x240 base screen, 2 on the 640x360 high-resolution one; 1 on the
// CoreP4X, whose 480x480 panel shows its 480x480 screen 1:1). Dividing the
// finger's movement by that keeps the cursor under the same physical distance
// in both modes.
#if defined(FMRB_HW_COREP4X)
#define TOUCH_PANEL_SHORT 480
#else
#define TOUCH_PANEL_SHORT 720
#endif

// Hold this long without moving to press the button (drag start).
// Taps must release within this window; 150 ms keeps drags snappy
// while normal taps (~100 ms) still register as clicks.
#define TOUCH_HOLD_MS        150
// Panel-space displacement from the touch-down point that switches a
// pending touch into cursor-move mode (jitter tolerance)
#define TOUCH_MOVE_THRES     5

typedef enum {
    TOUCH_STATE_IDLE,
    TOUCH_STATE_PENDING,  // touched; tap / hold-drag / move not decided yet
    TOUCH_STATE_MOVE,     // cursor movement only, button not pressed
    TOUCH_STATE_DRAG,     // button held down (press-and-hold), dragging
    TOUCH_STATE_TWO,      // two fingers down; right click on release
} touch_state_t;

static touch_state_t g_state = TOUCH_STATE_IDLE;

// Current cursor position in virtual display coordinates
static int g_cursor_x = TOUCH_VIRTUAL_W / 2;
static int g_cursor_y = TOUCH_VIRTUAL_H / 2;

// Touch anchor: panel-space coordinates the movement delta is taken from
static int16_t g_anchor_tx = 0;
static int16_t g_anchor_ty = 0;

// Touch-down point and time, for tap / hold detection
static int16_t  g_down_tx = 0;
static int16_t  g_down_ty = 0;
static uint32_t g_down_ms = 0;

// Virtual screen the cursor lives in. It follows the host's screen size
// (fullscreen high-resolution mode, doc/fullscreen_hires/). PSRAM: no new
// internal RAM statics.
FMRB_EXT_RAM_BSS_ATTR static int g_virt_w;
FMRB_EXT_RAM_BSS_ATTR static int g_virt_h;

#if defined(FMRB_HW_COREP4X)
// The CST3530 is read the way M5Stack's own firmware reads it
// (doc/corep4x/report/c1.md): on the falling edge of its INT line (GPIO1)
// rather than on a fixed 33 ms timer, so a report is picked up as soon as the
// chip has one. Every read ends with the chip's "done with this report"
// command (D00002AB, inside LovyanGFX's Touch_CST3530::getTouchRaw). If INT is
// still low after a read, another report is waiting: it is read too, up to
// TOUCH_DRAIN_MAX, and the newest one is used. The 33 ms timer stays as the
// fallback, so a missed edge or a quiet chip still gets a read (and a
// release is still seen). Nothing is written to the chip beyond what every
// read already sends.
#include "driver/gpio.h"
#include "esp_timer.h"
#include "fmrb_pin_assign.h"
#define TOUCH_INT_GPIO    FMRB_PIN_TOUCH_INT
#define TOUCH_DRAIN_MAX   4
static TaskHandle_t s_touch_task_handle;
static volatile uint32_t s_int_edges;
static bool s_int_ok;

static void touch_int_isr(void *arg) {
    (void)arg;
    s_int_edges++;
    BaseType_t woken = pdFALSE;
    if (s_touch_task_handle) vTaskNotifyGiveFromISR(s_touch_task_handle, &woken);
    portYIELD_FROM_ISR(woken);
}

// Arm the falling-edge interrupt on INT. false: stay on the 33 ms timer.
static bool touch_int_setup(void) {
    s_touch_task_handle = xTaskGetCurrentTaskHandle();
    gpio_config_t io = {
        .pin_bit_mask = 1ULL << TOUCH_INT_GPIO,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_NEGEDGE,
    };
    esp_err_t err = gpio_config(&io);
    if (err == ESP_OK) {
        err = gpio_install_isr_service(0);
        if (err == ESP_ERR_INVALID_STATE) err = ESP_OK;  // already installed
    }
    if (err == ESP_OK) err = gpio_isr_handler_add(TOUCH_INT_GPIO, touch_int_isr, NULL);
    if (err != ESP_OK) {
        FMRB_LOGW(TAG, "touch INT (GPIO%d) not armed (%d); reading every %d ms",
                  (int)TOUCH_INT_GPIO, (int)err, TOUCH_POLL_MS);
        return false;
    }
    FMRB_LOGI(TAG, "touch INT armed on GPIO%d (falling edge), level now %d",
              (int)TOUCH_INT_GPIO, gpio_get_level(TOUCH_INT_GPIO));
    return true;
}

// Touch timing evidence for the CoreP4X (doc/corep4x/report/c2.md, c1.md):
// how long one CST3530 read takes, how far apart the reads really are, how
// many were started by INT, and per stroke how far the reported point moves
// from one read to the next. A bounded number of lines, then quiet. PSRAM:
// no new internal RAM statics.
#define TSTAT_WINDOWS   8    // read-cost summaries (300 reads each)
#define TSTAT_IDLE_WINDOWS 2 // of which with no INT edge (the rest wait for touches)
#define TSTAT_STROKES   24   // stroke summaries
#define TSTAT_STEPS     96   // per-read step sizes kept for one stroke
typedef struct {
    int64_t  last_us;        // start of the previous read
    uint32_t n;              // reads in this window
    uint32_t read_sum_us, read_max_us;
    uint32_t gap_sum_us, gap_max_us;
    uint32_t by_int, drained, edges0;
    int      windows;
    // the stroke being made
    uint32_t s_reads, s_moves, s_start_ms;
    uint32_t s_int, s_drained;  // reads started by INT, extra reads drained
    int16_t  s_px, s_py;
    uint16_t s_steps[TSTAT_STEPS];
    uint32_t s_nsteps, s_path;
    int      strokes;
} touch_stat_t;
FMRB_EXT_RAM_BSS_ATTR static touch_stat_t g_ts;

static void tstat_read(int64_t t0, int64_t t1) {
    uint32_t r = (uint32_t)(t1 - t0);
    g_ts.read_sum_us += r;
    if (r > g_ts.read_max_us) g_ts.read_max_us = r;
    if (g_ts.last_us) {
        uint32_t g = (uint32_t)(t0 - g_ts.last_us);
        g_ts.gap_sum_us += g;
        if (g > g_ts.gap_max_us) g_ts.gap_max_us = g;
    }
    g_ts.last_us = t0;
    if (++g_ts.n >= 300) {
        uint32_t edges = s_int_edges;
        // Windows without an INT edge (nobody touching) are only worth a
        // couple of lines; the rest of the budget waits for real strokes.
        bool quiet = (edges == g_ts.edges0);
        if (g_ts.windows >= TSTAT_WINDOWS || (quiet && g_ts.windows >= TSTAT_IDLE_WINDOWS)) {
            g_ts.n = 0;
            g_ts.read_sum_us = g_ts.read_max_us = g_ts.gap_sum_us = g_ts.gap_max_us = 0;
            g_ts.by_int = g_ts.drained = 0;
            g_ts.edges0 = edges;
            g_ts.last_us = 0;
            return;
        }
        g_ts.windows++;
        FMRB_LOGI(TAG, "touch reads: %u (%u on INT, %u drained), INT edges %u, "
                  "read avg %u us max %u us, interval avg %u us max %u us",
                  (unsigned)g_ts.n, (unsigned)g_ts.by_int, (unsigned)g_ts.drained,
                  (unsigned)(edges - g_ts.edges0), (unsigned)(g_ts.read_sum_us / g_ts.n),
                  (unsigned)g_ts.read_max_us, (unsigned)(g_ts.gap_sum_us / (g_ts.n - 1)),
                  (unsigned)g_ts.gap_max_us);
        g_ts.n = 0;
        g_ts.read_sum_us = g_ts.read_max_us = g_ts.gap_sum_us = g_ts.gap_max_us = 0;
        g_ts.by_int = g_ts.drained = 0;
        g_ts.edges0 = edges;
        g_ts.last_us = 0;
    }
}

static void tstat_point(int16_t x, int16_t y, uint32_t now) {
    if (g_ts.s_reads == 0) {
        g_ts.s_start_ms = now;
        g_ts.s_moves = g_ts.s_nsteps = g_ts.s_path = 0;
    } else {
        int dx = x - g_ts.s_px, dy = y - g_ts.s_py;
        int d = (dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy);
        if (d) g_ts.s_moves++;
        g_ts.s_path += (uint32_t)d;
        if (g_ts.s_nsteps < TSTAT_STEPS) g_ts.s_steps[g_ts.s_nsteps++] = (uint16_t)d;
    }
    g_ts.s_reads++;
    g_ts.s_px = x;
    g_ts.s_py = y;
}

static void tstat_release(uint32_t now) {
    if (g_ts.s_reads == 0) return;
    if (g_ts.strokes < TSTAT_STROKES) {
        g_ts.strokes++;
        // The step sizes (|dx|+|dy| panel pixels between reads) in order: a
        // chip that smooths shows a long tail of shrinking steps after the
        // finger stops; one that queues reports shows steady steps.
        static FMRB_EXT_RAM_BSS_ATTR char buf[TSTAT_STEPS * 4 + 1];
        int o = 0;
        for (uint32_t i = 0; i < g_ts.s_nsteps && o < (int)sizeof(buf) - 5; i++) {
            o += snprintf(buf + o, sizeof(buf) - (size_t)o, "%u ", (unsigned)g_ts.s_steps[i]);
        }
        buf[o] = '\0';
        FMRB_LOGI(TAG, "stroke #%d: %u ms, %u reads (%u on INT, %u drained), %u moved, "
                  "path %u px, steps: %s",
                  g_ts.strokes, (unsigned)(now - g_ts.s_start_ms), (unsigned)g_ts.s_reads,
                  (unsigned)g_ts.s_int, (unsigned)g_ts.s_drained,
                  (unsigned)g_ts.s_moves, (unsigned)g_ts.s_path, buf);
    }
    g_ts.s_reads = 0;
    g_ts.s_int = g_ts.s_drained = 0;
}
#endif

static uint32_t now_ms(void) {
    return (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
}

// Pick up a screen size change: keep the cursor at the same place on the
// panel by scaling it with the ratio of the two sizes.
static void sync_screen_size(void) {
    int w, h;
    fmrb_host_get_screen_size(&w, &h);
    if (w <= 0 || h <= 0) {
        w = TOUCH_VIRTUAL_W;
        h = TOUCH_VIRTUAL_H;
    }
    if (w == g_virt_w && h == g_virt_h) return;
    if (g_virt_w > 0 && g_virt_h > 0) {
        g_cursor_x = g_cursor_x * w / g_virt_w;
        g_cursor_y = g_cursor_y * h / g_virt_h;
    }
    g_virt_w = w;
    g_virt_h = h;
}

static int touch_scale(void) {
    int scale = TOUCH_PANEL_SHORT / (g_virt_h > 0 ? g_virt_h : TOUCH_VIRTUAL_H);
    return scale > 0 ? scale : 1;
}

static void clamp_cursor(void) {
    if (g_cursor_x < 0) g_cursor_x = 0;
    if (g_cursor_y < 0) g_cursor_y = 0;
    if (g_cursor_x >= g_virt_w) g_cursor_x = g_virt_w - 1;
    if (g_cursor_y >= g_virt_h) g_cursor_y = g_virt_h - 1;
}

static void touch_task(void *arg) {
    (void)arg;

    // Wait for display_local LGFX init to complete
    while (!display_local_is_ready()) {
        vTaskDelay(pdMS_TO_TICKS(TOUCH_READY_POLL_MS));
    }
    FMRB_LOGI(TAG, "Touch task started (trackpad mode, poll=%dms)", TOUCH_POLL_MS);
#if defined(FMRB_HW_COREP4X)
    s_int_ok = touch_int_setup();
#endif

    uint32_t poll_count = 0;

    while (1) {
#if defined(FMRB_HW_COREP4X)
        // Woken by INT (a report is ready), or by the timer as a fallback.
        bool on_int = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(TOUCH_POLL_MS)) > 0;
#else
        vTaskDelay(pdMS_TO_TICKS(TOUCH_POLL_MS));
#endif

        // Headphone jack polling shares this task so its lgfx-level I2C
        // access stays serialized with the GT911 reads (every ~165 ms)
        if ((poll_count++ % 5) == 0) {
            display_local_poll_headphone();
        }

        int16_t tx, ty;
#if defined(FMRB_HW_COREP4X)
        int64_t t_read = esp_timer_get_time();
        int count = display_local_get_touch(&tx, &ty);
        // INT still low after the read: the chip holds another report. Read
        // on and keep the newest.
        int drained = 0;
        while (s_int_ok && drained < TOUCH_DRAIN_MAX && gpio_get_level(TOUCH_INT_GPIO) == 0) {
            int16_t nx, ny;
            int n = display_local_get_touch(&nx, &ny);
            drained++;
            count = n;
            if (n > 0) {
                tx = nx;
                ty = ny;
            }
        }
        if (on_int) {
            g_ts.by_int++;
            g_ts.s_int++;
        }
        g_ts.drained += (uint32_t)drained;
        g_ts.s_drained += (uint32_t)drained;
        tstat_read(t_read, esp_timer_get_time());
#else
        int count = display_local_get_touch(&tx, &ty);
#endif
        uint32_t now = now_ms();
        sync_screen_size();
#if defined(FMRB_HW_COREP4X)
        if (count > 0) {
            tstat_point(tx, ty, now);
        } else {
            tstat_release(now);
        }
#endif

        if (count > 0) {
            // Second finger before any button action promotes to a
            // right-click-on-release. Deliberately NOT entered from MOVE
            // or DRAG: a finger resting down mid-drag must not turn the
            // drag into a right click. In TWO the cursor stays put and
            // GT911 point-0 flapping between fingers is ignored.
            if (count >= 2 &&
                (g_state == TOUCH_STATE_IDLE || g_state == TOUCH_STATE_PENDING)) {
                g_state = TOUCH_STATE_TWO;
            }

            if (g_state == TOUCH_STATE_IDLE) {
#if defined(FMRB_HW_COREP4X)
                // Bring-up evidence (doc/corep4x C0): where the first touches
                // land on the panel, so a boot log shows the CST3530 answers
                // and which way its axes run. A few lines, then quiet.
                static int s_down_logged = 0;
                if (s_down_logged < 16) {
                    s_down_logged++;
                    FMRB_LOGI(TAG, "touch down #%d at panel (%d, %d), %d point(s), cursor (%d, %d)",
                              s_down_logged, (int)tx, (int)ty, count, g_cursor_x, g_cursor_y);
                }
#endif
                // Touch down: record anchor and tap origin, decide later
                g_anchor_tx = tx;
                g_anchor_ty = ty;
                g_down_tx = tx;
                g_down_ty = ty;
                g_down_ms = now;
                g_state = TOUCH_STATE_PENDING;
            } else if (g_state == TOUCH_STATE_PENDING) {
                int mdx = (int)tx - (int)g_down_tx;
                int mdy = (int)ty - (int)g_down_ty;
                if (mdx < 0) mdx = -mdx;
                if (mdy < 0) mdy = -mdy;
                if (mdx > TOUCH_MOVE_THRES || mdy > TOUCH_MOVE_THRES) {
                    // Finger moved before the hold expired: cursor move only
                    g_state = TOUCH_STATE_MOVE;
                } else if ((uint32_t)(now - g_down_ms) >= TOUCH_HOLD_MS) {
                    // Press-and-hold: press the button at the cursor position
                    fmrb_host_send_mouse_move(g_cursor_x, g_cursor_y);
                    fmrb_host_send_mouse_click(g_cursor_x, g_cursor_y, 1, 1);
                    g_state = TOUCH_STATE_DRAG;
                }
            }

            if (g_state == TOUCH_STATE_MOVE || g_state == TOUCH_STATE_DRAG) {
                // Relative movement: delta from anchor in panel space,
                // converted to virtual pixels
                const int scale = touch_scale();
                int dx = ((int)tx - (int)g_anchor_tx) / scale;
                int dy = ((int)ty - (int)g_anchor_ty) / scale;
                if (dx != 0 || dy != 0) {
                    g_cursor_x += dx;
                    g_cursor_y += dy;
                    clamp_cursor();
                    fmrb_host_send_mouse_move(g_cursor_x, g_cursor_y);
                    // Update anchor to current position for continuous tracking
                    g_anchor_tx = tx;
                    g_anchor_ty = ty;
                }
            }
        } else {
            switch (g_state) {
            case TOUCH_STATE_PENDING:
                // Tap: quick stationary touch -> click at the cursor
                // (a longer hold would already have moved to DRAG)
                fmrb_host_send_mouse_move(g_cursor_x, g_cursor_y);
                fmrb_host_send_mouse_click(g_cursor_x, g_cursor_y, 1, 1);
                fmrb_host_send_mouse_click(g_cursor_x, g_cursor_y, 1, 0);
                break;
            case TOUCH_STATE_DRAG:
                // Release the held button
                fmrb_host_send_mouse_click(g_cursor_x, g_cursor_y, 1, 0);
                break;
            case TOUCH_STATE_TWO:
                // Two-finger tap: right click at the cursor position
                fmrb_host_send_mouse_move(g_cursor_x, g_cursor_y);
                fmrb_host_send_mouse_click(g_cursor_x, g_cursor_y, 3, 1);
                fmrb_host_send_mouse_click(g_cursor_x, g_cursor_y, 3, 0);
                break;
            default:
                break;
            }
            g_state = TOUCH_STATE_IDLE;
        }
    }
}

fmrb_err_t touch_task_init(void) {
    BaseType_t ok = xTaskCreatePinnedToCore(
        touch_task, "touch", FMRB_TOUCH_TASK_STACK_SIZE, NULL,
        FMRB_TOUCH_TASK_PRIORITY, NULL, FMRB_TOUCH_TASK_CORE);
    if (ok != pdPASS) {
        FMRB_LOGE(TAG, "Failed to create touch task");
        return FMRB_ERR_FAILED;
    }
    return FMRB_OK;
}

fmrb_err_t touch_task_deinit(void) {
    return FMRB_OK;
}
