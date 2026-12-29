#pragma once

/**
 * @file stackchan_voice.h
 * @brief One sound of the StackChan as samples: a WAV (POST /speak) or a tone
 *        (POST /beep), how loud it goes out and how far the mouth opens to it.
 *
 * Pure C over memory the caller owns: tested on the host (rake
 * stackchan:test). The I2S line, the amplifier and the task are
 * stackchan_sound.c's.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "fmrb_wav.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SC_TONE_HZ_MIN  100
#define SC_TONE_HZ_MAX  4000
#define SC_TONE_MS_MIN  10
#define SC_TONE_MS_MAX  2000
#define SC_TONE_RATE    16000   /**< a voice's usual rate: the two follow each other without a stop */

/** @brief The factor for a volume of 0-100 percent: 0 is silence, and it goes
 *         up as the square, which sounds about even. The top is SC_GAIN_MAX. */
float sc_volume_gain(int percent);
/** 8 dB under full scale. The AW88298 runs at a gain of 16 from a supply of a
 *  few volts (M5Unified's setting, its boost off), so a full scale signal
 *  would be cut off at the supply. */
#define SC_GAIN_MAX     0.4f

/** @brief The rate to play a WAV of this rate at: its own when the AW88298 has
 *         it, else the next one above. */
uint32_t sc_sound_rate(uint32_t wav_rate);

/** @brief The AW88298's code for a rate of sc_sound_rate (I2SCTRL, bits 0-3),
 *         -1 for any other rate. */
int sc_sound_rate_code(uint32_t rate);

/** A sound under way. */
typedef struct {
    uint8_t *file;      /**< the WAV's memory, whoever has the voice frees it; NULL for a tone */
    uint32_t rate;      /**< of the samples it makes */
    uint32_t left;      /**< samples until its end */
    bool     cut;       /**< set it to end the sound now, in a fade as short as the others */
    /* private */
    fmrb_wav_stream_t wav;
    float    phase, step;
    float    gain;
    int      env, fade;
} sc_voice_t;

/** @brief A whole WAV file. It is rearranged in place and stays in use. NULL
 *         when it can be played, else why not. */
const char *sc_voice_wav(sc_voice_t *v, uint8_t *file, size_t len);

/** @brief A sine. False when hz or ms is out of its range. */
bool sc_voice_tone(sc_voice_t *v, int hz, int ms);

/** @brief How long what is left of it takes. */
uint32_t sc_voice_ms(const sc_voice_t *v);

/**
 * @brief The next n samples, silence after the end. The first and the last 10
 *        ms fade, and a change of gain is spread over some 50 ms. *rms gets
 *        how loud they are before the gain.
 * @return false when the sound is over with these.
 */
bool sc_voice_fill(sc_voice_t *v, int16_t *out, int n, float gain, float *rms);

/** The mouth. Samples are heard SC_LIPS_LATE pieces of 10 ms after they were
 *  made, less the time a new mouth takes to the screen. */
#define SC_LIPS_LATE    4
typedef struct {
    uint8_t late[SC_LIPS_LATE];
    int     at;
    int     open;
} sc_lips_t;

/** @brief One more 10 ms piece of this loudness. How far the mouth is open
 *         now, 0-100: it opens at once and shuts in about a tenth of a second. */
int sc_lips_step(sc_lips_t *l, float rms);

/** @brief The AW88298's status (SYSST) in words, for the log. */
void sc_amp_words(uint16_t status, char *out, size_t cap);

#ifdef __cplusplus
}
#endif
