// A sound's samples (stackchan_voice.c): what a WAV may be, the volume, the
// fades, one sound ending for another, the mouth. Run by main.c.

#include "stackchan_voice.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern int s_fail, s_run;
#define CHECK(c) do { s_run++; if (!(c)) { s_fail++; printf("%s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static void put(uint8_t *p, uint32_t v, int n)
{
    while (n--) {
        *p++ = (uint8_t)v;
        v >>= 8;
    }
}

// A WAV of a square wave (PCM) or of zero nibbles (ADPCM blocks of 256).
static uint8_t *wav(int format, int channels, uint32_t rate, uint32_t bytes, size_t *len)
{
    *len = 44 + bytes;
    uint8_t *f = calloc(1, *len + 64);   // room for the ADPCM decoder's header
    const size_t pad = format == 0x11 ? 64 : 0;
    *len += pad;
    memcpy(f, "RIFF", 4);
    put(f + 4, (uint32_t)*len - 8, 4);
    memcpy(f + 8, "WAVEfmt ", 8);
    put(f + 16, 16, 4);
    put(f + 20, (uint32_t)format, 2);
    put(f + 22, (uint32_t)channels, 2);
    put(f + 24, rate, 4);
    put(f + 32, format == 0x11 ? 256 : 2, 2);
    put(f + 34, format == 0x11 ? 4 : 16, 2);
    uint8_t *d = f + 36;
    if (pad) {
        memcpy(d, "LIST", 4);
        put(d + 4, (uint32_t)pad - 8, 4);
        d += pad;
    }
    memcpy(d, "data", 4);
    put(d + 4, bytes, 4);
    if (!pad) {
        for (uint32_t i = 0; i + 1 < bytes; i += 2) put(d + 8 + i, (uint32_t)(i / 2 % 40 < 20 ? 20000 : -20000), 2);
    }
    return f;
}

// Runs the voice to its end; how many samples, the largest of them, the
// largest step between two.
static uint32_t run(sc_voice_t *v, float gain, int *peak, int *jump)
{
    int16_t out[480];
    const int n = (int)v->rate / 100;
    uint32_t total = 0;
    int last = 0;
    bool more = true;
    *peak = *jump = 0;
    while (more) {
        const uint32_t left = v->left;
        float rms;
        more = sc_voice_fill(v, out, n, gain, &rms);
        total += left < (uint32_t)n ? left : (uint32_t)n;
        for (int i = 0; i < n; i++) {
            if (abs(out[i]) > *peak) *peak = abs(out[i]);
            if (abs(out[i] - last) > *jump) *jump = abs(out[i] - last);
            last = out[i];
        }
        if (total > 100000000u) break;
    }
    if (abs(last) > *jump) *jump = abs(last);
    return total;
}

static void files(void)
{
    static const struct { int format, channels; uint32_t rate; bool ok; uint32_t at; } c[] = {
        { 1, 1, 16000, true, 16000 }, { 1, 1, 8000, true, 8000 }, { 1, 1, 48000, true, 48000 },
        { 1, 1, 44100, true, 44100 }, { 1, 1, 24000, true, 24000 }, { 1, 1, 16001, true, 22050 },
        { 1, 1, 9000, true, 11025 }, { 0x11, 1, 16000, true, 16000 }, { 0x11, 1, 22050, true, 22050 },
        { 1, 2, 16000, false, 0 }, { 1, 1, 7999, false, 0 }, { 1, 1, 48001, false, 0 }, { 3, 1, 16000, false, 0 },
    };
    for (size_t i = 0; i < sizeof(c) / sizeof(c[0]); i++) {
        size_t len;
        uint8_t *f = wav(c[i].format, c[i].channels, c[i].rate, 25600, &len);
        sc_voice_t v;
        const char *why = sc_voice_wav(&v, f, len);
        CHECK((why == NULL) == c[i].ok);
        if (!why) {
            CHECK(v.rate == c[i].at && sc_sound_rate_code(v.rate) >= 0 && v.file == f);
            const uint32_t frames = c[i].format == 1 ? 12800 : 100 * 505;
            const uint32_t want = (uint32_t)((uint64_t)frames * 1000 / c[i].rate);
            CHECK(abs((int)sc_voice_ms(&v) - (int)want) <= 1);
            int peak, jump;
            const uint32_t left = v.left;
            CHECK(run(&v, 0.4f, &peak, &jump) == left && v.wav.pos + 3 >= v.wav.frames);
            CHECK(c[i].format != 1 || (peak > 7900 && peak <= 8001));
        }
        free(f);
    }
    CHECK(sc_sound_rate_code(16000) == 3 && sc_sound_rate_code(48000) == 8 && sc_sound_rate_code(12345) == -1);

    // Cut anywhere: refused, or what has come is played.
    size_t len;
    uint8_t *f = wav(1, 1, 16000, 400, &len);
    for (size_t n = 0; n <= len; n++) {
        uint8_t *part = malloc(n + 1);
        memcpy(part, f, n);
        sc_voice_t v;
        const char *why = sc_voice_wav(&v, part, n);
        CHECK((why == NULL) == (n >= 46));
        int peak, jump;
        if (!why) CHECK(run(&v, 0.4f, &peak, &jump) == (n - 44) / 2);
        free(part);
    }
    free(f);
    sc_voice_t v;
    CHECK(sc_voice_wav(&v, (uint8_t *)"not a sound at all", 18) != NULL);
}

static void volume(void)
{
    CHECK(sc_volume_gain(0) == 0.0f && sc_volume_gain(-5) == 0.0f);
    for (int p = 1; p <= 100; p++) CHECK(sc_volume_gain(p) > sc_volume_gain(p - 1));
    CHECK(sc_volume_gain(100) == SC_GAIN_MAX && sc_volume_gain(1000) == SC_GAIN_MAX);

    // At 0 there is nothing but zeros, and as long as at any other volume.
    size_t len;
    uint8_t *f = wav(1, 1, 16000, 32000, &len);
    sc_voice_t v;
    int peak, jump;
    CHECK(sc_voice_wav(&v, f, len) == NULL);
    CHECK(run(&v, sc_volume_gain(0), &peak, &jump) == 16000 && peak == 0);
    free(f);

    // Another volume in the middle: no step larger than the sine's own.
    CHECK(sc_voice_tone(&v, 100, 400));
    int16_t out[160];
    float rms;
    int last = 0, most = 0;
    for (int i = 0; i < 40; i++) {
        sc_voice_fill(&v, out, 160, i < 15 ? 0.0f : i < 25 ? SC_GAIN_MAX : 0.0f, &rms);
        CHECK(rms > 10000 && rms < 12500);   // the mouth's does not know the volume
        for (int k = 0; k < 160; k++) {
            if (abs(out[k] - last) > most) most = abs(out[k] - last);
            last = out[k];
        }
        if (i < 15 || i > 30) for (int k = 0; k < 160; k++) CHECK(out[k] == 0);
        if (i == 21) CHECK(rms > 0 && (out[40] != 0 || out[80] != 0));
    }
    CHECK(most < 300);
}

static void tones(void)
{
    sc_voice_t v;
    CHECK(!sc_voice_tone(&v, 99, 100) && !sc_voice_tone(&v, 4001, 100));
    CHECK(!sc_voice_tone(&v, 440, 9) && !sc_voice_tone(&v, 440, 2001));
    CHECK(sc_voice_tone(&v, 100, 10) && sc_voice_tone(&v, 4000, 2000) && sc_voice_ms(&v) == 2000);
    int peak, jump;
    CHECK(sc_voice_tone(&v, 100, 500) && run(&v, 1.0f, &peak, &jump) == 8000);
    CHECK(peak > 16000 && peak <= 16384 && jump < 700);   // 643 a sample is the sine's own

    // The pitch: a period of 1 kHz is 16 samples.
    int16_t out[160];
    float rms;
    CHECK(sc_voice_tone(&v, 1000, 100));
    for (int i = 0; i < 3; i++) sc_voice_fill(&v, out, 160, 1.0f, &rms);
    int up = 0;
    for (int i = 1; i < 160; i++) up += out[i - 1] < 0 && out[i] >= 0;
    CHECK(up == 10 || up == 9);
}

static void cut(void)
{
    // Whenever it comes, the sound is over 10 ms later without a step.
    for (int at = 0; at < 6; at++) {
        sc_voice_t v;
        CHECK(sc_voice_tone(&v, 200, 45));
        int16_t out[80];
        float rms;
        int last = 0, most = 0, after = 0;
        bool more = true;
        for (int i = 0; more; i++) {
            if (i == at * 2) v.cut = true;
            after += v.cut;
            more = sc_voice_fill(&v, out, 80, 1.0f, &rms);
            for (int k = 0; k < 80; k++) {
                if (abs(out[k] - last) > most) most = abs(out[k] - last);
                last = out[k];
            }
        }
        CHECK(after <= 2 && abs(last) < 110 && v.left == 0 && most < 1500);
    }
}

static void mouth(void)
{
    sc_lips_t l = { 0 };
    for (int i = 0; i < 20; i++) CHECK(sc_lips_step(&l, 100) == 0);
    int at = 0;
    for (int i = 1; i <= 10; i++) if (sc_lips_step(&l, 9000) == 100 && !at) at = i;
    CHECK(at == SC_LIPS_LATE + 1);                    // when it is heard
    int shut = 0;
    for (int i = 1; i <= 40; i++) if (sc_lips_step(&l, 0) == 0 && !shut) shut = i;
    CHECK(shut > 10 && shut < 20);
    int last = 0;
    for (float r = 200; r < 6000; r += 200) {         // louder, wider
        int o = 0;
        for (int i = 0; i < 30; i++) o = sc_lips_step(&l, r);
        CHECK(o > last && o < 100);
        last = o;
    }
}

static void amp(void)
{
    char s[96];
    sc_amp_words(0x0111, s, sizeof(s));
    CHECK(strcmp(s, "clock locked, switching") == 0);
    sc_amp_words(0x0028, s, sizeof(s));
    CHECK(strcmp(s, "CLOCK NOT LOCKED, not switching, NO CLOCK, OVER CURRENT") == 0);
    for (size_t cap = 0; cap < 90; cap++) {
        char *small = malloc(cap + 1);
        small[cap] = 'x';
        sc_amp_words(0xFFFF, small, cap);
        CHECK(small[cap] == 'x' && (cap == 0 || strlen(small) < cap));
        free(small);
    }
}

void test_sound(void)
{
    files();
    volume();
    tones();
    cut();
    mouth();
    amp();
}
