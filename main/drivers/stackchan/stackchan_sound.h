#pragma once

/**
 * @file stackchan_sound.h
 * @brief The StackChan's speaker: POST /speak, /beep and /volume
 *        (doc/stackchan/plan.md 5.2). One sound at a time; a new one ends the
 *        one before.
 *
 * The server puts a WAV here, the app plays it (stackchan_speak in
 * fmrb_stackchan.h). What a sound is made of: stackchan_voice.h.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "fmrb_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SC_SOUND_BODY   (1024 * 1024)
#define SC_VOLUME_BOOT  30

/** @brief Before anything else here; the app's first serve does it. */
fmrb_err_t stackchan_sound_init(void);

/** @brief A WAV that waits for the app, instead of the one before. Takes the
 *         memory (heap_caps_malloc), whatever comes of it. NULL when it is
 *         there; *status 400 or 503 otherwise. */
const char *stackchan_sound_put(uint8_t *file, size_t len, int *status);

/** @brief Forget the WAV that waits, if the app did not play it. */
void stackchan_sound_drop(void);

/** @brief Play the WAV that waits. Its length in ms, -1 without one. */
int stackchan_sound_speak(void);

/** @brief Play a sine. False when it is out of range or cannot be played. */
bool stackchan_sound_beep(int hz, int ms);

/** @brief 0-100, SC_VOLUME_BOOT until it is set. At 0 the amplifier is not
 *         turned on at all. */
void stackchan_sound_set_volume(int percent);
int  stackchan_sound_volume(void);

/** @brief Keep the speaker's line for a recording: no sound is taken until the
 *         hold ends. False when one plays. */
bool stackchan_sound_hold(bool on);
bool stackchan_sound_held(void);

/** @brief From the moment a sound was taken until it has been heard. */
bool stackchan_sound_playing(void);

/** @brief How far the mouth is open to the sound, 0-100; -1 without a sound. */
int stackchan_sound_mouth(void);

/* ---- the amplifier (board_display_stackchan.cpp) ---- */

/** @brief The AW88298 out of its reset and running at a rate (the code of
 *         sc_sound_rate_code). The I2S clocks must be there already. */
fmrb_err_t stackchan_amp_on(int rate_code);

/** @brief Stopped and back in its reset, as it is from boot. */
fmrb_err_t stackchan_amp_off(void);

/** @brief One of its registers. */
bool stackchan_amp_read(uint8_t reg, uint16_t *value);

#ifdef __cplusplus
}
#endif
