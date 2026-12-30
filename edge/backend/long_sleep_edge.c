/*
 * long_sleep_edge.c - which Tasks of the apps wait for a time of day
 * (edge/gems/mruby-edge-long-sleep), for the host to know when to bring the
 * machine back and when it can put it away again.
 *
 * The table is in linear memory and so in a saved image. An entry is made by
 * the first long sleep of a Task here and stays after it: the Task is then awake
 * until it sleeps again or ends. Nobody tells when an app is killed or a Task
 * ends, so the entries are checked against the living whenever they are asked
 * for; the host asks between two pumps, when no VM is in the middle of a
 * change.
 */

#include <stdbool.h>
#include <stdint.h>
#include <sys/time.h>

#include <emscripten/emscripten.h>

#include <mruby.h>

#include "fmrb_app.h"
#include "fmrb_log.h"

static const char *TAG = "long_sleep";

#define SLEEPERS_MAX 128

typedef struct {
    mrb_state *mrb;                  /* NULL: free */
    const void *task;                   /* NULL: code outside any Task */
    int32_t app_id;
    uint32_t gen;                    /* of the app's slot */
    bool asleep;
    double until_ms;
} sleeper_t;

static sleeper_t s_sleepers[SLEEPERS_MAX];

/* The gem's: whether a Task has not ended. */
mrb_bool fmrb_edge_sleep_task_lives(mrb_state *mrb, const void *task);

static bool lives(const sleeper_t *s)
{
    const fmrb_app_task_context_t *ctx = fmrb_app_get_context_by_id(s->app_id);
    return ctx && ctx->gen == s->gen && ctx->mrb == s->mrb &&
           ctx->vm_type == FMRB_VM_TYPE_MRUBY &&
           (ctx->state == PROC_STATE_RUNNING || ctx->state == PROC_STATE_SUSPENDED) &&
           (!s->task || fmrb_edge_sleep_task_lives(s->mrb, s->task));
}

/* An app behind a full-screen one is stopped by the kernel (fmrb_app_suspend):
 * it would not run if the machine were brought back for it. It counts again
 * once it goes on. */
static bool stopped(const sleeper_t *s)
{
    const fmrb_app_task_context_t *ctx = fmrb_app_get_context_by_id(s->app_id);
    return ctx->state == PROC_STATE_SUSPENDED;
}

static sleeper_t *find(mrb_state *mrb, const void *task)
{
    for (int i = 0; i < SLEEPERS_MAX; i++) {
        if (s_sleepers[i].mrb == mrb && s_sleepers[i].task == task) return &s_sleepers[i];
    }
    return NULL;
}

/* ---- from the gem ---- */

double fmrb_edge_sleep_now(void)
{
    /* As Time.now has it. */
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return tv.tv_sec * 1000.0 + tv.tv_usec / 1000.0;
}

static void set(mrb_state *mrb, const void *task, bool asleep, double until_ms)
{
    const fmrb_app_task_context_t *ctx = fmrb_current();
    if (!ctx) return;
    sleeper_t *s = find(mrb, task);
    if (!s) s = find(NULL, NULL);
    if (!s) {
        /* It sleeps all the same, but does not bring the machine back. */
        FMRB_LOGW(TAG, "[%s] more than %d Tasks sleep", ctx->app_name, SLEEPERS_MAX);
        return;
    }
    *s = (sleeper_t){ .mrb = mrb, .task = task, .app_id = ctx->app_id, .gen = ctx->gen,
                      .asleep = asleep, .until_ms = until_ms };
}

void fmrb_edge_sleep_begin(mrb_state *mrb, const void *task, double until_ms)
{
    set(mrb, task, true, until_ms);
}

/* The entry may be missing: the sleep began on another machine and its time
 * went by on the way here. */
void fmrb_edge_sleep_end(mrb_state *mrb, const void *task)
{
    set(mrb, task, false, 0);
}

/* ---- from the host, between two pumps ---- */

/* The time of day in ms at which the first of the sleeping has to wake, or -1.
 * It may have gone by. */
EMSCRIPTEN_KEEPALIVE double fmrb_edge_sleep_until(void)
{
    double first = -1;
    for (int i = 0; i < SLEEPERS_MAX; i++) {
        sleeper_t *s = &s_sleepers[i];
        if (!s->mrb) continue;
        if (!lives(s)) *s = (sleeper_t){ 0 };
        else if (s->asleep && !stopped(s) && (first < 0 || s->until_ms < first)) first = s->until_ms;
    }
    return first;
}

/* How many are awake after a long sleep and have not begun the next one. */
EMSCRIPTEN_KEEPALIVE int fmrb_edge_sleep_awake(void)
{
    int awake = 0;
    for (int i = 0; i < SLEEPERS_MAX; i++) {
        sleeper_t *s = &s_sleepers[i];
        if (!s->mrb) continue;
        if (!lives(s)) *s = (sleeper_t){ 0 };
        else if (!s->asleep && !stopped(s)) awake++;
    }
    return awake;
}
