// The touch zones and the events (stackchan_events.h).

#include "stackchan_events.h"

#include <inttypes.h>
#include <stdio.h>

static const char *const ZONE[SC_ZONES] = { "front", "middle", "back" };

static void add(sc_events_t *e, uint64_t now_ms, bool stroke, uint8_t zone)
{
    const uint32_t id = ++e->last;
    e->ring[id % SC_EVENTS] = (sc_event_t){ .id = id, .ms = now_ms, .stroke = stroke, .zone = zone };
}

// A zone was touched: the next of a stroke, or perhaps the first of one.
static void follow(sc_events_t *e, uint64_t now_ms, uint8_t zone)
{
    const bool in_time = e->path && now_ms - e->path_ms <= SC_STROKE_MS;
    if (in_time && zone == e->at) return;
    const uint8_t opposite = (uint8_t)(SC_ZONES - 1 - e->from);
    if (in_time && e->path == 1 && zone == 1) {
        e->path = 2;
    } else if (in_time && e->path == 2 && zone == opposite) {
        add(e, now_ms, true, e->from);
        e->path = 0;
        return;
    } else {
        e->path = zone == 1 ? 0 : 1;
        e->from = zone;
    }
    e->at = zone;
    e->path_ms = now_ms;
}

void sc_events_touch(sc_events_t *e, uint64_t now_ms, const uint8_t level[SC_ZONES])
{
    // Several at once are taken in the order a stroke would have them.
    const bool backwards = e->path ? e->from == SC_ZONES - 1 : !(level[0] && !e->level[0]);
    for (int i = 0; i < SC_ZONES; i++) {
        const uint8_t z = (uint8_t)(backwards ? SC_ZONES - 1 - i : i);
        const bool down = level[z] && !e->level[z];
        e->level[z] = level[z];
        if (level[z]) {
            e->touched = true;
            e->touched_ms = now_ms;
        }
        if (!down) continue;
        add(e, now_ms, false, z);
        follow(e, now_ms, z);
    }
}

size_t sc_touch_json(const sc_events_t *e, uint64_t now_ms, char *out, size_t cap)
{
    char ago[24] = "null";
    if (e->touched) snprintf(ago, sizeof(ago), "%" PRIu64, now_ms - e->touched_ms);
    const int n = snprintf(out, cap, "{\"ok\":true,\"front\":%d,\"middle\":%d,\"back\":%d,\"last_touch_ms_ago\":%s}",
                           e->level[0], e->level[1], e->level[2], ago);
    return n > 0 && (size_t)n < cap ? (size_t)n : 0;
}

size_t sc_events_json(const sc_events_t *e, uint64_t now_ms, uint32_t since, char *out, size_t cap)
{
    if (since > e->last) since = 0;
    if (e->last > SC_EVENTS && since < e->last - SC_EVENTS) since = e->last - SC_EVENTS;
    int n = snprintf(out, cap, "{\"ok\":true,\"uptime_ms\":%" PRIu64 ",\"last_id\":%" PRIu32 ",\"events\":[",
                     now_ms, e->last);
    for (uint32_t id = since + 1; id <= e->last && n > 0 && (size_t)n < cap; id++) {
        const sc_event_t *v = &e->ring[id % SC_EVENTS];
        n += snprintf(out + n, cap - (size_t)n, "%s{\"id\":%" PRIu32 ",\"type\":\"%s\",\"%s\":\"%s\",\"uptime_ms\":%" PRIu64 "}",
                      id == since + 1 ? "" : ",", id, v->stroke ? "stroke" : "touch", v->stroke ? "from" : "zone",
                      ZONE[v->zone], v->ms);
    }
    if (n > 0 && (size_t)n < cap) n += snprintf(out + n, cap - (size_t)n, "]}");
    return n > 0 && (size_t)n < cap ? (size_t)n : 0;
}

bool sc_query_number(const char *text, uint32_t min, uint32_t max, uint32_t *out)
{
    uint64_t v = 0;
    int digits = 0;
    for (; text[digits] >= '0' && text[digits] <= '9' && digits < 10; digits++) v = v * 10 + (uint64_t)(text[digits] - '0');
    if (digits == 0 || text[digits] != '\0' || v < min || v > max) return false;
    *out = (uint32_t)v;
    return true;
}
