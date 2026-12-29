#pragma once

/**
 * @file stackchan_take.h
 * @brief GET /camera and GET /record: a photograph or a recording is taken by
 *        a task of its own, only while the LEDs and the screen say so.
 */

#include <stdbool.h>
#include <stdint.h>

#include "esp_http_server.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { SC_TAKE_NOTHING = 0, SC_TAKE_PHOTO, SC_TAKE_RECORDING } sc_take_t;

/**
 * @brief Take it and answer the request, which goes on without the server's
 *        task; one at a time. amount: the seconds of a recording; 1 for the
 *        camera's colour bars. NULL when it has begun, else why not and the
 *        *status for it.
 */
const char *stackchan_take_begin(httpd_req_t *req, sc_take_t what, uint32_t amount, int *status);

/** @brief What is being taken, for the mark on the screen. The app asks at
 *         every update: its second look tells that the mark is there. */
sc_take_t stackchan_take_look(void);

/* ---- the LEDs (stackchan_api.c) ---- */

/** @brief This colour instead of the app's until the release. False when the
 *         LEDs do not take it. */
bool stackchan_led_hold(int r, int g, int b);
void stackchan_led_release(void);

/** @brief A refusal, as the API sends them. */
esp_err_t stackchan_api_refuse(httpd_req_t *req, int status, const char *error);

#ifdef __cplusplus
}
#endif
