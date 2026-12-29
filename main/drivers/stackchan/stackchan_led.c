// The body's LEDs (stackchan_led.h). The registers and the order are
// StackChan-BSP's (PY32IOExpander.cpp, M5StackChan.cpp; MIT, Copyright (c)
// 2026 M5Stack Technology CO LTD).

#include "stackchan_led.h"

#define REG_MODE_H   0x04   // 1 = output
#define REG_PULLUP_H 0x0A
#define REG_DRV_H    0x14   // 1 = open drain
#define REG_LED_CFG  0x24   // the count, and bit 6: show the colours
#define REG_LED_RAM  0x30   // RGB565, low byte first
#define LED_REFRESH  0x40
#define LED_PIN_BIT  0x20   // IO 13

uint16_t sc_led_565(int r, int g, int b)
{
    return (uint16_t)((r & 0xF8) << 8 | (g & 0xFC) << 3 | (b & 0xFF) >> 3);
}

bool sc_led_reg_ok(uint8_t reg, size_t len)
{
    if (reg >= REG_LED_RAM) return len >= 1 && reg + len <= REG_LED_RAM + SC_LED_COUNT * 2;
    return len == 1 && (reg == REG_MODE_H || reg == REG_PULLUP_H || reg == REG_DRV_H || reg == REG_LED_CFG);
}

static bool put(const sc_led_bus_t *bus, const uint8_t *frame, size_t len)
{
    return sc_led_reg_ok(frame[0], len - 1) && bus->write(frame, len);
}

static bool pin_bit(const sc_led_bus_t *bus, uint8_t reg, bool on)
{
    uint8_t v;
    if (!bus->read(reg, &v)) return false;
    const uint8_t frame[2] = { reg, (uint8_t)(on ? v | LED_PIN_BIT : v & ~LED_PIN_BIT) };
    return put(bus, frame, sizeof(frame));
}

static bool begin(const sc_led_bus_t *bus)
{
    const uint8_t count[2] = { REG_LED_CFG, SC_LED_COUNT };
    return pin_bit(bus, REG_MODE_H, true) && pin_bit(bus, REG_PULLUP_H, true) && pin_bit(bus, REG_DRV_H, false) &&
           put(bus, count, sizeof(count));
}

static bool colour(const sc_led_bus_t *bus, uint16_t rgb565)
{
    uint8_t frame[1 + SC_LED_COUNT * 2] = { REG_LED_RAM };
    for (int i = 0; i < SC_LED_COUNT; i++) {
        frame[1 + i * 2] = (uint8_t)rgb565;
        frame[2 + i * 2] = (uint8_t)(rgb565 >> 8);
    }
    const uint8_t show[2] = { REG_LED_CFG, SC_LED_COUNT | LED_REFRESH };
    return put(bus, frame, sizeof(frame)) && put(bus, show, sizeof(show));
}

bool sc_led_show(sc_led_t *s, const sc_led_bus_t *bus, uint32_t now_ms, int r, int g, int b)
{
    const uint16_t want = sc_led_565(r, g, b);
    if (s->known && s->shown == want) return true;
    if (s->waiting && (int32_t)(now_ms - s->wait_ms) < 0) return true;
    bool ok;
    if (!s->ready) {
        ok = s->ready = begin(bus);
    } else {
        ok = colour(bus, want);
        s->known = ok;
        s->shown = want;
        if (!ok) s->ready = false;   // it may have restarted: from the beginning
    }
    s->waiting = true;
    s->wait_ms = now_ms + (ok ? SC_LED_GAP_MS : SC_LED_WAIT_MS);
    return ok;
}
