// The LEDs (stackchan_led.c), a picture's header and a text fit to draw
// (stackchan_picture.c). Run by main.c.

#include "stackchan_led.h"
#include "stackchan_picture.h"

#include <stdio.h>
#include <string.h>

extern int s_fail, s_run;
#define CHECK(c) do { s_run++; if (!(c)) { s_fail++; printf("%s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

/* ---- the LEDs: a PY32 of 256 registers ---- */

static uint8_t s_reg[256];
static int s_writes, s_shows;
static bool s_dead;

static bool fake_write(const uint8_t *f, size_t n)
{
    if (s_dead) return false;
    s_writes++;
    if (f[0] == 0x24 && (f[1] & 0x40)) s_shows++;
    memcpy(s_reg + f[0], f + 1, n - 1);
    return true;
}

static bool fake_read(uint8_t reg, uint8_t *v)
{
    *v = s_reg[reg];
    return !s_dead;
}

static void leds(void)
{
    // Only these registers, so never IO 0-7's half of a pin register: IO 0 is
    // the servos' power.
    for (int r = 0; r < 256; r++) {
        const bool mine = r == 0x04 || r == 0x0A || r == 0x14 || r == 0x24 || (r >= 0x30 && r < 0x48);
        CHECK(sc_led_reg_ok((uint8_t)r, 1) == mine);
        CHECK(!sc_led_reg_ok((uint8_t)r, 0) && !sc_led_reg_ok((uint8_t)r, 25));
        CHECK(sc_led_reg_ok((uint8_t)r, 24) == (r == 0x30));
        CHECK(!sc_led_reg_ok((uint8_t)r, 2) || r >= 0x30);
    }

    const sc_led_bus_t bus = { fake_write, fake_read };
    for (int fill = 0; fill < 256; fill += 85) {     // whatever was there before
        uint8_t before[256];
        memset(s_reg, fill, sizeof(s_reg));
        memcpy(before, s_reg, sizeof(before));
        sc_led_t led = { 0 };
        s_shows = 0;
        for (uint32_t t = 0; t < 1000; t += 10) CHECK(sc_led_show(&led, &bus, t, 40, 20, 8));
        CHECK(s_shows == 1);                         // the same colour once
        for (int i = 0; i < 12; i++) CHECK(s_reg[0x30 + i * 2] == 0xA1 && s_reg[0x31 + i * 2] == 0x28);
        CHECK(s_reg[0x24] == (12 | 0x40));
        CHECK((s_reg[0x04] & 0x20) && (s_reg[0x0A] & 0x20) && !(s_reg[0x14] & 0x20));
        for (int r = 0; r < 256; r++) {
            const uint8_t others = r == 0x04 || r == 0x0A || r == 0x14 ? (uint8_t)~0x20 : 0xFF;
            if (r != 0x24 && !(r >= 0x30 && r < 0x48)) CHECK(((s_reg[r] ^ before[r]) & others) == 0);
        }

        // Another colour every millisecond: ten a second, and the last one stays.
        s_shows = 0;
        for (uint32_t t = 1000; t < 2000; t++) sc_led_show(&led, &bus, t, (int)(t % 25) * 8, 0, 0);
        CHECK(s_shows <= 10);
        for (uint32_t t = 2000; t < 2200; t++) sc_led_show(&led, &bus, t, 0, 0, 0);
        for (int i = 0; i < 24; i++) CHECK(s_reg[0x30 + i] == 0);
    }

    // It does not answer: once a second, and from the beginning when it does.
    sc_led_t led = { 0 };
    s_dead = true;
    int failed = 0;
    for (uint32_t t = 0; t < 5000; t += 10) failed += !sc_led_show(&led, &bus, t, 9, 9, 9);
    CHECK(failed == 5);
    s_dead = false;
    memset(s_reg, 0, sizeof(s_reg));
    for (uint32_t t = 5000; t < 7000; t += 10) CHECK(sc_led_show(&led, &bus, t, 0, 0, 255));
    CHECK(s_reg[0x04] == 0x20 && s_reg[0x30] == 0x1F);
}

/* ---- a picture's header ---- */

static const char *look(const uint8_t *d, size_t n, int *w, int *h)
{
    sc_picture_kind_t kind;
    return sc_picture_look(d, n, &kind, w, h);
}

static void pictures(void)
{
    int w = 0, h = 0;
    uint8_t png[33] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n', 0, 0, 0, 13, 'I', 'H', 'D', 'R',
                        0, 0, 1, 0x40, 0, 0, 0, 0xF0, 8, 2 };
    CHECK(look(png, sizeof(png), &w, &h) == NULL && w == 320 && h == 240);
    for (size_t n = 0; n < sizeof(png); n++) CHECK(look(png, n, &w, &h) != NULL);
    png[19] = 0x41;
    CHECK(look(png, sizeof(png), &w, &h) != NULL);   // 321 wide
    png[19] = 0x40;
    png[20] = 0x80;
    CHECK(look(png, sizeof(png), &w, &h) != NULL);   // as high as can be written
    png[20] = 0;
    png[23] = 0;
    CHECK(look(png, sizeof(png), &w, &h) != NULL);   // no height

    uint8_t jpg[] = { 0xFF, 0xD8, 0xFF, 0xE0, 0, 6, 'J', 'F', 'I', 'F', 0xFF, 0xFF, 0xC0, 0, 11, 8,
                      0, 100, 0, 50, 1, 1, 0x11, 0 };
    CHECK(look(jpg, sizeof(jpg), &w, &h) == NULL && w == 50 && h == 100);
    for (size_t n = 0; n < 20; n++) CHECK(look(jpg, n, &w, &h) != NULL);
    jpg[12] = 0xC2;
    CHECK(strstr(look(jpg, sizeof(jpg), &w, &h), "baseline") != NULL);
    jpg[12] = 0xC0;
    jpg[18] = 2;
    CHECK(strstr(look(jpg, sizeof(jpg), &w, &h), "larger") != NULL);
    jpg[4] = 0xFF;                                   // a segment past the end
    CHECK(look(jpg, sizeof(jpg), &w, &h) != NULL);
    jpg[4] = jpg[5] = 0;                             // one shorter than its own length
    CHECK(look(jpg, sizeof(jpg), &w, &h) != NULL);
    CHECK(strstr(look((const uint8_t *)"GIF89a....", 10, &w, &h), "neither") != NULL);
}

/* ---- a text ---- */

static bool glyph(uint32_t c) { return c < 0xFFFF && c != 0x2603; }

static void fixed(const char *in, const char *want)
{
    char out[SC_TEXT_ROOM(64)];
    const int n = sc_text_fix(in, strlen(in), out, glyph);
    CHECK(want ? n == (int)strlen(want) && memcmp(out, want, (size_t)n) == 0 : n == -1);
}

static void texts(void)
{
    fixed("", "");
    fixed("abc あいう。", "abc あいう。");
    fixed("a\r\nb\rc\nd\te\x01\x7F", "a\nb\nc\nd e");
    fixed("😀!", "〓!");
    fixed("❤\xEF\xB8\x8F☃", "❤〓");                // the variation selector goes
    fixed("\xC3\xA9☃☃☃☃☃☃☃☃☃☃", "é〓〓〓〓〓〓〓〓〓〓");
    fixed("\xE3\x81", NULL);                         // cut
    fixed("\x80", NULL);
    fixed("\xC0\x80", NULL);                         // longer than needed
    fixed("\xE0\x80\xAF", NULL);
    fixed("\xED\xA0\x80", NULL);                     // half of a pair
    fixed("\xF4\x90\x80\x80", NULL);
    fixed("\xFF", NULL);
    fixed("a\xE3" "b", NULL);
}

void test_show(void)
{
    leds();
    pictures();
    texts();
}
