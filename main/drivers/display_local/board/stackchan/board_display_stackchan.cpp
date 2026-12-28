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

// No headphone jack; the speaker is not driven yet.
void board_display_poll_headphone(void) {}
