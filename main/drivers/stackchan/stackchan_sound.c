// The speaker (stackchan_sound.h): the I2S line, the AW88298 and the task that
// feeds them. The samples are stackchan_voice.c's.
//
// The task is made by the first sound and then waits for the next one. The
// line (its DMA ring of 80 ms, 2.5 KB of internal RAM at 16 kHz and 7.7 KB at
// 48) and the amplifier are there only while something plays. A WAV stays in
// external RAM and goes to the ring 10 ms at a time: the DMA never reads the
// external RAM, which the screen shares.
//
// Without a click: the line runs on silence before the amplifier comes on and
// until after it is off, and every sound fades in and out. At volume 0 the
// amplifier stays off and everything else goes on as usual.
//
// The sound ends early when another one comes, when the app that serves has
// ended or is silent for 3 seconds, and before a restart.
//
// The microphones (stackchan_mic.c) are on the same two clocks and take this
// port while nothing plays (stackchan_sound_hold).

#include "stackchan_sound.h"
#include "stackchan_voice.h"
#include "stackchan_watch.h"

#include "fmrb_attr.h"
#include "fmrb_hal_time.h"
#include "fmrb_log.h"
#include "fmrb_pin_assign.h"
#include "fmrb_rtos.h"
#include "fmrb_task_config.h"

#include "driver/i2s_std.h"
#include "esp_heap_caps.h"
#include "esp_system.h"

#include <string.h>

static const char *TAG = "stackchan";

#define SOUND_I2S       I2S_NUM_1
#define PIECES          8       // of 10 ms, in the ring
#define PIECE_MAX       480     // samples: 10 ms at 48 kHz
#define WRITE_WAIT_MS   500
#define APP_QUIET_MS    3000
#define AMP_LOOK        10      // pieces after it came on: its status goes to the log

// s_lock guards the two voices that wait and s_playing. It and s_wake are made
// by stackchan_sound_init; the task alone touches the rest.
static fmrb_semaphore_t s_lock;
static fmrb_semaphore_t s_wake;
FMRB_EXT_RAM_BSS_ATTR static fmrb_task_handle_t s_task;
FMRB_EXT_RAM_BSS_ATTR static sc_voice_t s_put, s_next, s_now;
FMRB_EXT_RAM_BSS_ATTR static bool s_has_put;
FMRB_EXT_RAM_BSS_ATTR static volatile bool s_held;   // the port is a recording's
FMRB_EXT_RAM_BSS_ATTR static volatile bool s_has_next, s_playing, s_stop;
FMRB_EXT_RAM_BSS_ATTR static volatile int s_mouth;
FMRB_EXT_RAM_BSS_ATTR static volatile int s_volume;

FMRB_EXT_RAM_BSS_ATTR static i2s_chan_handle_t s_tx;
FMRB_EXT_RAM_BSS_ATTR static uint32_t s_rate;
FMRB_EXT_RAM_BSS_ATTR static int s_piece;            // samples in a piece at s_rate
FMRB_EXT_RAM_BSS_ATTR static volatile uint32_t s_gaps;   // times the ring ran dry
FMRB_EXT_RAM_BSS_ATTR static enum { AMP_OFF, AMP_ON, AMP_BAD } s_amp;
FMRB_EXT_RAM_BSS_ATTR static int s_amp_look;
FMRB_EXT_RAM_BSS_ATTR static sc_lips_t s_lips;

static uint32_t now_ms(void) { return (uint32_t)fmrb_hal_time_get_ms(); }
static void lock(void)   { fmrb_semaphore_take(s_lock, FMRB_TICK_MAX); }
static void unlock(void) { fmrb_semaphore_give(s_lock); }

static void drop(sc_voice_t *v)
{
    heap_caps_free(v->file);
    memset(v, 0, sizeof(*v));
}

/* ---- the amplifier ---- */

static void amp_say(const char *when)
{
    uint16_t id = 0, st = 0, irq = 0, ctl = 0;
    // SYSINT keeps what has happened since it was last read.
    const bool ok = stackchan_amp_read(0x00, &id) && stackchan_amp_read(0x01, &st) &&
                    stackchan_amp_read(0x02, &irq) && stackchan_amp_read(0x04, &ctl);
    if (!ok) {
        FMRB_LOGE(TAG, "amp: %s: does not answer on I2C", when);
        return;
    }
    char words[96];
    sc_amp_words(st, words, sizeof(words));
    FMRB_LOGI(TAG, "amp: %s: id %04x status %04x (%s) since then %04x control %04x", when, id, st, words, irq, ctl);
}

// On with the first volume above 0; it then stays on until the line closes.
static void amp_follow(void)
{
    if (s_amp == AMP_OFF && s_volume > 0) {
        const uint32_t t0 = now_ms();
        const fmrb_err_t err = stackchan_amp_on(sc_sound_rate_code(s_rate));
        s_amp = err == FMRB_OK ? AMP_ON : AMP_BAD;
        s_amp_look = AMP_LOOK;
        if (err == FMRB_OK) {
            FMRB_LOGI(TAG, "amp: on in %u ms", (unsigned)(now_ms() - t0));
        } else {
            FMRB_LOGE(TAG, "amp: did not come on: this sound is not heard");
            stackchan_amp_off();
        }
    } else if (s_amp == AMP_ON && s_amp_look > 0 && --s_amp_look == 0) {
        amp_say("playing");
    }
}

static void amp_stop(void)
{
    if (s_amp == AMP_ON) {
        amp_say("before off");
        if (stackchan_amp_off() != FMRB_OK) FMRB_LOGE(TAG, "amp: NOT CONFIRMED OFF");
    }
    s_amp = AMP_OFF;
}

/* ---- the line ---- */

static bool ran_dry(i2s_chan_handle_t h, i2s_event_data_t *e, void *arg)
{
    (void)h;
    (void)e;
    (void)arg;
    s_gaps = s_gaps + 1;
    return false;
}

static void line_close(void)
{
    if (!s_tx) return;
    amp_stop();
    i2s_channel_disable(s_tx);
    i2s_del_channel(s_tx);
    s_tx = NULL;
    s_mouth = 0;
}

static bool line_open(uint32_t rate)
{
    s_piece = (int)(rate / 100) & ~1;   // whole words in a DMA buffer
    i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(SOUND_I2S, I2S_ROLE_MASTER);
    cc.dma_desc_num = PIECES;
    cc.dma_frame_num = (uint32_t)s_piece;
    cc.auto_clear = true;               // a dry ring is silent
    if (i2s_new_channel(&cc, &s_tx, NULL) != ESP_OK) {
        s_tx = NULL;
        return false;
    }
    // One channel in the ring, the same samples on both sides of the line.
    const i2s_std_config_t sc = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(rate),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,    // the AW88298 takes the bit clock
            .bclk = FMRB_PIN_I2S_SCLK,
            .ws = FMRB_PIN_I2S_LRCK,
            .dout = FMRB_PIN_I2S_DOUT,
            .din = I2S_GPIO_UNUSED,
        },
    };
    const i2s_event_callbacks_t cb = { .on_send_q_ovf = ran_dry };
    s_gaps = 0;
    s_rate = rate;
    memset(&s_lips, 0, sizeof(s_lips));
    if (i2s_channel_init_std_mode(s_tx, &sc) != ESP_OK ||
        i2s_channel_register_event_callback(s_tx, &cb, NULL) != ESP_OK) {
        i2s_del_channel(s_tx);
        s_tx = NULL;
        return false;
    }
    // A ring full of silence, so that the task is ahead from the start.
    const int16_t quiet[PIECE_MAX] = { 0 };
    for (int i = 0; i < PIECES; i++) {
        size_t n;
        i2s_channel_preload_data(s_tx, quiet, (size_t)s_piece * 2, &n);
    }
    if (i2s_channel_enable(s_tx) != ESP_OK) {
        i2s_del_channel(s_tx);
        s_tx = NULL;
        return false;
    }
    return true;
}

static bool line_put(const int16_t *piece, float rms)
{
    size_t n = 0;
    const size_t want = (size_t)s_piece * 2;
    const esp_err_t err = i2s_channel_write(s_tx, piece, want, &n, WRITE_WAIT_MS);
    s_mouth = sc_lips_step(&s_lips, rms);
    return err == ESP_OK && n == want;
}

// Silence until the ring holds nothing else, or a sound comes that goes on
// from there.
static void line_drain(bool until_next)
{
    const int16_t quiet[PIECE_MAX] = { 0 };
    for (int i = 0; i < PIECES; i++) {
        if (until_next && s_has_next) return;
        if (!line_put(quiet, 0)) return;
    }
}

/* ---- the task ---- */

static bool must_end(void)
{
    return s_has_next || s_stop || !stackchan_watch_app_answers(APP_QUIET_MS);
}

static void play(sc_voice_t *v)
{
    int16_t piece[PIECE_MAX];
    const uint32_t whole = sc_voice_ms(v), gaps = s_gaps;
    uint32_t pieces = 0, t0 = 0;
    bool more = true;
    while (more) {
        if (must_end()) v->cut = true;
        amp_follow();
        float rms;
        more = sc_voice_fill(v, piece, s_piece, s_amp == AMP_ON ? sc_volume_gain(s_volume) : 0.0f, &rms);
        if (!line_put(piece, rms)) {
            FMRB_LOGE(TAG, "sound: the I2S line does not take samples");
            return;
        }
        if (pieces++ == 0) t0 = now_ms();
    }
    // The first piece and the last each went in when the ring had room for one.
    FMRB_LOGI(TAG, "sound: %s after %u of %u ms at %u Hz, took %u ms, %u gap(s), stack %u B free",
              v->cut ? "cut" : "ended", (unsigned)((uint64_t)(pieces - 1) * (uint32_t)s_piece * 1000 / s_rate),
              (unsigned)whole, (unsigned)s_rate, (unsigned)(now_ms() - t0), (unsigned)(s_gaps - gaps),
              (unsigned)fmrb_task_get_stack_high_water_mark(NULL));
}

// The next sound into s_now. False when there is none: the line is closed then.
static bool take_next(void)
{
    while (1) {
        lock();
        if (s_stop && s_has_next) {
            drop(&s_next);
            s_has_next = false;
        }
        const bool any = s_has_next;
        if (any) {
            s_now = s_next;
            s_has_next = false;
        } else if (!s_tx) {
            s_playing = false;
        }
        unlock();
        if (any || !s_tx) return any;
        line_close();
    }
}

static void sound_task(void *arg)
{
    (void)arg;
    while (1) {
        if (!take_next()) {
            fmrb_semaphore_take(s_wake, FMRB_TICK_MAX);
            continue;
        }
        if (s_tx && s_rate != s_now.rate) {
            line_drain(false);
            line_close();
        }
        if (s_tx || line_open(s_now.rate)) {
            play(&s_now);
            line_drain(true);
        } else {
            FMRB_LOGE(TAG, "sound: no I2S line (internal RAM free %u B)",
                      (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
        }
        drop(&s_now);
    }
}

// esp_restart runs this first.
static void at_restart(void)
{
    s_stop = true;
    for (int i = 0; i < 60 && s_playing; i++) fmrb_task_delay_ms(5);
    if (s_playing) stackchan_amp_off();
}

/* ---- for the server and the app ---- */

fmrb_err_t stackchan_sound_init(void)
{
    if (s_lock) return FMRB_OK;
    s_volume = SC_VOLUME_BOOT;
    if (!s_wake) s_wake = fmrb_semaphore_create_binary();
    if (s_wake) s_lock = fmrb_semaphore_create_mutex();
    return s_lock ? FMRB_OK : FMRB_ERR_NO_MEMORY;
}

const char *stackchan_sound_put(uint8_t *file, size_t len, int *status)
{
    sc_voice_t v;
    const char *why = s_lock ? sc_voice_wav(&v, file, len) : "the app is not running";
    if (why) {
        *status = s_lock ? 400 : 503;
        heap_caps_free(file);
        return why;
    }
    lock();
    if (s_has_put) drop(&s_put);
    s_put = v;
    s_has_put = true;
    unlock();
    return NULL;
}

void stackchan_sound_drop(void)
{
    if (!s_lock) return;
    lock();
    if (s_has_put) drop(&s_put);
    s_has_put = false;
    unlock();
}

// The app's task only, so the sound's task is made once.
static bool ready(void)
{
    if (s_task) return true;
    if (!s_lock) return false;
    if (fmrb_task_create_psram(sound_task, "sc_sound", FMRB_STACKCHAN_SOUND_TASK_STACK_SIZE, NULL,
                               FMRB_STACKCHAN_SOUND_TASK_PRIORITY, &s_task) != FMRB_PASS) {
        s_task = NULL;
        FMRB_LOGE(TAG, "sound: its task could not be made");
        return false;
    }
    esp_register_shutdown_handler(at_restart);
    return true;
}

// Locked. Instead of whatever has not begun yet; what plays fades out.
static bool give(const sc_voice_t *v)
{
    if (s_held) return false;
    if (s_has_next) drop(&s_next);
    s_next = *v;
    s_has_next = true;
    s_playing = true;
    return true;
}

int stackchan_sound_speak(void)
{
    if (!ready()) return -1;
    lock();
    const int ms = s_has_put && give(&s_put) ? (int)sc_voice_ms(&s_put) : -1;
    if (ms >= 0) s_has_put = false;   // else stackchan_sound_drop has it
    unlock();
    if (ms >= 0) fmrb_semaphore_give(s_wake);
    return ms;
}

bool stackchan_sound_beep(int hz, int ms)
{
    sc_voice_t v;
    if (!sc_voice_tone(&v, hz, ms) || !ready()) return false;
    lock();
    const bool taken = give(&v);
    unlock();
    if (taken) fmrb_semaphore_give(s_wake);
    return taken;
}

bool stackchan_sound_hold(bool on)
{
    if (!s_lock) return false;
    lock();
    const bool ok = !on || !s_playing;
    if (ok) s_held = on;
    unlock();
    return ok;
}

bool stackchan_sound_held(void) { return s_held; }

void stackchan_sound_set_volume(int percent)
{
    s_volume = percent < 0 ? 0 : percent > 100 ? 100 : percent;
}

int stackchan_sound_volume(void) { return s_lock ? s_volume : SC_VOLUME_BOOT; }

bool stackchan_sound_playing(void) { return s_playing; }

int stackchan_sound_mouth(void) { return s_playing ? s_mouth : -1; }
