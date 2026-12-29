#pragma once

/**
 * @file stackchan_events.h
 * @brief What the three touch zones on the StackChan's head tell, and the
 *        last of it as events for GET /events (doc/stackchan/plan.md 5.3).
 *
 * Pure C over memory the caller owns, no locks: tested on the host
 * (rake stackchan:test).
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SC_ZONES           3      /**< front, middle, back */
#define SC_EVENTS          16     /**< kept; the oldest goes first */
#define SC_STROKE_MS       800    /**< from one zone to the next */
#define SC_EVENTS_JSON_CAP 2048   /**< enough for all of them */

typedef struct {
    uint32_t id;       /**< from 1 on; goes on when events are lost */
    uint64_t ms;       /**< since boot */
    bool     stroke;   /**< over all three, beginning at zone; else a touch */
    uint8_t  zone;
} sc_event_t;

/** All zero to begin with. */
typedef struct {
    uint8_t    level[SC_ZONES];   /**< 0-3 now */
    bool       touched;           /**< ever */
    uint64_t   touched_ms;        /**< the last time any was above 0 */
    int        path;              /**< zones of a stroke so far, */
    uint8_t    from, at;          /**< its first and its last */
    uint64_t   path_ms;
    uint32_t   last;              /**< the newest event's id */
    sc_event_t ring[SC_EVENTS];   /**< event id is at id % SC_EVENTS */
} sc_events_t;

/** @brief The zones' levels at a moment. A zone that goes from 0 up is a
 *         touch; the third of a stroke in either direction adds the stroke. */
void sc_events_touch(sc_events_t *e, uint64_t now_ms, const uint8_t level[SC_ZONES]);

/** @brief {"ok":true,"front":0,...} for GET /touch. Its length. */
size_t sc_touch_json(const sc_events_t *e, uint64_t now_ms, char *out, size_t cap);

/** @brief The events after id since, the oldest first, for GET /events; all of
 *         them when since is newer than the newest (the board has restarted). */
size_t sc_events_json(const sc_events_t *e, uint64_t now_ms, uint32_t since, char *out, size_t cap);

/** @brief A whole number of min to max out of a query's value. */
bool sc_query_number(const char *text, uint32_t min, uint32_t max, uint32_t *out);

#ifdef __cplusplus
}
#endif
