// The camera, for whoever takes pictures (doc/camera/plan.md): the Ruby class
// Camera, and main/app, which gives the camera back when an app ends. One app
// has it at a time. No memory but a few bytes is held while no app has it.
//
// What a board's own camera has to do is in fmrb_camera_driver.h. A board
// without one (no FMRB_HAS_CAMERA, components/fmrb_common/
// fmrb_hw_defines.cmake) gets the functions that main/ calls as empty ones.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "fmrb_rtos.h"

#ifdef __cplusplus
extern "C" {
#endif

#if defined(FMRB_HAS_CAMERA)

#define FMRB_CAMERA_MIN_SIDE 16

typedef enum {
    FMRB_CAMERA_GRAY,    // one byte a pixel, 0 black .. 255 white
    FMRB_CAMERA_RGB332,  // one byte a pixel, dithered; never 0x01 (the color key)
} fmrb_camera_format_t;

// The largest picture this board's camera gives.
void fmrb_camera_max_size(int *w, int *h);

// The functions below answer NULL, or what went wrong (a constant text). They
// are for the task that opened the camera.

// Starts the camera for pictures of w x h. An error at once when a task has
// the camera already.
const char *fmrb_camera_open(int w, int h);

// Takes a picture and keeps it as the current one.
const char *fmrb_camera_capture(void);

// The current picture, w * h bytes.
const char *fmrb_camera_read(fmrb_camera_format_t format, uint8_t *dst);

// Rows y .. y+n-1 of the current picture as a 24-bit BMP holds them: from the
// lowest row up, blue first, each padded to 4 bytes. y counts from the bottom.
const char *fmrb_camera_read_bmp(int y, int n, uint8_t *dst);

// Nothing when the calling task does not have the camera.
void fmrb_camera_close(void);

// Whether an app has the camera, from its open to the end of its close. For
// any task; takes no lock.
bool fmrb_camera_in_use(void);

// Closes the camera if owner has it: called by the owner as it ends, or by
// the task that deleted it, before fmrb_camera_unhold.
void fmrb_camera_release_owner(fmrb_task_handle_t owner);

// Around the delete of a task by another: once hold returns, the task is in
// no camera call and starts none until unhold. Other tasks go on as they are.
void fmrb_camera_hold(fmrb_task_handle_t task);
void fmrb_camera_unhold(void);

#else

static inline bool fmrb_camera_in_use(void) { return false; }
static inline void fmrb_camera_release_owner(fmrb_task_handle_t owner) { (void)owner; }
static inline void fmrb_camera_hold(fmrb_task_handle_t task) { (void)task; }
static inline void fmrb_camera_unhold(void) {}

#endif

#ifdef __cplusplus
}
#endif
