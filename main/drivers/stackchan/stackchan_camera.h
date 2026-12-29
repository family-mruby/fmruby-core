#pragma once

/**
 * @file stackchan_camera.h
 * @brief One photograph from the StackChan's camera (GC0308) as a JPEG of
 *        320x240. The caller shows that it is taken (stackchan_take.c).
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Wake the camera, let its exposure settle, take one frame, and hold it
 *        in its reset again: about two seconds. test: the sensor's own colour
 *        bars instead of what it sees. NULL and the picture (heap_caps_free),
 *        else what went wrong.
 */
const char *stackchan_camera_shoot(bool test, uint8_t **jpeg, size_t *len);

/** @brief The camera's reset line, an output of the AW9523B
 *         (board_display_stackchan.cpp). It is held from boot. */
bool stackchan_camera_reset(bool held);

#ifdef __cplusplus
}
#endif
