// The microphones (stackchan_mic.h): an ES7210 on the clocks of the speaker's
// amplifier, so nothing plays meanwhile (stackchan_sound_hold), and the
// amplifier stays in its reset.
//
// How much is amplified is one number: gain_db under [mic] in
// /home/stackchan.toml, read for every recording, SC_EAR_GAIN_DB without it.
//
// The ES7210's registers are M5Unified's (M5Unified.inl,
// _microphone_enabled_cb_cores3; MIT, Copyright (c) M5Stack), but for the gain.

#include "stackchan_mic.h"
#include "stackchan_ear.h"

#include "display_local_task.h"
#include "fmrb_hal_time.h"
#include "fmrb_log.h"
#include "fmrb_pin_assign.h"
#include "fmrb_rtos.h"
#include "fmrb_toml.h"

#include "driver/gpio.h"
#include "driver/i2s_std.h"
#include "esp_heap_caps.h"

#include <inttypes.h>
#include <string.h>

static const char *TAG = "stackchan";

#define OWN_PATH      "/home/stackchan.toml"
#define ES7210_ADDR   0x40
#define ES7210_HZ     400000
#define REG_ID        0x3D     // 0x72
#define REG_MIC1_GAIN 0x43
#define REG_MIC2_GAIN 0x44
#define GAIN_ON       0x10
#define PIECES        10       // of 10 ms, in the ring: 6.4 KB of internal RAM
#define PIECE         (SC_EAR_RATE / 100)
#define SETTLE_PIECES 30       // thrown away: the filters settle
#define READ_WAIT_MS  500

static bool put(uint8_t reg, uint8_t value)
{
    return display_local_i2c_write_reg8(ES7210_ADDR, reg, value, ES7210_HZ) == FMRB_OK;
}

static bool get(uint8_t reg, uint8_t *value)
{
    return display_local_i2c_write(ES7210_ADDR, &reg, 1, ES7210_HZ) == FMRB_OK &&
           display_local_i2c_read(ES7210_ADDR, value, 1, ES7210_HZ) == FMRB_OK;
}

static int gain_db(void)
{
    char err[64];
    bool found = false;
    int db = SC_EAR_GAIN_DB;
    toml_table_t *root = fmrb_toml_load_file_found(OWN_PATH, err, sizeof(err), &found);
    if (!root) return db;
    const toml_table_t *t = toml_table_in(root, "mic");
    if (t) {
        const toml_datum_t d = toml_int_in(t, "gain_db");
        if (d.ok) db = d.u.i < 0 ? 0 : d.u.i > SC_EAR_GAIN_MAX ? SC_EAR_GAIN_MAX : (int)d.u.i;
    }
    toml_free(root);
    return db;
}

// Its clocks must be there already.
static bool mic_on(int gain_code)
{
    static const uint8_t regs[][2] = {
        { 0x00, 0xFF }, { 0x00, 0x41 },                                   // reset, on
        { 0x01, 0x1F }, { 0x06, 0x00 }, { 0x07, 0x20 }, { 0x08, 0x10 },   // clocks off, oversampling, mode
        { 0x09, 0x30 }, { 0x0A, 0x30 },
        { 0x20, 0x0A }, { 0x21, 0x2A }, { 0x22, 0x0A }, { 0x23, 0x2A },   // the high-pass filters
        { 0x02, 0xC1 }, { 0x04, 0x01 }, { 0x05, 0x00 },                   // master clock: 256 a sample
        { 0x11, 0x60 },                                                   // I2S, 16 bits
        { 0x40, 0x42 }, { 0x41, 0x70 }, { 0x42, 0x70 },                   // the analogue side, the bias
        { REG_MIC1_GAIN, GAIN_ON }, { REG_MIC2_GAIN, GAIN_ON }, { 0x45, 0x00 }, { 0x46, 0x00 },
        { 0x47, 0x00 }, { 0x48, 0x00 }, { 0x49, 0x00 }, { 0x4A, 0x00 },
        { 0x4B, 0x00 }, { 0x4C, 0xFF },                                   // microphones 1 and 2 on, 3 and 4 off
        { 0x01, 0x14 },
    };
    for (size_t i = 0; i < sizeof(regs) / sizeof(regs[0]); i++) {
        const uint8_t reg = regs[i][0];
        const bool gain = reg == REG_MIC1_GAIN || reg == REG_MIC2_GAIN;
        if (!put(reg, (uint8_t)(regs[i][1] | (gain ? gain_code : 0)))) return false;
    }
    return true;
}

static bool overran(i2s_chan_handle_t h, i2s_event_data_t *e, void *arg)
{
    (void)h;
    (void)e;
    volatile uint32_t *lost = arg;
    *lost = *lost + 1;
    return false;
}

static i2s_chan_handle_t line_open(volatile uint32_t *lost)
{
    i2s_chan_handle_t rx = NULL;
    i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_1, I2S_ROLE_MASTER);
    cc.dma_desc_num = PIECES;
    cc.dma_frame_num = PIECE;
    if (i2s_new_channel(&cc, NULL, &rx) != ESP_OK) return NULL;
    const i2s_std_config_t sc = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(SC_EAR_RATE),   // master clock: 256 a sample
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = FMRB_PIN_I2S_MCLK,
            .bclk = FMRB_PIN_I2S_SCLK,
            .ws = FMRB_PIN_I2S_LRCK,
            .dout = I2S_GPIO_UNUSED,
            .din = FMRB_PIN_I2S_DIN,
        },
    };
    const i2s_event_callbacks_t cb = { .on_recv_q_ovf = overran };
    if (i2s_channel_init_std_mode(rx, &sc) == ESP_OK &&
        i2s_channel_register_event_callback(rx, &cb, (void *)lost) == ESP_OK && i2s_channel_enable(rx) == ESP_OK) {
        return rx;
    }
    i2s_del_channel(rx);
    return NULL;
}

static const char *listen(i2s_chan_handle_t rx, int seconds, float factor, bool (*go_on)(void), int16_t *out,
                          sc_ear_level_t *level)
{
    int16_t pairs[PIECE * 2];
    for (int i = -SETTLE_PIECES; i < seconds * 100; i++) {
        size_t n = 0;
        if (i2s_channel_read(rx, pairs, sizeof(pairs), &n, READ_WAIT_MS) != ESP_OK || n != sizeof(pairs)) {
            return "the microphones send nothing";
        }
        if (i < 0) continue;
        sc_ear_mix(pairs, out + (size_t)i * PIECE, PIECE, factor, level);
        if (i % 10 == 0 && !go_on()) return "the app does not answer: the recording was stopped";
    }
    return NULL;
}

const char *stackchan_mic_record(int seconds, bool (*go_on)(void), uint8_t **wav, size_t *len)
{
    const size_t size = SC_EAR_BYTES(seconds);
    uint8_t *file = heap_caps_malloc(size, MALLOC_CAP_SPIRAM);
    if (!file) return "no memory for the recording";
    float factor;
    const int db = gain_db(), code = sc_ear_gain(db, &factor);
    volatile uint32_t lost = 0;
    sc_ear_level_t level = { 0 };
    const char *why = "the microphones do not answer";
    uint8_t id = 0;
    uint32_t took = 0, room = 0;
    i2s_chan_handle_t rx = get(REG_ID, &id) ? line_open(&lost) : NULL;
    if (rx) {
        if (mic_on(code)) {
            const uint32_t t0 = (uint32_t)fmrb_hal_time_get_ms();
            lost = 0;
            why = listen(rx, seconds, factor, go_on, (int16_t *)(file + SC_EAR_HEAD), &level);
            took = (uint32_t)fmrb_hal_time_get_ms() - t0;
        }
        room = (uint32_t)heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
        put(0x00, 0xFF);                      // its reset
        i2s_channel_disable(rx);
        i2s_del_channel(rx);
        gpio_reset_pin(FMRB_PIN_I2S_MCLK);    // the boot pin: an input again
    }
    if (why) {
        FMRB_LOGE(TAG, "mic: %s (id %02x)", why, id);
        heap_caps_free(file);
        return why;
    }
    sc_ear_wav(file, (uint32_t)(seconds * SC_EAR_RATE));
    FMRB_LOGI(TAG, "mic: %d s in %" PRIu32 " ms, %" PRIu32 " piece(s) lost, gain %d dB, peak %d dB, mean %d dB, "
              "%" PRIu32 " clipped, internal RAM free %" PRIu32 " B, stack %u B free", seconds, took, lost, db,
              sc_ear_peak_db(&level), sc_ear_rms_db(&level), level.clipped, room,
              (unsigned)fmrb_task_get_stack_high_water_mark(NULL));
    *wav = file;
    *len = size;
    return NULL;
}
