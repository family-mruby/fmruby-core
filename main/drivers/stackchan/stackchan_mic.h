#pragma once

/**
 * @file stackchan_mic.h
 * @brief A recording from the StackChan's two microphones (ES7210), as a WAV
 *        of 16 kHz, mono, 16 bits. The caller shows that it is made, and has
 *        the speaker's line (stackchan_take.c).
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Record for so many seconds, until go_on says no. NULL and the WAV
 *         (heap_caps_free), else what went wrong. */
const char *stackchan_mic_record(int seconds, bool (*go_on)(void), uint8_t **wav, size_t *len);

#ifdef __cplusplus
}
#endif
