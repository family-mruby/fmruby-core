// Custom LovyanGFX device for the NARYA v4 HDMI output:
// ESP32-P4 MIPI-DSI (2 lanes) -> LT8912B bridge -> HDMI, 800x600@60.
//
// Where this differs from lgfx_tab5.hpp, and why:
//
//   * The panel is not a LovyanGFX panel class. M5GFX v0.2.28 does ship a
//     Panel_LT8912B (used by the M5Unit-PoE-P4-HDMI), but it hardcodes its own
//     timing table and I2C plumbing; the bridge here is driven by Espressif's
//     esp_lcd_lt8912b with M5GFX's timing values, which is the combination
//     that measured stable (below). The two drivers' init register sequences
//     are byte-for-byte identical, so nothing is lost by the choice.
//   * The frame buffer is RGB888 (the LT8912B accepts nothing else),
//     800x600x3 = 1.44MB in PSRAM, allocated by the DPI panel.
//   * No touch, no backlight, no power sequencer: the picture goes to a
//     monitor and the board has no PI4IO expanders.
//
// The DSI bus itself is still lgfx's Bus_DSI -- it does exactly what the
// bring-up needs (DPHY LDO channel, esp_lcd_new_dsi_bus) and keeps the object
// graph the same shape as the Tab5's, so LGFX_Device::init() drives both.
//
// LovyanGFX draws on this panel through Panel_FrameBufferBase, i.e. straight
// into the DSI frame buffer: that is what the boot screen uses. Composited
// frames do not come this way -- PPA SRM writes the frame buffer directly
// (display_backend_ppa.cpp).
#pragma once

#include <M5GFX.h>  // LovyanGFX library headers (we do not use the M5GFX/M5Unified device objects)
#include <lgfx/v1/platforms/esp32p4/Bus_DSI.hpp>
#include <lgfx/v1/panel/Panel_FrameBufferBase.hpp>

#include "driver/i2c_master.h"
#include "esp_heap_caps.h"
#include "esp_lcd_lt8912b.h"
#include "esp_lcd_mipi_dsi.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"

#include "fmrb_log.h"
#include "fmrb_pin_assign.h"

#include "dpi_fb_align.hpp"
#include "naryav4_hdmi_mode.h"

// Display mode. Fixed by P0 measurement; see the file comment before changing
// any of it.
// Display mode: 1280x720 at a real 80MHz -- M5GFX's numbers for the
// M5Unit-PoE-P4-HDMI. CEA 720p timings (1650x750) with the pixel clock set to
// 80MHz instead of the standard 74.25, which makes the refresh 64.6Hz but lets
// the P4 produce it exactly.
//
// "Exactly" is the whole point, and it is what 800x600 did NOT have. That mode
// asks for 40MHz and the P4 delivers 39.70 -- measured two independent ways on
// the device: the bridge's own line counter (a ~800MHz reference) read 21281
// per line where 40MHz would give 21120, and its DDS settled at a word worth
// 39.70MHz. Feeding the bridge an off-nominal clock left its DDS hunting
// +/-0.1..0.7% for over two minutes after every boot, which is the startup
// shear this board had. At 80MHz the counter reads exactly 16500 (htotal 1650
// x 10) and the DDS sits inside +/-0.01% from ~2s. See doc/naryav4/report/p2.md.
//
// 426x240 x3 = 1278x720 also lands on this mode exactly, and 16:9 removes the
// 4:3 stretch a 800x600 signal suffered on a widescreen monitor.
// The numbers are in naryav4_hdmi_mode.h.
#define NARYAV4_DSI_LANES       2
#define NARYAV4_DSI_LANE_MBPS   1000
#define NARYAV4_DSI_LDO_CHAN    3
#define NARYAV4_DSI_LDO_MV      2500

// The board's single I2C bus: the LT8912B lives here together with the ES8311
// codec and whatever the user hangs off the header. The display owns it (it is
// the first thing that needs it) and lends the handle out.
#define NARYAV4_I2C_PORT        I2C_NUM_0
#define NARYAV4_I2C_FREQ        100000

// A LovyanGFX panel over the LT8912B's DSI frame buffer.
//
// Panel_FrameBufferBase wants an array of row pointers and draws with the CPU;
// everything below init() is the bridge bring-up that produces the buffer
// those rows point into.
class Panel_Naryav4Hdmi : public lgfx::Panel_FrameBufferBase
{
public:
    Panel_Naryav4Hdmi(void) { _cfg.bus_shared = false; }

    // The I2C bus the bridge is reached on. Must be set before init().
    void setI2cBus(i2c_master_bus_handle_t bus) { _i2c_bus = bus; }

    void *getFrameBuffer(void) const { return _fb; }
    esp_lcd_panel_handle_t getPanelHandle(void) const { return _panel; }

    bool init(bool use_reset) override
    {
        if (_lines_buffer) return false;

        _cfg.memory_width  = NARYAV4_HDMI_W;
        _cfg.memory_height = NARYAV4_HDMI_H;
        _cfg.panel_width   = NARYAV4_HDMI_W;
        _cfg.panel_height  = NARYAV4_HDMI_H;
        setColorDepth(lgfx::rgb888_nonswapped);

        // Brings up Bus_DSI (DPHY LDO + esp_lcd DSI bus) as a side effect.
        if (!lgfx::Panel_FrameBufferBase::init(use_reset)) return false;

        auto bus = getBus();
        if (!bus || bus->busType() != lgfx::bus_type_t::bus_dsi) {
            FMRB_LOGE("naryav4_hdmi", "no DSI bus attached");
            return false;
        }
        auto dsi = static_cast<lgfx::Bus_DSI *>(bus)->getMipiDsiBus();
        if (!dsi || !bring_up(dsi)) {
            release();
            return false;
        }
        return build_line_table();
    }

    // Nothing refreshes on demand: the DPI panel scans the frame buffer
    // continuously, so a finished draw only has to reach PSRAM. The base class
    // does that write-back (it sets _auto_display for exactly this reason).
    void waitDisplay(void) override {}
    bool displayBusy(void) override { return false; }

private:
    static esp_lcd_panel_io_i2c_config_t io_cfg(uint8_t address)
    {
        // Field by field rather than through the vendor's LT8912B_IO_CFG
        // macro: that macro's designated initialisers are not in declaration
        // order, which C accepts and C++ does not.
        esp_lcd_panel_io_i2c_config_t cfg = {};
        cfg.dev_addr             = address;
        cfg.control_phase_bytes  = 1;
        cfg.lcd_cmd_bits         = 8;
        cfg.lcd_param_bits       = 8;
        cfg.flags.disable_control_phase = 1;
        cfg.scl_speed_hz         = NARYAV4_I2C_FREQ;
        return cfg;
    }

    bool bring_up(esp_lcd_dsi_bus_handle_t dsi)
    {
        static const char *TAG = "naryav4_hdmi";

        if (!_i2c_bus) {
            FMRB_LOGE(TAG, "no I2C bus for the LT8912B");
            return false;
        }

        // Three register pages, three I2C addresses.
        auto main_cfg = io_cfg(LT8912B_IO_I2C_MAIN_ADDRESS);
        auto cec_cfg  = io_cfg(LT8912B_IO_I2C_CEC_ADDRESS);
        auto avi_cfg  = io_cfg(LT8912B_IO_I2C_AVI_ADDRESS);
        if (esp_lcd_new_panel_io_i2c(_i2c_bus, &main_cfg, &_io.main) != ESP_OK
         || esp_lcd_new_panel_io_i2c(_i2c_bus, &cec_cfg,  &_io.cec_dsi) != ESP_OK
         || esp_lcd_new_panel_io_i2c(_i2c_bus, &avi_cfg,  &_io.avi) != ESP_OK) {
            FMRB_LOGE(TAG, "LT8912B panel IO failed (bridge not answering on I2C?)");
            return false;
        }

        // The timing is naryav4_hdmi_mode.h's, spelled out here rather than
        // through the driver's macros for the same C++ reason as above.
        //
        // dpi_clk_src stays at DEFAULT (PLL_F240M): 240/3 = exactly 80MHz.
        // Do not move this to APLL -- it produces the same nominal frequency
        // with fractional-divider jitter, and the LT8912B's DDS never locks to
        // it (measured both ways, doc/naryav4/report/p0.md).
        _dpi = {};
        _dpi.virtual_channel    = 0;
        _dpi.dpi_clk_src        = MIPI_DSI_DPI_CLK_SRC_DEFAULT;
        _dpi.dpi_clock_freq_mhz = NARYAV4_HDMI_PCLK_MHZ;
        _dpi.pixel_format       = LCD_COLOR_PIXEL_FORMAT_RGB888;
        _dpi.num_fbs            = 1;
        _dpi.video_timing.h_size            = NARYAV4_HDMI_W;
        _dpi.video_timing.v_size            = NARYAV4_HDMI_H;
        _dpi.video_timing.hsync_pulse_width = NARYAV4_HDMI_HS;
        _dpi.video_timing.hsync_back_porch  = NARYAV4_HDMI_HBP;
        _dpi.video_timing.hsync_front_porch = NARYAV4_HDMI_HFP;
        _dpi.video_timing.vsync_pulse_width = NARYAV4_HDMI_VS;
        _dpi.video_timing.vsync_back_porch  = NARYAV4_HDMI_VBP;
        _dpi.video_timing.vsync_front_porch = NARYAV4_HDMI_VFP;
        _dpi.flags.disable_lp   = true;

        // The same numbers on the bridge side. Not the driver's own
        // ESP_LCD_LT8912B_VIDEO_TIMING_1280x720_60Hz(): that one is CVT-RB at
        // 64MHz, which the P4 cannot divide exactly (240/64 = 3.75, rounded to
        // 60MHz) -- the case P0 measured as broken.
        lt8912b_vendor_config_t vendor = {};
        vendor.video_timing.hfp          = NARYAV4_HDMI_HFP;
        vendor.video_timing.hs           = NARYAV4_HDMI_HS;
        vendor.video_timing.hbp          = NARYAV4_HDMI_HBP;
        vendor.video_timing.hact         = NARYAV4_HDMI_W;
        vendor.video_timing.htotal       = NARYAV4_HDMI_HTOTAL;
        vendor.video_timing.vfp          = NARYAV4_HDMI_VFP;
        vendor.video_timing.vs           = NARYAV4_HDMI_VS;
        vendor.video_timing.vbp          = NARYAV4_HDMI_VBP;
        vendor.video_timing.vact         = NARYAV4_HDMI_H;
        vendor.video_timing.vtotal       = NARYAV4_HDMI_VTOTAL;
        vendor.video_timing.h_polarity   = 1;
        vendor.video_timing.v_polarity   = 1;
        vendor.video_timing.vic          = NARYAV4_HDMI_VIC;
        vendor.video_timing.aspect_ratio = NARYAV4_HDMI_ASPECT;
        vendor.video_timing.pclk_mhz     = NARYAV4_HDMI_PCLK_MHZ;
        vendor.mipi_config.dsi_bus    = dsi;
        vendor.mipi_config.dpi_config = &_dpi;
        vendor.mipi_config.lane_num   = NARYAV4_DSI_LANES;

        esp_lcd_panel_dev_config_t dev = {};
        dev.reset_gpio_num = -1;          // no reset line to the bridge
        dev.rgb_ele_order  = LCD_RGB_ELEMENT_ORDER_RGB;
        dev.bits_per_pixel = 24;
        dev.vendor_config  = &vendor;

        // The DPI panel allocates its frame buffer inside the call below.
        // Arrange the heap first so that allocation lands page aligned
        // (dpi_fb_align.hpp).
        const size_t fb_pad = dpi_fb_align_next((size_t)NARYAV4_HDMI_W * NARYAV4_HDMI_H * 3, TAG);

        esp_lcd_panel_lt8912b_io_t io_all = { _io.main, _io.cec_dsi, _io.avi };
        if (esp_lcd_new_panel_lt8912b(&io_all, &dev, &_panel) != ESP_OK) {
            FMRB_LOGE(TAG, "LT8912B panel create failed");
            return false;
        }
        // With no reset line this is the bridge's software reset.
        if (esp_lcd_panel_reset(_panel) != ESP_OK
         || esp_lcd_panel_init(_panel) != ESP_OK) {
            FMRB_LOGE(TAG, "LT8912B panel init failed");
            return false;
        }

        if (esp_lcd_dpi_panel_get_frame_buffer(_panel, 1, &_fb) != ESP_OK || !_fb) {
            FMRB_LOGE(TAG, "DPI frame buffer unavailable");
            return false;
        }

        FMRB_LOGI(TAG, "HDMI %dx%d up, RGB888 fb @%p (%s, pad %u)",
                  NARYAV4_HDMI_W, NARYAV4_HDMI_H, _fb,
                  dpi_fb_is_aligned(_fb) ? "aligned" : "UNALIGNED",
                  (unsigned)fb_pad);
#if FMRB_HDMI_MODE != 0
        xTaskCreate(mode_trial_task, "hdmi_trial", 4096, this, 2, nullptr);
#endif
        return true;
    }

#if FMRB_HDMI_MODE != 0
    static bool rd(esp_lcd_panel_io_handle_t io, int reg, uint8_t *v)
    {
        return esp_lcd_panel_io_rx_param(io, reg, v, 1) == ESP_OK;
    }

    // What the bridge makes of a trial mode, once a second for a minute: its
    // count of a line (main page 0x9c/0x9d, a 800MHz reference, so htotal x 10
    // at an exact 80MHz) and its DDS word (CEC page 0x0c..0x0f, 0x16C16 a MHz).
    // A locked DDS stays within +/-0.01% (doc/naryav4/report/p2.md).
    static void mode_trial_task(void *arg)
    {
        auto self = static_cast<Panel_Naryav4Hdmi *>(arg);
        static const char *TAG = "hdmi_trial";
        FMRB_LOGI(TAG, "mode %d: %dx%d of %dx%d, line count %d expected", FMRB_HDMI_MODE,
                  NARYAV4_HDMI_W, NARYAV4_HDMI_H, NARYAV4_HDMI_HTOTAL, NARYAV4_HDMI_VTOTAL,
                  NARYAV4_HDMI_HTOTAL * 800 / NARYAV4_HDMI_PCLK_MHZ);
        for (int i = 1; i <= 60; ++i) {
            vTaskDelay(pdMS_TO_TICKS(1000));
            uint8_t h[2] = {}, v[2] = {}, d[4] = {};
            bool ok = rd(self->_io.main, 0x9c, &h[0]) && rd(self->_io.main, 0x9d, &h[1])
                   && rd(self->_io.main, 0x9e, &v[0]) && rd(self->_io.main, 0x9f, &v[1]);
            for (int n = 0; ok && n < 4; ++n) ok = rd(self->_io.cec_dsi, 0x0c + n, &d[n]);
            if (!ok) {
                FMRB_LOGW(TAG, "t=%d the bridge did not answer", i);
                continue;
            }
            uint32_t dds = d[0] | (d[1] << 8) | ((uint32_t)d[2] << 16) | ((uint32_t)d[3] << 24);
            FMRB_LOGI(TAG, "t=%d line=%u frame=%u dds=0x%08x", i, (unsigned)(h[0] | (h[1] << 8)),
                      (unsigned)(v[0] | (v[1] << 8)), (unsigned)dds);
        }
        vTaskDelete(nullptr);
    }
#endif

    bool build_line_table(void)
    {
        const size_t stride = (size_t)NARYAV4_HDMI_W * (_write_bits >> 3);
        auto rows = (uint8_t **)heap_caps_malloc(NARYAV4_HDMI_H * sizeof(uint8_t *),
                                                 MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        if (!rows) return false;
        auto p = (uint8_t *)_fb;
        for (int y = 0; y < NARYAV4_HDMI_H; ++y) {
            rows[y] = p;
            p += stride;
        }
        _lines_buffer = rows;
        return true;
    }

    void release(void)
    {
        if (_panel)       { esp_lcd_panel_del(_panel);      _panel = nullptr; }
        if (_io.avi)      { esp_lcd_panel_io_del(_io.avi);      _io.avi = nullptr; }
        if (_io.cec_dsi)  { esp_lcd_panel_io_del(_io.cec_dsi);  _io.cec_dsi = nullptr; }
        if (_io.main)     { esp_lcd_panel_io_del(_io.main);     _io.main = nullptr; }
        _fb = nullptr;
    }

    i2c_master_bus_handle_t   _i2c_bus = nullptr;
    esp_lcd_panel_lt8912b_io_t _io     = {};
    esp_lcd_panel_handle_t    _panel   = nullptr;
    esp_lcd_dpi_panel_config_t _dpi    = {};   // referenced by the driver during init
    void                     *_fb      = nullptr;
};

class LGFX_Naryav4 : public lgfx::LGFX_Device
{
    lgfx::Bus_DSI      _bus;
    Panel_Naryav4Hdmi  _panel;
    i2c_master_bus_handle_t _i2c = nullptr;

public:
    // Build the bus/panel objects and the I2C bus they need. Must be called
    // exactly once, before init(); nothing else on this object is valid until
    // it has run. Unlike the Tab5's configure() this touches no power rails --
    // the board has none to sequence.
    bool configure(void)
    {
        i2c_master_bus_config_t bus_cfg = {};
        bus_cfg.i2c_port   = NARYAV4_I2C_PORT;
        bus_cfg.sda_io_num = FMRB_PIN_I2C1_SDA;
        bus_cfg.scl_io_num = FMRB_PIN_I2C1_SCL;
        bus_cfg.clk_source = I2C_CLK_SRC_DEFAULT;
        bus_cfg.glitch_ignore_cnt = 7;
        // The board fits 2.2k pull-ups; the internal ones would only fight
        // them, and they are far too weak for this bus anyway.
        bus_cfg.flags.enable_internal_pullup = false;
        if (i2c_new_master_bus(&bus_cfg, &_i2c) != ESP_OK) {
            FMRB_LOGE("naryav4_hdmi", "I2C bus init failed (SDA=%d SCL=%d)",
                      (int)FMRB_PIN_I2C1_SDA, (int)FMRB_PIN_I2C1_SCL);
            return false;
        }

        {
            auto cfg = _bus.config();
            cfg.bus_id         = 0;
            cfg.lane_num       = NARYAV4_DSI_LANES;
            cfg.lane_mbps      = NARYAV4_DSI_LANE_MBPS;
            cfg.ldo_chan_id    = NARYAV4_DSI_LDO_CHAN;
            cfg.ldo_voltage_mv = NARYAV4_DSI_LDO_MV;
            _bus.config(cfg);
        }

        {
            auto cfg = _panel.config();
            cfg.memory_width    = NARYAV4_HDMI_W;
            cfg.memory_height   = NARYAV4_HDMI_H;
            cfg.panel_width     = NARYAV4_HDMI_W;
            cfg.panel_height    = NARYAV4_HDMI_H;
            cfg.offset_x        = 0;
            cfg.offset_y        = 0;
            cfg.offset_rotation = 0;
            cfg.readable        = true;
            cfg.rgb_order       = true;
            cfg.bus_shared      = false;
            cfg.pin_cs          = -1;
            cfg.pin_rst         = -1;
            _panel.config(cfg);
        }
        _panel.setBus(&_bus);
        _panel.setI2cBus(_i2c);
        setPanel(&_panel);
        return true;
    }

    // Direct pointer to the esp_lcd DPI frame buffer (RGB888, 800x600, row
    // stride = 800*3 bytes). Valid after init(). This is what PPA SRM writes.
    void *getFrameBuffer(void) { return _panel.getFrameBuffer(); }

    // The board I2C bus, for everything else that lives on it (the ES8311
    // codec, mruby app transactions). Valid after configure().
    i2c_master_bus_handle_t i2cBus(void) const { return _i2c; }
};
