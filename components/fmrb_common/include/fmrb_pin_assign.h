#pragma once

#ifndef CONFIG_IDF_TARGET_LINUX
#include "driver/gpio.h"

// ============================================================
// Pin assignments for Modern boards (ESP32-P4): TAB5 / NARYAv4 / COREP4X
// The P4 boards share few pins, so they get a block each. Every block must
// define the same macro names -- a board section that leaves one out does not
// fail here, it fails in the pin manager (which is how the ATOM section came
// to be unbuildable).
// NOTE: in the Tab5 block, only the Keyboard / touch / backlight pins are
// confirmed. Pins marked TODO are GPIO_NUM_NC placeholders until verified
// against the Tab5 schematic; register_system_pin / HAL gpio calls skip NC
// safely.
// ============================================================
#if defined(FMRB_HW_TAB5)

// Tab5 Keyboard accessory (STM32F030 @ I2C 0x6D)
#define FMRB_PIN_KBD_I2C_SDA   GPIO_NUM_0
#define FMRB_PIN_KBD_I2C_SCL   GPIO_NUM_1
#define FMRB_PIN_KBD_INT       GPIO_NUM_50

// Body capacitive touch (GT911/ST7123 @ I2C 0x55) + display backlight.
// The DSI panel and touch are driven via LovyanGFX; these are informational
// (LovyanGFX configures the bus/INT itself from its panel config).
#define FMRB_PIN_TOUCH_I2C_SDA GPIO_NUM_31
#define FMRB_PIN_TOUCH_I2C_SCL GPIO_NUM_32
#define FMRB_PIN_TOUCH_INT     GPIO_NUM_23
#define FMRB_PIN_LCD_BACKLIGHT GPIO_NUM_22

// Generic I2C (reuse the body touch bus as I2C1 for now)
#define FMRB_PIN_I2C1_SDA      GPIO_NUM_31
#define FMRB_PIN_I2C1_SCL      GPIO_NUM_32
// I2C2 = Tab5 Grove port (GPIO53/54). Same dual-role convention as Retro's
// GROVE port 2: either an I2C bus or serial MIDI out (TX rides SDA); the
// pin manager arbitrates at open time.
#define FMRB_PIN_I2C2_SDA      GPIO_NUM_53
#define FMRB_PIN_I2C2_SCL      GPIO_NUM_54

// Restricted pins (TODO: set real ESP32-P4 flash/PSRAM/strap pins)
#define FMRB_PIN_RESTRICTED_BOOT    GPIO_NUM_NC
#define FMRB_PIN_RESTRICTED_JTAG    GPIO_NUM_NC
// USB-Serial-JTAG data pins (P4 default: D-=GPIO24, D+=GPIO25). This is
// the USB-C flash/console link; reserving them keeps a user app from
// acquiring the pins and killing the serial console. The USB-A host port
// uses the HS OTG PHY's dedicated pads (not GPIO-muxed), so it needs no
// entry here. Note the OTG-FS alternative pins GPIO26/27 are already
// taken by I2S audio on this board -- USB must stay on the HS PHY.
#define FMRB_PIN_RESTRICTED_USB_DN  GPIO_NUM_24
#define FMRB_PIN_RESTRICTED_USB_DP  GPIO_NUM_25
#define FMRB_PIN_RESTRICTED_PSRAM0  GPIO_NUM_NC
#define FMRB_PIN_RESTRICTED_PSRAM1  GPIO_NUM_NC
#define FMRB_PIN_RESTRICTED_PSRAM2  GPIO_NUM_NC
#define FMRB_PIN_RESTRICTED_STRAP1  GPIO_NUM_NC
#define FMRB_PIN_RESTRICTED_STRAP2  GPIO_NUM_NC

// microSD. Modern wires the slot to the P4's SDMMC host (slot 0), not to a
// SPI bus, so the SPI pins stay NC and FMRB_SD_HOST_SDMMC selects the other
// bring-up path in fmrb_hal_file_esp32.c. There is no card-detect line to
// the P4: the mount code treats "no detect pin" as "assume a card is in".
#define FMRB_SD_HOST_SDMMC     1
#define FMRB_PIN_SD_CLK        GPIO_NUM_43
#define FMRB_PIN_SD_CMD        GPIO_NUM_44
#define FMRB_PIN_SD_D0         GPIO_NUM_39
#define FMRB_PIN_SD_D1         GPIO_NUM_40
#define FMRB_PIN_SD_D2         GPIO_NUM_41
#define FMRB_PIN_SD_D3         GPIO_NUM_42

// Audio: ES8388 (out) and ES7210 (in) share one I2S bus. The I2S peripheral
// is set up from audio_p4_hw.c's own constants; these carry the same numbers
// so the pin manager knows the lines (change both together).
#define FMRB_PIN_I2S_MCLK      GPIO_NUM_30
#define FMRB_PIN_I2S_SCLK      GPIO_NUM_27
#define FMRB_PIN_I2S_LRCK      GPIO_NUM_29
#define FMRB_PIN_I2S_DOUT      GPIO_NUM_26
#define FMRB_PIN_I2S_DIN       GPIO_NUM_28

// Radio: ESP32-C6 over SDIO. esp_hosted takes the lines from
// config/boards/tab5/sdkconfig.defaults; these name the same numbers for the pin
// manager, which checks them against sdkconfig when it is built.
#define FMRB_PIN_SDIO_CLK      GPIO_NUM_12
#define FMRB_PIN_SDIO_CMD      GPIO_NUM_13
#define FMRB_PIN_SDIO_D0       GPIO_NUM_11
#define FMRB_PIN_SDIO_D1       GPIO_NUM_10
#define FMRB_PIN_SDIO_D2       GPIO_NUM_9
#define FMRB_PIN_SDIO_D3       GPIO_NUM_8
#define FMRB_PIN_RADIO_EN      GPIO_NUM_15  // esp_hosted's reset line to the C6

// Not applicable / not yet mapped on Tab5 (no WROVER child chip). NC = unused.
#define FMRB_PIN_SD_CS         GPIO_NUM_NC
#define FMRB_PIN_SD_MOSI       GPIO_NUM_NC
#define FMRB_PIN_SD_SCLK       GPIO_NUM_NC
#define FMRB_PIN_SD_MISO       GPIO_NUM_NC
#define FMRB_PIN_SD_DETECT     GPIO_NUM_NC
#define FMRB_PIN_GFX_SPI_MOSI  GPIO_NUM_NC
#define FMRB_PIN_GFX_SPI_MISO  GPIO_NUM_NC
#define FMRB_PIN_GFX_SPI_SCLK  GPIO_NUM_NC
#define FMRB_PIN_GFX_SPI_CS    GPIO_NUM_NC
#define FMRB_PIN_GFX_SPI_INTR  GPIO_NUM_NC
#define FMRB_PIN_GFX_UART_TX   GPIO_NUM_NC
#define FMRB_PIN_GFX_UART_RX   GPIO_NUM_NC
#define FMRB_PIN_GFX_UART_RTS  GPIO_NUM_NC
#define FMRB_PIN_GFX_UART_CTS  GPIO_NUM_NC
#define FMRB_PIN_USB_POWER     GPIO_NUM_NC
#define FMRB_PIN_STATUS_LED    GPIO_NUM_NC
#define FMRB_PIN_ERROR_LED     GPIO_NUM_NC
#define FMRB_PIN_WROVER_RESET  GPIO_NUM_NC
#define FMRB_PIN_BUTTON_UP     GPIO_NUM_NC
#define FMRB_PIN_BUTTON_DOWN   GPIO_NUM_NC
#define FMRB_PIN_BUTTON_ENTER  GPIO_NUM_NC

// ============================================================
// Pin assignments for Narya board v4 (ESP32-P4, HDMI)
//
// The board is still being designed; these are the pins of its bring-up
// hardware, the Waveshare ESP32-P4-Nano (the final board's reference
// design), read off the published schematic -- see doc/naryav4/report/p0.md.
// Expect to swap values here, and only here, when the real board arrives.
//
// Pins occupied on the board but never driven by us:
//   GPIO28-31, 34, 35, 49-52  100M Ethernet PHY (IP101GRI, RMII). Ethernet
//                             is out of scope for this machine, but the
//                             traces exist, so treat them as reserved.
//                             GPIO35 doubles as the BOOT strap/button.
//   USB-A host                HS OTG PHY dedicated pads, not GPIO-muxed.
//   MIPI-DSI                  dedicated pads (2 data lanes + clock).
// ============================================================
#elif defined(FMRB_HW_NARYAV4)

// No keyboard accessory and no touch panel: this machine drives an HDMI
// monitor and takes its input from USB. The backlight is the monitor's
// business too.
#define FMRB_PIN_KBD_I2C_SDA   GPIO_NUM_NC
#define FMRB_PIN_KBD_I2C_SCL   GPIO_NUM_NC
#define FMRB_PIN_KBD_INT       GPIO_NUM_NC
#define FMRB_PIN_TOUCH_I2C_SDA GPIO_NUM_NC
#define FMRB_PIN_TOUCH_I2C_SCL GPIO_NUM_NC
#define FMRB_PIN_TOUCH_INT     GPIO_NUM_NC
#define FMRB_PIN_LCD_BACKLIGHT GPIO_NUM_NC

// One I2C bus for the whole board: the DSI connector (LT8912B bridge on the
// Olimex adapter), the CSI connector, the ES8311 codec (0x18) and the pin
// header all hang off it. Pull-ups are fitted on the board. The display
// owns the bus and audio borrows the handle, exactly as on Tab5 -- only the
// pins differ (31/32 there, 7/8 here).
#define FMRB_PIN_I2C1_SDA      GPIO_NUM_7
#define FMRB_PIN_I2C1_SCL      GPIO_NUM_8
// No second bus: the pins Tab5 gives its Grove port (53/54) drive the
// speaker amplifier and the C6's EN line on this board.
#define FMRB_PIN_I2C2_SDA      GPIO_NUM_NC
#define FMRB_PIN_I2C2_SCL      GPIO_NUM_NC

// Restricted pins
// BOOT strap / button (shared with the Ethernet PHY block).
#define FMRB_PIN_RESTRICTED_BOOT    GPIO_NUM_35
#define FMRB_PIN_RESTRICTED_JTAG    GPIO_NUM_NC
// The USB-C console. Same role as Tab5's entry in these two slots -- keep a
// user app from acquiring the pins and killing the serial console -- but a
// different link: this board bridges UART0 (TX=37 / RX=38) through a CH343P
// rather than using the P4's USB-Serial-JTAG. The USB-A host port is on the
// HS OTG PHY's dedicated pads and needs no entry.
#define FMRB_PIN_RESTRICTED_USB_DN  GPIO_NUM_37
#define FMRB_PIN_RESTRICTED_USB_DP  GPIO_NUM_38
// PSRAM is in package on the P4; no GPIO to reserve.
#define FMRB_PIN_RESTRICTED_PSRAM0  GPIO_NUM_NC
#define FMRB_PIN_RESTRICTED_PSRAM1  GPIO_NUM_NC
#define FMRB_PIN_RESTRICTED_PSRAM2  GPIO_NUM_NC
#define FMRB_PIN_RESTRICTED_STRAP1  GPIO_NUM_NC
#define FMRB_PIN_RESTRICTED_STRAP2  GPIO_NUM_NC

// microSD on the P4's SDMMC host (slot 0), same wiring as Tab5 -- both
// follow the Espressif reference design. No card-detect line either, so the
// mount code assumes a card is in.
#define FMRB_SD_HOST_SDMMC     1
#define FMRB_PIN_SD_CLK        GPIO_NUM_43
#define FMRB_PIN_SD_CMD        GPIO_NUM_44
#define FMRB_PIN_SD_D0         GPIO_NUM_39
#define FMRB_PIN_SD_D1         GPIO_NUM_40
#define FMRB_PIN_SD_D2         GPIO_NUM_41
#define FMRB_PIN_SD_D3         GPIO_NUM_42

// Audio: one ES8311 codec (I2C 0x18 on the bus above) for both playback and
// the on-board microphone, plus an NS4150B speaker amplifier whose enable is
// a plain GPIO here (Tab5 reaches its amplifier through a PI4IO expander).
// The I2S peripheral is still configured from audio_p4_hw.c's own constants;
// P3 moves it onto these (doc/naryav4/plan.md).
#define FMRB_PIN_I2S_MCLK      GPIO_NUM_13
#define FMRB_PIN_I2S_SCLK      GPIO_NUM_12
#define FMRB_PIN_I2S_LRCK      GPIO_NUM_10
#define FMRB_PIN_I2S_DOUT      GPIO_NUM_9   // P4 -> codec DAC (DSDIN)
#define FMRB_PIN_I2S_DIN       GPIO_NUM_11  // codec ADC -> P4 (ASDOUT)
#define FMRB_PIN_AUDIO_AMP_EN  GPIO_NUM_53

// Radio: ESP32-C6 over SDIO. The lines belong to esp_hosted and are set in
// config/boards/naryav4/sdkconfig.defaults; these name the same numbers for the pin
// manager, which checks them against sdkconfig when it is built.
#define FMRB_PIN_SDIO_CLK      GPIO_NUM_18
#define FMRB_PIN_SDIO_CMD      GPIO_NUM_19
#define FMRB_PIN_SDIO_D0       GPIO_NUM_14
#define FMRB_PIN_SDIO_D1       GPIO_NUM_15
#define FMRB_PIN_SDIO_D2       GPIO_NUM_16
#define FMRB_PIN_SDIO_D3       GPIO_NUM_17
#define FMRB_PIN_RADIO_EN      GPIO_NUM_54

// The 100M Ethernet PHY's RMII lines (doc/naryav4/report/p0.md; GPIO35, the
// ninth, is FMRB_PIN_RESTRICTED_BOOT above). Never driven by us, but wired on
// the board. Which signal each one carries is not recorded here.
#define FMRB_PIN_ETH_RMII_0    GPIO_NUM_28
#define FMRB_PIN_ETH_RMII_1    GPIO_NUM_29
#define FMRB_PIN_ETH_RMII_2    GPIO_NUM_30
#define FMRB_PIN_ETH_RMII_3    GPIO_NUM_31
#define FMRB_PIN_ETH_RMII_4    GPIO_NUM_34
#define FMRB_PIN_ETH_RMII_5    GPIO_NUM_49
#define FMRB_PIN_ETH_RMII_6    GPIO_NUM_50
#define FMRB_PIN_ETH_RMII_7    GPIO_NUM_51
#define FMRB_PIN_ETH_RMII_8    GPIO_NUM_52

// Not applicable on this board (no WROVER child chip, no LEDs, no buttons
// beyond BOOT, no SPI SD).
#define FMRB_PIN_SD_CS         GPIO_NUM_NC
#define FMRB_PIN_SD_MOSI       GPIO_NUM_NC
#define FMRB_PIN_SD_SCLK       GPIO_NUM_NC
#define FMRB_PIN_SD_MISO       GPIO_NUM_NC
#define FMRB_PIN_SD_DETECT     GPIO_NUM_NC
#define FMRB_PIN_GFX_SPI_MOSI  GPIO_NUM_NC
#define FMRB_PIN_GFX_SPI_MISO  GPIO_NUM_NC
#define FMRB_PIN_GFX_SPI_SCLK  GPIO_NUM_NC
#define FMRB_PIN_GFX_SPI_CS    GPIO_NUM_NC
#define FMRB_PIN_GFX_SPI_INTR  GPIO_NUM_NC
#define FMRB_PIN_GFX_UART_TX   GPIO_NUM_NC
#define FMRB_PIN_GFX_UART_RX   GPIO_NUM_NC
#define FMRB_PIN_GFX_UART_RTS  GPIO_NUM_NC
#define FMRB_PIN_GFX_UART_CTS  GPIO_NUM_NC
#define FMRB_PIN_USB_POWER     GPIO_NUM_NC
#define FMRB_PIN_STATUS_LED    GPIO_NUM_NC
#define FMRB_PIN_ERROR_LED     GPIO_NUM_NC
#define FMRB_PIN_WROVER_RESET  GPIO_NUM_NC
#define FMRB_PIN_BUTTON_UP     GPIO_NUM_NC
#define FMRB_PIN_BUTTON_DOWN   GPIO_NUM_NC
#define FMRB_PIN_BUTTON_ENTER  GPIO_NUM_NC

// ============================================================
// Pin assignments for M5Stack CoreP4X (Stamp-P4X, ESP32-P4NRW32X)
//
// From M5Stack's CoreP4X documentation page (pin tables), the board bring-up
// in M5GFX (managed_components/m5stack__m5gfx, board_M5CoreP4X) and
// M5Unified, and the pin map of M5Stack's M5CoreP4X-UserDemo
// (doc/corep4x/report/c0.md). The panel's power, reset and backlight, the
// touch reset, the audio and speaker power, the USB host 5V and the microSD
// power and detect are not GPIOs: they are pins of the M5IOE1 expander
// (I2C 0x4F) on the internal bus.
//
// Pins occupied on the board but never driven by us:
//   GPIO28-33, 35, 36, 41, 52  100M Ethernet PHY (IP101GRI, RMII + reset).
//                             GPIO35 doubles as the BOOT strap.
//   GPIO13 / GPIO49           infrared receiver / transmitter.
//   GPIO24 / GPIO25           the USB-C host port (USB_PHY_SEL is burned so
//                             that the debug port moved to GPIO26/27).
//   MIPI-DSI, USB-A host      dedicated pads.
// ============================================================
#elif defined(FMRB_HW_COREP4X)

// No keyboard accessory. The touch panel (CST3530, I2C 0x58) is on the
// internal bus below, driven by LovyanGFX like the Tab5's; its reset is
// M5IOE1 pin 8.
#define FMRB_PIN_KBD_I2C_SDA   GPIO_NUM_NC
#define FMRB_PIN_KBD_I2C_SCL   GPIO_NUM_NC
#define FMRB_PIN_KBD_INT       GPIO_NUM_NC
#define FMRB_PIN_TOUCH_I2C_SDA GPIO_NUM_11
#define FMRB_PIN_TOUCH_I2C_SCL GPIO_NUM_9
#define FMRB_PIN_TOUCH_INT     GPIO_NUM_1
// The backlight is the M5IOE1's PWM (its pin 9), not a GPIO.
#define FMRB_PIN_LCD_BACKLIGHT GPIO_NUM_NC

// The internal I2C bus: M5IOE1 (0x4F), M5PM1 (0x6E), touch (0x58), ES8311
// (0x18), ES7210 (0x40), RX8130CE (0x32), LSM6DS3TR-C (0x6A) -- and the C6
// add-on's I2C lines. The display owns the bus and lends it out, as on the
// other P4 boards.
#define FMRB_PIN_I2C1_SDA      GPIO_NUM_11
#define FMRB_PIN_I2C1_SCL      GPIO_NUM_9
// I2C2 = PORT.A (Grove, yellow G18 / white G16). Its 5V is M5IOE1 pin 5
// (doc/corep4x C1).
#define FMRB_PIN_I2C2_SDA      GPIO_NUM_18
#define FMRB_PIN_I2C2_SCL      GPIO_NUM_16

// Restricted pins
#define FMRB_PIN_RESTRICTED_BOOT    GPIO_NUM_35
#define FMRB_PIN_RESTRICTED_JTAG    GPIO_NUM_NC
// The USB-C debug port: the P4's USB-Serial-JTAG, moved to GPIO26/27 by the
// USB_PHY_SEL eFuse M5Stack burns at the factory. Reserving them keeps a user
// app from acquiring the pins and killing the serial console.
#define FMRB_PIN_RESTRICTED_USB_DN  GPIO_NUM_26
#define FMRB_PIN_RESTRICTED_USB_DP  GPIO_NUM_27
// PSRAM is in package on the P4; no GPIO to reserve.
#define FMRB_PIN_RESTRICTED_PSRAM0  GPIO_NUM_NC
#define FMRB_PIN_RESTRICTED_PSRAM1  GPIO_NUM_NC
#define FMRB_PIN_RESTRICTED_PSRAM2  GPIO_NUM_NC
#define FMRB_PIN_RESTRICTED_STRAP1  GPIO_NUM_NC
#define FMRB_PIN_RESTRICTED_STRAP2  GPIO_NUM_NC

// microSD is on a SPI bus here (CS G50, MOSI G7, MISO G8, SCK G10): the SoC's
// SDMMC host is the C6 add-on's. Its power (the L3B rail, M5IOE1 pin 12) and
// its card detect (M5IOE1 pin 13) are on the expander, which the display task
// brings up after the filesystem: so the card is mounted late, once the
// display is up (fmrb_hal_file_mount_sd_late, from the kernel's start), and
// the detect line is not a GPIO (the mount itself decides).
#define FMRB_PIN_SD_CS         GPIO_NUM_50
#define FMRB_PIN_SD_MOSI       GPIO_NUM_7
#define FMRB_PIN_SD_SCLK       GPIO_NUM_10
#define FMRB_PIN_SD_MISO       GPIO_NUM_8
#define FMRB_PIN_SD_DETECT     GPIO_NUM_NC
#define FMRB_SD_MOUNT_LATE     1

// Audio: ES8311 (playback) + ES7210 (two microphones) on one I2S bus, the
// AW8737A amplifier powered through the M5IOE1. Brought up in doc/corep4x
// C1; the pins are named now so the pin manager keeps apps off them.
#define FMRB_PIN_I2S_MCLK      GPIO_NUM_2
#define FMRB_PIN_I2S_SCLK      GPIO_NUM_6
#define FMRB_PIN_I2S_LRCK      GPIO_NUM_4
#define FMRB_PIN_I2S_DOUT      GPIO_NUM_3   // P4 -> ES8311 (DSDIN)
#define FMRB_PIN_I2S_DIN       GPIO_NUM_5   // ES7210 (SDOUT1) -> P4

// Radio: the Stamp-AddOn C6 over SDIO (slot 1). esp_hosted takes the lines
// from config/boards/corep4x/sdkconfig.defaults; these name the same numbers for the
// pin manager, which checks them against sdkconfig when it is built.
#define FMRB_PIN_SDIO_CLK      GPIO_NUM_43
#define FMRB_PIN_SDIO_CMD      GPIO_NUM_44
#define FMRB_PIN_SDIO_D0       GPIO_NUM_45
#define FMRB_PIN_SDIO_D1       GPIO_NUM_46
#define FMRB_PIN_SDIO_D2       GPIO_NUM_47
#define FMRB_PIN_SDIO_D3       GPIO_NUM_48
#define FMRB_PIN_RADIO_EN      GPIO_NUM_42  // esp_hosted's reset line to the C6

// The Ethernet PHY's lines (RMII and its reset). Never driven by us, but
// wired on the board.
#define FMRB_PIN_ETH_RMII_0    GPIO_NUM_28
#define FMRB_PIN_ETH_RMII_1    GPIO_NUM_29
#define FMRB_PIN_ETH_RMII_2    GPIO_NUM_30
#define FMRB_PIN_ETH_RMII_3    GPIO_NUM_31
#define FMRB_PIN_ETH_RMII_4    GPIO_NUM_32
#define FMRB_PIN_ETH_RMII_5    GPIO_NUM_33
#define FMRB_PIN_ETH_RMII_6    GPIO_NUM_36
#define FMRB_PIN_ETH_RMII_7    GPIO_NUM_41
#define FMRB_PIN_ETH_RMII_8    GPIO_NUM_52

// Not applicable on this board (no WROVER child chip, no LEDs, no buttons --
// the power button belongs to the M5PM1).
#define FMRB_PIN_GFX_SPI_MOSI  GPIO_NUM_NC
#define FMRB_PIN_GFX_SPI_MISO  GPIO_NUM_NC
#define FMRB_PIN_GFX_SPI_SCLK  GPIO_NUM_NC
#define FMRB_PIN_GFX_SPI_CS    GPIO_NUM_NC
#define FMRB_PIN_GFX_SPI_INTR  GPIO_NUM_NC
#define FMRB_PIN_GFX_UART_TX   GPIO_NUM_NC
#define FMRB_PIN_GFX_UART_RX   GPIO_NUM_NC
#define FMRB_PIN_GFX_UART_RTS  GPIO_NUM_NC
#define FMRB_PIN_GFX_UART_CTS  GPIO_NUM_NC
#define FMRB_PIN_USB_POWER     GPIO_NUM_NC
#define FMRB_PIN_STATUS_LED    GPIO_NUM_NC
#define FMRB_PIN_ERROR_LED     GPIO_NUM_NC
#define FMRB_PIN_WROVER_RESET  GPIO_NUM_NC
#define FMRB_PIN_BUTTON_UP     GPIO_NUM_NC
#define FMRB_PIN_BUTTON_DOWN   GPIO_NUM_NC
#define FMRB_PIN_BUTTON_ENTER  GPIO_NUM_NC

// ============================================================
// Pin assignments for M5Stack AtomS3R (ESP32-S3-PICO-1-N8R8)
// Checked against the board schematic and on the device
// (doc/headless_s3/report/h0.md). No WROVER, no SD slot, no USB host: the
// USB-C port is the S3's own USB-Serial-JTAG (console + flashing).
// Must come before the Narya v3 default below, which would otherwise take it.
// ============================================================
#elif defined(FMRB_HW_ATOMS3R)

// Restricted pins
#define FMRB_PIN_RESTRICTED_BOOT    GPIO_NUM_NC  // GPIO0 is the system I2C SCL (see below)
#define FMRB_PIN_RESTRICTED_JTAG    GPIO_NUM_NC  // GPIO3 is not bonded out
#define FMRB_PIN_RESTRICTED_USB_DN  GPIO_NUM_19  // USB-Serial-JTAG console
#define FMRB_PIN_RESTRICTED_USB_DP  GPIO_NUM_20
#define FMRB_PIN_RESTRICTED_PSRAM0  GPIO_NUM_35  // in-package octal PSRAM (33-37)
#define FMRB_PIN_RESTRICTED_PSRAM1  GPIO_NUM_36
#define FMRB_PIN_RESTRICTED_PSRAM2  GPIO_NUM_37
#define FMRB_PIN_RESTRICTED_STRAP1  GPIO_NUM_NC  // GPIO45 is the system I2C SDA; VDD_SPI fixed by eFuse
#define FMRB_PIN_RESTRICTED_STRAP2  GPIO_NUM_46  // strap, not bonded out

// System I2C: LP5562 (0x30, LCD backlight on its W output) + BMI270 (0x68,
// BMM150 behind its aux port). 2.2K pull-ups on the board. GPIO0 and GPIO45
// are straps, but their pull-ups already hold the boot values, so they are
// not reserved: an app opening I2C unit 1 has to be able to take them.
#define FMRB_PIN_I2C1_SDA      GPIO_NUM_45
#define FMRB_PIN_I2C1_SCL      GPIO_NUM_0
// Grove (HY2.0-4P): connector pin 1 = GPIO1, pin 2 = GPIO2. No pull-ups.
#define FMRB_PIN_I2C2_SDA      GPIO_NUM_2
#define FMRB_PIN_I2C2_SCL      GPIO_NUM_1

// LCD: GC9107 or ST7735S (lot-dependent, told apart by the panel ID),
// 128x128, 3-wire SPI (no MISO).
#define FMRB_PIN_LCD_SPI_MOSI  GPIO_NUM_21
#define FMRB_PIN_LCD_SPI_SCLK  GPIO_NUM_15
#define FMRB_PIN_LCD_SPI_CS    GPIO_NUM_14
#define FMRB_PIN_LCD_SPI_DC    GPIO_NUM_42
#define FMRB_PIN_LCD_SPI_RST   GPIO_NUM_48
#define FMRB_PIN_LCD_BACKLIGHT GPIO_NUM_NC   // LP5562 W channel, not a GPIO

#define FMRB_PIN_IMU_INT       GPIO_NUM_16   // BMI270 INT1
#define FMRB_PIN_IR_TX         GPIO_NUM_47
#define FMRB_PIN_BUTTON_ENTER  GPIO_NUM_41   // active low, 10K pull-up

// Bottom headers (not claimed by the system): 1x5 = 3V3, G5, G6, G7, G8;
// 1x4 = G39, G38, 5V, GND.

// Not on this board
#define FMRB_PIN_SD_CS         GPIO_NUM_NC
#define FMRB_PIN_SD_MOSI       GPIO_NUM_NC
#define FMRB_PIN_SD_SCLK       GPIO_NUM_NC
#define FMRB_PIN_SD_MISO       GPIO_NUM_NC
#define FMRB_PIN_SD_DETECT     GPIO_NUM_NC
#define FMRB_PIN_GFX_SPI_MOSI  GPIO_NUM_NC
#define FMRB_PIN_GFX_SPI_MISO  GPIO_NUM_NC
#define FMRB_PIN_GFX_SPI_SCLK  GPIO_NUM_NC
#define FMRB_PIN_GFX_SPI_CS    GPIO_NUM_NC
#define FMRB_PIN_GFX_SPI_INTR  GPIO_NUM_NC
#define FMRB_PIN_GFX_UART_TX   GPIO_NUM_NC
#define FMRB_PIN_GFX_UART_RX   GPIO_NUM_NC
#define FMRB_PIN_GFX_UART_RTS  GPIO_NUM_NC
#define FMRB_PIN_GFX_UART_CTS  GPIO_NUM_NC
#define FMRB_PIN_USB_POWER     GPIO_NUM_NC
#define FMRB_PIN_STATUS_LED    GPIO_NUM_NC   // the green LED is driven by a helper MCU
#define FMRB_PIN_ERROR_LED     GPIO_NUM_NC
#define FMRB_PIN_WROVER_RESET  GPIO_NUM_NC
#define FMRB_PIN_BUTTON_UP     GPIO_NUM_NC
#define FMRB_PIN_BUTTON_DOWN   GPIO_NUM_NC
#define FMRB_PIN_KBD_I2C_SDA   GPIO_NUM_NC
#define FMRB_PIN_KBD_I2C_SCL   GPIO_NUM_NC
#define FMRB_PIN_KBD_INT       GPIO_NUM_NC
#define FMRB_PIN_TOUCH_I2C_SDA GPIO_NUM_NC
#define FMRB_PIN_TOUCH_I2C_SCL GPIO_NUM_NC
#define FMRB_PIN_TOUCH_INT     GPIO_NUM_NC

// ============================================================
// Pin assignments for M5Stack StickS3 (ESP32-S3-PICO-1-N8R8)
// From the board schematic and M5GFX / M5Unified, checked on the device
// (doc/headless_s3/report/m3s.md). Same chip and the same headless setup as
// the AtomS3R: no WROVER, no SD slot, no USB host; the USB-C port is the S3's
// own USB-Serial-JTAG. Power is managed by the M5PM1 (a PY32 MCU) on the
// system I2C bus: it switches the S3's own 3.3 V rail (on by a click of the
// power button, off by a double click) and the LCD / audio rail (its G2),
// so there is no hold pin for the S3 to drive.
// ============================================================
#elif defined(FMRB_HW_STICKS3)

// Restricted pins
#define FMRB_PIN_RESTRICTED_BOOT    GPIO_NUM_0   // driven by the M5PM1 (BOOT_OUT) for download mode
#define FMRB_PIN_RESTRICTED_JTAG    GPIO_NUM_NC  // GPIO3 is a Hat2 pin; JTAG source is not strapped
#define FMRB_PIN_RESTRICTED_USB_DN  GPIO_NUM_19  // USB-Serial-JTAG console
#define FMRB_PIN_RESTRICTED_USB_DP  GPIO_NUM_20
#define FMRB_PIN_RESTRICTED_PSRAM0  GPIO_NUM_35  // in-package octal PSRAM (33-37)
#define FMRB_PIN_RESTRICTED_PSRAM1  GPIO_NUM_36
#define FMRB_PIN_RESTRICTED_PSRAM2  GPIO_NUM_37
#define FMRB_PIN_RESTRICTED_STRAP1  GPIO_NUM_NC  // GPIO45 is the LCD DC; VDD_SPI fixed by eFuse
#define FMRB_PIN_RESTRICTED_STRAP2  GPIO_NUM_NC  // GPIO46 is the IR LED, held low by its FET's pull-down

// System I2C: M5PM1 power manager (0x6E), BMI270 (0x68), and the ES8311
// codec (0x18) behind a level shifter that is powered only while the
// LCD / audio rail is on. 2.2K pull-ups on the board.
#define FMRB_PIN_I2C1_SDA      GPIO_NUM_47
#define FMRB_PIN_I2C1_SCL      GPIO_NUM_48
// Grove (HY2.0-4P): yellow = G9, white = G10. No pull-ups.
#define FMRB_PIN_I2C2_SDA      GPIO_NUM_9
#define FMRB_PIN_I2C2_SCL      GPIO_NUM_10

// LCD: ST7789P3, 135x240, 3-wire SPI (no MISO). Powered from the rail the
// M5PM1's G2 switches.
#define FMRB_PIN_LCD_SPI_MOSI  GPIO_NUM_39
#define FMRB_PIN_LCD_SPI_SCLK  GPIO_NUM_40
#define FMRB_PIN_LCD_SPI_CS    GPIO_NUM_41
#define FMRB_PIN_LCD_SPI_DC    GPIO_NUM_45
#define FMRB_PIN_LCD_SPI_RST   GPIO_NUM_21
#define FMRB_PIN_LCD_BACKLIGHT GPIO_NUM_38   // PWM, active high (through a FET)

// ES8311 codec (not driven yet; the board builds without sound output).
#define FMRB_PIN_I2S_MCLK      GPIO_NUM_18
#define FMRB_PIN_I2S_SCLK      GPIO_NUM_17
#define FMRB_PIN_I2S_LRCK      GPIO_NUM_15
#define FMRB_PIN_I2S_DOUT      GPIO_NUM_14
#define FMRB_PIN_I2S_DIN       GPIO_NUM_16

#define FMRB_PIN_PM1_IRQ       GPIO_NUM_13   // M5PM1 G1, interrupt out
#define FMRB_PIN_IR_TX         GPIO_NUM_46
#define FMRB_PIN_IR_RX         GPIO_NUM_42
// Buttons: KEY1 (the large one on the face, M5Unified's BtnA) and KEY2 (the
// side one, BtnB), each active low with a 10K pull-up. The third button
// (power) belongs to the M5PM1 and is not a GPIO.
#define FMRB_PIN_BUTTON_ENTER  GPIO_NUM_11   // KEY1
#define FMRB_PIN_BUTTON_DOWN   GPIO_NUM_12   // KEY2
#define FMRB_PIN_BUTTON_UP     GPIO_NUM_NC

// Hat2 header (not claimed by the system): G1-G8, G43, G44 (and G0, above).

// Not on this board
#define FMRB_PIN_SD_CS         GPIO_NUM_NC
#define FMRB_PIN_SD_MOSI       GPIO_NUM_NC
#define FMRB_PIN_SD_SCLK       GPIO_NUM_NC
#define FMRB_PIN_SD_MISO       GPIO_NUM_NC
#define FMRB_PIN_SD_DETECT     GPIO_NUM_NC
#define FMRB_PIN_GFX_SPI_MOSI  GPIO_NUM_NC
#define FMRB_PIN_GFX_SPI_MISO  GPIO_NUM_NC
#define FMRB_PIN_GFX_SPI_SCLK  GPIO_NUM_NC
#define FMRB_PIN_GFX_SPI_CS    GPIO_NUM_NC
#define FMRB_PIN_GFX_SPI_INTR  GPIO_NUM_NC
#define FMRB_PIN_GFX_UART_TX   GPIO_NUM_NC
#define FMRB_PIN_GFX_UART_RX   GPIO_NUM_NC
#define FMRB_PIN_GFX_UART_RTS  GPIO_NUM_NC
#define FMRB_PIN_GFX_UART_CTS  GPIO_NUM_NC
#define FMRB_PIN_USB_POWER     GPIO_NUM_NC
#define FMRB_PIN_STATUS_LED    GPIO_NUM_NC   // the green LED is the M5PM1's
#define FMRB_PIN_ERROR_LED     GPIO_NUM_NC
#define FMRB_PIN_WROVER_RESET  GPIO_NUM_NC
#define FMRB_PIN_KBD_I2C_SDA   GPIO_NUM_NC
#define FMRB_PIN_KBD_I2C_SCL   GPIO_NUM_NC
#define FMRB_PIN_KBD_INT       GPIO_NUM_NC
#define FMRB_PIN_TOUCH_I2C_SDA GPIO_NUM_NC
#define FMRB_PIN_TOUCH_I2C_SCL GPIO_NUM_NC
#define FMRB_PIN_TOUCH_INT     GPIO_NUM_NC

// ============================================================
// Pin assignments for M5Stack StopWatch (ESP32-S3R8, 16MB flash)
// From the board's documentation (docs.m5stack.com, StopWatch) and M5GFX /
// M5Unified (board_M5StopWatch), checked on the device
// (doc/stopwatch_timer/report/w1.md). The same headless shape as the
// StickS3: no WROVER, no SD slot, no USB host; the USB-C port is the S3's
// own USB-Serial-JTAG. The M5PM1 (0x6E) switches the S3's rails (power
// button: click on / reset, double click off); the M5IOE1 I/O expander
// (0x4F) powers and resets the panel and drives the vibration motor (its
// PWM 1 on IO9).
// ============================================================
#elif defined(FMRB_HW_STOPWATCH)

// Restricted pins
#define FMRB_PIN_RESTRICTED_BOOT    GPIO_NUM_0   // BOOT, on the rear header
#define FMRB_PIN_RESTRICTED_JTAG    GPIO_NUM_NC  // GPIO3 is a rear header pin; JTAG source is not strapped
#define FMRB_PIN_RESTRICTED_USB_DN  GPIO_NUM_19  // USB-Serial-JTAG console
#define FMRB_PIN_RESTRICTED_USB_DP  GPIO_NUM_20
#define FMRB_PIN_RESTRICTED_PSRAM0  GPIO_NUM_35  // in-package octal PSRAM (33-37)
#define FMRB_PIN_RESTRICTED_PSRAM1  GPIO_NUM_36
#define FMRB_PIN_RESTRICTED_PSRAM2  GPIO_NUM_37
#define FMRB_PIN_RESTRICTED_STRAP1  GPIO_NUM_NC  // GPIO45 is panel data 3 (below)
#define FMRB_PIN_RESTRICTED_STRAP2  GPIO_NUM_NC  // GPIO46 is panel data 2 (below)

// System I2C: M5PM1 (0x6E), M5IOE1 (0x4F), CST820 touch (0x15), BMI270
// (0x68), RX8130 RTC (0x32), ES8311 codec (0x18).
#define FMRB_PIN_I2C1_SDA      GPIO_NUM_47
#define FMRB_PIN_I2C1_SCL      GPIO_NUM_48
// Grove (HY2.0-4P): yellow = G10, white = G11. No pull-ups.
#define FMRB_PIN_I2C2_SDA      GPIO_NUM_10
#define FMRB_PIN_I2C2_SCL      GPIO_NUM_11

// Panel: CO5300 AMOLED, 466x466 round, on quad SPI. MOSI is data line 0.
// Its power (M5IOE1 IO8) and reset (IO5) are on the expander, not GPIOs.
#define FMRB_PIN_LCD_SPI_MOSI  GPIO_NUM_41   // D0
#define FMRB_PIN_LCD_QSPI_D1   GPIO_NUM_42
#define FMRB_PIN_LCD_QSPI_D2   GPIO_NUM_46
#define FMRB_PIN_LCD_QSPI_D3   GPIO_NUM_45
#define FMRB_PIN_LCD_SPI_SCLK  GPIO_NUM_40
#define FMRB_PIN_LCD_SPI_CS    GPIO_NUM_39
#define FMRB_PIN_LCD_TE        GPIO_NUM_38   // tearing effect, input
#define FMRB_PIN_LCD_SPI_DC    GPIO_NUM_NC
#define FMRB_PIN_LCD_SPI_RST   GPIO_NUM_NC
#define FMRB_PIN_LCD_BACKLIGHT GPIO_NUM_NC   // AMOLED: brightness is a panel command

// ES8311 codec: the beep of audio_stopwatch.cpp (output only).
#define FMRB_PIN_I2S_MCLK      GPIO_NUM_18
#define FMRB_PIN_I2S_SCLK      GPIO_NUM_17
#define FMRB_PIN_I2S_LRCK      GPIO_NUM_15
#define FMRB_PIN_I2S_DOUT      GPIO_NUM_21   // to the codec (DSDIN)
#define FMRB_PIN_I2S_DIN       GPIO_NUM_16   // from the codec (ASDOUT)

#define FMRB_PIN_PM1_IRQ       GPIO_NUM_12   // M5PM1 G1, interrupt out
// Buttons, each active low: yellow (KEYA, M5Unified's BtnA) and blue
// (KEYB, BtnB). The power button belongs to the M5PM1.
#define FMRB_PIN_BUTTON_ENTER  GPIO_NUM_2    // yellow
#define FMRB_PIN_BUTTON_DOWN   GPIO_NUM_1    // blue
#define FMRB_PIN_BUTTON_UP     GPIO_NUM_NC

// Rear header (not claimed by the system): G3-G9, G0 (above), and the
// MUX_IO pair (G43/G44 or USB, switched by M5IOE1 IO1).

// Not on this board
#define FMRB_PIN_SD_CS         GPIO_NUM_NC
#define FMRB_PIN_SD_MOSI       GPIO_NUM_NC
#define FMRB_PIN_SD_SCLK       GPIO_NUM_NC
#define FMRB_PIN_SD_MISO       GPIO_NUM_NC
#define FMRB_PIN_SD_DETECT     GPIO_NUM_NC
#define FMRB_PIN_GFX_SPI_MOSI  GPIO_NUM_NC
#define FMRB_PIN_GFX_SPI_MISO  GPIO_NUM_NC
#define FMRB_PIN_GFX_SPI_SCLK  GPIO_NUM_NC
#define FMRB_PIN_GFX_SPI_CS    GPIO_NUM_NC
#define FMRB_PIN_GFX_SPI_INTR  GPIO_NUM_NC
#define FMRB_PIN_GFX_UART_TX   GPIO_NUM_NC
#define FMRB_PIN_GFX_UART_RX   GPIO_NUM_NC
#define FMRB_PIN_GFX_UART_RTS  GPIO_NUM_NC
#define FMRB_PIN_GFX_UART_CTS  GPIO_NUM_NC
#define FMRB_PIN_USB_POWER     GPIO_NUM_NC
#define FMRB_PIN_STATUS_LED    GPIO_NUM_NC   // the green LED is the M5PM1's
#define FMRB_PIN_ERROR_LED     GPIO_NUM_NC
#define FMRB_PIN_WROVER_RESET  GPIO_NUM_NC
#define FMRB_PIN_KBD_I2C_SDA   GPIO_NUM_NC
#define FMRB_PIN_KBD_I2C_SCL   GPIO_NUM_NC
#define FMRB_PIN_KBD_INT       GPIO_NUM_NC
#define FMRB_PIN_TOUCH_I2C_SDA GPIO_NUM_NC   // the touch is on the system I2C
#define FMRB_PIN_TOUCH_I2C_SCL GPIO_NUM_NC
#define FMRB_PIN_TOUCH_INT     GPIO_NUM_13   // CST820 INT

// ============================================================
// Pin assignments for M5Stack StackChan (SKU K151: CoreS3, ESP32-S3 with 16MB
// flash and QUAD PSRAM, on a body with two servos). From the board's
// documentation, M5GFX (board_M5StackChan) and StackChan-BSP
// (doc/stackchan/plan.md). The same headless shape as the StickS3: no WROVER,
// no USB host; the USB-C port is the S3's own USB-Serial-JTAG. The PSRAM is
// quad, so G33-G37 are ordinary pins here: the codecs' and the panel's. The
// AXP2101 (0x34) switches the rails; the AW9523B expander (0x58) holds the
// panel's reset; the body's PY32 expander (0x6F) switches the servos' power.
// ============================================================
#elif defined(FMRB_HW_STACKCHAN)

// Restricted pins
#define FMRB_PIN_RESTRICTED_BOOT    GPIO_NUM_0   // BOOT; also the ES7210's MCLK
#define FMRB_PIN_RESTRICTED_JTAG    GPIO_NUM_NC  // GPIO3 is the panel's CS (below)
#define FMRB_PIN_RESTRICTED_USB_DN  GPIO_NUM_19  // USB-Serial-JTAG console
#define FMRB_PIN_RESTRICTED_USB_DP  GPIO_NUM_20
#define FMRB_PIN_RESTRICTED_PSRAM0  GPIO_NUM_NC  // quad PSRAM: on the flash's own pins (26-32)
#define FMRB_PIN_RESTRICTED_PSRAM1  GPIO_NUM_NC
#define FMRB_PIN_RESTRICTED_PSRAM2  GPIO_NUM_NC
#define FMRB_PIN_RESTRICTED_STRAP1  GPIO_NUM_NC  // GPIO45 is the camera's PCLK (below)
#define FMRB_PIN_RESTRICTED_STRAP2  GPIO_NUM_NC  // GPIO46 is the camera's VSYNC (below)
#define FMRB_PSRAM_QUAD             1            // no octal data lines on G33-G37

// System I2C: AXP2101 (0x34), AW9523B (0x58), FT6336U touch (0x38), BM8563
// RTC (0x51), BMI270 (0x69), AW88298 (0x36) and ES7210 (0x40) audio, GC0308
// camera (0x21); on the body PY32 (0x6F), Si12T head touch (0x68), INA226
// (0x41), NFC (0x50).
#define FMRB_PIN_I2C1_SDA      GPIO_NUM_12
#define FMRB_PIN_I2C1_SCL      GPIO_NUM_11
// Grove PORT.A (HY2.0-4P): yellow = G2, white = G1. PORT.B (G9, G8) and
// PORT.C (G17, G18) are left to apps too.
#define FMRB_PIN_I2C2_SDA      GPIO_NUM_2
#define FMRB_PIN_I2C2_SCL      GPIO_NUM_1

// The servos' serial bus (SCS0009 x2, 1 Mbps). The head moves on what is sent
// here, so no app may open these two pins by any road (GPIO, UART, I2C, RMT),
// and UART1 is the system's (main/drivers/stackchan/stackchan_head.c).
#define FMRB_PIN_SERVO_TX      GPIO_NUM_6
#define FMRB_PIN_SERVO_RX      GPIO_NUM_7
#define FMRB_PIN_IS_SERVO(p)   ((p) == FMRB_PIN_SERVO_TX || (p) == FMRB_PIN_SERVO_RX)

// LCD: ILI9342C or ILI9342E, 320x240. D/C shares its pin with MISO. The reset
// is the AW9523B's P1_1 and the backlight the AXP2101's DLDO1: no GPIOs.
#define FMRB_PIN_LCD_SPI_MOSI  GPIO_NUM_37
#define FMRB_PIN_LCD_SPI_SCLK  GPIO_NUM_36
#define FMRB_PIN_LCD_SPI_CS    GPIO_NUM_3
#define FMRB_PIN_LCD_SPI_DC    GPIO_NUM_35
#define FMRB_PIN_LCD_SPI_RST   GPIO_NUM_NC
#define FMRB_PIN_LCD_BACKLIGHT GPIO_NUM_NC
// The microSD slot shares the panel's SPI lines. It is not used (no FMRB_PIN_SD_*
// below), only kept deselected.
#define FMRB_PIN_TF_CS         GPIO_NUM_4

// AW88298 (speaker, main/drivers/stackchan/stackchan_sound.c) and ES7210
// (microphones, stackchan_mic.c), one clock pair.
#define FMRB_PIN_I2S_MCLK      GPIO_NUM_0
#define FMRB_PIN_I2S_SCLK      GPIO_NUM_34
#define FMRB_PIN_I2S_LRCK      GPIO_NUM_33
#define FMRB_PIN_I2S_DOUT      GPIO_NUM_13
#define FMRB_PIN_I2S_DIN       GPIO_NUM_14

// GC0308 camera (stackchan_camera.c). Its clock is an oscillator on the board.
#define FMRB_PIN_CAM_D0        GPIO_NUM_39
#define FMRB_PIN_CAM_D1        GPIO_NUM_40
#define FMRB_PIN_CAM_D2        GPIO_NUM_41
#define FMRB_PIN_CAM_D3        GPIO_NUM_42
#define FMRB_PIN_CAM_D4        GPIO_NUM_15
#define FMRB_PIN_CAM_D5        GPIO_NUM_16
#define FMRB_PIN_CAM_D6        GPIO_NUM_48
#define FMRB_PIN_CAM_D7        GPIO_NUM_47
#define FMRB_PIN_CAM_VSYNC     GPIO_NUM_46
#define FMRB_PIN_CAM_HREF      GPIO_NUM_38
#define FMRB_PIN_CAM_PCLK      GPIO_NUM_45

#define FMRB_PIN_IR_TX         GPIO_NUM_5    // on the body
#define FMRB_PIN_IR_RX         GPIO_NUM_10
// No button is a GPIO: the power button is the AXP2101's, the reset the S3's.
#define FMRB_PIN_BUTTON_ENTER  GPIO_NUM_NC
#define FMRB_PIN_BUTTON_DOWN   GPIO_NUM_NC
#define FMRB_PIN_BUTTON_UP     GPIO_NUM_NC

// Not on this board (or not used: the card slot, above)
#define FMRB_PIN_SD_CS         GPIO_NUM_NC
#define FMRB_PIN_SD_MOSI       GPIO_NUM_NC
#define FMRB_PIN_SD_SCLK       GPIO_NUM_NC
#define FMRB_PIN_SD_MISO       GPIO_NUM_NC
#define FMRB_PIN_SD_DETECT     GPIO_NUM_NC
#define FMRB_PIN_GFX_SPI_MOSI  GPIO_NUM_NC
#define FMRB_PIN_GFX_SPI_MISO  GPIO_NUM_NC
#define FMRB_PIN_GFX_SPI_SCLK  GPIO_NUM_NC
#define FMRB_PIN_GFX_SPI_CS    GPIO_NUM_NC
#define FMRB_PIN_GFX_SPI_INTR  GPIO_NUM_NC
#define FMRB_PIN_GFX_UART_TX   GPIO_NUM_NC
#define FMRB_PIN_GFX_UART_RX   GPIO_NUM_NC
#define FMRB_PIN_GFX_UART_RTS  GPIO_NUM_NC
#define FMRB_PIN_GFX_UART_CTS  GPIO_NUM_NC
#define FMRB_PIN_USB_POWER     GPIO_NUM_NC
#define FMRB_PIN_STATUS_LED    GPIO_NUM_NC   // the power LED is the AXP2101's
#define FMRB_PIN_ERROR_LED     GPIO_NUM_NC
#define FMRB_PIN_WROVER_RESET  GPIO_NUM_NC
#define FMRB_PIN_KBD_I2C_SDA   GPIO_NUM_NC
#define FMRB_PIN_KBD_I2C_SCL   GPIO_NUM_NC
#define FMRB_PIN_KBD_INT       GPIO_NUM_NC
#define FMRB_PIN_TOUCH_I2C_SDA GPIO_NUM_NC   // the touch is on the system I2C (not read yet)
#define FMRB_PIN_TOUCH_I2C_SCL GPIO_NUM_NC
#define FMRB_PIN_TOUCH_INT     GPIO_NUM_21   // FT6336U INT, shared with the AW9523B

// ============================================================
// Pin assignments for Narya board v3 (N16R8, default)
// ============================================================
#elif !defined(FMRB_HW_ATOM_DISPLAY)

// ============================================================
// ESP32-S3 WROOM package: hardware-restricted pins
// These pins must not be used by user applications.
// ============================================================
#define FMRB_PIN_RESTRICTED_BOOT    GPIO_NUM_0   // UART reflash strapping pin
#define FMRB_PIN_RESTRICTED_JTAG    GPIO_NUM_3   // JTAG pull-down
#define FMRB_PIN_RESTRICTED_USB_DN  GPIO_NUM_19  // USB D-
#define FMRB_PIN_RESTRICTED_USB_DP  GPIO_NUM_20  // USB D+
#define FMRB_PIN_RESTRICTED_PSRAM0  GPIO_NUM_35  // PSRAM 8M (N8R8/N16R8)
#define FMRB_PIN_RESTRICTED_PSRAM1  GPIO_NUM_36  // PSRAM 8M
#define FMRB_PIN_RESTRICTED_PSRAM2  GPIO_NUM_37  // PSRAM 8M
#define FMRB_PIN_RESTRICTED_STRAP1  GPIO_NUM_45  // Strapping pin (VDD_SPI)
#define FMRB_PIN_RESTRICTED_STRAP2  GPIO_NUM_46  // Strapping pin (boot mode)
// UART0, the console: the USB-serial bridge's log and flashing line (the
// chip's default pins, soc/esp32s3 U0TXD_GPIO_NUM / U0RXD_GPIO_NUM). Not
// brought out for apps on this board (2026-11-25).
#define FMRB_PIN_CONSOLE_TX         GPIO_NUM_43
#define FMRB_PIN_CONSOLE_RX         GPIO_NUM_44

// SD Card SPI Interface (SPI3)
#define FMRB_PIN_SD_CS     GPIO_NUM_15
#define FMRB_PIN_SD_MOSI   GPIO_NUM_16
#define FMRB_PIN_SD_SCLK   GPIO_NUM_17
#define FMRB_PIN_SD_MISO   GPIO_NUM_18
#define FMRB_PIN_SD_DETECT GPIO_NUM_38

// SPI for Graphics-Audio board communication (SPI2 - Master)
#define FMRB_PIN_GFX_SPI_MOSI  GPIO_NUM_11
#define FMRB_PIN_GFX_SPI_MISO  GPIO_NUM_13
#define FMRB_PIN_GFX_SPI_SCLK  GPIO_NUM_12
#define FMRB_PIN_GFX_SPI_CS    GPIO_NUM_10
#define FMRB_PIN_GFX_SPI_INTR  GPIO_NUM_9

// UART for Graphics-Audio board communication (UART1 - reuses SPI wiring)
#define FMRB_PIN_GFX_UART_TX   GPIO_NUM_11  // -> WROVER RX (GPIO21)
#define FMRB_PIN_GFX_UART_RX   GPIO_NUM_13  // <- WROVER TX (GPIO18)
#define FMRB_PIN_GFX_UART_RTS  GPIO_NUM_12  // -> WROVER CTS (GPIO19)
#define FMRB_PIN_GFX_UART_CTS  GPIO_NUM_10  // <- WROVER RTS (GPIO22)

#define FMRB_PIN_USB_POWER  GPIO_NUM_1

#define FMRB_PIN_STATUS_LED  GPIO_NUM_4
#define FMRB_PIN_ERROR_LED   GPIO_NUM_39  // Red LED, shared with MTCK

#define FMRB_PIN_WROVER_RESET  GPIO_NUM_5

// Buttons
#define FMRB_PIN_BUTTON_UP      GPIO_NUM_6
#define FMRB_PIN_BUTTON_DOWN    GPIO_NUM_7
#define FMRB_PIN_BUTTON_ENTER   GPIO_NUM_8

// I2C
#define FMRB_PIN_I2C1_SDA      GPIO_NUM_14
#define FMRB_PIN_I2C1_SCL      GPIO_NUM_21
#define FMRB_PIN_I2C2_SDA      GPIO_NUM_47
#define FMRB_PIN_I2C2_SCL      GPIO_NUM_48

// ============================================================
// Pin assignments for AtomS3 + Atom Display (N8R8)
//
// SUSPENDED (see CLAUDE.md): this section did not follow the P4-era
// hardware-branch rework and the target no longer builds -- it is missing
// FMRB_PIN_RESTRICTED_BOOT / _JTAG, which fmrb_hal_pin_manager_esp32.c
// requires. Fix when ATOM support resumes; do not treat it as a live bug.
// ============================================================
#else // FMRB_HW_ATOM_DISPLAY

// Atom Display HDMI - SPI (SPI2, directly used by M5AtomDisplay)
#define FMRB_PIN_HDMI_SPI_MOSI  GPIO_NUM_6
#define FMRB_PIN_HDMI_SPI_MISO  GPIO_NUM_5
#define FMRB_PIN_HDMI_SPI_SCLK  GPIO_NUM_7
#define FMRB_PIN_HDMI_SPI_CS    GPIO_NUM_8

// Atom Display HDMI - I2C (for HDMI transmitter)
#define FMRB_PIN_HDMI_I2C_SDA   GPIO_NUM_38
#define FMRB_PIN_HDMI_I2C_SCL   GPIO_NUM_39

// AtomS3 built-in button
#define FMRB_PIN_BUTTON_ENTER   GPIO_NUM_41

// AtomS3 built-in LED (optional, IR LED on some models)
#define FMRB_PIN_STATUS_LED     GPIO_NUM_4
#define FMRB_PIN_ERROR_LED      GPIO_NUM_NC

// I2C (Grove port on AtomS3)
#define FMRB_PIN_I2C1_SDA      GPIO_NUM_2
#define FMRB_PIN_I2C1_SCL      GPIO_NUM_1

// Pins not available on AtomS3 (defined as GPIO_NUM_NC for compile compatibility)
#define FMRB_PIN_SD_CS          GPIO_NUM_NC
#define FMRB_PIN_SD_MOSI        GPIO_NUM_NC
#define FMRB_PIN_SD_SCLK        GPIO_NUM_NC
#define FMRB_PIN_SD_MISO        GPIO_NUM_NC
#define FMRB_PIN_SD_DETECT      GPIO_NUM_NC
#define FMRB_PIN_GFX_SPI_MOSI   GPIO_NUM_NC
#define FMRB_PIN_GFX_SPI_MISO   GPIO_NUM_NC
#define FMRB_PIN_GFX_SPI_SCLK   GPIO_NUM_NC
#define FMRB_PIN_GFX_SPI_CS     GPIO_NUM_NC
#define FMRB_PIN_GFX_SPI_INTR   GPIO_NUM_NC
#define FMRB_PIN_USB_POWER      GPIO_NUM_NC
#define FMRB_PIN_WROVER_RESET   GPIO_NUM_NC
#define FMRB_PIN_BUTTON_UP      GPIO_NUM_NC
#define FMRB_PIN_BUTTON_DOWN    GPIO_NUM_NC
#define FMRB_PIN_I2C2_SDA       GPIO_NUM_NC
#define FMRB_PIN_I2C2_SCL       GPIO_NUM_NC

#endif // FMRB_HW_ATOM_DISPLAY

#else

// SD Card SPI Interface (SPI3)
#define FMRB_PIN_SD_CS     0
#define FMRB_PIN_SD_MOSI   0
#define FMRB_PIN_SD_SCLK   0
#define FMRB_PIN_SD_MISO   0
#define FMRB_PIN_SD_DETECT 0

#define FMRB_PIN_WROVER_RESET  0
#define FMRB_PIN_STATUS_LED    0
#define FMRB_PIN_ERROR_LED     0
#endif
