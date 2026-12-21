// LovyanGFX device for the M5Stack StopWatch's 1.75" 466x466 round AMOLED
// (CO5300 on quad SPI), and the board's power and expander chores that come
// before it.
//
// As with LGFX_StickS3, the LovyanGFX classes are configured here directly
// from fmrb_pin_assign.h rather than through M5GFX's board autodetect. The
// values and the order are M5GFX 0.2.36's (M5GFX.cpp, board_M5StopWatch and
// Panel_StopWatch) and M5Unified's (Power_Class, board_M5StopWatch).
//
// Power. The M5PM1 (0x6E on the system I2C bus, SDA=G47 / SCL=G48,
// I2C_NUM_1) is always powered and switches the S3's rails itself (power
// button: click on / reset, double click off). The firmware turns off its I2C
// idle sleep and its watchdog (both survive a reset on battery) and sets the
// rails M5GFX sets (PWR_CFG |= 0x17: charge, DCDC 3.3 V, LDO 3.3 V, LED).
//
// The M5IOE1 expander (0x4F) holds the rest:
//   IO1 rear header USB/UART switch (high, as M5GFX leaves it)
//   IO3 codec power (low; audio_stopwatch.cpp raises it for a beep)
//   IO4 touch reset, IO5 panel reset (pulsed low together)
//   IO8 panel power (L3B_EN, high)
//   IO9 vibration motor, PWM channel 1 (0x1B/0x1C duty, 12 bits, bit 7 of
//       the high byte enables it; 0x25/0x26 the shared frequency in Hz).
//       Set up here as an output with the PWM off; apps write the duty.
//   IO10 speaker amplifier (off; on only while a beep sounds)
//
// Panel: CO5300 in a 480x480 memory. M5GFX uses 468x468 from column 6 and
// keeps a PSRAM frame buffer (Panel_AMOLED_Framebuffer) that sends the
// changed range rounded to even coordinates, because the panel garbles a
// window that starts at an odd coordinate. The same here: the device draws
// into that frame buffer after init() (attach_framebuffer()), and its flush
// sends whole rows of the changed range, from an even column and row, each
// copied to an internal DMA buffer first. Pushing straight to the panel
// does not work: Panel_AMOLED drops windows with an odd x or width, sends a
// long push in pieces that each restart at the window's corner (RAMWR), and
// its DMA reads PSRAM without the S3's cache being written back -- a frame
// pushed that way came out as horizontal stripes.
#pragma once

#include <M5GFX.h>  // LovyanGFX library headers (the M5GFX device object is not used)
#include <lgfx/v1/panel/Panel_CO5300.hpp>

#include "fmrb_log.h"
#include "fmrb_pin_assign.h"

#define STOPWATCH_I2C_PORT   I2C_NUM_1
#define STOPWATCH_PM1        0x6E
#define STOPWATCH_IOE1       0x4F
#define STOPWATCH_I2C_FREQ   100000

// M5PM1 registers (M5Unified's M5PM1_Class, as in lgfx_sticks3.hpp).
#define SW_PM1_REG_DEVICE_ID  0x00
#define SW_PM1_REG_PWR_SRC    0x04
#define SW_PM1_REG_PWR_CFG    0x06
#define SW_PM1_REG_I2C_CFG    0x09
#define SW_PM1_REG_WDT_CNT    0x0A
#define SW_PM1_REG_VBAT_L     0x22
#define SW_PM1_REG_VIN_L      0x24

// M5IOE1 registers (M5Unified's M5IOE1_Class): pairs, low byte IO1-IO8,
// high byte IO9-IO14.
#define SW_IOE1_REG_UID_L     0x00
#define SW_IOE1_REG_MODE_L    0x03   // 1 = output
#define SW_IOE1_REG_MODE_H    0x04
#define SW_IOE1_REG_OUT_L     0x05
#define SW_IOE1_REG_OUT_H     0x06
#define SW_IOE1_REG_DRV_L     0x13   // 1 = open drain
#define SW_IOE1_REG_DRV_H     0x14
#define SW_IOE1_REG_PWM1_L    0x1B
#define SW_IOE1_REG_I2C_CFG   0x23
#define SW_IOE1_REG_PWM_FREQ  0x25
#define SW_IOE1_MOTOR_HZ      2000   // M5Unified's motor PWM frequency

class Panel_StopWatchFmrb : public lgfx::Panel_CO5300
{
public:
    Panel_StopWatchFmrb(void)
    {
        _cfg.memory_width  = _cfg.panel_width  = 480;
        _cfg.memory_height = _cfg.panel_height = 480;
    }

    // M5GFX's Panel_StopWatch list: brightness 0xA0 at power-up (the
    // firmware lowers it right after, board_display_after_init()).
    const uint8_t* getInitCommands(uint8_t listno) const override
    {
        static constexpr uint8_t list0[] = {
            0x11, 0 + CMD_INIT_DELAY, 150,   // sleep out
            0xC4, 1, 0x80,
            0x35, 1, 0x80,                   // tearing effect on
            0x44, 2, 0x01, 0xD2,             // tear line 466
            0x53, 1, 0x20,
            0x20, 0,                         // inversion off
            0x36, 1, 0,
            0x51, 1, 0xA0,                   // brightness
            0x29, 0,                         // display on
            0xff, 0xff
        };
        return listno == 0 ? list0 : nullptr;
    }
};

class LGFX_StopWatch : public lgfx::LGFX_Device
{
public:
    // Bring the power manager and the expander into a known state, power and
    // reset the panel and attach it. false when either chip did not answer:
    // init() must not be called then.
    bool configure(void)
    {
        static const char *TAG = "lgfx_stopwatch";

        lgfx::i2c::init(STOPWATCH_I2C_PORT, FMRB_PIN_I2C1_SDA, FMRB_PIN_I2C1_SCL);
        if (!power_up(TAG)) return false;
        if (!expander_up(TAG)) return false;

        auto cfg = _bus.config();
        cfg.spi_host   = SPI2_HOST;
        cfg.spi_mode   = 0;
        cfg.spi_3wire  = true;
        cfg.pin_sclk   = FMRB_PIN_LCD_SPI_SCLK;
        cfg.pin_mosi   = -1;
        cfg.pin_miso   = -1;
        cfg.pin_dc     = -1;
        cfg.pin_io0    = FMRB_PIN_LCD_SPI_MOSI;
        cfg.pin_io1    = FMRB_PIN_LCD_QSPI_D1;
        cfg.pin_io2    = FMRB_PIN_LCD_QSPI_D2;
        cfg.pin_io3    = FMRB_PIN_LCD_QSPI_D3;
        cfg.freq_write = 80000000;
        cfg.freq_read  = 1000000;
        _bus.config(cfg);
        _panel.bus(&_bus);

        auto pc = _panel.config();
        pc.pin_cs          = FMRB_PIN_LCD_SPI_CS;
        pc.pin_rst         = -1;
        pc.pin_busy        = -1;
        pc.panel_width     = 468;
        pc.panel_height    = 468;
        pc.offset_x        = 6;
        pc.offset_y        = 0;
        pc.offset_rotation = 0;
        pc.readable        = false;
        pc.invert          = false;
        pc.bus_shared      = false;
        _panel.config(pc);

        lgfx::pinMode(FMRB_PIN_LCD_TE, lgfx::pin_mode_t::input_pullup);

        setPanel(&_panel);
        FMRB_LOGI(TAG, "CO5300 468x468 (QSPI) attached");
        return true;
    }

    // After init(): draw through the PSRAM frame buffer, which sends what
    // changed at the end of every write. false: no frame buffer (out of
    // PSRAM); the panel is then drawn directly and frames come out wrong.
    bool attach_framebuffer(void)
    {
        if (!_panel.initPanelFb()) return false;
        auto fb = _panel.getPanelFb();
        if (!fb) return false;
        fb->setBus(&_bus);
        fb->setAutoDisplay(true);
        setPanel(fb);
        return true;
    }

private:
    lgfx::Bus_SPI        _bus;
    Panel_StopWatchFmrb  _panel;

    // The M5IOE1 now and then NAKs one transaction of the bring-up (seen as
    // one failed step in a few boots): every helper tries up to three times.
    // All of them are idempotent (bitOn/bitOff read and write back).
    static constexpr int TRIES = 3;

    static bool rd(uint8_t addr, uint8_t reg, uint8_t *data, size_t len)
    {
        for (int i = 0; i < TRIES; i++) {
            if (!lgfx::i2c::readRegister(STOPWATCH_I2C_PORT, addr, reg, data, len,
                                         STOPWATCH_I2C_FREQ).has_error()) return true;
        }
        return false;
    }

    static bool wr(uint8_t addr, uint8_t reg, uint8_t value)
    {
        for (int i = 0; i < TRIES; i++) {
            if (!lgfx::i2c::writeRegister8(STOPWATCH_I2C_PORT, addr, reg, value, 0,
                                           STOPWATCH_I2C_FREQ).has_error()) return true;
        }
        return false;
    }

    static bool bit_on(uint8_t addr, uint8_t reg, uint8_t bits)
    {
        for (int i = 0; i < TRIES; i++) {
            if (!lgfx::i2c::bitOn(STOPWATCH_I2C_PORT, addr, reg, bits,
                                  STOPWATCH_I2C_FREQ).has_error()) return true;
        }
        return false;
    }

    static bool bit_off(uint8_t addr, uint8_t reg, uint8_t bits)
    {
        for (int i = 0; i < TRIES; i++) {
            if (!lgfx::i2c::bitOff(STOPWATCH_I2C_PORT, addr, reg, bits,
                                   STOPWATCH_I2C_FREQ).has_error()) return true;
        }
        return false;
    }

    static bool write_block(uint8_t addr, const uint8_t *data, size_t len)
    {
        for (int i = 0; i < TRIES; i++) {
            if (!lgfx::i2c::transactionWrite(STOPWATCH_I2C_PORT, addr, data, len,
                                             STOPWATCH_I2C_FREQ).has_error()) return true;
        }
        return false;
    }

    static bool power_up(const char *TAG)
    {
        uint8_t id[2] = {0, 0};
        if (!rd(STOPWATCH_PM1, SW_PM1_REG_DEVICE_ID, id, 2)) {
            FMRB_LOGE(TAG, "M5PM1 (0x%02x) did not answer: no panel", STOPWATCH_PM1);
            return false;
        }
        // Before any other access: a sleeping PM1 interface drops transfers,
        // and its watchdog would cut the power of a firmware that does not
        // feed it.
        bool ok = wr(STOPWATCH_PM1, SW_PM1_REG_I2C_CFG, 0x00);
        ok &= wr(STOPWATCH_PM1, SW_PM1_REG_WDT_CNT, 0x00);
        ok &= bit_on(STOPWATCH_PM1, SW_PM1_REG_PWR_CFG, 0x17);

        uint8_t src = 0, pwr = 0, vb[2] = {0, 0}, vi[2] = {0, 0};
        rd(STOPWATCH_PM1, SW_PM1_REG_PWR_SRC, &src, 1);
        rd(STOPWATCH_PM1, SW_PM1_REG_PWR_CFG, &pwr, 1);
        rd(STOPWATCH_PM1, SW_PM1_REG_VBAT_L, vb, 2);
        rd(STOPWATCH_PM1, SW_PM1_REG_VIN_L, vi, 2);
        FMRB_LOGI(TAG, "M5PM1 id=0x%02x%02x%s; power: src=0x%02x cfg=0x%02x vbat=%u mV vin=%u mV",
                  id[1], id[0], ok ? "" : " (a write FAILED)", src, pwr,
                  (unsigned)(vb[0] | (vb[1] << 8)), (unsigned)(vi[0] | (vi[1] << 8)));
        return true;
    }

    static bool expander_up(const char *TAG)
    {
        uint8_t uid[2] = {0, 0};
        if (!rd(STOPWATCH_IOE1, SW_IOE1_REG_UID_L, uid, 2)) {
            FMRB_LOGE(TAG, "M5IOE1 (0x%02x) did not answer: no panel", STOPWATCH_IOE1);
            return false;
        }
        // The panel's chip select high before its power comes up.
        lgfx::pinMode(FMRB_PIN_LCD_SPI_CS, lgfx::pin_mode_t::output);
        lgfx::gpio_hi(FMRB_PIN_LCD_SPI_CS);

        // Which steps failed, one bit each in order, for the log.
        uint32_t fail = 0;
        int n = 0;
        fail |= wr(STOPWATCH_IOE1, SW_IOE1_REG_I2C_CFG, 0x00) ? 0 : 1u << n; n++;   // no idle sleep
        // IO1, 3, 4, 5, 8: push-pull outputs; 1, 4, 5, 8 high (3 = codec off).
        fail |= bit_off(STOPWATCH_IOE1, SW_IOE1_REG_DRV_L, 0x9D) ? 0 : 1u << n; n++;
        fail |= bit_on(STOPWATCH_IOE1, SW_IOE1_REG_MODE_L, 0x9D) ? 0 : 1u << n; n++;
        fail |= bit_on(STOPWATCH_IOE1, SW_IOE1_REG_OUT_L, 0x99) ? 0 : 1u << n; n++;
        lgfx::delay(10);
        // Reset the panel and the touch (IO4, IO5).
        fail |= bit_off(STOPWATCH_IOE1, SW_IOE1_REG_OUT_L, 0x18) ? 0 : 1u << n; n++;
        lgfx::delay(8);
        fail |= bit_on(STOPWATCH_IOE1, SW_IOE1_REG_OUT_L, 0x18) ? 0 : 1u << n; n++;
        lgfx::delay(2);
        // IO10 (speaker amplifier): output, off.
        fail |= bit_off(STOPWATCH_IOE1, SW_IOE1_REG_DRV_H, 0x02) ? 0 : 1u << n; n++;
        fail |= bit_on(STOPWATCH_IOE1, SW_IOE1_REG_MODE_H, 0x02) ? 0 : 1u << n; n++;
        fail |= bit_off(STOPWATCH_IOE1, SW_IOE1_REG_OUT_H, 0x02) ? 0 : 1u << n; n++;
        // IO9 (motor): PWM 1 off, latch low, push-pull output. An app turns
        // the motor on by writing PWM 1's duty with the enable bit.
        const uint8_t pwm_off[] = { SW_IOE1_REG_PWM1_L, 0x00, 0x00 };
        const uint8_t freq[] = { SW_IOE1_REG_PWM_FREQ, (uint8_t)(SW_IOE1_MOTOR_HZ & 0xFF),
                                 (uint8_t)(SW_IOE1_MOTOR_HZ >> 8) };
        fail |= write_block(STOPWATCH_IOE1, pwm_off, sizeof(pwm_off)) ? 0 : 1u << n; n++;
        fail |= write_block(STOPWATCH_IOE1, freq, sizeof(freq)) ? 0 : 1u << n; n++;
        fail |= bit_off(STOPWATCH_IOE1, SW_IOE1_REG_OUT_H, 0x01) ? 0 : 1u << n; n++;
        fail |= bit_off(STOPWATCH_IOE1, SW_IOE1_REG_DRV_H, 0x01) ? 0 : 1u << n; n++;
        fail |= bit_on(STOPWATCH_IOE1, SW_IOE1_REG_MODE_H, 0x01) ? 0 : 1u << n; n++;
        if (fail) {
            FMRB_LOGW(TAG, "M5IOE1 uid=0x%02x%02x: panel power and reset, failed steps 0x%05lx",
                      uid[1], uid[0], (unsigned long)fail);
        } else {
            FMRB_LOGI(TAG, "M5IOE1 uid=0x%02x%02x: panel power and reset", uid[1], uid[0]);
        }
        return true;
    }
};
