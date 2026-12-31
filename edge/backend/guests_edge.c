/*
 * guests_edge.c - apps that come from another machine and go back
 * (doc/cloudflare/instruction_s2.md), for the host.
 *
 * The host puts an image under /tmp and asks for it to be started, or asks for
 * the image of a running app; the ways in and out are those of doc/checkpoint
 * (fmrb_app.h). They go through the kernel and wait, which only a task can do,
 * so the host leaves its request here, pumps and looks at the answer.
 *
 * One request at a time. It is in linear memory and so in a saved image: a
 * request that has not been answered is still there when the machine goes on.
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <emscripten/emscripten.h>

#include "fmrb_app.h"
#include "fmrb_log.h"
#include "fmrb_msg.h"
#include "fmrb_rtos.h"
#include "fmrb_task_config.h"
#include "guests_edge.h"

static const char *TAG = "guests";

#define TURN_MS 20

typedef enum { GUEST_NONE, GUEST_ASKED, GUEST_WAITING, GUEST_DONE, GUEST_REFUSED } guest_status_t;

static struct {
    guest_status_t status;
    bool in;                         /* start an image, or write one */
    char what[256];                  /* in: the image; then the methods it lacks here, the image written, or why not */
    int32_t pid;
    uint32_t gen;                    /* of the app's slot */
} s_guest;

static bool lives(int32_t pid, uint32_t gen)
{
    const fmrb_app_task_context_t *ctx = pid < 0 ? NULL : fmrb_app_get_context_by_id(pid);
    return ctx && ctx->gen == gen && (ctx->state == PROC_STATE_RUNNING || ctx->state == PROC_STATE_SUSPENDED);
}

static void answer(guest_status_t status, const char *what)
{
    if (what) snprintf(s_guest.what, sizeof(s_guest.what), "%s", what);
    s_guest.status = status;
    FMRB_LOGI(TAG, "%s pid %d: %s (%s)", s_guest.in ? "in," : "out,", (int)s_guest.pid,
              status == GUEST_DONE ? "done" : "refused", s_guest.what);
}

static void ask(void)
{
    s_guest.status = GUEST_WAITING;
    fmrb_err_t err = s_guest.in ? fmrb_app_checkpoint_restore_ask(s_guest.what)
                                : fmrb_app_checkpoint_ask(s_guest.pid, false, 0);
    if (err != FMRB_OK) answer(GUEST_REFUSED, "the kernel could not be asked");
}

static void look_in(void)
{
    char what[sizeof(s_guest.what)];
    int32_t pid = -1;
    fmrb_app_restore_status_t status = fmrb_app_checkpoint_restore_poll(&pid, what, sizeof(what));
    if (status == FMRB_APP_RESTORE_PENDING) return;
    if (status != FMRB_APP_RESTORE_DONE) return answer(GUEST_REFUSED, what);
    const fmrb_app_task_context_t *ctx = fmrb_app_get_context_by_id(pid);
    s_guest.pid = pid;
    s_guest.gen = ctx ? ctx->gen : 0;
    answer(GUEST_DONE, what);
}

static void look_out(void)
{
    char what[sizeof(s_guest.what)];
    fmrb_app_ckpt_status_t status = fmrb_app_checkpoint_poll(s_guest.pid, what, sizeof(what));
    if (status == FMRB_APP_CKPT_REFUSED) return answer(GUEST_REFUSED, what);
    if (lives(s_guest.pid, s_guest.gen)) return;
    /* It has closed: with its image written, or for a reason of its own. */
    if (status == FMRB_APP_CKPT_WRITTEN) answer(GUEST_DONE, what);
    else answer(GUEST_REFUSED, "it ended before it was written");
}

static void guests_task(void *arg)
{
    (void)arg;
    for (;;) {
        if (s_guest.status == GUEST_ASKED) ask();
        if (s_guest.status == GUEST_WAITING) s_guest.in ? look_in() : look_out();
        fmrb_task_delay_ms(TURN_MS);
    }
}

void fmrb_edge_guests_start(void)
{
    if (fmrb_task_create(guests_task, "guests", 16384, NULL, 5, NULL) != FMRB_PASS) {
        FMRB_LOGE(TAG, "failed to create the task");
    }
}

/* ---- from the host, between two pumps ---- */

/* Whether a machine that was started from the beginning has its desktop. Its
 * message queue is asked for, which may be done before there is anything. */
EMSCRIPTEN_KEEPALIVE int fmrb_edge_booted(void) { return fmrb_msg_queue_exists(PROC_ID_SYSTEM_APP); }

/* Start the image at `path` (/tmp/<name>.ckpt, with its .toml beside it).
 * -1: the request before has not been taken back yet. */
EMSCRIPTEN_KEEPALIVE int fmrb_edge_guest_in(const char *path)
{
    if (s_guest.status != GUEST_NONE || strlen(path) >= sizeof(s_guest.what)) return -1;
    s_guest.in = true;
    s_guest.pid = -1;
    snprintf(s_guest.what, sizeof(s_guest.what), "%s", path);
    s_guest.status = GUEST_ASKED;
    return 0;
}

/* Write the image of an app and close it. */
EMSCRIPTEN_KEEPALIVE int fmrb_edge_guest_out(int32_t pid, uint32_t gen)
{
    if (s_guest.status != GUEST_NONE || !lives(pid, gen)) return -1;
    s_guest.in = false;
    s_guest.pid = pid;
    s_guest.gen = gen;
    s_guest.what[0] = '\0';
    s_guest.status = GUEST_ASKED;
    return 0;
}

/* 0: nothing asked, 1: no answer yet, 2: done, 3: refused. */
EMSCRIPTEN_KEEPALIVE int fmrb_edge_guest_status(void)
{
    return s_guest.status == GUEST_NONE ? 0 : s_guest.status == GUEST_DONE ? 2 : s_guest.status == GUEST_REFUSED ? 3 : 1;
}

EMSCRIPTEN_KEEPALIVE const char *fmrb_edge_guest_what(void) { return s_guest.what; }
EMSCRIPTEN_KEEPALIVE int32_t fmrb_edge_guest_pid(void) { return s_guest.pid; }
EMSCRIPTEN_KEEPALIVE uint32_t fmrb_edge_guest_gen(void) { return s_guest.gen; }

/* The answer has been read. */
EMSCRIPTEN_KEEPALIVE void fmrb_edge_guest_forget(void) { s_guest.status = GUEST_NONE; }

EMSCRIPTEN_KEEPALIVE int fmrb_edge_app_lives(int32_t pid, uint32_t gen) { return lives(pid, gen); }

/* Behind a full-screen app, where it takes no message. */
EMSCRIPTEN_KEEPALIVE int fmrb_edge_app_stopped(int32_t pid)
{
    const fmrb_app_task_context_t *ctx = fmrb_app_get_context_by_id(pid);
    return ctx && ctx->state == PROC_STATE_SUSPENDED;
}

/* Whether an app runs. A page that is for one app sees from it that the app
 * has ended. */
EMSCRIPTEN_KEEPALIVE int fmrb_edge_any_user_app(void) { return fmrb_app_any_user_app(); }
