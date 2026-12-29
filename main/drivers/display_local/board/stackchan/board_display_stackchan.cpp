// The board display interface (board/board_display.h) for the M5Stack
// StackChan (K151).
//
// configure() turns the servos' power off, brings the rails up and attaches
// the ILI9342 (lgfx_stackchan.hpp). The panel is used landscape (320x240,
// rotation 1). The system I2C bus is driven through lgfx's I2C helpers, so
// every other transaction on it goes through them under the display's I2C
// lock, as on the StickS3.

#include "board_display.h"
#include "lgfx_stackchan.hpp"

#include "fmrb_log.h"
#include "fmrb_rtos.h"
#include "fmrb_stackchan.h"
#include "stackchan_camera.h"
#include "stackchan_sound.h"

static const char *TAG = "display_local";

static LGFX_StackChan g_lcd;

lgfx::LGFX_Device *board_display_lcd(void) { return &g_lcd; }

bool board_display_configure(void) {
    FMRB_LOGI(TAG, "StackChan display: AXP2101 and AW9523B power-up, ILI9342 panel");
    return g_lcd.configure();
}

// Landscape, the screen upright on the robot's face.
void board_display_after_init(void) {
    g_lcd.setRotation(1);
    FMRB_LOGI(TAG, "StackChan panel %dx%d", (int)g_lcd.width(), (int)g_lcd.height());
}

void board_display_after_audio(void) {}

// An SPI panel keeps its frame in the controller.
void *board_display_panel_framebuffer(void) { return NULL; }

fmrb_err_t board_display_i2c_write(uint8_t addr, const uint8_t *data,
                                   size_t len, uint32_t freq) {
    auto res = lgfx::i2c::transactionWrite(STACKCHAN_I2C_PORT, addr, data,
                                           (uint8_t)len, freq);
    return res.has_error() ? FMRB_ERR_FAILED : FMRB_OK;
}

fmrb_err_t board_display_i2c_read(uint8_t addr, uint8_t *data,
                                  size_t len, uint32_t freq) {
    auto res = lgfx::i2c::transactionRead(STACKCHAN_I2C_PORT, addr, data,
                                          (uint8_t)len, freq);
    return res.has_error() ? FMRB_ERR_FAILED : FMRB_OK;
}

fmrb_err_t board_display_i2c_write_reg8(uint8_t addr, uint8_t reg,
                                        uint8_t value, uint32_t freq) {
    auto res = lgfx::i2c::writeRegister8(STACKCHAN_I2C_PORT, addr, reg, value,
                                         0, freq);
    return res.has_error() ? FMRB_ERR_FAILED : FMRB_OK;
}

// Off is tried three times: it is what stops the head.
extern "C" fmrb_err_t stackchan_servo_power(bool on) {
    bool ok = false;
    for (int i = 0; i < (on ? 1 : 3) && !ok; i++) {
        if (!display_local_i2c_lock()) return FMRB_ERR_INVALID_STATE;
        ok = LGFX_StackChan::servo_power(on);
        display_local_i2c_unlock();
    }
    return ok ? FMRB_OK : FMRB_ERR_FAILED;
}

extern "C" int stackchan_servo_powered(void) {
    if (!display_local_i2c_lock()) return -1;
    const int r = LGFX_StackChan::servo_powered();
    display_local_i2c_unlock();
    return r;
}

extern "C" bool stackchan_py32_read(uint8_t reg, uint8_t *value) {
    static constexpr uint8_t addr = 0x6F;
    static constexpr uint32_t hz = 100000;
    if (!display_local_i2c_lock()) return false;
    const bool ok = board_display_i2c_write(addr, &reg, 1, hz) == FMRB_OK &&
                    board_display_i2c_read(addr, value, 1, hz) == FMRB_OK;
    display_local_i2c_unlock();
    return ok;
}

// The speaker's amplifier. The registers and their order are M5Unified's
// (M5Unified.inl, _speaker_enabled_cb_cores3; MIT, Copyright (c) M5Stack), but
// for the chip being waited for after its reset. Its reset is the AW9523B's
// P0_2; its registers are 16 bits, the high byte first.
static constexpr uint8_t AW88298 = 0x36;
static constexpr uint16_t AW88298_ID = 0x1852;

static bool amp_write(uint8_t reg, uint16_t value) {
    const uint8_t frame[3] = { reg, (uint8_t)(value >> 8), (uint8_t)value };
    return board_display_i2c_write(AW88298, frame, sizeof(frame), STACKCHAN_I2C_FREQ) == FMRB_OK;
}

static bool amp_reset(bool held) {
    constexpr uint8_t reg = 0x02, bit = 1 << 2;
    return !(held ? lgfx::i2c::bitOff(STACKCHAN_I2C_PORT, STACKCHAN_AW9523, reg, bit, STACKCHAN_I2C_FREQ)
                  : lgfx::i2c::bitOn(STACKCHAN_I2C_PORT, STACKCHAN_AW9523, reg, bit, STACKCHAN_I2C_FREQ))
                .has_error();
}

extern "C" bool stackchan_amp_read(uint8_t reg, uint16_t *value) {
    uint8_t v[2];
    if (!display_local_i2c_lock()) return false;
    const bool ok = board_display_i2c_write(AW88298, &reg, 1, STACKCHAN_I2C_FREQ) == FMRB_OK &&
                    board_display_i2c_read(AW88298, v, sizeof(v), STACKCHAN_I2C_FREQ) == FMRB_OK;
    display_local_i2c_unlock();
    if (ok) *value = (uint16_t)(v[0] << 8 | v[1]);
    return ok;
}

extern "C" fmrb_err_t stackchan_amp_on(int rate_code) {
    if (rate_code < 0) return FMRB_ERR_INVALID_PARAM;
    if (!display_local_i2c_lock()) return FMRB_ERR_INVALID_STATE;
    bool ok = amp_reset(false);
    display_local_i2c_unlock();
    uint16_t id = 0;
    for (int i = 0; ok && i < 25 && id != AW88298_ID; i++) {
        fmrb_task_delay_ms(2);
        if (!stackchan_amp_read(0x00, &id)) id = 0;
    }
    if (id != AW88298_ID) return FMRB_ERR_FAILED;
    if (!display_local_i2c_lock()) return FMRB_ERR_INVALID_STATE;
    ok = amp_write(0x61, 0x0673);                             // boost off
    ok = ok && amp_write(0x04, 0x4040);                       // I2S on, powered
    ok = ok && amp_write(0x05, 0x0008);                       // not muted, no limiter
    ok = ok && amp_write(0x06, (uint16_t)(0x14C0 | rate_code));   // 16 bit clocks a side
    ok = ok && amp_write(0x0C, 0x0064);                       // 0 dB: the samples carry the volume
    display_local_i2c_unlock();
    return ok ? FMRB_OK : FMRB_ERR_FAILED;
}

// Tried three times, as the servos' power is. The reset alone silences it.
extern "C" fmrb_err_t stackchan_amp_off(void) {
    bool ok = false;
    for (int i = 0; i < 3 && !ok; i++) {
        if (!display_local_i2c_lock()) return FMRB_ERR_INVALID_STATE;
        amp_write(0x04, 0x4000);                              // I2S off
        ok = amp_reset(true);
        display_local_i2c_unlock();
    }
    return ok ? FMRB_OK : FMRB_ERR_FAILED;
}

// The camera's reset, the AW9523B's P1_0.
extern "C" bool stackchan_camera_reset(bool held) {
    constexpr uint8_t reg = 0x03, bit = 1 << 0;
    if (!display_local_i2c_lock()) return false;
    const bool ok = !(held ? lgfx::i2c::bitOff(STACKCHAN_I2C_PORT, STACKCHAN_AW9523, reg, bit, STACKCHAN_I2C_FREQ)
                           : lgfx::i2c::bitOn(STACKCHAN_I2C_PORT, STACKCHAN_AW9523, reg, bit, STACKCHAN_I2C_FREQ))
                         .has_error();
    display_local_i2c_unlock();
    return ok;
}

// No headphone jack.
void board_display_poll_headphone(void) {}
