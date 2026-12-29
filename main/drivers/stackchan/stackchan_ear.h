#pragma once

/**
 * @file stackchan_ear.h
 * @brief What a recording of the StackChan's two microphones is made of: the
 *        amplification, one channel out of two, the WAV's header.
 *
 * Pure C: tested on the host (rake stackchan:test). The I2S line and the
 * ES7210 are stackchan_mic.c's.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SC_EAR_RATE       16000
#define SC_EAR_HEAD       44     /**< the WAV's header */
#define SC_EAR_SECONDS    30     /**< at most */
#define SC_EAR_GAIN_DB    39     /**< M5Unified's: 33 dB in the ES7210 and twice after it */
#define SC_EAR_GAIN_MAX   60
#define SC_EAR_BYTES(sec) ((size_t)(sec) * SC_EAR_RATE * 2 + SC_EAR_HEAD)

/** @brief A gain of 0 to SC_EAR_GAIN_MAX dB, in two: the code for the ES7210's
 *         amplifier (steps of 3 dB up to 33), and the factor for the samples. */
int sc_ear_gain(int db, float *factor);

/** How loud it was. All zero to begin with. */
typedef struct {
    int      peak;
    uint32_t clipped;
    double   squares;
    uint32_t n;
} sc_ear_level_t;

/** @brief n pairs of left and right into n samples: their mean, times factor. */
void sc_ear_mix(const int16_t *pairs, int16_t *out, int n, float factor, sc_ear_level_t *level);

/** @brief In dB below full scale; -99 for silence. */
int sc_ear_peak_db(const sc_ear_level_t *level);
int sc_ear_rms_db(const sc_ear_level_t *level);

/** @brief The header in front of n samples. */
void sc_ear_wav(uint8_t out[SC_EAR_HEAD], uint32_t n);

#ifdef __cplusplus
}
#endif
