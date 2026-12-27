// The camera's common part (fmrb_camera.h): who has it, how it goes back, and
// the forms of the pixels. The board's camera is fmrb_camera_driver.
//
// The owner alone calls the driver, so its calls come one after another. A
// task that deletes the owner waits for the end of the call the owner is in
// (hold), and calls close in its place afterwards. The spinlock covers a few
// instructions and is never held over a call.
#include "fmrb_camera.h"
#include "fmrb_camera_driver.h"

#include <string.h>

#include "fmrb_app.h"
#include "fmrb_attr.h"
#include "fmrb_hal_time.h"
#include "fmrb_log.h"

static const char *TAG = "camera";

// In PSRAM, but for the spinlock: internal RAM is for the whole machine
FMRB_EXT_RAM_BSS_ATTR static volatile fmrb_task_handle_t s_owner;  // NULL: nobody has the camera
FMRB_EXT_RAM_BSS_ATTR static fmrb_task_handle_t s_held;            // being deleted: starts no call
FMRB_EXT_RAM_BSS_ATTR static bool s_busy;                          // the owner is in a driver's call
FMRB_EXT_RAM_BSS_ATTR static int s_w, s_h;
FMRB_EXT_RAM_BSS_ATTR static const uint16_t *s_picture;            // the driver's; NULL: none yet
static fmrb_spinlock_t s_lock = FMRB_SPINLOCK_INITIALIZER;

static const char *const s_not_open = "the camera is closed";
static const char *const s_no_picture = "no picture has been taken yet";
static const char *const s_ending = "the app is ending";

// ---- who has it ----------------------------------------------------------

static bool mine(void)
{
    return s_owner == fmrb_task_get_current();
}

// Into a call of the driver. With open, the camera is taken for it. NULL, or
// why not. A task that is being deleted does not come back from here.
static const char *enter(bool open)
{
    const fmrb_task_handle_t me = fmrb_task_get_current();
    for (;;) {
        const char *err = NULL;
        fmrb_enter_critical(&s_lock);
        const bool held = s_held == me;
        if (open && s_owner) {
            err = s_owner == me ? "the camera is open already" : "another app is using the camera";
        } else if (!open && s_owner != me) {
            err = s_not_open;
        } else if (!held) {
            s_owner = me;
            s_busy = true;
        }
        fmrb_exit_critical(&s_lock);
        if (err || !held) return err;
        fmrb_task_delay(1);
    }
}

static void leave(void)
{
    fmrb_enter_critical(&s_lock);
    s_busy = false;
    fmrb_exit_critical(&s_lock);
}

// The end of every use of the camera, a failed open included.
static void give_back(void)
{
    fmrb_camera_driver.close();
    s_picture = NULL;
    fmrb_enter_critical(&s_lock);
    s_owner = NULL;
    s_busy = false;
    fmrb_exit_critical(&s_lock);
}

bool fmrb_camera_in_use(void)
{
    return s_owner != NULL;
}

void fmrb_camera_hold(fmrb_task_handle_t task)
{
    for (;;) {
        fmrb_enter_critical(&s_lock);
        // One delete at a time; another's waits here, with nothing held
        const bool held = !s_held && !(s_busy && s_owner == task);
        if (held) s_held = task;
        fmrb_exit_critical(&s_lock);
        if (held) return;
        fmrb_task_delay(1);  // a call ends within FMRB_CAMERA_CALL_MAX_MS
    }
}

void fmrb_camera_unhold(void)
{
    fmrb_enter_critical(&s_lock);
    s_held = NULL;
    fmrb_exit_critical(&s_lock);
}

void fmrb_camera_release_owner(fmrb_task_handle_t owner)
{
    // Every app ends here. A task that is not the owner now cannot become it:
    // it is either the caller or deleted.
    if (!owner || s_owner != owner) return;
    FMRB_LOGI(TAG, "its app ended");
    if (mine()) {
        fmrb_camera_close();
    } else {
        give_back();
    }
}

bool fmrb_camera_stopping(void)
{
    const fmrb_app_task_context_t *ctx = fmrb_current();
    return ctx && ctx->should_exit;
}

// ---- open, capture, close ------------------------------------------------

void fmrb_camera_max_size(int *w, int *h)
{
    *w = fmrb_camera_driver.max_w;
    *h = fmrb_camera_driver.max_h;
}

// A driver that gave up because the app is to end may have stopped anywhere,
// with any reason: say the real one.
static const char *reason(const char *err)
{
    return err && fmrb_camera_stopping() ? s_ending : err;
}

const char *fmrb_camera_open(int w, int h)
{
    if (w < FMRB_CAMERA_MIN_SIDE || h < FMRB_CAMERA_MIN_SIDE ||
        w > fmrb_camera_driver.max_w || h > fmrb_camera_driver.max_h) {
        return "the camera has no pictures of this size";
    }
    if (fmrb_camera_stopping()) return s_ending;
    const char *err = enter(true);
    if (err) return err;
    s_w = w;
    s_h = h;
    const uint32_t t0 = fmrb_hal_time_get_ms();
    err = reason(fmrb_camera_driver.open(w, h));
    if (err) {
        FMRB_LOGW(TAG, "open: %s (%u ms)", err, (unsigned)(fmrb_hal_time_get_ms() - t0));
        give_back();
        return err;
    }
    FMRB_LOGI(TAG, "open: %dx%d in %u ms", w, h, (unsigned)(fmrb_hal_time_get_ms() - t0));
    leave();
    return NULL;
}

const char *fmrb_camera_capture(void)
{
    const char *err = enter(false);
    if (err) return err;
    err = reason(fmrb_camera_driver.capture(&s_picture));
    leave();
    return err;
}

void fmrb_camera_close(void)
{
    if (enter(false)) return;
    give_back();
    FMRB_LOGI(TAG, "closed");
}

// ---- the forms of the picture --------------------------------------------

const char *fmrb_camera_read(fmrb_camera_format_t format, uint8_t *dst)
{
    if (!mine()) return s_not_open;
    if (!s_picture) return s_no_picture;
    const uint16_t *src = s_picture;
    if (format == FMRB_CAMERA_GRAY) {
        for (size_t n = (size_t)s_w * s_h; n > 0; n--) {
            const uint32_t p = *src++;
            const uint32_t r = p >> 11, g = p >> 5 & 63, b = p & 31;
            // 0.299, 0.587, 0.114, of the parts' own ranges
            *dst++ = (uint8_t)((r * 2519 + g * 2434 + b * 960) >> 10);
        }
        return NULL;
    }
    static const uint8_t bayer[4][4] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };
    for (int y = 0; y < s_h; y++) {
        for (int x = 0; x < s_w; x++) {
            const uint32_t p = *src++;
            const uint32_t t = bayer[y & 3][x & 3];
            // From the top step down, so that white stays white
            const uint32_t r = ((p >> 11) * 7 * 16 + t * 31 + 15) / (31 * 16);
            const uint32_t g = ((p >> 5 & 63) * 7 * 16 + t * 63 + 31) / (63 * 16);
            const uint32_t b = ((p & 31) * 3 * 16 + t * 31 + 15) / (31 * 16);
            const uint8_t v = (uint8_t)(r << 5 | g << 2 | b);
            *dst++ = v == 0x01 ? 0 : v;
        }
    }
    return NULL;
}

const char *fmrb_camera_read_bmp(int y, int n, uint8_t *dst)
{
    if (!mine()) return s_not_open;
    if (!s_picture) return s_no_picture;
    const size_t pad = (4 - s_w * 3 % 4) % 4;
    for (int row = y; row < y + n; row++) {
        const uint16_t *src = s_picture + (size_t)(s_h - 1 - row) * s_w;
        for (int x = 0; x < s_w; x++) {
            const uint32_t p = *src++;
            const uint32_t r = p >> 11, g = p >> 5 & 63, b = p & 31;
            *dst++ = (uint8_t)(b << 3 | b >> 2);
            *dst++ = (uint8_t)(g << 2 | g >> 4);
            *dst++ = (uint8_t)(r << 3 | r >> 2);
        }
        memset(dst, 0, pad);
        dst += pad;
    }
    return NULL;
}
