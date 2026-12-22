#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief The machine's output settings: mute and volume (doc/reference/audio_output.md).
 *
 * Only the record. The audio keeps running and the backend applies these at
 * its last output stage (audio_p4 on Modern, graphics-audio on Retro and in
 * the simulator), told by FMRB_AUDIO_CMD_SET_OUTPUT. Callers change them
 * through fmrb_host_set_audio_mute / fmrb_host_set_audio_volume.
 *
 * The volume is a step, 0-10: 0 is silence, and 1-10 are spaced evenly in dB
 * from the level range's minimum (step 0's notional level) up to its maximum
 * (audio_level_min / max in system_conf, default -50 / 0 dB).
 */
#define FMRB_AUDIO_VOLUME_MAX 10
#define FMRB_AUDIO_VOLUME_DEFAULT 7

void fmrb_audio_set_muted(bool muted);
bool fmrb_audio_is_muted(void);

void fmrb_audio_set_volume_step(uint8_t step);   // clamped to 0-10
uint8_t fmrb_audio_volume_step(void);

/** @brief Level range for steps 1-10, in tenths of a dB. */
void fmrb_audio_set_level_range(int16_t min_db_x10, int16_t max_db_x10);
void fmrb_audio_level_range(int16_t *min_db_x10, int16_t *max_db_x10);

/**
 * @brief The level of a volume step, in tenths of a dB.
 * min + (max - min) * step / 10: step 10 is max, and each step is a tenth of
 * the range (5 dB with the default 0 / -50 dB). Step 0 (silence) answers min;
 * callers treat it as silence, not as a level.
 */
int16_t fmrb_audio_step_db_x10(uint8_t step, int16_t min_db_x10, int16_t max_db_x10);

#ifdef __cplusplus
}
#endif