// The touch zones and their events (stackchan_events.c), a recording's samples
// (stackchan_ear.c) and the JPEG encoder (stackchan_jpeg.c). See main.c.

#include "stackchan_ear.h"
#include "stackchan_events.h"
#include "stackchan_jpeg.h"

#include "fmrb_wav.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern int s_fail, s_run;
#define CHECK(c) do { s_run++; if (!(c)) { s_fail++; printf("%s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static void touch(sc_events_t *e, uint64_t ms, int front, int middle, int back)
{
    const uint8_t level[SC_ZONES] = { (uint8_t)front, (uint8_t)middle, (uint8_t)back };
    sc_events_touch(e, ms, level);
}

static bool newest_is_stroke(const sc_events_t *e, uint8_t from)
{
    const sc_event_t *v = &e->ring[e->last % SC_EVENTS];
    return e->last && v->stroke && v->zone == from;
}

static void test_events(void)
{
    static char out[SC_EVENTS_JSON_CAP];
    static sc_events_t e;
    sc_touch_json(&e, 5, out, sizeof(out));
    CHECK(strcmp(out, "{\"ok\":true,\"front\":0,\"middle\":0,\"back\":0,\"last_touch_ms_ago\":null}") == 0);
    sc_events_json(&e, 5, 0, out, sizeof(out));
    CHECK(strcmp(out, "{\"ok\":true,\"uptime_ms\":5,\"last_id\":0,\"events\":[]}") == 0);

    // Held is one touch, however the level changes.
    touch(&e, 1000, 0, 2, 0);
    touch(&e, 1050, 0, 3, 0);
    touch(&e, 1100, 0, 1, 0);
    CHECK(e.last == 1);
    touch(&e, 1150, 0, 0, 0);
    sc_touch_json(&e, 1300, out, sizeof(out));
    CHECK(strstr(out, "\"middle\":0") && strstr(out, "\"last_touch_ms_ago\":200}"));
    sc_events_json(&e, 1300, 0, out, sizeof(out));
    CHECK(strstr(out, "\"last_id\":1,\"events\":[{\"id\":1,\"type\":\"touch\",\"zone\":\"middle\",\"uptime_ms\":1000}]}"));

    // Strokes: with and without the zones overlapping, both ways.
    memset(&e, 0, sizeof(e));
    touch(&e, 1000, 1, 0, 0);
    touch(&e, 1200, 1, 1, 0);
    CHECK(e.last == 2);
    touch(&e, 1400, 0, 1, 1);
    CHECK(e.last == 4 && newest_is_stroke(&e, 0));
    touch(&e, 1500, 0, 0, 0);
    touch(&e, 1600, 0, 0, 1);
    touch(&e, 1700, 0, 0, 0);
    touch(&e, 1800, 0, 1, 0);
    touch(&e, 1900, 0, 0, 0);
    touch(&e, 2000, 1, 0, 0);
    CHECK(e.last == 8 && newest_is_stroke(&e, 2));
    sc_events_json(&e, 2000, 7, out, sizeof(out));
    CHECK(strstr(out, "\"events\":[{\"id\":8,\"type\":\"stroke\",\"from\":\"back\",\"uptime_ms\":2000}]}"));

    // Too fast for one look each, and a hand on all of them at once.
    memset(&e, 0, sizeof(e));
    touch(&e, 1000, 0, 0, 1);
    touch(&e, 1050, 1, 1, 0);
    CHECK(newest_is_stroke(&e, 2));

    // Not strokes: too slow, out of order, back where it began, the middle first.
    memset(&e, 0, sizeof(e));
    touch(&e, 1000, 1, 0, 0);
    touch(&e, 1500, 0, 1, 0);
    touch(&e, 1500 + SC_STROKE_MS + 1, 0, 0, 1);
    CHECK(e.last == 3);
    memset(&e, 0, sizeof(e));
    touch(&e, 1000, 1, 0, 0);
    touch(&e, 1100, 0, 0, 1);
    touch(&e, 1200, 0, 1, 0);
    CHECK(e.last == 3);
    touch(&e, 1300, 1, 0, 0);   // from the back, over the middle, to the front
    CHECK(e.last == 5 && newest_is_stroke(&e, 2));
    memset(&e, 0, sizeof(e));
    touch(&e, 1000, 1, 0, 0);
    touch(&e, 1100, 0, 1, 0);
    touch(&e, 1200, 1, 0, 0);
    CHECK(e.last == 3);

    // The oldest are lost; the ids go on.
    memset(&e, 0, sizeof(e));
    for (int i = 0; i < 40; i++) touch(&e, 4000000000000ull + (uint64_t)i, 0, i % 2 == 0 ? 3 : 0, 0);
    CHECK(e.last == 20);
    const size_t n = sc_events_json(&e, 4000000000100ull, 0, out, sizeof(out));
    CHECK(n > 0 && strstr(out, "[{\"id\":5,") && strstr(out, "{\"id\":20,") && !strstr(out, "{\"id\":4,"));
    CHECK(sc_events_json(&e, 1, 18, out, sizeof(out)) && strstr(out, "[{\"id\":19,"));
    CHECK(sc_events_json(&e, 1, 20, out, sizeof(out)) && strstr(out, "\"events\":[]}"));
    CHECK(sc_events_json(&e, 1, 21, out, sizeof(out)) && strstr(out, "[{\"id\":5,"));   // from before a restart
    CHECK(sc_events_json(&e, 4000000000100ull, 0, out, n) == 0 && sc_events_json(&e, 1, 0, out, 20) == 0);
    // The longest there can be.
    e.last = UINT32_MAX;
    for (uint32_t i = 0; i < SC_EVENTS; i++) {
        e.ring[(UINT32_MAX - i) % SC_EVENTS] = (sc_event_t){ .id = UINT32_MAX - i, .ms = UINT64_MAX, .stroke = true, .zone = 1 };
    }
    e.last--;
    CHECK(sc_events_json(&e, UINT64_MAX, 0, out, sizeof(out)) > 0);
}

static void test_query(void)
{
    uint32_t v = 7;
    CHECK(sc_query_number("1", 1, 30, &v) && v == 1);
    CHECK(sc_query_number("30", 1, 30, &v) && v == 30);
    CHECK(sc_query_number("4294967295", 0, UINT32_MAX, &v) && v == UINT32_MAX);
    static const char *const bad[] = { "", "0", "31", "-1", "1.5", " 5", "5 ", "5s", "0x5", "+5", "99999999999" };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) CHECK(!sc_query_number(bad[i], 1, 30, &v));
    CHECK(!sc_query_number("4294967296", 0, UINT32_MAX, &v));
}

static void test_ear(void)
{
    for (int db = -5; db <= SC_EAR_GAIN_MAX + 5; db++) {
        float f;
        const int code = sc_ear_gain(db, &f), want = db < 0 ? 0 : db > SC_EAR_GAIN_MAX ? SC_EAR_GAIN_MAX : db;
        CHECK(code >= 0 && code <= 11 && f >= 0.999f && fabsf((float)(code * 3) + 20.0f * log10f(f) - (float)want) < 0.01f);
    }
    const int16_t in[10] = { 100, 300, -100, -300, 32767, 32767, -32768, -32768, 5, -5 };
    int16_t out[5];
    sc_ear_level_t l = { 0 };
    CHECK(sc_ear_peak_db(&l) == -99 && sc_ear_rms_db(&l) == -99);
    sc_ear_mix(in, out, 5, 2.0f, &l);
    CHECK(out[0] == 400 && out[1] == -400 && out[2] == 32767 && out[3] == -32767 && out[4] == 0);
    CHECK(l.clipped == 2 && l.peak == 32767 && l.n == 5 && sc_ear_peak_db(&l) == 0 && sc_ear_rms_db(&l) == -4);

    static uint8_t wav[SC_EAR_BYTES(1)];
    sc_ear_wav(wav, SC_EAR_RATE);
    fmrb_wav_info_t w;
    CHECK(fmrb_wav_parse(wav, sizeof(wav), &w) == FMRB_WAV_OK && w.frames == SC_EAR_RATE && w.sample_rate == SC_EAR_RATE);
}

// The picture itself is looked at with a real decoder when the encoder changes;
// here: the frame around it, and that no memory outside is touched.
static void test_jpeg(void)
{
    enum { W = 320, H = 240, CAP = W * H * 4 };
    uint8_t *in = malloc(W * H * 2), *out = malloc(CAP);
    static sc_jpeg_t j;
    size_t last = 0;
    for (int kind = 0; kind < 3; kind++) {
        for (int i = 0; i < W * H * 2; i++) {
            in[i] = kind == 0 ? 128 : kind == 1 ? (uint8_t)(i / 2 % W) : (uint8_t)(rand() >> 7);
        }
        const size_t n = sc_jpeg_yuyv(&j, in, W, H, 85, out, CAP);
        CHECK(n > last && out[0] == 0xFF && out[1] == 0xD8 && out[n - 2] == 0xFF && out[n - 1] == 0xD9);
        last = n;
        // Nothing in the data looks like a marker.
        size_t at = 2;
        while (at + 4 < n && out[at + 1] != 0xDA) at += 2u + (size_t)(out[at + 2] << 8 | out[at + 3]);
        CHECK(out[at] == 0xFF && out[at + 1] == 0xDA);
        int marks = 0;
        for (size_t i = at + 14; i + 2 < n; i++) marks += out[i] == 0xFF && out[i + 1] != 0;
        CHECK(marks == 0);
        CHECK(sc_jpeg_yuyv(&j, in, W, H, 85, out, n) == n);
        CHECK(sc_jpeg_yuyv(&j, in, W, H, 85, out, n - 1) == 0);
    }
    for (int q = -1; q <= 101; q += 6) CHECK(sc_jpeg_yuyv(&j, in, W, H, q, out, CAP) > 0);
    CHECK(sc_jpeg_yuyv(&j, in, 312, H, 85, out, CAP) == 0 && sc_jpeg_yuyv(&j, in, W, 0, 85, out, CAP) == 0);
    free(in);
    free(out);
}

void test_sense(void)
{
    test_events();
    test_query();
    test_ear();
    test_jpeg();
}
