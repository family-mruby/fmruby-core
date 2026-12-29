// The samples of a sound (stackchan_voice.h).

#include "stackchan_voice.h"

#include <math.h>
#include <string.h>

#define FADE_PER_S  100     // of a second: 10 ms
#define SLEW_PER_S  20      // from silence to SC_GAIN_MAX in 50 ms
#define TONE_PEAK   16384   // a sine at full scale is much louder than a voice
#define TURN        6.2831853f

float sc_volume_gain(int percent)
{
    if (percent <= 0) return 0.0f;
    const float p = percent >= 100 ? 1.0f : (float)percent / 100.0f;
    return SC_GAIN_MAX * p * p;
}

// In the order of the AW88298's codes.
static const uint32_t s_rates[] = { 8000, 11025, 12000, 16000, 22050, 24000, 32000, 44100, 48000 };
#define RATE_COUNT ((int)(sizeof(s_rates) / sizeof(s_rates[0])))

uint32_t sc_sound_rate(uint32_t wav_rate)
{
    for (int i = 0; i < RATE_COUNT; i++) {
        if (s_rates[i] >= wav_rate) return s_rates[i];
    }
    return s_rates[RATE_COUNT - 1];
}

int sc_sound_rate_code(uint32_t rate)
{
    for (int i = 0; i < RATE_COUNT; i++) {
        if (s_rates[i] == rate) return i;
    }
    return -1;
}

static void begin(sc_voice_t *v, uint32_t rate)
{
    memset(v, 0, sizeof(*v));
    v->rate = rate;
    v->fade = (int)(rate / FADE_PER_S);
    v->gain = -1.0f;   // the first piece starts at its gain
}

const char *sc_voice_wav(sc_voice_t *v, uint8_t *file, size_t len)
{
    fmrb_wav_info_t info;
    fmrb_wav_err_t err = fmrb_wav_parse(file, len, &info);
    if (err != FMRB_WAV_OK) return fmrb_wav_strerror(err);
    begin(v, sc_sound_rate(info.sample_rate));
    err = fmrb_wav_stream_start_file(&v->wav, file, &info, v->rate);
    if (err != FMRB_WAV_OK) return fmrb_wav_strerror(err);
    v->left = (uint32_t)(((uint64_t)info.frames << 16) / v->wav.step_q16);
    v->file = file;
    return NULL;
}

bool sc_voice_tone(sc_voice_t *v, int hz, int ms)
{
    if (hz < SC_TONE_HZ_MIN || hz > SC_TONE_HZ_MAX || ms < SC_TONE_MS_MIN || ms > SC_TONE_MS_MAX) return false;
    begin(v, SC_TONE_RATE);
    v->step = TURN * (float)hz / SC_TONE_RATE;
    v->left = (uint32_t)ms * (SC_TONE_RATE / 1000);
    return true;
}

uint32_t sc_voice_ms(const sc_voice_t *v)
{
    return (uint32_t)((uint64_t)v->left * 1000 / v->rate);
}

static void tone(sc_voice_t *v, int16_t *out, int n)
{
    for (int i = 0; i < n; i++) {
        out[i] = (int16_t)(TONE_PEAK * sinf(v->phase));
        v->phase += v->step;
        if (v->phase >= TURN) v->phase -= TURN;
    }
}

bool sc_voice_fill(sc_voice_t *v, int16_t *out, int n, float gain, float *rms)
{
    memset(out, 0, (size_t)n * sizeof(*out));
    const int count = v->left < (uint32_t)n ? (int)v->left : n;
    if (v->wav.src) fmrb_wav_stream_mix(&v->wav, out, count);
    else tone(v, out, count);

    if (v->gain < 0) v->gain = gain;
    const float slew = SC_GAIN_MAX * SLEW_PER_S / (float)v->rate;
    float sum = 0;
    for (int i = 0; i < count; i++) {
        sum += (float)out[i] * (float)out[i];
        if (v->cut) {
            if (v->env > 0) v->env--;
            if (v->env == 0) v->left = 0;
        } else if (v->env < v->fade) {
            v->env++;
        }
        const uint32_t to_end = v->left;
        const int env = to_end < (uint32_t)v->env ? (int)to_end : v->env;
        if (v->gain < gain) v->gain = v->gain + slew < gain ? v->gain + slew : gain;
        else if (v->gain > gain) v->gain = v->gain - slew > gain ? v->gain - slew : gain;
        out[i] = (int16_t)lrintf((float)out[i] * v->gain * (float)env / (float)v->fade);
        if (v->left > 0) v->left--;
    }
    *rms = count > 0 ? sqrtf(sum / (float)n) : 0.0f;
    return v->left > 0;
}

/* ---- the mouth ---- */

#define LIPS_QUIET  150.0f    // breath and noise under this (-47 dB)
#define LIPS_WIDE   6000.0f   // a loud vowel (-15 dB)
#define LIPS_SHUT   8         // of 100, in 10 ms

int sc_lips_step(sc_lips_t *l, float rms)
{
    int in = 0;
    if (rms >= LIPS_WIDE) in = 100;
    else if (rms > LIPS_QUIET) in = (int)(100.0f * sqrtf(rms / LIPS_WIDE));
    const int now = l->late[l->at];
    l->late[l->at] = (uint8_t)in;
    l->at = (l->at + 1) % SC_LIPS_LATE;
    const int shut = l->open - LIPS_SHUT;
    l->open = now > shut ? now : shut;
    return l->open;
}

/* ---- the amplifier's status ---- */

void sc_amp_words(uint16_t status, char *out, size_t cap)
{
    // Bits of SYSST (AWINIC's PID 1852h).
    static const struct { uint16_t bit; const char *set, *clear; } words[] = {
        { 0x0001, "clock locked", "CLOCK NOT LOCKED" },
        { 0x0100, "switching", "not switching" },
        { 0x0020, "NO CLOCK", NULL },
        { 0x0008, "OVER CURRENT", NULL },
        { 0x0002, "TOO HOT", NULL },
        { 0x0080, "clipping", NULL },
        { 0x4000, "SUPPLY UNDER 2.8 V", NULL },
    };
    size_t at = 0;
    if (cap == 0) return;
    out[0] = '\0';
    for (size_t i = 0; i < sizeof(words) / sizeof(words[0]); i++) {
        const char *w = status & words[i].bit ? words[i].set : words[i].clear;
        if (!w) continue;
        const size_t n = strlen(w), sep = at ? 2 : 0;
        if (at + sep + n + 1 > cap) return;
        memcpy(out + at, ", ", sep);
        memcpy(out + at + sep, w, n + 1);
        at += sep + n;
    }
}
