// What a board's camera has to give to the common part (fmrb_camera.c): one
// table. The sensor, its wiring, the exposure and the scaling are the
// driver's; who has the camera, how its app ends, and the forms of the pixels
// are not (doc/camera/plan.md).
//
// To add a camera: a component with a const fmrb_camera_driver_t named
// fmrb_camera_driver, its name in fmrb_hw_camera_driver() (components/
// fmrb_common/fmrb_hw_defines.cmake), and the board in the rake configuration
// that takes the gem picoruby-fmrb-camera (lib/upstream/). The example is
// components_tab5/fmrb_camera_tab5.
//
// The rules. (D) the driver keeps, (C) the common part keeps for it.
//
// Starting
//  1. (D) Memory, power, pins, buses and engines are taken in open, nothing
//     at boot.
//  2. (D) open stops at the first thing it cannot have and says why. (C) then
//     calls close, which gives back what was taken, last first.
// Ending
//  3. (D) close works however far open came, and does nothing the second
//     time. It stops the interrupts and the DMA before it frees their memory;
//     memory that a DMA may still write to is not freed.
//  4. (C) However the app ends (close, its end, an exception, a kill), close
//     is called once. The driver does not look at apps ending.
// Sharing
//  5. (C) One task has the camera. Another's open is an error at once.
//  6. (C) One call at a time, and a task is not deleted in the middle of one.
//     So the driver needs no lock but one against its own interrupts.
//  7. (D) A call ends in a bounded time, FMRB_CAMERA_CALL_MAX_MS at most, and
//     gives up as soon as fmrb_camera_stopping() is true. close does not ask:
//     it always goes to its end.
//  8. (D) What others use too (an I2C or SPI bus, the PPA, a power supply)
//     goes through its owner's lock or count, never to the registers. Pins of
//     the camera's own are taken from the pin manager.
//  9. (D) No waiting for a lock with another one held, and no lock that can
//     block in an interrupt.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FMRB_CAMERA_CALL_MAX_MS 5000

typedef struct {
    int max_w, max_h;

    // Starts the camera for pictures of w x h (checked against the limits).
    // NULL, or what went wrong (a constant text).
    const char *(*open)(int w, int h);

    // Takes a picture: w x h pixels of RGB565 in one piece, upright and not
    // mirrored. The memory is the driver's, and stays as it is until the next
    // capture or close. After an error the camera is still open, and the next
    // capture tries again.
    const char *(*capture)(const uint16_t **picture);

    void (*close)(void);
} fmrb_camera_driver_t;

extern const fmrb_camera_driver_t fmrb_camera_driver;

// For the driver: whether the calling app has been told to end.
bool fmrb_camera_stopping(void);

#ifdef __cplusplus
}
#endif
