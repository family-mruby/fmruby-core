// Host tests of the USB gamepad code: main/drivers/usb/hid_gamepad.c (report
// descriptors, reports, maps) and the tables of hid_device_config.c.
//
//   pad_test <the shipped hid_devices.toml> <a file to write to>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hid_gamepad.h"
#include "hid_device_config.h"
#include "hid_report_parser.h"

const char *test_config_path;

static int s_checks, s_failed;

#define CHECK(what, got, want) check(__LINE__, what, (long)(got), (long)(want))
static void check(int line, const char *what, long got, long want)
{
    s_checks++;
    if (got == want) return;
    s_failed++;
    printf("  FAIL line %d: %s: got %ld, want %ld\n", line, what, got, want);
}

// ---- pads ----

// The JC-GP40S as README.md of doc/usb_gamepad has it: four axes of 8 bits, a
// hat, 13 buttons, 15 vendor bits, no Report ID.
static const uint8_t PAD_8BIT[] = {
    0x05, 0x01, 0x09, 0x05, 0xA1, 0x01, 0xA1, 0x02,
    0x15, 0x00, 0x26, 0xFF, 0x00, 0x35, 0x00, 0x46, 0xFF, 0x00,
    0x09, 0x30, 0x09, 0x31, 0x09, 0x32, 0x09, 0x35, 0x75, 0x08, 0x95, 0x04, 0x81, 0x02,
    0x25, 0x07, 0x46, 0x3B, 0x01, 0x65, 0x14, 0x09, 0x39, 0x75, 0x04, 0x95, 0x01, 0x81, 0x42,
    0x65, 0x00, 0x05, 0x09, 0x19, 0x01, 0x29, 0x0D, 0x25, 0x01, 0x75, 0x01, 0x95, 0x0D, 0x81, 0x02,
    0x06, 0x00, 0xFF, 0x09, 0x20, 0x75, 0x01, 0x95, 0x0F, 0x81, 0x02,
    0xC0, 0xC0,
};

// Sticks of 16 bits from 0 to 65535 written with four bytes (X, Y) and with two
// (Rx, Ry), triggers of 10 bits, a hat from 1 to 8, ten buttons.
static const uint8_t PAD_16BIT[] = {
    0x05, 0x01, 0x09, 0x05, 0xA1, 0x01,
    0x09, 0x01, 0xA1, 0x00, 0x09, 0x30, 0x09, 0x31, 0x15, 0x00, 0x27, 0xFF, 0xFF, 0x00, 0x00,
    0x95, 0x02, 0x75, 0x10, 0x81, 0x02, 0xC0,
    0x09, 0x01, 0xA1, 0x00, 0x09, 0x33, 0x09, 0x34, 0x15, 0x00, 0x26, 0xFF, 0xFF,
    0x95, 0x02, 0x75, 0x10, 0x81, 0x02, 0xC0,
    0x05, 0x01, 0x09, 0x32, 0x15, 0x00, 0x26, 0xFF, 0x03, 0x95, 0x01, 0x75, 0x0A, 0x81, 0x02,
    0x15, 0x00, 0x25, 0x00, 0x75, 0x06, 0x95, 0x01, 0x81, 0x03,
    0x05, 0x01, 0x09, 0x35, 0x15, 0x00, 0x26, 0xFF, 0x03, 0x95, 0x01, 0x75, 0x0A, 0x81, 0x02,
    0x15, 0x00, 0x25, 0x00, 0x75, 0x06, 0x95, 0x01, 0x81, 0x03,
    0x05, 0x09, 0x19, 0x01, 0x29, 0x0A, 0x15, 0x00, 0x25, 0x01, 0x95, 0x0A, 0x75, 0x01, 0x81, 0x02,
    0x75, 0x06, 0x95, 0x01, 0x81, 0x03,
    0x05, 0x01, 0x09, 0x39, 0x15, 0x01, 0x25, 0x08, 0x75, 0x04, 0x95, 0x01, 0x81, 0x42,
    0x75, 0x04, 0x95, 0x01, 0x81, 0x03,
    0xC0,
};

// Behind volume keys (ID 1), ID 3: 16 buttons, then signed axes of 8 bits; a
// second report of the pad (ID 4) with axes of its own, and an output report.
static const uint8_t PAD_SIGNED_ID[] = {
    0x05, 0x0C, 0x09, 0x01, 0xA1, 0x01, 0x85, 0x01, 0x19, 0x00, 0x2A, 0x3C, 0x02, 0x15, 0x00,
    0x26, 0x3C, 0x02, 0x75, 0x10, 0x95, 0x01, 0x81, 0x00, 0xC0,
    0x05, 0x01, 0x09, 0x04, 0xA1, 0x01, 0x85, 0x03,
    0x05, 0x09, 0x19, 0x01, 0x29, 0x08, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x81, 0x02,
    0x19, 0x09, 0x29, 0x10, 0x81, 0x02,
    0x05, 0x01, 0xA4, 0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x04,
    0x09, 0x30, 0x09, 0x31, 0x09, 0x33, 0x09, 0x34, 0x81, 0x02, 0xB4,
    0x05, 0x08, 0x09, 0x4B, 0x75, 0x08, 0x95, 0x02, 0x91, 0x02,
    0x85, 0x04, 0x05, 0x01, 0x16, 0x00, 0x80, 0x26, 0xFF, 0x7F, 0x75, 0x10, 0x95, 0x02,
    0x09, 0x32, 0x09, 0x35, 0x81, 0x02,
    0xC0,
};

// A stick whose fields cross the bytes: X and Y of 10 bits, a hat of four
// directions, buttons in two groups with a gap between.
static const uint8_t STICK_10BIT[] = {
    0x05, 0x01, 0x09, 0x04, 0xA1, 0x01,
    0x15, 0x00, 0x26, 0xFF, 0x03, 0x75, 0x0A, 0x95, 0x02, 0x09, 0x30, 0x09, 0x31, 0x81, 0x02,
    0x25, 0x03, 0x75, 0x04, 0x95, 0x01, 0x09, 0x39, 0x81, 0x42,
    0x05, 0x09, 0x19, 0x01, 0x29, 0x06, 0x25, 0x01, 0x75, 0x01, 0x95, 0x06, 0x81, 0x02,
    0x95, 0x02, 0x81, 0x01,
    0x19, 0x07, 0x29, 0x08, 0x95, 0x02, 0x81, 0x02,
    0x95, 0x06, 0x81, 0x01,
    0xC0,
};

// ---- others ----

static const uint8_t VOLUME_KEYS[] = {
    0x05, 0x0C, 0x09, 0x01, 0xA1, 0x01, 0x85, 0x01, 0x19, 0x00, 0x2A, 0x3C, 0x02, 0x15, 0x00,
    0x26, 0x3C, 0x02, 0x75, 0x10, 0x95, 0x01, 0x81, 0x00, 0xC0,
    0x06, 0x00, 0xFF, 0x09, 0x01, 0xA1, 0x01, 0x85, 0x02, 0x09, 0x02, 0x15, 0x00, 0x26, 0xFF, 0x00,
    0x75, 0x08, 0x95, 0x1F, 0x81, 0x02, 0xC0,
};

static const uint8_t KEYBOARD[] = {
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7, 0x15, 0x00, 0x25, 0x01,
    0x75, 0x01, 0x95, 0x08, 0x81, 0x02, 0x95, 0x01, 0x75, 0x08, 0x81, 0x01, 0x95, 0x06, 0x75, 0x08,
    0x15, 0x00, 0x25, 0x65, 0x05, 0x07, 0x19, 0x00, 0x29, 0x65, 0x81, 0x00, 0xC0,
};

static const uint8_t MOUSE[] = {
    0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x09, 0x01, 0xA1, 0x00, 0x05, 0x09, 0x19, 0x01, 0x29, 0x03,
    0x15, 0x00, 0x25, 0x01, 0x95, 0x03, 0x75, 0x01, 0x81, 0x02, 0x95, 0x01, 0x75, 0x05, 0x81, 0x01,
    0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x09, 0x38, 0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x03,
    0x81, 0x06, 0xC0, 0xC0,
};

// A joystick collection with X and Y but no button, and one with buttons only.
static const uint8_t NO_BUTTON[] = {
    0x05, 0x01, 0x09, 0x04, 0xA1, 0x01, 0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x95, 0x02,
    0x09, 0x30, 0x09, 0x31, 0x81, 0x02, 0xC0,
};
static const uint8_t NO_AXIS[] = {
    0x05, 0x01, 0x09, 0x05, 0xA1, 0x01, 0x05, 0x09, 0x19, 0x01, 0x29, 0x08, 0x15, 0x00, 0x25, 0x01,
    0x75, 0x01, 0x95, 0x08, 0x81, 0x02, 0xC0,
};

static hid_gamepad_report_layout_t pad(const uint8_t *desc, size_t len)
{
    hid_mouse_report_layout_t mouse;
    CHECK("not taken for a mouse", hid_report_parse_mouse(desc, len, &mouse), false);
    hid_gamepad_report_layout_t l;
    CHECK("recognized", hid_gamepad_parse(desc, len, &l), true);
    CHECK("valid", l.valid, true);
    return l;
}

static hid_gamepad_state_t read_report(const hid_gamepad_report_layout_t *l, const uint8_t *r, size_t len)
{
    hid_gamepad_state_t s;
    CHECK("report read", hid_gamepad_read(l, 0x1234, 0x5678, r, len, &s), true);
    return s;
}

static void test_8bit(void)
{
    hid_gamepad_report_layout_t l = pad(PAD_8BIT, sizeof(PAD_8BIT));
    CHECK("no Report ID", l.has_report_id, false);
    CHECK("bytes in use", l.report_len, 6);
    CHECK("buttons beside a hat", l.buttons_bit_size, 12);
    CHECK("no L2 axis", l.axes[GAMEPAD_AXIS_L2].found, false);

    uint8_t r[8] = {0x80, 0x80, 0x80, 0x80, 0x0F, 0, 0, 0};
    hid_gamepad_state_t s = read_report(&l, r, 8);
    CHECK("rest: buttons", s.buttons, 0);
    for (int a = 0; a < GAMEPAD_MAX_AXES; a++) CHECK("rest: axis", s.axes[a], 0);

    // Z and Rz are the right stick here.
    uint8_t m[8] = {0x00, 0xFF, 0x40, 0xC0, 0x1F, 0x80, 0xFF, 0xFF};
    s = read_report(&l, m, 8);
    CHECK("left x", s.axes[0], -128);
    CHECK("left y", s.axes[1], 127);
    CHECK("right x", s.axes[2], -64);
    CHECK("right y", s.axes[3], 64);
    // Buttons 0 and 11 of the pad; its 13th and the vendor bits are not used.
    CHECK("buttons", s.buttons, 0x0801);

    static const uint16_t dirs[16] = {0x1000, 0x9000, 0x8000, 0xA000, 0x2000, 0x6000, 0x4000, 0x5000};
    for (int h = 0; h < 16; h++) {
        r[4] = (uint8_t)h;
        CHECK("hat", read_report(&l, r, 8).buttons, dirs[h]);
    }
    CHECK("too short", hid_gamepad_read(&l, 1, 2, r, 5, &s), false);
}

static void test_16bit(void)
{
    hid_gamepad_report_layout_t l = pad(PAD_16BIT, sizeof(PAD_16BIT));
    CHECK("bytes in use", l.report_len, 15);
    CHECK("buttons", l.buttons_bit_size, 10);

    uint8_t r[15] = {0};
    // Sticks in the middle, triggers at rest, no direction (0).
    r[1] = r[3] = r[5] = r[7] = 0x80;
    hid_gamepad_state_t s = read_report(&l, r, sizeof(r));
    for (int a = 0; a < 4; a++) CHECK("rest: stick", s.axes[a], 0);
    CHECK("rest: l2", s.axes[GAMEPAD_AXIS_L2], -128);
    CHECK("rest: r2", s.axes[GAMEPAD_AXIS_R2], -128);
    CHECK("rest: buttons", s.buttons, 0);

    memset(r, 0xFF, 2);                     // x: right
    memset(r + 2, 0x00, 2);                 // y: up
    memset(r + 4, 0xFF, 2);                 // rx, whose range is written 0..-1
    memset(r + 6, 0x00, 2);
    r[8] = 0xFF; r[9] = 0x03;               // z: full
    r[10] = 0x00; r[11] = 0x02;             // rz: half
    r[12] = 0x01; r[13] = 0x02;             // buttons 0 and 9
    r[14] = 3;                              // right
    s = read_report(&l, r, sizeof(r));
    CHECK("x", s.axes[0], 127);
    CHECK("y", s.axes[1], -128);
    CHECK("rx", s.axes[2], 127);
    CHECK("ry", s.axes[3], -128);
    CHECK("z is l2", s.axes[GAMEPAD_AXIS_L2], 127);
    CHECK("rz is r2", s.axes[GAMEPAD_AXIS_R2], 0);
    CHECK("buttons and hat", s.buttons, 0x8201);
    r[12] = r[13] = 0;
    r[14] = 1;
    CHECK("hat 1 is up", read_report(&l, r, sizeof(r)).buttons, 0x1000);
    r[14] = 8;
    CHECK("hat 8 is up left", read_report(&l, r, sizeof(r)).buttons, 0x5000);
    r[14] = 9;
    CHECK("hat 9 is nothing", read_report(&l, r, sizeof(r)).buttons, 0);
}

static void test_signed_id(void)
{
    hid_gamepad_report_layout_t l = pad(PAD_SIGNED_ID, sizeof(PAD_SIGNED_ID));
    CHECK("Report ID", l.has_report_id, true);
    CHECK("its value", l.report_id, 3);
    CHECK("bytes in use", l.report_len, 7);
    CHECK("two groups of buttons", l.buttons_bit_size, 16);
    CHECK("nothing from the other report", l.axes[GAMEPAD_AXIS_L2].found, false);

    uint8_t r[7] = {3, 0x01, 0x80, 0x00, 0x81, 0x7F, 0x40};
    hid_gamepad_state_t s = read_report(&l, r, sizeof(r));
    CHECK("buttons without a hat", s.buttons, 0x8001);
    CHECK("x: middle", s.axes[0], 0);
    CHECK("y: -127", s.axes[1], -128);
    CHECK("rx: 127", s.axes[2], 127);
    CHECK("ry", s.axes[3], 64);
    r[4] = 0x80;                            // -128, outside the range it told
    CHECK("y: held to the range", read_report(&l, r, sizeof(r)).axes[1], -128);
    r[0] = 1;
    CHECK("a report of another ID", hid_gamepad_read(&l, 1, 2, r, sizeof(r), &s), false);
}

static void test_10bit(void)
{
    hid_gamepad_report_layout_t l = pad(STICK_10BIT, sizeof(STICK_10BIT));
    CHECK("the group behind the gap is left out", l.buttons_bit_size, 6);
    // x = 1023, y = 0, hat = 1, button 5
    uint32_t v = 0x3FF | (0u << 10) | (1u << 20) | (0x20u << 24);
    uint8_t r[5] = {(uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24), 0};
    hid_gamepad_state_t s = read_report(&l, r, sizeof(r));
    CHECK("x", s.axes[0], 127);
    CHECK("y", s.axes[1], -128);
    CHECK("1 of 4 directions is right", s.buttons, 0x8020);
}

static void test_others(void)
{
    static const struct { const char *name; const uint8_t *desc; size_t len; bool mouse; } T[] = {
        {"volume keys", VOLUME_KEYS, sizeof(VOLUME_KEYS), false},
        {"keyboard", KEYBOARD, sizeof(KEYBOARD), false},
        {"mouse", MOUSE, sizeof(MOUSE), true},
        {"joystick without a button", NO_BUTTON, sizeof(NO_BUTTON), false},
        {"pad without an axis", NO_AXIS, sizeof(NO_AXIS), false},
        {"nothing", MOUSE, 0, false},
    };
    for (size_t i = 0; i < sizeof(T) / sizeof(T[0]); i++) {
        hid_gamepad_report_layout_t l;
        CHECK(T[i].name, hid_gamepad_parse(T[i].desc, T[i].len, &l), false);
        CHECK("not valid", l.valid, false);
        hid_mouse_report_layout_t m;
        CHECK("mouse", hid_report_parse_mouse(T[i].desc, T[i].len, &m), T[i].mouse);
    }
}

// Broken descriptors: the sanitizers watch, and what is taken stays in bounds.
static void test_broken(void)
{
    static const struct { const uint8_t *d; size_t n; } D[] = {
        {PAD_8BIT, sizeof(PAD_8BIT)}, {PAD_16BIT, sizeof(PAD_16BIT)},
        {PAD_SIGNED_ID, sizeof(PAD_SIGNED_ID)}, {STICK_10BIT, sizeof(STICK_10BIT)},
    };
    long bad = 0;
    srand(1);
    for (int i = 0; i < 40000; i++) {
        size_t n = D[i % 4].n;
        uint8_t *d = malloc(n);
        memcpy(d, D[i % 4].d, n);
        for (int k = rand() % 4; k >= 0; k--) d[(size_t)rand() % n] = (uint8_t)rand();
        size_t cut = i % 3 ? n : (size_t)rand() % n;
        hid_gamepad_report_layout_t l;
        if (hid_gamepad_parse(d, cut, &l)) {
            uint8_t r[GAMEPAD_MAX_REPORT_LEN];
            for (size_t k = 0; k < sizeof(r); k++) r[k] = (uint8_t)rand();
            r[0] = l.report_id;
            hid_gamepad_state_t s;
            if (!l.valid || l.report_len < 1 || l.report_len > GAMEPAD_MAX_REPORT_LEN) bad++;
            if (!hid_gamepad_read(&l, 0, 0, r, sizeof(r), &s)) bad++;
            for (int a = 0; a < GAMEPAD_MAX_AXES; a++) {
                if (s.axes[a] < -128 || s.axes[a] > 127) bad++;
            }
        }
        free(d);
    }
    CHECK("broken descriptors", bad, 0);
}

// ---- pads with an entry or built in: as before ----

// process_gamepad_report of usb_task.c before hid_gamepad.c, up to the events.
static uint32_t old_bits(const uint8_t *data, size_t data_len, uint16_t bit_offset, uint8_t bit_size)
{
    if (bit_size == 0 || bit_size > 32) return 0;
    uint32_t result = 0;
    for (int i = 0; i < bit_size; i++) {
        uint16_t bit_pos = bit_offset + i;
        uint16_t byte_idx = bit_pos / 8;
        uint8_t bit_idx = bit_pos % 8;
        if (byte_idx >= data_len) break;
        if (data[byte_idx] & (1 << bit_idx)) {
            result |= (1U << i);
        }
    }
    return result;
}

static bool old_read(const hid_gamepad_report_layout_t *layout, uint16_t vid, uint16_t pid,
                     const uint8_t *data, size_t len, uint16_t *out_buttons, int16_t *axes)
{
    uint16_t buttons = 0;
    memset(axes, 0, sizeof(int16_t) * GAMEPAD_MAX_AXES);
    if (layout->valid) {
        if (len < layout->report_len) return false;
        if (layout->buttons_bit_size > 0) {
            buttons = (uint16_t)old_bits(data, len, layout->buttons_bit_offset, layout->buttons_bit_size);
        }
        for (int a = 0; a < GAMEPAD_MAX_AXES; a++) {
            if (!layout->axes[a].found) continue;
            uint32_t raw = old_bits(data, len, layout->axes[a].bit_offset, layout->axes[a].bit_size);
            axes[a] = (int16_t)((int32_t)raw - layout->axes[a].center);
        }
        if (layout->has_hat) {
            uint8_t hat = (uint8_t)old_bits(data, len, layout->hat_bit_offset, layout->hat_bit_size);
            uint16_t hat_buttons = 0;
            if (hat <= 7) {
                static const uint16_t hat_map[8] = {
                    0x1000, 0x1000 | 0x8000, 0x8000, 0x2000 | 0x8000,
                    0x2000, 0x2000 | 0x4000, 0x4000, 0x1000 | 0x4000,
                };
                hat_buttons = hat_map[hat];
            }
            buttons |= hat_buttons;
        }
    } else if (vid == 0x054C && pid == 0x0CE6) {
        if (len < 10) return false;
        for (int a = 0; a < 4; a++) axes[a] = (int16_t)((int)data[1 + a] - 128);
        axes[4] = data[5];
        axes[5] = data[6];
        buttons = ((uint16_t)data[8]) | (((uint16_t)data[9]) << 8);
    } else if (vid == 0x046D) {
        if (len < 6) return false;
        for (int a = 0; a < 4; a++) axes[a] = (int8_t)data[a];
        buttons = ((uint16_t)data[4]) | (((uint16_t)data[5]) << 8);
        if (len >= 8) {
            axes[4] = data[6];
            axes[5] = data[7];
        }
    } else {
        return false;
    }
    *out_buttons = buttons;
    return true;
}

static void same_as_before(const char *what, uint16_t vid, uint16_t pid, bool listed)
{
    hid_gamepad_report_layout_t l;
    memset(&l, 0, sizeof(l));
    CHECK("has an entry", hid_device_config_find_gamepad(vid, pid, &l), listed);
    hid_gamepad_map_t map;
    CHECK("has no map", hid_device_config_find_gamepad_map(vid, pid, &map), false);
    long differ = 0;
    for (int i = 0; i < 20000; i++) {
        uint8_t r[64];
        size_t len = i % 5 ? sizeof(r) : (size_t)rand() % sizeof(r);
        for (size_t k = 0; k < sizeof(r); k++) r[k] = (uint8_t)rand();
        uint16_t buttons = 0;
        int16_t axes[GAMEPAD_MAX_AXES];
        bool before = old_read(&l, vid, pid, r, len, &buttons, axes);
        hid_gamepad_state_t s;
        bool now = hid_gamepad_read(&l, vid, pid, r, len, &s);
        hid_gamepad_map_apply(&map, &s);
        if (before != now) differ++;
        else if (now && (buttons != s.buttons || memcmp(axes, s.axes, sizeof(axes)) != 0)) differ++;
    }
    CHECK(what, differ, 0);
}

static void test_as_before(const char *shipped)
{
    test_config_path = shipped;
    hid_device_config_init();
    srand(2);
    same_as_before("HORI PAD 3 TURBO", 0x0F0D, 0x0009, true);
    same_as_before("ELECOM JC-GP40S", 0x056E, 0x2026, true);
    same_as_before("DualSense", 0x054C, 0x0CE6, false);
    same_as_before("Logitech F310", 0x046D, 0xC216, false);
    same_as_before("Logitech F710", 0x046D, 0xC219, false);
    CHECK("DualSense is built in", hid_gamepad_is_builtin(0x054C, 0x0CE6), true);
    CHECK("F310 is built in", hid_gamepad_is_builtin(0x046D, 0xC216), true);
    CHECK("another Logitech is not", hid_gamepad_is_builtin(0x046D, 0xC534), false);
    hid_mouse_report_layout_t m;
    uint8_t copy = 0;
    CHECK("mouse entry", hid_device_config_find_mouse(0x062A, 0x4101, &m, &copy), true);
    CHECK("its length", copy, 7);
    CHECK("its protocol", hid_device_config_wants_report_protocol(0x062A, 0x4101), true);
    CHECK("another's protocol", hid_device_config_wants_report_protocol(0x046D, 0xC534), false);
    CHECK("no control transfer", hid_device_config_skip_control_transfer(0x359F, 0x3302), true);

    // Without its entry the JC-GP40S gives the same from its descriptor.
    hid_gamepad_report_layout_t entry, found;
    hid_device_config_find_gamepad(0x056E, 0x2026, &entry);
    hid_gamepad_parse(PAD_8BIT, sizeof(PAD_8BIT), &found);
    long differ = 0;
    for (int i = 0; i < 20000; i++) {
        uint8_t r[8];
        for (size_t k = 0; k < sizeof(r); k++) r[k] = (uint8_t)rand();
        hid_gamepad_state_t a, b;
        hid_gamepad_read(&entry, 0, 0, r, sizeof(r), &a);
        hid_gamepad_read(&found, 0, 0, r, sizeof(r), &b);
        if (memcmp(&a, &b, sizeof(a)) != 0) differ++;
    }
    CHECK("entry and descriptor agree", differ, 0);
}

// ---- maps ----

static void test_map(void)
{
    hid_gamepad_state_t own = {.buttons = 0x8005, .axes = {-128, 127, 63, 64, 255, -64}};
    hid_gamepad_state_t s = own;
    hid_gamepad_map_t map;
    memset(&map, 0, sizeof(map));
    hid_gamepad_map_apply(&map, &s);
    CHECK("no map", memcmp(&s, &own, sizeof(s)), 0);

    hid_gamepad_map_set(&map, NULL, 0, NULL, 0);
    hid_gamepad_map_apply(&map, &s);
    CHECK("empty map", memcmp(&s, &own, sizeof(s)), 0);

    int64_t buttons[16] = {2, 1, 0, -1, 17, 18, 20, 22, 24, 27, 16, 19, 12, 13, 14, 15};
    int64_t axes[6] = {-1, -2, 3, 2, 4, 5};
    hid_gamepad_map_set(&map, buttons, 16, axes, 6);
    s = own;
    hid_gamepad_map_apply(&map, &s);
    // 0 and 2 change places (both down), 4: axis 0 -, 5: axis 1 +, 6: axis 2 +
    // at 63 (up), 7: axis 3 + at 64 (down), 8: axis 4 +, 9: axis 5 - at -64,
    // 10: axis 0 + (up), 11: axis 1 - (up), 15 stays.
    CHECK("buttons", s.buttons, 0x83B5);
    CHECK("axis 0 reversed", s.axes[0], 127);
    CHECK("axis 1 reversed", s.axes[1], -127);
    CHECK("axis 2 from 3", s.axes[2], 64);
    CHECK("axis 3 from 2", s.axes[3], 63);

    // Missing and out of range: as the pad has it.
    int64_t odd[5] = {28, -2, 1, INT64_MIN, 300};
    int64_t odd_axes[4] = {6, -7, 0, 1000};
    hid_gamepad_map_set(&map, odd, 5, odd_axes, 4);
    CHECK("28", map.buttons[0], 0);
    CHECK("-2", map.buttons[1], 1);
    CHECK("1", map.buttons[2], 1);
    CHECK("the smallest", map.buttons[3], 3);
    CHECK("300", map.buttons[4], 4);
    CHECK("missing button", map.buttons[15], 15);
    CHECK("axis 6", map.axes[0], 0);
    CHECK("axis -7", map.axes[1], 1);
    CHECK("axis 0", map.axes[2], 0);
    CHECK("axis 1000", map.axes[3], 3);
    CHECK("missing axis", map.axes[5], 5);
}

static void write_config(const char *path, const char *text)
{
    FILE *f = fopen(path, "w");
    if (!f) exit(2);
    fputs(text, f);
    fclose(f);
}

static void test_reload(const char *path)
{
    hid_gamepad_map_t map;
    hid_gamepad_report_layout_t l;
    test_config_path = path;
    write_config(path,
                 "[[gamepad]]\nvid = 0x1111\npid = 1\nreport_len = 4\n"
                 "[[gamepad_map]]\npid = 5\nvid = 0\nbuttons = []\n"
                 "[[gamepad_map]]\nbuttons = [9]\n"
                 "[[gamepad_map]]\nvid = 0x1111\npid = 1\nbuttons = [2, 1, 0, 99]\naxes = [0, -2]\n"
                 "[[gamepad_map]]\nvid = 0x1111\npid = 1\nbuttons = [7]\n"
                 "[[gamepad_map]]\nvid = 0x2222\npid = 2\nbuttons = [\"a\", 0]\n");
    CHECK("reload", hid_device_config_reload(), true);
    CHECK("the shipped entries are gone", hid_device_config_find_gamepad(0x0F0D, 0x0009, &l), false);
    CHECK("a new entry", hid_device_config_find_gamepad(0x1111, 1, &l), true);
    CHECK("map", hid_device_config_find_gamepad_map(0x1111, 1, &map), true);
    CHECK("the first one counts", map.buttons[0], 2);
    CHECK("out of range", map.buttons[3], 3);
    CHECK("reversed", map.axes[1], -2);
    CHECK("map of a pad without an entry", hid_device_config_find_gamepad_map(0x2222, 2, &map), true);
    CHECK("a string", map.buttons[0], 0);
    CHECK("the number behind it", map.buttons[1], 0);
    CHECK("another pad", hid_device_config_find_gamepad_map(0x1111, 2, &map), false);
    CHECK("no map", map.valid, false);

    write_config(path, "[[gamepad_map]]\nvid = \n");
    CHECK("a mistake", hid_device_config_reload(), false);
    CHECK("the old map stays", hid_device_config_find_gamepad_map(0x1111, 1, &map), true);

    char many[4096] = "";
    for (int i = 0; i < HID_DEVICE_CONFIG_MAX_ENTRIES + 4; i++) {
        snprintf(many + strlen(many), sizeof(many) - strlen(many),
                 "[[gamepad_map]]\nvid = 1\npid = %d\nbuttons = [1]\n", i);
    }
    write_config(path, many);
    CHECK("more than fit", hid_device_config_reload(), true);
    CHECK("the last that fits", hid_device_config_find_gamepad_map(1, HID_DEVICE_CONFIG_MAX_ENTRIES - 1, &map), true);
    CHECK("the first that does not", hid_device_config_find_gamepad_map(1, HID_DEVICE_CONFIG_MAX_ENTRIES, &map), false);

    remove(path);
    CHECK("no file", hid_device_config_reload(), true);
    CHECK("nothing is left", hid_device_config_find_gamepad_map(1, 0, &map), false);
}

int main(int argc, char **argv)
{
    if (argc != 3) return 2;
    test_8bit();
    test_16bit();
    test_signed_id();
    test_10bit();
    test_others();
    test_broken();
    test_as_before(argv[1]);
    test_map();
    test_reload(argv[2]);
    printf("hid_gamepad: %d checks, %d failed\n", s_checks, s_failed);
    return s_failed ? 1 : 0;
}
