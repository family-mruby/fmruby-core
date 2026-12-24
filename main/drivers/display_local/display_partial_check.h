/*
 * display_partial_check.h - the check and the timings of the partial present
 * (doc/reference/partial_present.md; only with FMRB_PARTIAL_PRESENT=2)
 *
 * Driven by lines in /tmp/pp.cmd (put over WiFi, read by the display task and
 * removed), answering in /tmp/pp.out:
 *
 *   mode 0|1|2|3    0 the whole frame every time (as `partial_present = false`),
 *                   1..3 what changed: 1 with nothing done about its edge, 2
 *                   as the normal build does it, 3 with the edge mended after
 *                   a direct scale-out
 *   check 0|1       compare the whole panel with a full scale-out of the same
 *                   framebuffer after every update
 *   stat            what was counted since the last stat, apart for the two
 *                   ways of drawing, then start again
 *   snap NAME       panel and reference to /mnt/sd/NAME.pan / NAME.ref
 *   snapc N NAME    the same, right after the N-th cursor move from now
 *   bench           time each way of putting a rectangle on the panel
 *   shape 0|1       put random changes into a frame aside and check them on a
 *                   panel buffer aside: 0 like the NARYA v4's (RGB888), 1 like
 *                   the Tab5's (RGB565, turned 90 degrees). Holds the screen
 *                   for a few seconds.
 *
 * One command in the file at a time is safest: a new file replaces one that
 * was not read yet.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "display_partial_ppa.h"

enum { PP_CURSOR, PP_PARTIAL, PP_FULL, PP_COMMIT, PP_KINDS };

typedef struct {
    int  mode;    /* how a rectangle is put on the panel, partial_way_t */
    bool check;
} pp_ctl_t;
extern pp_ctl_t g_pp;

typedef struct {
    uint32_t diff;            /* panel pixels that differ from the reference */
    uint32_t diff_off_cursor; /* ... of them, away from the cursor */
    int x0, y0, x1, y1;       /* where, in panel pixels */
} pp_compare_t;

/* In display_partial_check.cpp. Display task only. */
void pp_poll(void);
void pp_note(int kind, uint32_t us, uint32_t compose_us, uint32_t out_us, uint32_t pixels);
/* After an update was shown and timed: whether pp_compared is wanted. */
bool pp_wants_compare(int kind);
void pp_compared(int kind, const pp_compare_t *c);
void pp_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/* Compare the panel with a whole scale-out of fb. (cx, cy, cw, ch): the
 * cursor, framebuffer coordinates. */
void pp_ppa_compare(void *fb, int fb_w, int fb_h,
                    int cx, int cy, int cw, int ch, pp_compare_t *out);
void pp_ppa_bench(void *fb, int fb_w, int fb_h);

/* In display_backend_ppa.cpp: the panel, and the client that scales onto it. */
ppa_client_handle_t pp_own_panel(partial_panel_t *out);

/* In display_local_task.cpp: whether only what changed is drawn, and changing
 * it (the next frame is a whole one); the whole frame again (nothing of the last mode
 * stays on the panel), compare now, and the bench with the current
 * framebuffer. */
bool pp_partial_on(void);
void pp_partial_set(bool on);
void pp_present_now(void);
void pp_compare_now(pp_compare_t *out);
void pp_bench_now(void);
