// audio_p4.h for the M5Stack StopWatch: a beep, nothing more.
//
// Built in place of audio_none.c on this board. There is no APU here: of the
// audio commands only NOTE_ON / NOTE_OFF / STOP and the mute of SET_OUTPUT
// do anything, so an app sounds a tone with FmrbAudio#note_on(ch, hz,
// volume) and ends it with note_off. Every channel is the same one voice.
//
// The path: the ES8311 codec (0x18 on the system I2C bus) takes I2S from the
// S3 (BCLK G17, LRCK G15, DOUT G21; the codec makes its master clock from
// BCLK, as M5Unified sets it up) and drives the AW8737A amplifier. The
// codec's supply is M5IOE1 IO3 and the amplifier's enable M5IOE1 IO10.
//
// No task and no sample loop: one period-exact cycle of a sine is preloaded
// into the I2S DMA ring with auto-clear off, so the DMA repeats it until the
// channel is torn down. The ring (8 KB of internal DMA memory) exists only
// while a tone sounds. Between tones the amplifier is off and the DAC powered
// down; the codec's supply goes off IDLE_OFF_MS after the last tone (a
// pattern of short beeps does not cycle the rail each time). A tone that is
// never ended stops by itself after MAX_TONE_MS.
//
// Context: the commands arrive on the display task, which owns the I2C bus;
// the timer runs on the esp_timer task. Both hold s_lock, then the display's
// I2C lock.

#include "audio_p4.h"
#include "audio_commands.h"
#include "board_display.h"
#include "lgfx_stopwatch.hpp"

#include "fmrb_log.h"

#include "driver/i2s_std.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include <math.h>
#include <string.h>

static const char *TAG = "audio_sw";

#define ES8311_ADDR      0x18
#define SAMPLE_RATE      44100
#define DMA_DESC_NUM     4
#define DMA_FRAME_NUM    500
#define RING_FRAMES      (DMA_DESC_NUM * DMA_FRAME_NUM)   // 45 ms, 22 Hz steps
#define MAX_TONE_MS      5000
#define IDLE_OFF_MS      1500
#define IOE1_IO3_CODEC   0x04   // OUT_L
#define IOE1_IO10_PA     0x02   // OUT_H
// Peak of a tone at volume 15. The 1 W speaker is loud at full scale; the
// volume steps go up as a square, so the low ones stay usable.
#define PEAK_AT_MAX      16000

static SemaphoreHandle_t s_lock;
static esp_timer_handle_t s_timer;
static i2s_chan_handle_t s_tx;
static bool s_powered;   // codec supply on and its registers written
static bool s_playing;
static bool s_muted;

// ---- the bus ----------------------------------------------------------------

static bool bus_wr(uint8_t addr, uint8_t reg, uint8_t value)
{
    for (int i = 0; i < 3; i++) {
        if (!lgfx::i2c::writeRegister8(STOPWATCH_I2C_PORT, addr, reg, value, 0,
                                       STOPWATCH_I2C_FREQ).has_error()) return true;
    }
    return false;
}

static bool bus_bits(uint8_t reg, uint8_t bits, bool on)
{
    for (int i = 0; i < 3; i++) {
        auto r = on ? lgfx::i2c::bitOn(STOPWATCH_I2C_PORT, STOPWATCH_IOE1, reg, bits, STOPWATCH_I2C_FREQ)
                    : lgfx::i2c::bitOff(STOPWATCH_I2C_PORT, STOPWATCH_IOE1, reg, bits, STOPWATCH_I2C_FREQ);
        if (!r.has_error()) return true;
    }
    return false;
}

// M5Unified's StopWatch speaker list, at 0 dB: master clock from BCLK x8
// (BCLK is 32 fs, so 256 fs), analog and DAC up, output to the driver, the
// equalizer bypassed.
static bool codec_dac_on(void)
{
    static const uint8_t regs[][2] = {
        { 0x00, 0x80 }, { 0x01, 0xB5 }, { 0x02, 0x18 }, { 0x0D, 0x01 },
        { 0x12, 0x00 }, { 0x13, 0x10 }, { 0x32, 0xBF }, { 0x37, 0x08 },
    };
    bool ok = true;
    for (size_t i = 0; i < sizeof(regs) / sizeof(regs[0]); i++) {
        ok &= bus_wr(ES8311_ADDR, regs[i][0], regs[i][1]);
    }
    return ok;
}

// ---- I2S ----------------------------------------------------------------------

static void i2s_stop(void)
{
    if (!s_tx) return;
    i2s_channel_disable(s_tx);
    i2s_del_channel(s_tx);
    s_tx = NULL;
}

// One sine of `periods` cycles over the ring, so the ring loops seamlessly.
static bool i2s_start(int freq, int volume)
{
    i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    cc.dma_desc_num = DMA_DESC_NUM;
    cc.dma_frame_num = DMA_FRAME_NUM;
    cc.auto_clear = false;
    if (i2s_new_channel(&cc, &s_tx, NULL) != ESP_OK) {
        s_tx = NULL;
        return false;
    }
    i2s_std_config_t sc = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(SAMPLE_RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = FMRB_PIN_I2S_MCLK,
            .bclk = FMRB_PIN_I2S_SCLK,
            .ws = FMRB_PIN_I2S_LRCK,
            .dout = FMRB_PIN_I2S_DOUT,
            .din = I2S_GPIO_UNUSED,
            .invert_flags = { false, false, false },
        },
    };
    if (i2s_channel_init_std_mode(s_tx, &sc) != ESP_OK) {
        i2s_del_channel(s_tx);
        s_tx = NULL;
        return false;
    }

    int periods = (int)lroundf((float)freq * RING_FRAMES / SAMPLE_RATE);
    if (periods < 1) periods = 1;
    if (periods > RING_FRAMES / 4) periods = RING_FRAMES / 4;
    float peak = (float)PEAK_AT_MAX * volume * volume / (15.0f * 15.0f);
    const float step = 2.0f * (float)M_PI * periods / RING_FRAMES;

    int16_t chunk[2 * 50];
    int n = 0;
    while (n < RING_FRAMES) {
        int k = 0;
        for (; k < 50 && n < RING_FRAMES; k++, n++) {
            int16_t v = (int16_t)lroundf(peak * sinf(step * n));
            chunk[2 * k] = v;
            chunk[2 * k + 1] = v;
        }
        size_t loaded = 0;
        i2s_channel_preload_data(s_tx, chunk, (size_t)k * 4, &loaded);
    }
    if (i2s_channel_enable(s_tx) != ESP_OK) {
        i2s_stop();
        return false;
    }
    return true;
}

// ---- the tone -----------------------------------------------------------------

static void timer_arm(int ms)
{
    esp_timer_stop(s_timer);
    esp_timer_start_once(s_timer, (uint64_t)ms * 1000);
}

// s_lock held. The amplifier first, so the speaker hears no edge.
static void tone_off_locked(void)
{
    if (!s_playing) return;
    if (display_local_i2c_lock()) {
        bus_bits(SW_IOE1_REG_OUT_H, IOE1_IO10_PA, false);
        bus_wr(ES8311_ADDR, 0x12, 0x02);   // DAC power-down
        display_local_i2c_unlock();
    }
    i2s_stop();
    s_playing = false;
    timer_arm(IDLE_OFF_MS);
}

static void tone_on_locked(int freq, int volume)
{
    tone_off_locked();
    if (s_muted || volume <= 0 || freq < 20) return;
    if (volume > 15) volume = 15;
    if (freq > 16000) freq = 16000;
    if (!display_local_i2c_lock()) {
        FMRB_LOGW(TAG, "beep: I2C busy");
        return;
    }
    bool ok = true;
    if (!s_powered) {
        ok = bus_bits(SW_IOE1_REG_OUT_L, IOE1_IO3_CODEC, true);
        vTaskDelay(pdMS_TO_TICKS(10));
        FMRB_LOGI(TAG, "codec power on%s", ok ? "" : " FAILED");
    }
    bool started = ok && i2s_start(freq, volume);
    if (started) {
        ok = codec_dac_on();
        ok &= bus_bits(SW_IOE1_REG_OUT_H, IOE1_IO10_PA, true);
    }
    display_local_i2c_unlock();
    s_powered = true;
    if (!started) {
        FMRB_LOGW(TAG, "beep %d Hz: I2S did not start", freq);
        timer_arm(IDLE_OFF_MS);
        return;
    }
    if (!ok) FMRB_LOGW(TAG, "beep %d Hz: a codec or amplifier write failed", freq);
    s_playing = true;
    timer_arm(MAX_TONE_MS);
}

// esp_timer task: a tone held too long ends; an idle codec loses its supply.
static void timer_cb(void *arg)
{
    (void)arg;
    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(500)) != pdTRUE) return;
    if (s_playing) {
        FMRB_LOGW(TAG, "beep longer than %d ms: stopped", MAX_TONE_MS);
        tone_off_locked();
    } else if (s_powered && display_local_i2c_lock()) {
        bus_bits(SW_IOE1_REG_OUT_L, IOE1_IO3_CODEC, false);
        display_local_i2c_unlock();
        s_powered = false;
        FMRB_LOGI(TAG, "codec power off");
    }
    xSemaphoreGive(s_lock);
}

// ---- audio_backend.h ------------------------------------------------------------

static fmrb_err_t sw_init(void)
{
    s_lock = xSemaphoreCreateMutex();
    if (!s_lock) return FMRB_ERR_NO_MEMORY;
    const esp_timer_create_args_t ta = {
        .callback = timer_cb,
        .arg = NULL,
        .dispatch_method = ESP_TIMER_TASK,
        .name = "beep",
        .skip_unhandled_events = true,
    };
    if (esp_timer_create(&ta, &s_timer) != ESP_OK) return FMRB_ERR_NO_MEMORY;
    return FMRB_OK;
}

static bool sw_ready(void) { return s_lock != NULL; }

static void sw_write(const int16_t *samples, int len, int channels)
{
    (void)samples;
    (void)len;
    (void)channels;
}

static const audio_backend_t s_backend = {
    .name  = "stopwatch-beep",
    .init  = sw_init,
    .ready = sw_ready,
    .write = sw_write,
};

const audio_backend_t *audio_backend(void) { return &s_backend; }

fmrb_err_t audio_p4_task_init(void) { return FMRB_OK; }

int audio_p4_process_command(const uint8_t *data, size_t size)
{
    if (!data || size == 0 || !s_lock) return -1;
    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(500)) != pdTRUE) return -1;
    int ret = 0;
    switch (data[0]) {
    case FMRB_AUDIO_CMD_NOTE_ON:
        if (size >= sizeof(fmrb_audio_note_on_cmd_t)) {
            fmrb_audio_note_on_cmd_t cmd;
            memcpy(&cmd, data, sizeof(cmd));
            tone_on_locked(cmd.freq, cmd.volume);
        } else {
            ret = -1;
        }
        break;
    case FMRB_AUDIO_CMD_NOTE_OFF:
    case FMRB_AUDIO_CMD_STOP:
        tone_off_locked();
        break;
    case FMRB_AUDIO_CMD_SET_OUTPUT:
        if (size >= sizeof(fmrb_audio_output_cmd_t)) {
            fmrb_audio_output_cmd_t cmd;
            memcpy(&cmd, data, sizeof(cmd));
            s_muted = cmd.muted != 0;
            if (s_muted) tone_off_locked();
        }
        break;
    default:
        break;   // no APU, no WAV: accepted and dropped
    }
    xSemaphoreGive(s_lock);
    return ret;
}

size_t audio_p4_nsf_status(uint8_t *out, size_t out_size)
{
    (void)out;
    (void)out_size;
    return 0;
}

bool audio_p4_mic_available(void) { return false; }

int audio_p4_mic_sample_rate(void) { return 0; }

fmrb_err_t audio_p4_mic_enable(bool on)
{
    (void)on;
    return FMRB_ERR_NOT_SUPPORTED;
}

int audio_p4_mic_read(int16_t *dst, int max_samples, int timeout_ms)
{
    (void)dst;
    (void)max_samples;
    (void)timeout_ms;
    return -1;
}
