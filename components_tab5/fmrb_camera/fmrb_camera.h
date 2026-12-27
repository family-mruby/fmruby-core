// The Tab5's camera: SC202CS over MIPI-CSI, the P4's ISP, and the PPA for the
// scaling (doc/camera/plan.md). One app has it at a time. Nothing of it runs,
// and no memory but a few bytes is held, while no app has it open.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "fmrb_rtos.h"

#ifdef __cplusplus
extern "C" {
#endif

#define FMRB_CAMERA_MAX_W 1280
#define FMRB_CAMERA_MAX_H 720
#define FMRB_CAMERA_MIN_SIDE 16

typedef enum {
    FMRB_CAMERA_GRAY,    // one byte a pixel, 0 black .. 255 white
    FMRB_CAMERA_RGB332,  // one byte a pixel, dithered; never 0x01 (the color key)
} fmrb_camera_format_t;

// The functions below answer NULL, or what went wrong (a constant text). All
// but the last three are for the task that opened the camera.

// Starts the camera for pictures of w x h and waits until the brightness has
// settled (about half a second).
const char *fmrb_camera_open(int w, int h);

// Waits for the next frame and keeps it as the current picture.
const char *fmrb_camera_capture(void);

// The current picture, w * h bytes.
const char *fmrb_camera_read(fmrb_camera_format_t format, uint8_t *dst);

// Rows y .. y+n-1 of the current picture as a 24-bit BMP holds them: from the
// lowest row up, blue first, each padded to 4 bytes. y counts from the bottom.
const char *fmrb_camera_read_bmp(int y, int n, uint8_t *dst);

void fmrb_camera_close(void);

// Whether the calling task has the camera.
bool fmrb_camera_mine(void);

// The camera goes back when its app ends (main/app): after the owner's last
// use of it, or after the owner is deleted.
void fmrb_camera_release_owner(fmrb_task_handle_t owner);

// Around the delete of a task: no camera call is under way in between.
void fmrb_camera_hold(void);
void fmrb_camera_unhold(void);

#ifdef __cplusplus
}
#endif
