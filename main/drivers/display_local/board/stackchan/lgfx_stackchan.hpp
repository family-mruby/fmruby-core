// LovyanGFX device for the M5Stack StackChan (SKU K151: a CoreS3 on a body
// with two servos), its 2.0" 320x240 panel (ILI9342C or, on later units,
// ILI9342E), and the board's power chores that come before it.
//
// As with LGFX_StickS3, the LovyanGFX classes are configured here directly
// from fmrb_pin_assign.h rather than through M5GFX's board autodetect. The
// values and the order are M5GFX 0.2.36's (M5GFX.cpp, board_M5StackChan;
// MIT, Copyright (c) 2021 M5Stack). The AXP2101 is given no voltage that
// M5GFX does not give it.
//
// The system I2C bus is SDA=G12 / SCL=G11, I2C_NUM_1:
//   AXP2101 (0x34)  power manager; ALDO3 the camera, ALDO4 the card slot,
//                   DLDO1 the backlight (its voltage is the brightness)
//   AW9523B (0x58)  expander: P0_1 BUS_OUT_EN (5 V to the body's side),
//                   P0_2 the AW88298's reset, P1_0 the camera's, P1_1 the
//                   LCD's, P1_7 BOOST_EN
//   FT6336U (0x38)  the screen's touch
//   PY32 (0x6F)     the body's expander (StackChan-BSP, MIT): IO 0 switches
//                   the servos' power
//
// The servos. Powered, a servo moves by itself to the last position it was
// told, so their power is turned OFF at every boot -- a reset of the S3 alone
// leaves the PY32 as the previous firmware set it -- once before the body
// gets its 5 V and once after. Turning them on is a person's doing
// (drivers/stackchan/stackchan_head.c).
//
// Panel: 4-wire SPI with one line shared: G35 is the panel's D/C while CS is
// low and MISO while it is high, so the panel class switches the pin at every
// CS change.
#pragma once

#include <M5GFX.h>  // LovyanGFX library headers (the M5GFX device object is not used)
#include <lgfx/v1/panel/Panel_ILI9342.hpp>
#include <lgfx/v1/touch/Touch_FT5x06.hpp>

#include "soc/gpio_reg.h"
#include "soc/gpio_sig_map.h"
#include "soc/io_mux_reg.h"

#include "fmrb_log.h"
#include "fmrb_pin_assign.h"

#define STACKCHAN_I2C_PORT   I2C_NUM_1
#define STACKCHAN_I2C_FREQ   400000
#define STACKCHAN_SLOW_FREQ  100000   // the PY32, and the BUS_OUT precharge
#define STACKCHAN_AXP2101    0x34
#define STACKCHAN_AW9523     0x58
#define STACKCHAN_PY32       0x6F
#define STACKCHAN_FT6336     0x38

// PY32 registers (StackChan-BSP's PY32IOExpander), IO 0-7 in the low byte.
#define PY32_REG_VERSION     0x02
#define PY32_REG_MODE_L      0x03   // 1 = output
#define PY32_REG_OUT_L       0x05
#define PY32_REG_IN_L        0x07
#define PY32_REG_DRV_L       0x13   // 1 = open drain
#define PY32_SERVO_POWER     0x01   // IO 0, high = on
#define PY32_BOOT_WAIT_MS    1200   // the BSP's: the PY32 may boot slowly

// M5GFX's Panel_M5StackCoreS3_T.
template <class Base>
struct Panel_StackChan_T : public Base
{
    Panel_StackChan_T(void)
    {
        this->_cfg.pin_cs = FMRB_PIN_LCD_SPI_CS;
        this->_cfg.invert = true;
        this->_cfg.offset_rotation = 3;
        this->_rotation = 1;
    }

    // The reset line is the AW9523B's P1_1.
    void rst_control(bool level) override
    {
        const uint8_t bit = 1 << 1;
        lgfx::i2c::writeRegister8(STACKCHAN_I2C_PORT, STACKCHAN_AW9523, 0x03,
                                  level ? bit : 0, level ? ~0 : ~bit, STACKCHAN_I2C_FREQ);
    }

    void cs_control(bool level) override
    {
        Base::cs_control(level);
        // CS high: G35 is an input (MISO). CS low: a GPIO output (D/C).
        *(volatile uint32_t *)GPIO_FUNC35_OUT_SEL_CFG_REG = level ? FSPIQ_OUT_IDX : SIG_GPIO_OUT_IDX;
        *(volatile uint32_t *)(level ? GPIO_ENABLE1_W1TC_REG : GPIO_ENABLE1_W1TS_REG) =
            1u << (FMRB_PIN_LCD_SPI_DC & 31);
    }
};

// The backlight is the AXP2101's DLDO1 (M5GFX's Light_M5StackCoreS3).
struct Light_StackChan : public lgfx::ILight
{
    bool init(uint8_t brightness) override
    {
        setBrightness(brightness);
        return true;
    }

    void setBrightness(uint8_t brightness) override
    {
        if (brightness) {
            brightness = (brightness + 641) >> 5;   // 20-28: 2.5-3.3 V
            lgfx::i2c::bitOn(STACKCHAN_I2C_PORT, STACKCHAN_AXP2101, 0x90, 0x80, STACKCHAN_I2C_FREQ);
        } else {
            lgfx::i2c::bitOff(STACKCHAN_I2C_PORT, STACKCHAN_AXP2101, 0x90, 0x80, STACKCHAN_I2C_FREQ);
        }
        lgfx::i2c::writeRegister8(STACKCHAN_I2C_PORT, STACKCHAN_AXP2101, 0x99, brightness, 0,
                                  STACKCHAN_I2C_FREQ);
    }
};

// M5GFX's Touch_M5StackCoreS3 without the INT line (G21): that one is the
// AW9523B's, shared with its other inputs. The chip is asked every time.
struct Touch_StackChan : public lgfx::Touch_FT5x06
{
    Touch_StackChan(void)
    {
        _cfg.pin_int  = -1;
        _cfg.pin_sda  = FMRB_PIN_I2C1_SDA;
        _cfg.pin_scl  = FMRB_PIN_I2C1_SCL;
        _cfg.i2c_addr = STACKCHAN_FT6336;
        _cfg.i2c_port = STACKCHAN_I2C_PORT;
        _cfg.freq     = STACKCHAN_I2C_FREQ;
        _cfg.x_min = 0;
        _cfg.x_max = 319;
        _cfg.y_min = 0;
        _cfg.y_max = 239;
        _cfg.bus_shared = false;
    }
};

class LGFX_StackChan : public lgfx::LGFX_Device
{
public:
    // Servo power off, the rails and the expander, then the panel. false when
    // a chip of the main unit did not answer: init() must not be called then.
    // A body that does not answer (no PY32) is only a warning.
    bool configure(void)
    {
        static const char *TAG = "lgfx_stackchan";

        lgfx::i2c::init(STACKCHAN_I2C_PORT, FMRB_PIN_I2C1_SDA, FMRB_PIN_I2C1_SCL);
        const bool early = servo_power_off();
        const bool ok = power_up(TAG);
        servo_power_off_wait(TAG, early);
        if (!ok) return false;

        auto cfg = _bus.config();
        cfg.spi_host    = SPI2_HOST;
        cfg.dma_channel = SPI_DMA_CH_AUTO;
        cfg.spi_mode    = 0;
        cfg.spi_3wire   = true;
        cfg.pin_sclk    = FMRB_PIN_LCD_SPI_SCLK;
        cfg.pin_mosi    = FMRB_PIN_LCD_SPI_MOSI;
        cfg.pin_miso    = FMRB_PIN_LCD_SPI_DC;    // shared with D/C, see above
        cfg.pin_dc      = FMRB_PIN_LCD_SPI_DC;
        cfg.freq_write  = 40000000;
        cfg.freq_read   = 16000000;
        _bus.config(cfg);
        _bus.init();
        card_to_spi_mode(cfg.spi_host);

        attach_panel(TAG);
        return true;
    }

    // IO 0 of the PY32, as a push-pull output, and read back. The latch is set
    // before the pin becomes an output, so off never pulses high. After boot
    // only under the display's I2C lock (stackchan_servo_power).
    static bool servo_power(bool on)
    {
        const int ver = rd(STACKCHAN_PY32, PY32_REG_VERSION, STACKCHAN_SLOW_FREQ);
        if (ver <= 0 || ver == 0xFF) return false;
        if (!(on ? bit_on(STACKCHAN_PY32, PY32_REG_OUT_L, PY32_SERVO_POWER, STACKCHAN_SLOW_FREQ)
                 : bit_off(STACKCHAN_PY32, PY32_REG_OUT_L, PY32_SERVO_POWER, STACKCHAN_SLOW_FREQ))) return false;
        if (!bit_off(STACKCHAN_PY32, PY32_REG_DRV_L, PY32_SERVO_POWER, STACKCHAN_SLOW_FREQ)) return false;
        if (!bit_on(STACKCHAN_PY32, PY32_REG_MODE_L, PY32_SERVO_POWER, STACKCHAN_SLOW_FREQ)) return false;
        return servo_powered() == (on ? 1 : 0);
    }

    static int servo_powered(void)
    {
        const int mode = rd(STACKCHAN_PY32, PY32_REG_MODE_L, STACKCHAN_SLOW_FREQ);
        const int out  = rd(STACKCHAN_PY32, PY32_REG_OUT_L, STACKCHAN_SLOW_FREQ);
        if (mode < 0 || out < 0 || !(mode & PY32_SERVO_POWER)) return -1;
        return out & PY32_SERVO_POWER ? 1 : 0;
    }

private:
    lgfx::Bus_SPI                            _bus;
    Panel_StackChan_T<lgfx::Panel_ILI9342>   _panel_c;
    Panel_StackChan_T<lgfx::Panel_ILI9342E>  _panel_e;
    Light_StackChan                          _light;
    Touch_StackChan                          _touch;

    // --- I2C helpers ---

    static int rd(uint8_t addr, uint8_t reg, uint32_t freq = STACKCHAN_I2C_FREQ)
    {
        auto r = lgfx::i2c::readRegister8(STACKCHAN_I2C_PORT, addr, reg, freq);
        return r.has_value() ? (int)r.value() : -1;
    }

    static bool wr(uint8_t addr, uint8_t reg, uint8_t value, uint32_t freq = STACKCHAN_I2C_FREQ)
    {
        return lgfx::i2c::writeRegister8(STACKCHAN_I2C_PORT, addr, reg, value, 0, freq).has_value();
    }

    static bool bit_on(uint8_t addr, uint8_t reg, uint8_t bits, uint32_t freq = STACKCHAN_I2C_FREQ)
    {
        return lgfx::i2c::bitOn(STACKCHAN_I2C_PORT, addr, reg, bits, freq).has_value();
    }

    static bool bit_off(uint8_t addr, uint8_t reg, uint8_t bits, uint32_t freq = STACKCHAN_I2C_FREQ)
    {
        return lgfx::i2c::bitOff(STACKCHAN_I2C_PORT, addr, reg, bits, freq).has_value();
    }

    // --- the servos' power at boot ---

    static bool servo_power_off(void) { return servo_power(false); }

    static void servo_power_off_wait(const char *TAG, bool early)
    {
        uint32_t waited = 0;
        while (!servo_power_off()) {
            if (waited >= PY32_BOOT_WAIT_MS) {
                FMRB_LOGW(TAG, "PY32 (0x%02x) did not take the servo power off in %u ms: "
                          "no body, or its servos may be powered",
                          STACKCHAN_PY32, (unsigned)waited);
                return;
            }
            lgfx::delay(20);
            waited += 20;
        }
        FMRB_LOGI(TAG, "servo power off (PY32 v%d, mode 0x%02x out 0x%02x in 0x%02x; %s, waited %u ms)",
                  rd(STACKCHAN_PY32, PY32_REG_VERSION, STACKCHAN_SLOW_FREQ),
                  rd(STACKCHAN_PY32, PY32_REG_MODE_L, STACKCHAN_SLOW_FREQ),
                  rd(STACKCHAN_PY32, PY32_REG_OUT_L, STACKCHAN_SLOW_FREQ),
                  rd(STACKCHAN_PY32, PY32_REG_IN_L, STACKCHAN_SLOW_FREQ),
                  early ? "also before the body's 5 V" : "the PY32 was not up before the body's 5 V",
                  (unsigned)waited);
    }

    // --- rails and expander ---

    static bool power_up(const char *TAG)
    {
        const int axp_id = rd(STACKCHAN_AXP2101, 0x03);
        const int aw_id  = rd(STACKCHAN_AW9523, 0x10);
        if (axp_id < 0 || aw_id != 0x23) {
            FMRB_LOGE(TAG, "AXP2101 (0x%02x) id %d, AW9523B (0x%02x) id %d: no panel",
                      STACKCHAN_AXP2101, axp_id, STACKCHAN_AW9523, aw_id);
            return false;
        }

        // The panel's SPI lines all low against their pull-ups: something on
        // the bus is unpowered and drags them, so it gets its 5 V.
        lgfx::pinMode(FMRB_PIN_LCD_SPI_DC, lgfx::pin_mode_t::input_pullup);
        lgfx::pinMode(FMRB_PIN_LCD_SPI_SCLK, lgfx::pin_mode_t::input_pullup);
        lgfx::pinMode(FMRB_PIN_LCD_SPI_MOSI, lgfx::pin_mode_t::input_pullup);
        const bool lines_low = !lgfx::gpio_in(FMRB_PIN_LCD_SPI_DC)
                            && !lgfx::gpio_in(FMRB_PIN_LCD_SPI_SCLK)
                            && !lgfx::gpio_in(FMRB_PIN_LCD_SPI_MOSI);

        // Port 0 outputs: P0_0 up as M5GFX has it, but P0_2 down: the speaker's
        // amplifier stays in its reset until a sound (stackchan_amp_on), also
        // after a crash in the middle of one.
        bool ok = lgfx::i2c::writeRegister8(STACKCHAN_I2C_PORT, STACKCHAN_AW9523, 0x02, 0b00000001,
                                            0b11111010, STACKCHAN_I2C_FREQ).has_value();
        // Port 1: P1_7 is BOOST_EN. The camera (P1_0) stays in its reset until
        // a photograph (stackchan_camera_reset).
        ok &= lgfx::i2c::writeRegister8(STACKCHAN_I2C_PORT, STACKCHAN_AW9523, 0x03,
                                        lines_low ? 0b10000010 : 0b00000010, 0b11111110, STACKCHAN_I2C_FREQ).has_value();
        ok &= wr(STACKCHAN_AW9523, 0x04, 0b00011000);   // port 0 directions
        ok &= wr(STACKCHAN_AW9523, 0x05, 0b00001100);   // port 1 directions
        ok &= wr(STACKCHAN_AW9523, 0x11, 0b00010000);   // port 0 push-pull
        ok &= wr(STACKCHAN_AW9523, 0x12, 0xFF);         // GPIO mode, not LED
        ok &= wr(STACKCHAN_AW9523, 0x13, 0xFF);
        // A dip of a DCDC (inrush on a weak USB supply) would make the AXP2101
        // turn itself off for good; without this the S3 browns out and
        // restarts instead. The over-voltage protection (bit 5) stays.
        ok &= bit_off(STACKCHAN_AXP2101, 0x23, 0x1F);
        const char *bus_out = lines_low ? bus_out_on() : "left alone";

        ok &= wr(STACKCHAN_AXP2101, 0x90, 0xBF);        // LDOs on (all but DLDO2)
        ok &= wr(STACKCHAN_AXP2101, 0x94, 33 - 5);      // ALDO3 3.3 V, camera
        ok &= wr(STACKCHAN_AXP2101, 0x95, 33 - 5);      // ALDO4 3.3 V, card slot

        FMRB_LOGI(TAG, "power: AXP2101 id=0x%02x status=0x%02x/0x%02x battery=%d%%; "
                  "AW9523B port 0=0x%02x 1=0x%02x, BUS_OUT %s%s",
                  axp_id, rd(STACKCHAN_AXP2101, 0x00), rd(STACKCHAN_AXP2101, 0x01),
                  rd(STACKCHAN_AXP2101, 0xA4), rd(STACKCHAN_AW9523, 0x02),
                  rd(STACKCHAN_AW9523, 0x03), bus_out, ok ? "" : " (a write FAILED)");
        return true;
    }

    // BUS_OUT_EN into an empty BUS_OUT can pull the AXP2101's DCDC under its
    // threshold on a weak USB supply and power the board off, so it is
    // precharged first with pulses that get longer (M5GFX's sequence). A
    // precharged BUS_OUT must not be left off, so the last write is checked.
    static const char *bus_out_on(void)
    {
        const uint8_t reg = 0x02, en = 0x02;
        const int port0 = rd(STACKCHAN_AW9523, reg, STACKCHAN_SLOW_FREQ);
        if (port0 < 0) return "read FAILED";
        if (port0 & en) return "was on";
        const uint8_t off = (uint8_t)port0, on = off | en;

        for (uint32_t i = 0; i < 8; i++) {
            const bool pulsed = wr(STACKCHAN_AW9523, reg, on, STACKCHAN_SLOW_FREQ);
            if (pulsed) lgfx::delayMicroseconds(i * 16);
            if (!pulsed || !wr(STACKCHAN_AW9523, reg, off, STACKCHAN_SLOW_FREQ)) {
                // Which state did it stay in?
                int now = -1;
                for (int t = 0; t < 3; t++) {
                    wr(STACKCHAN_AW9523, reg, off, STACKCHAN_SLOW_FREQ);
                    now = rd(STACKCHAN_AW9523, reg, STACKCHAN_SLOW_FREQ);
                    if (now >= 0 && !(now & en)) break;
                }
                if (now < 0) return "precharge FAILED";
                if (now & en) break;                        // stuck on: finish it
                if (!pulsed) return "precharge FAILED";
            }
            lgfx::delayMicroseconds(1000);
        }
        for (int t = 0; t < 3; t++) {
            if (wr(STACKCHAN_AW9523, reg, on, STACKCHAN_SLOW_FREQ)
                && rd(STACKCHAN_AW9523, reg, STACKCHAN_SLOW_FREQ) == on) return "turned on";
        }
        return "on FAILED";
    }

    // --- the card slot shares the panel's SPI lines ---

    // A card left in its native mode would take the panel's traffic for
    // commands: put it in SPI mode, deselected (M5GFX's _set_sd_spimode).
    static void card_to_spi_mode(int host)
    {
        lgfx::spi::beginTransaction(host, 400000, 0);
        card_dummy_clock(host);
        uint8_t cmd58[] = { 0x7A, 0, 0, 0, 0, 0xFD, 0xFF, 0xFF };          // READ_OCR
        lgfx::spi::readBytes(host, cmd58, sizeof(cmd58));
        if (cmd58[6] == cmd58[7]) {                                        // not in SPI mode
            card_dummy_clock(host);
            static constexpr uint8_t cmd0[] = { 0x40, 0, 0, 0, 0, 0x95, 0xFF, 0xFF };   // GO_IDLE_STATE
            lgfx::spi::writeBytes(host, cmd0, sizeof(cmd0));
        }
        pin_level(FMRB_PIN_TF_CS, true);
        lgfx::spi::endTransaction(host);
    }

    static void card_dummy_clock(int host)
    {
        static constexpr uint32_t ones[] = { ~0u, ~0u, ~0u, ~0u };
        pin_level(FMRB_PIN_TF_CS, true);
        lgfx::spi::writeBytes(host, (const uint8_t *)ones, sizeof(ones));
        pin_level(FMRB_PIN_TF_CS, false);
    }

    static void pin_level(int pin, bool level)
    {
        lgfx::pinMode(pin, lgfx::pin_mode_t::output);
        if (level) lgfx::gpio_hi(pin);
        else       lgfx::gpio_lo(pin);
    }

    // --- the panel ---

    static void panel_write8(lgfx::Panel_LCD *p, uint8_t cmd, uint8_t data)
    {
        p->startWrite();
        p->writeCommand(cmd, 1);
        p->writeData(data, 1);
        p->endWrite();
    }

    static uint8_t panel_read_ext(lgfx::Panel_LCD *p, uint8_t cmd, uint8_t index)
    {
        panel_write8(p, 0xD9, 0x10 | index);
        const uint8_t v = p->readCommand(cmd, 0, 1) & 0xFF;
        // One dummy bit shifts the byte left by one.
        return p->config().dummy_read_bits == 1 ? (v >> 1) & 0x7F : v;
    }

    // RDDID. ILI9342 answers E3h in the low byte, either variant (M5GFX's
    // _read_panel_id). CS becomes an output here: the panel object does that
    // only in init(), and an unselected panel reads back as noise.
    uint32_t read_panel_id(void)
    {
        _bus.beginTransaction();
        pin_level(FMRB_PIN_LCD_SPI_CS, true);
        _bus.writeCommand(0, 8);
        _bus.wait();
        pin_level(FMRB_PIN_LCD_SPI_CS, false);
        _bus.writeCommand(0x04, 8);
        _bus.beginRead(1);
        const uint32_t id = _bus.readData(32);
        _bus.endTransaction();
        pin_level(FMRB_PIN_LCD_SPI_CS, true);
        return id;
    }

    // The two panels take different initial settings and share the ID. M5GFX's
    // test: an ILI9342E reads back what was just written to two of its
    // extended registers, which the ILI9342C does not have; if it does not,
    // the C is confirmed by its own ID4 (93h 42h), open once its key is sent.
    // Returns 'E', 'C', or '?' when neither answered.
    static char identify(lgfx::Panel_LCD *p, uint8_t keys[4])
    {
        for (int t = 0; t < 2; t++) {
            panel_write8(p, 0xD9, 0x00);
            panel_write8(p, 0xDD, 0x01);
            panel_write8(p, 0xCB, 0x1C);
            keys[0] = panel_read_ext(p, 0xDD, 1);
            keys[1] = panel_read_ext(p, 0xCB, 1);
            panel_write8(p, 0xD9, 0x00);
            if (keys[0] == 0x01 && keys[1] == 0x1C) return 'E';
            p->startWrite();
            p->writeCommand(0xC8, 1);
            p->writeData(0xFF, 1);
            p->writeData(0x93, 1);
            p->writeData(0x42, 1);
            p->endWrite();
            keys[2] = panel_read_ext(p, 0xD3, 2);
            keys[3] = panel_read_ext(p, 0xD3, 3);
            panel_write8(p, 0xD9, 0x00);
            if (keys[2] == (0x93 & 0x7F) && keys[3] == 0x42) return 'C';
            lgfx::delay(1);
        }
        return '?';
    }

    void attach_panel(const char *TAG)
    {
        _panel_c.bus(&_bus);
        const uint32_t id = read_panel_id();
        uint8_t keys[4] = { 0, 0, 0, 0 };
        const char variant = identify(&_panel_c, keys);
        lgfx::Panel_LCD *panel = &_panel_c;
        if (variant == 'E') {
            // The E needs more dummy clocks before the first pixel read.
            auto pc = _panel_e.config();
            pc.dummy_read_pixel = 32;
            _panel_e.config(pc);
            _panel_e.bus(&_bus);
            panel = &_panel_e;
        }
        panel->setLight(&_light);
        panel->setTouch(&_touch);
        const int touch_id = rd(STACKCHAN_FT6336, 0xA3);
        if (touch_id > 0) FMRB_LOGI(TAG, "touch: FT6x36 (id 0x%02x)", touch_id);
        else FMRB_LOGW(TAG, "touch: the chip does not answer");
        setPanel(panel);
        FMRB_LOGI(TAG, "ILI9342%c 320x240 attached (id 0x%08lx, keys %02x %02x %02x %02x)",
                  variant, (unsigned long)id, keys[0], keys[1], keys[2], keys[3]);
        if ((id & 0xFF) != 0xE3 || variant == '?')
            FMRB_LOGW(TAG, "the panel did not identify itself; driven as an ILI9342C");
    }
};
