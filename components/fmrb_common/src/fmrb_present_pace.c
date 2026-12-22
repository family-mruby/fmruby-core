#include "fmrb_present_pace.h"

#include <string.h>

#include "fmrb_attr.h"
#include "fmrb_rtos.h"

// Canvases followed at once: more than any display side holds.
#define PACE_SLOTS 24

typedef struct {
    uint16_t canvas_id;                       // 0: free
    uint8_t queued;                           // begun, not sent yet
    uint32_t used_tick;                       // the last begin
    uint32_t sent[FMRB_PRESENT_PACE_MAX];     // numbers of the last ones sent, 0: none
} pace_slot_t;

typedef struct {
    pace_slot_t slot[PACE_SLOTS];
    uint32_t sent;       // PUSH_CANVAS given to the link so far
    uint32_t done;       // ... and handled by the display side, never above sent
    uint8_t last_total;  // the last report
    bool reporting;      // a report has come: this display side can be waited for
    uint32_t waits;
    uint32_t wait_ms;
    uint32_t timeouts;
} pace_t;

FMRB_EXT_RAM_BSS_ATTR static pace_t s_pace;
static fmrb_spinlock_t s_lock = FMRB_SPINLOCK_INITIALIZER;

static uint32_t ticks_to_ms(uint32_t ticks)
{
    return (uint32_t)FMRB_TICKS_TO_MS(ticks);
}

static pace_slot_t *slot_find(uint16_t canvas_id)
{
    for (int i = 0; i < PACE_SLOTS; i++) {
        if (s_pace.slot[i].canvas_id == canvas_id) return &s_pace.slot[i];
    }
    return NULL;
}

static uint32_t slot_unfinished(const pace_slot_t *s)
{
    uint32_t n = s->queued;
    for (int i = 0; i < FMRB_PRESENT_PACE_MAX; i++) {
        if (s->sent[i] > s_pace.done) n++;
    }
    return n;
}

// The canvas's slot, or one nothing is unfinished in. NULL: all are busy,
// and the present goes unpaced.
static pace_slot_t *slot_take(uint16_t canvas_id)
{
    pace_slot_t *s = slot_find(canvas_id);
    if (s) return s;
    for (int i = 0; i < PACE_SLOTS; i++) {
        s = &s_pace.slot[i];
        if (s->canvas_id == 0 || slot_unfinished(s) == 0) {
            memset(s, 0, sizeof(*s));
            s->canvas_id = canvas_id;
            return s;
        }
    }
    return NULL;
}

void fmrb_present_pace_begin(uint16_t canvas_id)
{
    if (canvas_id == 0) return;
    uint32_t start = (uint32_t)fmrb_task_get_tick_count();
    bool waited = false;
    for (;;) {
        uint32_t now = (uint32_t)fmrb_task_get_tick_count();
        bool go = true;
        fmrb_enter_critical(&s_lock);
        pace_slot_t *s = slot_take(canvas_id);
        if (s) {
            // An app killed between begin and the queue leaves its count; the
            // display side may give the canvas's number to the next app.
            if (!waited && ticks_to_ms(now - s->used_tick) >= FMRB_PRESENT_PACE_TIMEOUT_MS) {
                s->queued = 0;
            }
            if (s_pace.reporting && slot_unfinished(s) >= FMRB_PRESENT_PACE_MAX) {
                if (ticks_to_ms(now - start) < FMRB_PRESENT_PACE_TIMEOUT_MS) {
                    go = false;
                } else {
                    s->queued = 0;
                    s_pace.done = s_pace.sent;
                    s_pace.timeouts++;
                }
            }
            if (go) {
                s->queued++;
                s->used_tick = now;
            }
        }
        if (go && waited) {
            s_pace.waits++;
            s_pace.wait_ms += ticks_to_ms(now - start);
        }
        fmrb_exit_critical(&s_lock);
        if (go) return;
        waited = true;
        fmrb_task_delay_ms(1);
    }
}

void fmrb_present_pace_cancel(uint16_t canvas_id)
{
    if (canvas_id == 0) return;
    fmrb_enter_critical(&s_lock);
    pace_slot_t *s = slot_find(canvas_id);
    if (s && s->queued > 0) s->queued--;
    fmrb_exit_critical(&s_lock);
}

void fmrb_present_pace_sent(uint16_t canvas_id)
{
    fmrb_enter_critical(&s_lock);
    s_pace.sent++;
    pace_slot_t *s = canvas_id ? slot_find(canvas_id) : NULL;
    if (s) {
        if (s->queued > 0) s->queued--;
        for (int i = FMRB_PRESENT_PACE_MAX - 1; i > 0; i--) s->sent[i] = s->sent[i - 1];
        s->sent[0] = s_pace.sent;
    }
    fmrb_exit_critical(&s_lock);
}

// If some did leave, done catches up early by that many until the link is
// empty once: it is held at sent then, and the two agree again.
void fmrb_present_pace_unsent(uint32_t count)
{
    fmrb_enter_critical(&s_lock);
    uint32_t open = s_pace.sent - s_pace.done;
    s_pace.done += count < open ? count : open;
    fmrb_exit_critical(&s_lock);
}

void fmrb_present_pace_done(uint8_t total)
{
    fmrb_enter_critical(&s_lock);
    if (!s_pace.reporting) {
        // What was sent before the first report is not worth waiting for.
        s_pace.reporting = true;
        s_pace.done = s_pace.sent;
    } else {
        uint32_t open = s_pace.sent - s_pace.done;
        uint8_t more = (uint8_t)(total - s_pace.last_total);
        s_pace.done += more < open ? more : open;
    }
    s_pace.last_total = total;
    fmrb_exit_critical(&s_lock);
}

void fmrb_present_pace_stats(uint32_t *waits, uint32_t *wait_ms, uint32_t *timeouts)
{
    fmrb_enter_critical(&s_lock);
    *waits = s_pace.waits;
    *wait_ms = s_pace.wait_ms;
    *timeouts = s_pace.timeouts;
    fmrb_exit_critical(&s_lock);
}
