#pragma once

/**
 * @file stackchan_watch.h
 * @brief The watch over the StackChan's app and HTTP server: restarts the
 *        board when one is stuck, a few times in a row at most.
 */

#include <stdbool.h>
#include <stdint.h>

#include "fmrb_app.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief ctx (the calling app) serves from now on. */
void stackchan_watch_app(fmrb_app_task_context_t *ctx);

/** @brief The app is alive. */
void stackchan_watch_beat(void);

/** @brief The app that serves, while it is running; its id, or -1. */
int stackchan_watch_app_id(void);

/** @brief Whether it is running and was alive in the last ms milliseconds. */
bool stackchan_watch_app_answers(uint32_t ms);

/** @brief The server to watch (an httpd_handle_t), NULL when it stops. The
 *         first one starts the watch, on a boot that runs one app. */
void stackchan_watch_server(void *server);

/** @brief A developer started or stopped an app over HTTP: from now on, until
 *         the next boot, an app that ends does not restart the board (one that
 *         hangs still does). */
void stackchan_watch_hands_on(void);

/** @brief Restart the board; it is reset anyway when that gets stuck. */
void stackchan_watch_restart(void);

#ifdef __cplusplus
}
#endif
