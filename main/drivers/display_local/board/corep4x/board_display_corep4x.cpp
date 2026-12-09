// The board display interface (board/board_display.h) for the M5Stack
// CoreP4X.
//
// configure() powers the panel and the touch panel through the M5PM1 and the
// M5IOE1 and attaches the ST7102 480x480 DSI panel with its CST3530 touch
// (lgfx_corep4x.hpp). The panel is square and shown 1:1, so the screen is
// 480x480 (doc/corep4x). The internal I2C bus is LovyanGFX's (touch and
// expander), so every other transaction -- the codec, the RTC, mruby apps --
// goes through lgfx's I2C helpers under the display's I2C lock, as on the
// Tab5.

#include "board_display.h"
#include "lgfx_corep4x.hpp"

#include "fmrb_log.h"

static const char *TAG = "display_local";

static LGFX_CoreP4X g_lcd;

lgfx::LGFX_Device *board_display_lcd(void) { return &g_lcd; }

bool board_display_configure(void) {
    FMRB_LOGI(TAG, "CoreP4X display: M5IOE1 power-up, ST7102 480x480");
    return g_lcd.configure();
}

// Square and shown as it is: no rotation beyond the panel's own
// offset_rotation (it is mounted upside down; lgfx_corep4x.hpp).
void board_display_after_init(void) {
    FMRB_LOGI(TAG, "CoreP4X panel %dx%d", (int)g_lcd.width(), (int)g_lcd.height());
}

// The codec is configured (audio_p4_hw.c): the speaker amplifier can go on
// without amplifying the codec's own power-on transient. Still in the init
// window (the touch task has not started polling).
void board_display_after_audio(void) {
    LGFX_CoreP4X::speaker_amp(true);
    FMRB_LOGI(TAG, "CoreP4X speaker amplifier on (M5IOE1 pin 3)");
}

void *board_display_panel_framebuffer(void) { return g_lcd.getFrameBuffer(); }

// ============================================================
// I2C primitives: LovyanGFX drives the controller at register level (the
// touch panel, the expander), so every transaction goes through lgfx's I2C
// helpers.
// ============================================================

fmrb_err_t board_display_i2c_write(uint8_t addr, const uint8_t *data,
                                   size_t len, uint32_t freq) {
    auto res = lgfx::i2c::transactionWrite(COREP4X_I2C_PORT, addr, data,
                                           (uint8_t)len, freq);
    return res.has_error() ? FMRB_ERR_FAILED : FMRB_OK;
}

fmrb_err_t board_display_i2c_read(uint8_t addr, uint8_t *data,
                                  size_t len, uint32_t freq) {
    auto res = lgfx::i2c::transactionRead(COREP4X_I2C_PORT, addr, data,
                                          (uint8_t)len, freq);
    return res.has_error() ? FMRB_ERR_FAILED : FMRB_OK;
}

fmrb_err_t board_display_i2c_write_reg8(uint8_t addr, uint8_t reg,
                                        uint8_t value, uint32_t freq) {
    auto res = lgfx::i2c::writeRegister8(COREP4X_I2C_PORT, addr, reg, value,
                                         0, freq);
    return res.has_error() ? FMRB_ERR_FAILED : FMRB_OK;
}

// No headphone jack on this board.
void board_display_poll_headphone(void) {}
