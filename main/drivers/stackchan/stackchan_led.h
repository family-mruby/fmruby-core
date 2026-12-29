#pragma once

/**
 * @file stackchan_led.h
 * @brief The 12 RGB LEDs of the StackChan's body, all one colour.
 *
 * They hang on IO 13 of the PY32 (0x6F), the expander whose IO 0 is the
 * servos' power, so what is written here is limited to the registers of
 * sc_led_reg_ok. The PY32 takes the colours as RGB565.
 *
 * Pure C over the bus it is given: tested on the host (rake stackchan:test).
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SC_LED_COUNT   12
#define SC_LED_GAP_MS  100    /**< between two writes: ten a second at most */
#define SC_LED_WAIT_MS 1000   /**< after a write that failed */

/** The PY32. write: the register's number and then its values. */
typedef struct {
    bool (*write)(const uint8_t *frame, size_t len);
    bool (*read)(uint8_t reg, uint8_t *value);
} sc_led_bus_t;

/** All zero to begin with. */
typedef struct {
    bool     ready;    /**< the pin and the count are set */
    bool     known;    /**< shown is what the LEDs show */
    bool     waiting;  /**< not before wait_ms */
    uint16_t shown;
    uint32_t wait_ms;
} sc_led_t;

/** @brief A colour as the PY32 takes it, and as shown has it. */
uint16_t sc_led_565(int r, int g, int b);

/** @brief Whether len registers from reg on belong to the LEDs alone: the
 *         halves for IO 8-13 of the pin registers (never IO 0-7's), the LED
 *         setting, the colours. */
bool sc_led_reg_ok(uint8_t reg, size_t len);

/**
 * @brief Show this colour (0-255 each). Call it over and over: it writes only
 *        a colour that is not shown yet, and not before the gap is over, so a
 *        colour in between may never appear. False when the PY32 did not take
 *        a write.
 */
bool sc_led_show(sc_led_t *s, const sc_led_bus_t *bus, uint32_t now_ms, int r, int g, int b);

#ifdef __cplusplus
}
#endif
