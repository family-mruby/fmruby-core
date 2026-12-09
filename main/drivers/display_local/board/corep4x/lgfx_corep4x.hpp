// LovyanGFX device for the M5Stack CoreP4X: the 2.64" 480x480 MIPI-DSI panel
// (ST7102, 2 lanes), the CST3530 touch panel, and the power chores that come
// before them.
//
// As with LGFX_Tab5, the LovyanGFX classes are configured here directly
// rather than through M5GFX's board autodetect. Every value follows M5GFX's
// CoreP4X bring-up (managed_components/m5stack__m5gfx/src/M5GFX.cpp,
// board_M5CoreP4X) and M5Stack's pin tables (doc/corep4x/report/c0.md):
//
//   Internal I2C bus  SDA G11 / SCL G9, I2C_NUM_1 (LovyanGFX's own driver).
//   M5PM1 (0x6E)      power manager: I2C idle sleep and watchdog off (both
//                     survive a reset of the P4 on battery), PWR_CFG bit 3 on.
//   M5IOE1 (0x4F)     IO expander: pin 1 the codecs' supply, pin 2 the
//                     USB-A host's 5V, pin 3 the speaker amplifier, pin 4
//                     the USB-C host's 5V, pin 6 the charger's status
//                     (input, low = charging), pin 8 touch reset, pin 9
//                     backlight (its PWM), pin 10 LCD power, pin 11 LCD
//                     reset, pin 12 the L3B rail (M-Bus, microSD, IMU, IR,
//                     Ethernet), pin 13 the microSD card detect (input).
//   DSI               2 lanes at 600 Mbps, LDO channel 3 at 2500 mV, DPI
//                     24 MHz, hsync 40/2/40, vsync 8/4/200.
//   Panel             480x480, mounted upside down: offset_rotation 2. The
//                     PPA writes the frame buffer itself and turns the picture
//                     by 180 degrees to match (board_display_conf.h).
//   Touch             CST3530, INT G1, the same 180 degree turn.
#pragma once

#include <M5GFX.h>  // LovyanGFX library headers (the M5GFX device object is not used)
#include <lgfx/v1/platforms/esp32p4/Bus_DSI.hpp>
#include <lgfx/v1/platforms/esp32p4/Panel_ST7102.hpp>
#include <lgfx/v1/touch/Touch_CSTxxx.hpp>

#include "fmrb_log.h"
#include "fmrb_pin_assign.h"

#include "dpi_fb_align.hpp"

#define COREP4X_I2C_PORT  I2C_NUM_1
#define COREP4X_PM1       0x6E
#define COREP4X_IOE1      0x4F
#define COREP4X_I2C_FREQ  100000

// M5PM1 registers (M5Unified's M5PM1_Class, as in lgfx_sticks3.hpp).
#define COREP4X_PM1_REG_DEVICE_ID 0x00
#define COREP4X_PM1_REG_PWR_SRC   0x04   // bits 2:0, which supply is present
#define COREP4X_PM1_REG_PWR_CFG   0x06
#define COREP4X_PM1_REG_I2C_CFG   0x09
#define COREP4X_PM1_REG_WDT_CNT   0x0A
#define COREP4X_PM1_REG_VBAT_L    0x22   // mV, little endian
#define COREP4X_PM1_REG_VIN_L     0x24   // mV, little endian

// M5IOE1 registers, as M5GFX writes them: a register pair per function, the
// first for pins 1-8, the second for pins 9-16.
#define COREP4X_IOE1_REG_MODE_L   0x03   // 1 = output
#define COREP4X_IOE1_REG_MODE_H   0x04
#define COREP4X_IOE1_REG_OUT_L    0x05
#define COREP4X_IOE1_REG_OUT_H    0x06
#define COREP4X_IOE1_REG_IN_L     0x07
#define COREP4X_IOE1_REG_IN_H     0x08
#define COREP4X_IOE1_REG_DRV_L    0x13   // 1 = open drain
#define COREP4X_IOE1_REG_DRV_H    0x14
#define COREP4X_IOE1_REG_PWM_DUTY 0x1B   // the backlight's channel: duty lo, 0x80 | duty hi
#define COREP4X_IOE1_REG_I2C_CFG  0x23
#define COREP4X_IOE1_REG_PWM_FREQ 0x25   // Hz, little endian

#define COREP4X_IOE1_AUDIO_PWR_L  (1u << 0)  // pin 1
#define COREP4X_IOE1_USBA_5V_L    (1u << 1)  // pin 2
#define COREP4X_IOE1_SPK_AMP_L    (1u << 2)  // pin 3
#define COREP4X_IOE1_USBC_5V_L    (1u << 3)  // pin 4
#define COREP4X_IOE1_CHARGING_L   (1u << 5)  // pin 6, low = charging
#define COREP4X_IOE1_TOUCH_RST_L  (1u << 7)  // pin 8
#define COREP4X_IOE1_DISPLAY_H    0x07u      // pins 9 (backlight), 10 (LCD power), 11 (LCD reset)
#define COREP4X_IOE1_BACKLIGHT_H  (1u << 0)  // pin 9
#define COREP4X_IOE1_L3B_H        (1u << 3)  // pin 12
#define COREP4X_IOE1_SD_DETECT_H  (1u << 4)  // pin 13
// The outputs power_up() drives on the low register: the touch reset, the
// codecs' supply and the USB-A host's 5V high; the amplifier low (it is turned
// on once the codec is configured, board_display_corep4x.cpp); the USB-C
// host's 5V low. The USB-C host port is the P4's full-speed controller
// (GPIO24/25), and the IDF v5.5 USB host stack drives one root port only: the
// high-speed one behind the USB-A socket, as on the Tab5. So the USB-C host
// port gets no power and nothing would answer a device on it.
#define COREP4X_IOE1_OUTS_L       (COREP4X_IOE1_TOUCH_RST_L | COREP4X_IOE1_AUDIO_PWR_L | \
                                   COREP4X_IOE1_USBA_5V_L | COREP4X_IOE1_SPK_AMP_L | \
                                   COREP4X_IOE1_USBC_5V_L)
#define COREP4X_IOE1_HIGH_L       (COREP4X_IOE1_TOUCH_RST_L | COREP4X_IOE1_AUDIO_PWR_L | \
                                   COREP4X_IOE1_USBA_5V_L)

// The panel's frame buffer, placed on a page boundary as on the other P4
// boards (dpi_fb_align.hpp). Panel_DSI is RGB565: 2 bytes a pixel.
class CoreP4XPanel : public lgfx::Panel_ST7102
{
public:
    bool init(bool use_reset) override
    {
        static const char *TAG = "corep4x_panel";
        const auto &cfg = this->config();
        const size_t fb_pad = dpi_fb_align_next((size_t)cfg.panel_width * cfg.panel_height * 2, TAG);

        if (!lgfx::Panel_ST7102::init(use_reset)) return false;

        void *fb = this->config_detail().buffer;
        FMRB_LOGI(TAG, "DSI %dx%d up, RGB565 fb @%p (%s, pad %u)",
                  (int)cfg.panel_width, (int)cfg.panel_height, fb,
                  dpi_fb_is_aligned(fb) ? "aligned" : "UNALIGNED",
                  (unsigned)fb_pad);
        return true;
    }
};

// The backlight: the M5IOE1's PWM on its pin 9, 1 kHz.
class CoreP4XLight : public lgfx::ILight
{
public:
    bool init(uint8_t brightness) override
    {
        static constexpr uint16_t freq = 1000;
        const uint8_t freq_data[] = { COREP4X_IOE1_REG_PWM_FREQ,
                                      (uint8_t)freq, (uint8_t)(freq >> 8) };
        lgfx::i2c::transactionWrite(COREP4X_I2C_PORT, COREP4X_IOE1, freq_data,
                                    sizeof(freq_data), COREP4X_I2C_FREQ);
        lgfx::i2c::bitOn(COREP4X_I2C_PORT, COREP4X_IOE1, COREP4X_IOE1_REG_OUT_H,
                         COREP4X_IOE1_BACKLIGHT_H, COREP4X_I2C_FREQ);
        setBrightness(brightness);
        return true;
    }

    void setBrightness(uint8_t brightness) override
    {
        // 8 bits stretched to the expander's 12.
        const uint16_t duty = (uint16_t)((brightness << 4) | (brightness >> 4));
        const uint8_t duty_data[] = { COREP4X_IOE1_REG_PWM_DUTY, (uint8_t)duty,
                                      (uint8_t)(0x80 | (duty >> 8)) };
        lgfx::i2c::transactionWrite(COREP4X_I2C_PORT, COREP4X_IOE1, duty_data,
                                    sizeof(duty_data), COREP4X_I2C_FREQ);
    }
};

class LGFX_CoreP4X : public lgfx::LGFX_Device
{
public:
    // Power the panel and touch through the M5PM1 and the M5IOE1, then attach
    // the DSI bus, the panel, the touch panel and the backlight. false when
    // the expander did not answer: the panel's power is then unknown and
    // init() must not be called.
    bool configure(void)
    {
        static const char *TAG = "lgfx_corep4x";
        lgfx::i2c::init(COREP4X_I2C_PORT, FMRB_PIN_I2C1_SDA, FMRB_PIN_I2C1_SCL);
        if (!power_up(TAG)) return false;

        {
            auto cfg = _bus.config();
            cfg.bus_id         = 0;
            cfg.lane_num       = 2;
            cfg.lane_mbps      = 600;
            cfg.ldo_chan_id    = 3;
            cfg.ldo_voltage_mv = 2500;
            _bus.config(cfg);
        }
        {
            auto det = _panel.config_detail();
            det.dpi_freq_mhz      = 24;
            det.hsync_back_porch  = 40;
            det.hsync_pulse_width = 2;
            det.hsync_front_porch = 40;
            det.vsync_back_porch  = 8;
            det.vsync_pulse_width = 4;
            det.vsync_front_porch = 200;
            _panel.config_detail(det);

            auto cfg = _panel.config();
            cfg.memory_width    = 480;
            cfg.memory_height   = 480;
            cfg.panel_width     = 480;
            cfg.panel_height    = 480;
            cfg.offset_x        = 0;
            cfg.offset_y        = 0;
            cfg.offset_rotation = 2;
            cfg.readable        = false;
            cfg.rgb_order       = true;
            cfg.bus_shared      = false;
            cfg.pin_cs          = -1;
            cfg.pin_rst         = -1;
            _panel.config(cfg);
        }
        _panel.setBus(&_bus);
        {
            auto cfg = _touch.config();
            cfg.pin_rst    = -1;  // M5IOE1 pin 8, released in power_up()
            cfg.pin_sda    = FMRB_PIN_TOUCH_I2C_SDA;
            cfg.pin_scl    = FMRB_PIN_TOUCH_I2C_SCL;
            cfg.pin_int    = FMRB_PIN_TOUCH_INT;
            cfg.freq       = 400000;
            cfg.x_min      = 0;
            cfg.x_max      = 479;
            cfg.y_min      = 0;
            cfg.y_max      = 479;
            cfg.i2c_port   = COREP4X_I2C_PORT;
            cfg.bus_shared = false;
            cfg.offset_rotation = 2;
            _touch.config(cfg);
            _panel.setTouch(&_touch);
        }
        _panel.setLight(&_light);
        setPanel(&_panel);
        FMRB_LOGI(TAG, "ST7102 480x480 + CST3530 attached");
        return true;
    }

    // The speaker amplifier (AW8737A) on or off: the M5IOE1's pin 3. Called
    // once the codec is configured, so the codec's own power-on transient is
    // not amplified. Caller holds the I2C lock or is in the init window.
    static void speaker_amp(bool on)
    {
        if (on) {
            lgfx::i2c::bitOn(COREP4X_I2C_PORT, COREP4X_IOE1, COREP4X_IOE1_REG_OUT_L,
                             COREP4X_IOE1_SPK_AMP_L, COREP4X_I2C_FREQ);
        } else {
            lgfx::i2c::bitOff(COREP4X_I2C_PORT, COREP4X_IOE1, COREP4X_IOE1_REG_OUT_L,
                              COREP4X_IOE1_SPK_AMP_L, COREP4X_I2C_FREQ);
        }
    }

    // Direct pointer to the esp_lcd DPI frame buffer (RGB565, 480x480, row
    // stride 960 bytes). Valid after init(). The PPA writes the finished
    // frame straight into it (display_backend_ppa.cpp).
    void *getFrameBuffer(void) { return _panel.config_detail().buffer; }

private:
    lgfx::Bus_DSI       _bus;
    CoreP4XPanel        _panel;
    lgfx::Touch_CST3530 _touch;
    CoreP4XLight        _light;

    // One line on the power state, so a boot log tells whether the board runs
    // from USB or the battery, and whether a microSD card is in the slot.
    static void log_power(const char *TAG)
    {
        uint8_t src = 0, cfg = 0, vb[2] = {0, 0}, vi[2] = {0, 0}, in_l = 0, in_h = 0;
        lgfx::i2c::readRegister(COREP4X_I2C_PORT, COREP4X_PM1, COREP4X_PM1_REG_PWR_SRC, &src, 1, COREP4X_I2C_FREQ);
        lgfx::i2c::readRegister(COREP4X_I2C_PORT, COREP4X_PM1, COREP4X_PM1_REG_PWR_CFG, &cfg, 1, COREP4X_I2C_FREQ);
        lgfx::i2c::readRegister(COREP4X_I2C_PORT, COREP4X_PM1, COREP4X_PM1_REG_VBAT_L, vb, 2, COREP4X_I2C_FREQ);
        lgfx::i2c::readRegister(COREP4X_I2C_PORT, COREP4X_PM1, COREP4X_PM1_REG_VIN_L, vi, 2, COREP4X_I2C_FREQ);
        lgfx::i2c::readRegister(COREP4X_I2C_PORT, COREP4X_IOE1, COREP4X_IOE1_REG_IN_L, &in_l, 1, COREP4X_I2C_FREQ);
        lgfx::i2c::readRegister(COREP4X_I2C_PORT, COREP4X_IOE1, COREP4X_IOE1_REG_IN_H, &in_h, 1, COREP4X_I2C_FREQ);
        FMRB_LOGI(TAG, "M5PM1 power: src=0x%02x cfg=0x%02x vbat=%u mV vin=%u mV, "
                  "M5IOE1 in=0x%02x%02x (charging=%d, sd detect=%d)",
                  src, cfg, (unsigned)(vb[0] | (vb[1] << 8)), (unsigned)(vi[0] | (vi[1] << 8)),
                  in_h, in_l, (in_l & COREP4X_IOE1_CHARGING_L) ? 0 : 1,
                  (in_h & COREP4X_IOE1_SD_DETECT_H) ? 1 : 0);
    }

    static bool power_up(const char *TAG)
    {
        uint16_t pm1_id = 0;
        auto r = lgfx::i2c::readRegister(COREP4X_I2C_PORT, COREP4X_PM1, COREP4X_PM1_REG_DEVICE_ID,
                                         (uint8_t *)&pm1_id, sizeof(pm1_id), COREP4X_I2C_FREQ);
        if (r.has_error()) {
            // Not fatal for the panel (the M5IOE1 switches it), but worth a
            // line: the watchdog below could not be turned off.
            FMRB_LOGW(TAG, "M5PM1 (0x%02x) did not answer", COREP4X_PM1);
        } else {
            FMRB_LOGI(TAG, "M5PM1 id 0x%04x", pm1_id);
            // Before anything else: a sleeping PM1 interface drops transfers,
            // and its watchdog would cut the power of a firmware that does
            // not feed it.
            lgfx::i2c::writeRegister8(COREP4X_I2C_PORT, COREP4X_PM1, COREP4X_PM1_REG_I2C_CFG,
                                      0x00, 0, COREP4X_I2C_FREQ);
            lgfx::i2c::writeRegister8(COREP4X_I2C_PORT, COREP4X_PM1, COREP4X_PM1_REG_WDT_CNT,
                                      0x00, 0, COREP4X_I2C_FREQ);
            lgfx::i2c::bitOn(COREP4X_I2C_PORT, COREP4X_PM1, COREP4X_PM1_REG_PWR_CFG,
                             1u << 3, COREP4X_I2C_FREQ);
        }

        uint16_t ioe1_id = 0;
        r = lgfx::i2c::readRegister(COREP4X_I2C_PORT, COREP4X_IOE1, 0x00,
                                    (uint8_t *)&ioe1_id, sizeof(ioe1_id), COREP4X_I2C_FREQ);
        if (r.has_error()) {
            FMRB_LOGE(TAG, "M5IOE1 (0x%02x) did not answer: no panel", COREP4X_IOE1);
            return false;
        }
        FMRB_LOGI(TAG, "M5IOE1 uid 0x%04x", ioe1_id);

        const uint8_t port = COREP4X_I2C_PORT;
        const uint8_t a = COREP4X_IOE1;
        const uint32_t f = COREP4X_I2C_FREQ;
        // The expander's I2C idle sleep off, then as push-pull outputs: on
        // the low register the touch reset, the codecs' supply and the USB-A
        // 5V high, the amplifier and the USB-C host's 5V low; on the high one
        // the display's three pins and the L3B rail (microSD, IMU) high.
        // The amplifier goes on after the codec (speaker_amp). The USB host
        // stack is already installed by now (boot.c); a device on the USB-A
        // port is seen when its 5V comes up here.
        lgfx::i2c::writeRegister8(port, a, COREP4X_IOE1_REG_I2C_CFG, 0x00, 0, f);
        lgfx::i2c::bitOff(port, a, COREP4X_IOE1_REG_OUT_L,
                          COREP4X_IOE1_SPK_AMP_L | COREP4X_IOE1_USBC_5V_L, f);
        lgfx::i2c::bitOff(port, a, COREP4X_IOE1_REG_DRV_L, COREP4X_IOE1_OUTS_L, f);
        lgfx::i2c::bitOff(port, a, COREP4X_IOE1_REG_DRV_H, COREP4X_IOE1_DISPLAY_H, f);
        lgfx::i2c::bitOff(port, a, COREP4X_IOE1_REG_DRV_H, COREP4X_IOE1_L3B_H, f);
        lgfx::i2c::bitOn(port, a, COREP4X_IOE1_REG_MODE_L, COREP4X_IOE1_OUTS_L, f);
        lgfx::i2c::bitOn(port, a, COREP4X_IOE1_REG_MODE_H, COREP4X_IOE1_DISPLAY_H, f);
        lgfx::i2c::bitOn(port, a, COREP4X_IOE1_REG_MODE_H, COREP4X_IOE1_L3B_H, f);
        lgfx::i2c::bitOn(port, a, COREP4X_IOE1_REG_OUT_L, COREP4X_IOE1_HIGH_L, f);
        lgfx::i2c::bitOn(port, a, COREP4X_IOE1_REG_OUT_H, COREP4X_IOE1_DISPLAY_H, f);
        lgfx::i2c::bitOn(port, a, COREP4X_IOE1_REG_OUT_H, COREP4X_IOE1_L3B_H, f);
        log_power(TAG);

        // Backlight dark until the panel is up (CoreP4XLight sets it then).
        static constexpr uint16_t freq = 1000;
        const uint8_t freq_data[] = { COREP4X_IOE1_REG_PWM_FREQ,
                                      (uint8_t)freq, (uint8_t)(freq >> 8) };
        const uint8_t duty_data[] = { COREP4X_IOE1_REG_PWM_DUTY, 0x00, 0x80 };
        lgfx::i2c::transactionWrite(port, a, freq_data, sizeof(freq_data), f);
        lgfx::i2c::transactionWrite(port, a, duty_data, sizeof(duty_data), f);
        // The panel's supply settles before the DSI link starts (M5GFX: 150 ms).
        lgfx::delay(150);
        return true;
    }
};
