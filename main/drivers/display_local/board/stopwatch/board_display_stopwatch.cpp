// The board display interface (board/board_display.h) for the M5Stack
// StopWatch.
//
// configure() sets the M5PM1 and the M5IOE1 up, powers and resets the panel
// and attaches the CO5300 (lgfx_stopwatch.hpp). After init() the device
// draws through LovyanGFX's PSRAM frame buffer (the panel cannot take a
// direct push, see there). The panel is square; there is no rotation. The system I2C bus is
// driven through lgfx's I2C helpers, so every other transaction on it goes
// through them under the display's I2C lock, as on the StickS3.

#include "board_display.h"
#include "lgfx_stopwatch.hpp"

#include "fmrb_log.h"

static const char *TAG = "display_local";

// The brightness at boot, before an app sets its own (0-255). An AMOLED
// burns in: low by default.
#define STOPWATCH_BOOT_BRIGHTNESS 96

static LGFX_StopWatch g_lcd;

lgfx::LGFX_Device *board_display_lcd(void) { return &g_lcd; }

bool board_display_configure(void) {
    FMRB_LOGI(TAG, "StopWatch display: M5PM1 and M5IOE1 power-up, CO5300 panel");
    return g_lcd.configure();
}

void board_display_after_init(void) {
    bool fb = g_lcd.attach_framebuffer();
    g_lcd.setRotation(0);
    g_lcd.setBrightness(STOPWATCH_BOOT_BRIGHTNESS);
    if (fb) {
        FMRB_LOGI(TAG, "StopWatch panel %dx%d, PSRAM frame buffer", (int)g_lcd.width(), (int)g_lcd.height());
    } else {
        FMRB_LOGE(TAG, "StopWatch panel %dx%d: NO frame buffer (out of PSRAM)", (int)g_lcd.width(), (int)g_lcd.height());
    }
}

void board_display_after_audio(void) {}

// The frame buffer is LovyanGFX's, reached through the device: no PPA here.
void *board_display_panel_framebuffer(void) { return NULL; }

fmrb_err_t board_display_i2c_write(uint8_t addr, const uint8_t *data,
                                   size_t len, uint32_t freq) {
    auto res = lgfx::i2c::transactionWrite(STOPWATCH_I2C_PORT, addr, data,
                                           (uint8_t)len, freq);
    return res.has_error() ? FMRB_ERR_FAILED : FMRB_OK;
}

fmrb_err_t board_display_i2c_read(uint8_t addr, uint8_t *data,
                                  size_t len, uint32_t freq) {
    auto res = lgfx::i2c::transactionRead(STOPWATCH_I2C_PORT, addr, data,
                                          (uint8_t)len, freq);
    return res.has_error() ? FMRB_ERR_FAILED : FMRB_OK;
}

fmrb_err_t board_display_i2c_write_reg8(uint8_t addr, uint8_t reg,
                                        uint8_t value, uint32_t freq) {
    auto res = lgfx::i2c::writeRegister8(STOPWATCH_I2C_PORT, addr, reg, value,
                                         0, freq);
    return res.has_error() ? FMRB_ERR_FAILED : FMRB_OK;
}

// No headphone jack (the codec is audio_stopwatch.cpp's).
void board_display_poll_headphone(void) {}
