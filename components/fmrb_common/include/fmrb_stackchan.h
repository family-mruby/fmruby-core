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

#ifdef __cplusplus
}
#endif
