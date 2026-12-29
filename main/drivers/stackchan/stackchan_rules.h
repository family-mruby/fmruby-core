#pragma once

/**
 * @file stackchan_rules.h
 * @brief The StackChan API's rules with no hardware in them: the token, the
 *        one request in flight between the HTTP server and the Ruby app, and
 *        when the board restarts itself (doc/stackchan/plan.md 4.3, 4.4).
 *
 * Pure C over memory the caller owns, no locks: tested on the host
 * (test/stackchan, rake stackchan:test).
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- the token ---- */

/** A token's room, the terminator included. */
#define SC_TOKEN_CAP 129

/**
 * @brief The token of an "Authorization: Bearer <token>" value, into out,
 *        whose rest is zeroed. False (out all zero) for anything else.
 */
bool sc_bearer(const char *header, char out[SC_TOKEN_CAP]);

/**
 * @brief Whether the two are the same, in a time that depends on neither.
 *        Both zero-filled past their end. An empty `want` never matches.
 */
bool sc_token_equal(const char given[SC_TOKEN_CAP], const char want[SC_TOKEN_CAP]);

/* ---- one request, from the server to the app and back ---- */

#define SC_PATH_CAP   16
#define SC_BODY_CAP   1025    /**< the largest body handed to the app, and its terminator */
#define SC_ANSWER_CAP 512

typedef enum { SC_BOX_IDLE = 0, SC_BOX_ASKED, SC_BOX_TAKEN, SC_BOX_ANSWERED } sc_box_state_t;

typedef struct {
    sc_box_state_t state;
    uint32_t id;                  /**< of the last request; never 0 once asked */
    size_t   body_len;
    int      status;              /**< the app's HTTP status */
    char     path[SC_PATH_CAP];
    char     body[SC_BODY_CAP];
    char     answer[SC_ANSWER_CAP];
} sc_box_t;

/** @brief Put a request in. Its number, or 0 when it does not fit. Whatever
 *         was there before is void. */
uint32_t sc_box_ask(sc_box_t *b, const char *path, const char *body, size_t len);

/** @brief The app takes the request. False when there is none it has not
 *         seen (it gave up waiting, or was taken already). */
bool sc_box_take(sc_box_t *b);

/** @brief The app answers request id. False when nobody waits for that one
 *         any more, or the answer does not fit. */
bool sc_box_answer(sc_box_t *b, uint32_t id, int status, const char *json, size_t len);

/** @brief The server stops waiting for id: true when it was answered (status
 *         and answer are valid until the next ask). The request is over
 *         either way, so a late answer finds nobody. */
bool sc_box_finish(sc_box_t *b, uint32_t id);

/* ---- restarting ---- */

#define SC_APP_LIMIT_MS     30000   /**< the app says nothing for this long */
#define SC_HTTPD_LIMIT_MS   60000   /**< the server runs nothing for this long */
#define SC_GONE_LIMIT_MS    30000   /**< the app died, or never came up */
#define SC_RESTARTS_MAX     3       /**< in a row */
#define SC_SETTLED_MS       300000  /**< up for this long: not in a row any more */

typedef enum { SC_WATCH_OK = 0, SC_WATCH_APP_HUNG, SC_WATCH_HTTPD_HUNG, SC_WATCH_APP_GONE } sc_watch_t;

/** What the watch sees at one moment. Times are a millisecond clock's. */
typedef struct {
    bool     app_serves;    /**< the app that answers the API is running */
    bool     app_there;     /**< some app is there, or none is meant to be: it
                                 was asked to end, or a developer started or
                                 stopped one on this boot */
    uint32_t app_beat_ms;   /**< when it last said it is alive */
    bool     httpd_on;
    uint32_t httpd_ok_ms;   /**< when the server last ran something */
} sc_watch_in_t;

typedef struct {
    bool     gone;
    uint32_t gone_ms;
} sc_watch_state_t;

sc_watch_t sc_watch_step(sc_watch_state_t *s, uint32_t now_ms, const sc_watch_in_t *in);

/** The restarts in a row, kept over a restart (not over a power cycle). */
typedef struct {
    uint32_t magic;
    uint32_t count;
    uint32_t ours;    /**< the restart under way is the watch's */
    uint32_t check;
} sc_boots_t;

/** @brief At boot. crashed: the last reset was a panic or a watchdog, which
 *         keeps the count; any other reset that is not the watch's starts
 *         from 0. Returns the restarts in a row so far. */
uint32_t sc_boots_begin(sc_boots_t *b, bool crashed);

/** @brief Whether the watch may restart once more; counts it when so. */
bool sc_boots_take(sc_boots_t *b);

/** @brief The board has been well for SC_SETTLED_MS. */
void sc_boots_settle(sc_boots_t *b);

#ifdef __cplusplus
}
#endif
