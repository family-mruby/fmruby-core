/*
 * audio_backend_edge.c - the sound of the edge target
 * (doc/cloudflare/instruction_g2.md): a ring that the host reads after a pump
 * (edge/worker/src/sound.mjs), and when the APU task renders.
 *
 * Elsewhere the task (main/drivers/audio_p4/audio_p4_task.c) wakes 60 times a
 * second for one frame each. Every wake is a pump here, which a desktop where
 * nothing happens would pay for (doc/cloudflare/report/g2.md), so it renders
 * several frames in a row instead. Nobody can tell: before anything is asked of the
 * players or the APU, the frames that are due by then are rendered. So a note
 * begins at the same sample, and a song is as far, as with a wake for each
 * frame, whether somebody listens or not.
 *
 * The task is not changed for this. edge/CMakeLists.txt gives it a function
 * below as its clock, and gives the command side (audio_p4_handler.c) the
 * functions at the end of this file in place of the engine's. A function that is
 * added there has to be added in both places.
 *
 * init() is also the only code of this target that the boot calls in a task, so
 * the task of guests_edge.c starts here.
 */

#include <stdbool.h>
#include <stdint.h>

#include <emscripten/emscripten.h>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include "audio_backend.h"
#include "audio_p4_internal.h"
#include "fmrb_err.h"
#include "fmrb_hal_time.h"
#include "fmrb_log.h"
#include "guests_edge.h"

static const char *TAG = "audio_edge";

#define FRAME_US 16667               /* as in audio_p4_task.c */
#define RING_SAMPLES 16384           /* a second at 15720 Hz, a power of two */
#define FRAMES_HEARD 3               /* in a row: 50 ms */
#define FRAMES_UNHEARD 15            /* 250 ms */
#define LATE_FRAMES 30               /* half a second; what is later is left out */

static int16_t s_ring[RING_SAMPLES];
static uint32_t s_written;           /* samples ever */
static bool s_heard;

static SemaphoreHandle_t s_wake;     /* for the task: somebody waits */
static SemaphoreHandle_t s_caught_up;
static int s_waiting;                /* how many do */
static bool s_running;
static uint64_t s_origin_us;         /* when frame 0 was due */
static uint64_t s_frames;            /* rendered */

/* ---- for the host -------------------------------------------------------- */

EMSCRIPTEN_KEEPALIVE const int16_t *fmrb_edge_audio_ring(void) { return s_ring; }
EMSCRIPTEN_KEEPALIVE uint32_t fmrb_edge_audio_ring_samples(void) { return RING_SAMPLES; }
EMSCRIPTEN_KEEPALIVE uint32_t fmrb_edge_audio_written(void) { return s_written; }

/* Whether somebody listens: the samples then come in smaller pieces. */
EMSCRIPTEN_KEEPALIVE void fmrb_edge_audio_heard(int heard) { s_heard = heard != 0; }

/* ---- the backend --------------------------------------------------------- */

static fmrb_err_t edge_init(void)
{
    fmrb_edge_guests_start();
    s_wake = xSemaphoreCreateBinary();
    s_caught_up = xSemaphoreCreateCounting(16, 0);
    if (!s_wake || !s_caught_up) return FMRB_ERR_NO_MEMORY;
    FMRB_LOGI(TAG, "a ring of %d samples", RING_SAMPLES);
    return FMRB_OK;
}

static bool edge_ready(void)
{
    return s_wake && s_caught_up;
}

static void edge_write(const int16_t *samples, int len, int channels)
{
    if (!samples || channels != 1) return;
    for (int i = 0; i < len; i++) s_ring[s_written++ % RING_SAMPLES] = samples[i];
}

static const audio_backend_t s_backend_edge = {
    .name  = "edge",
    .init  = edge_init,
    .ready = edge_ready,
    .write = edge_write,
};

const audio_backend_t *audio_backend(void)
{
    return &s_backend_edge;
}

/* ---- the clock of the APU task ------------------------------------------- */

/* The task asks once before its first frame and once after each, with its next
 * frame due 16667 us after the last. It is told that this very moment has come,
 * so that it neither waits nor starts counting anew; the waiting is done here. */
uint64_t fmrb_edge_audio_time_us(void)
{
    if (!s_running) {
        s_running = true;
        s_origin_us = fmrb_hal_time_get_us();
        return 0;
    }
    s_frames++;
    uint64_t until = 0;              /* what is waited for; 0: not yet known */
    for (;;) {
        uint64_t now = fmrb_hal_time_get_us();
        uint64_t due = s_origin_us + s_frames * FRAME_US;
        if (now > due + LATE_FRAMES * FRAME_US) {
            /* The machine was busy with something else. */
            s_origin_us += now - due;
            due = now;
        }
        if (until == 0 || s_waiting > 0) {
            if (due <= now) break;
            for (; s_waiting > 0; s_waiting--) xSemaphoreGive(s_caught_up);
            until = due + ((s_heard ? FRAMES_HEARD : FRAMES_UNHEARD) - 1) * FRAME_US;
        }
        if (now >= until) break;
        xSemaphoreTake(s_wake, pdMS_TO_TICKS((until - now + 999) / 1000));
    }
    return s_frames * FRAME_US;
}

/* Until every frame that is due is rendered. */
static void catch_up(void)
{
    if (!s_running) return;
    s_waiting++;
    xSemaphoreGive(s_wake);
    xSemaphoreTake(s_caught_up, portMAX_DELAY);
}

/* ---- the engine, as the command side sees it ------------------------------- */

int fmrb_edge_audio_nsf_play(const char *path, int track)
{
    catch_up();
    return audio_p4_engine_nsf_play(path, track);
}

void fmrb_edge_audio_nsf_status(fmrb_audio_nsf_status_t *st)
{
    catch_up();
    audio_p4_engine_nsf_status(st);
}

void fmrb_edge_audio_stop_all(void)
{
    catch_up();
    audio_p4_engine_stop_all();
}

void fmrb_edge_audio_hold_main(bool held)
{
    catch_up();
    audio_p4_engine_hold_main(held);
}

int fmrb_edge_audio_fmsq_play_slot(uint32_t music_id, uint8_t instance)
{
    catch_up();
    return audio_p4_engine_fmsq_play_slot(music_id, instance);
}

int fmrb_edge_audio_note_on(uint8_t channel, uint16_t freq, uint8_t volume, uint8_t duty, uint8_t sweep)
{
    catch_up();
    return audio_p4_engine_note_on(channel, freq, volume, duty, sweep);
}

int fmrb_edge_audio_note_off(uint8_t channel)
{
    catch_up();
    return audio_p4_engine_note_off(channel);
}

int fmrb_edge_audio_play_wav(const char *path)
{
    catch_up();
    return audio_p4_engine_play_wav(path);
}

void fmrb_edge_audio_stop_wav(void)
{
    catch_up();
    audio_p4_engine_stop_wav();
}

void fmrb_edge_audio_out_set(bool silent, uint32_t gain_q16)
{
    catch_up();
    audio_p4_out_set(silent, gain_q16);
}

void fmrb_edge_audio_main_volume_set(uint8_t percent)
{
    catch_up();
    audio_p4_main_volume_set(percent);
}
