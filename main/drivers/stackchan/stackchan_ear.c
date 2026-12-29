// A recording's samples (stackchan_ear.h).

#include "stackchan_ear.h"

#include <math.h>
#include <string.h>

int sc_ear_gain(int db, float *factor)
{
    db = db < 0 ? 0 : db > SC_EAR_GAIN_MAX ? SC_EAR_GAIN_MAX : db;
    const int code = db >= 33 ? 11 : db / 3;
    *factor = powf(10.0f, (float)(db - code * 3) / 20.0f);
    return code;
}

void sc_ear_mix(const int16_t *pairs, int16_t *out, int n, float factor, sc_ear_level_t *level)
{
    for (int i = 0; i < n; i++) {
        float v = (float)(pairs[i * 2] + pairs[i * 2 + 1]) * 0.5f * factor;
        if (v > 32767.0f || v < -32767.0f) {
            v = v > 0 ? 32767.0f : -32767.0f;
            level->clipped++;
        }
        const int s = (int)lrintf(v), a = s < 0 ? -s : s;
        out[i] = (int16_t)s;
        if (a > level->peak) level->peak = a;
        level->squares += (double)s * s;
    }
    level->n += (uint32_t)n;
}

static int db(double v) { return v < 0.5 ? -99 : (int)lround(20.0 * log10(v / 32767.0)); }

int sc_ear_peak_db(const sc_ear_level_t *l) { return db(l->peak); }
int sc_ear_rms_db(const sc_ear_level_t *l) { return db(l->n ? sqrt(l->squares / l->n) : 0); }

static void le(uint8_t *p, uint32_t v, int n)
{
    for (int i = 0; i < n; i++) p[i] = (uint8_t)(v >> (i * 8));
}

void sc_ear_wav(uint8_t out[SC_EAR_HEAD], uint32_t n)
{
    memcpy(out, "RIFF....WAVEfmt ", 16);
    le(out + 4, 36 + n * 2, 4);
    le(out + 16, 16, 4);
    le(out + 20, 1, 2);                 // PCM
    le(out + 22, 1, 2);                 // one channel
    le(out + 24, SC_EAR_RATE, 4);
    le(out + 28, SC_EAR_RATE * 2, 4);
    le(out + 32, 2, 2);
    le(out + 34, 16, 2);
    memcpy(out + 36, "data", 4);
    le(out + 40, n * 2, 4);
}
