// A photograph or a recording for GET /camera and GET /record
// (stackchan_take.h).
//
// Nothing is taken in secret: first the LEDs take their colour (white for the
// camera, red for the microphones) and the app has drawn its mark, and only
// then the camera or the microphones come on. When either does not happen, or
// the app stops answering during a recording, the answer is a 503.
//
// The task is made by the first request and stays (its stack is in external
// RAM): ESP-IDF deletes a task with such a stack from a small one of its own,
// and there is no room in that for what lwIP does for a task that has sent.

#include "stackchan_take.h"
#include "stackchan_camera.h"
#include "stackchan_mic.h"
#include "stackchan_sound.h"
#include "stackchan_watch.h"

#include "fmrb_attr.h"
#include "fmrb_hal_time.h"
#include "fmrb_log.h"
#include "fmrb_rtos.h"
#include "fmrb_task_config.h"

#include "esp_heap_caps.h"

#include <inttypes.h>
#include <stdatomic.h>

static const char *TAG = "stackchan";

#define APP_QUIET_MS 3000
#define MARK_WAIT_MS 2000

static atomic_bool s_busy;
static fmrb_semaphore_t s_begin;
static fmrb_task_handle_t s_task;
FMRB_EXT_RAM_BSS_ATTR static volatile sc_take_t s_what;    // what the app is to show
FMRB_EXT_RAM_BSS_ATTR static volatile uint32_t s_looks;    // how often it has seen that
FMRB_EXT_RAM_BSS_ATTR static httpd_req_t *s_req;
FMRB_EXT_RAM_BSS_ATTR static sc_take_t s_job;
FMRB_EXT_RAM_BSS_ATTR static uint32_t s_amount;

static bool app_answers(void) { return stackchan_watch_app_answers(APP_QUIET_MS); }

// The app draws after it has looked, so at its next look the mark is there.
static bool mark_shown(void)
{
    s_looks = 0;
    s_what = s_job;
    const uint32_t t0 = (uint32_t)fmrb_hal_time_get_ms();
    while (s_looks < 2) {
        if ((uint32_t)fmrb_hal_time_get_ms() - t0 > MARK_WAIT_MS) return false;
        fmrb_task_delay_ms(10);
    }
    return true;
}

static const char *take(uint8_t **file, size_t *len)
{
    const bool photo = s_job == SC_TAKE_PHOTO;
    if (!(photo ? stackchan_led_hold(24, 24, 24) : stackchan_led_hold(40, 0, 0))) return "the LEDs do not answer";
    if (!mark_shown()) return "the app did not answer";
    return photo ? stackchan_camera_shoot(s_amount == 1, file, len)
                 : stackchan_mic_record((int)s_amount, app_answers, file, len);
}

static void serve(void)
{
    httpd_req_t *req = s_req;
    uint8_t *file = NULL;
    size_t len = 0;
    const char *why = take(&file, &len);
    s_what = SC_TAKE_NOTHING;
    stackchan_led_release();
    if (s_job == SC_TAKE_RECORDING) stackchan_sound_hold(false);
    if (why) {
        stackchan_api_refuse(req, 503, why);
    } else {
        const uint32_t t0 = (uint32_t)fmrb_hal_time_get_ms();
        httpd_resp_set_type(req, s_job == SC_TAKE_PHOTO ? "image/jpeg" : "audio/wav");
        httpd_resp_set_hdr(req, "Cache-Control", "no-store");
        const esp_err_t r = httpd_resp_send(req, (const char *)file, (ssize_t)len);
        FMRB_LOGI(TAG, "%s: %u B %s in %" PRIu32 " ms, stack %u B free", s_job == SC_TAKE_PHOTO ? "/camera" : "/record",
                  (unsigned)len, r == ESP_OK ? "sent" : "NOT sent", (uint32_t)fmrb_hal_time_get_ms() - t0,
                  (unsigned)fmrb_task_get_stack_high_water_mark(NULL));
        heap_caps_free(file);
    }
    httpd_req_async_handler_complete(req);
    atomic_store(&s_busy, false);
}

static void take_task(void *arg)
{
    (void)arg;
    for (;;) {
        if (fmrb_semaphore_take(s_begin, FMRB_TICK_MAX) == FMRB_TRUE) serve();
    }
}

static bool task_there(void)
{
    if (!s_begin) s_begin = fmrb_semaphore_create_binary();
    if (!s_begin) return false;
    return s_task || fmrb_task_create_psram(take_task, "sc_take", FMRB_STACKCHAN_TAKE_TASK_STACK_SIZE, NULL,
                                            FMRB_STACKCHAN_TAKE_TASK_PRIORITY, &s_task) == FMRB_PASS;
}

const char *stackchan_take_begin(httpd_req_t *req, sc_take_t what, uint32_t amount, int *status)
{
    *status = 503;
    if (stackchan_watch_app_id() < 0) return "the app is not running";
    bool idle = false;
    if (!atomic_compare_exchange_strong(&s_busy, &idle, true)) {
        if (what == SC_TAKE_RECORDING) *status = 409;
        return "a photograph or a recording is being taken";
    }
    if (what == SC_TAKE_RECORDING && !stackchan_sound_hold(true)) {
        atomic_store(&s_busy, false);
        *status = 409;
        return "a sound is playing";
    }
    s_job = what;
    s_amount = amount;
    if (task_there() && httpd_req_async_handler_begin(req, &s_req) == ESP_OK) {
        fmrb_semaphore_give(s_begin);
        return NULL;
    }
    if (what == SC_TAKE_RECORDING) stackchan_sound_hold(false);
    atomic_store(&s_busy, false);
    return "no memory for the request";
}

sc_take_t stackchan_take_look(void)
{
    const sc_take_t what = s_what;
    if (what != SC_TAKE_NOTHING) s_looks = s_looks + 1;
    return what;
}
