#pragma once

/**
 * @file fmrb_stackchan.h
 * @brief The StackChan's HTTP API: the server's side of it (routes, token,
 *        sizes), the hand-over to the Ruby app that answers, and the watch
 *        that restarts a stuck board (doc/stackchan/plan.md 4.3, 4.4).
 *
 * Compiled for the StackChan only. The routes go on devctl's server
 * (devctl_task.c); the app's side is the class StackChan
 * (lib/gems/picoruby-fmrb-stackchan). To add a route, add a line to
 * s_routes in main/drivers/stackchan/stackchan_api.c and a branch in the app.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "fmrb_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief How many URI handlers stackchan_api_start registers. */
int stackchan_api_route_count(void);

/** @brief Register the routes. server is an httpd_handle_t. */
fmrb_err_t stackchan_api_start(void *server);

/**
 * @brief The API's part of GET /status, written as `"ok":true,...,` (it goes
 *        in front of what devctl answers). Returns the length.
 */
size_t stackchan_api_status(char *out, size_t cap);

/* ---- for the app (its own task only) ---- */

/** @brief The calling app answers the requests from now on, and is watched. */
fmrb_err_t stackchan_api_serve(void);

/** @brief The calling app is alive. */
void stackchan_api_beat(void);

/** @brief The waiting request, or false. The strings stay as they are until
 *         the next call. */
bool stackchan_api_take(uint32_t *id, const char **path, const char **body, size_t *len);

/** @brief Answer request id. False when nobody waits for it any more. */
bool stackchan_api_answer(uint32_t id, int status, const char *json, size_t len);

/** @brief The face now shown, for /status (letters and "_" only). */
bool stackchan_api_set_face(const char *name);

/** @brief What is on the screen now, for /status: face, say or image. */
bool stackchan_api_set_showing(const char *name);

/** @brief The body's 12 LEDs in one colour, 0-255 each. Call it at every
 *         update: it writes a new colour only, ten times a second at most.
 *         False when the LEDs do not answer. */
bool stackchan_led_show(int r, int g, int b);

/* ---- the speaker (stackchan_sound.h; the app's task only) ---- */

/** @brief Play the WAV of POST /speak. Its length in ms, -1 without one. A
 *         sound that plays ends for the new one, here as with a beep. */
int stackchan_speak(void);

/** @brief A tone of 100-4000 Hz for 10-2000 ms. False when it cannot be. */
bool stackchan_beep(int hz, int ms);

/** @brief 0-100, 30 from boot. */
void stackchan_set_volume(int percent);

/** @brief How far the mouth is open to the sound that plays, 0-100; -1
 *         without one. The volume does not matter. */
int stackchan_mouth(void);

/* ---- the camera, the microphones, the head's touch (the app's task only) ---- */

/** @brief What GET /camera or /record is taking: 1 a photograph, 2 a
 *         recording, 0 nothing. The app asks at every update and shows a mark
 *         meanwhile; without that nothing is taken. */
int stackchan_taking(void);

/** @brief Front, middle, back: 0-3 each. Call it at every update: GET /touch
 *         and /events tell what this has seen. False when the sensor does not
 *         answer. */
bool stackchan_touch(uint8_t level[3]);

/** @brief Where a finger is on the screen. False without one. */
bool stackchan_screen(int *x, int *y);

/** @brief Whether the board has the setup mode (system_conf setup_mode). */
bool stackchan_can_setup(void);

/** @brief Restart into it, for that one boot. Does not return, unless the
 *         board has none. */
void stackchan_setup(void);

/* ---- the head (doc/stackchan/plan.md 4.2; the app's task only) ---- */

/** One place of a gesture: an axis without has_ stays where it is. */
typedef struct {
    bool   has_yaw, has_pitch;
    double yaw, pitch;
    int    ms;       /**< the way there takes this long, or longer: the speeds have a cap */
} stackchan_key_t;

/** @brief Look there instead of whatever the head was doing. NULL for an axis
 *         that stays. The angles are clamped; target gets where it goes, NAN
 *         for a left-out axis not known yet. Turns the servos on when they are
 *         off (not after stackchan_head_off) and does not wait for that. NULL
 *         when it was taken, else why not; *bad: the numbers were wrong. */
const char *stackchan_head_look(const double *yaw, const double *pitch, int speed, float target[2], bool *bad);

/** @brief Go to these places one after the other. As stackchan_head_look. */
const char *stackchan_head_play(const stackchan_key_t *keys, int n, bool *bad);

/* ---- the servos' power (board_display_stackchan.cpp) ---- */

/** @brief IO 0 of the body's PY32, and nothing else of it. Read back: FMRB_OK
 *         when it is so. Only stackchan_head.c turns it on. */
fmrb_err_t stackchan_servo_power(bool on);

/** @brief 1 or 0 as the PY32 has it, -1 when it does not answer. */
int stackchan_servo_powered(void);

/** @brief One register of the PY32 (servo power, LEDs), its number and its value
 *         under one lock, so that nobody else's number comes between. */
bool stackchan_py32_read(uint8_t reg, uint8_t *value);

#ifdef __cplusplus
}
#endif
