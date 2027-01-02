/*
 * fmrb_layout_geom.h - where a maximized (or half-screen) window goes, and
 * where the maximize button is (doc/window_maximize/). Plain C: no RTOS, no
 * allocation, so the host tests (test/window/) drive it with numbers alone.
 * The task side is fmrb_app_layout.h.
 *
 *   work area   the screen below the menu bar (the taskbar is in the menu
 *               bar), the whole width
 *   maximize    the work area
 *   left/right  its left or right half (the right one takes the odd pixel)
 *   button      a 7x7 picture left of the close button, on a resizable
 *               window's title bar
 *
 * The kernel's router decides the presses in Ruby and has its own copy of the
 * button's place and of the double-click's limits
 * (main/ruby/kernel/fmrb_kernel/input_router.rb, MAX_BUTTON_* and
 * TITLE_DOUBLE_*): change both.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int x, y, w, h;
} fmrb_layout_rect_t;

typedef enum {
    FMRB_LAYOUT_NONE = 0,       /* as the user left it */
    FMRB_LAYOUT_MAX,            /* the work area */
    FMRB_LAYOUT_LEFT,           /* its left half */
    FMRB_LAYOUT_RIGHT,          /* its right half */
} fmrb_layout_t;

typedef enum {
    FMRB_LAYOUT_DO_MAX = 1,
    FMRB_LAYOUT_DO_LEFT,
    FMRB_LAYOUT_DO_RIGHT,
    FMRB_LAYOUT_DO_RESTORE,
    FMRB_LAYOUT_DO_TOGGLE,      /* maximized: back; else maximize */
} fmrb_layout_op_t;

/* What is remembered of one window. */
typedef struct {
    fmrb_layout_t layout;
    fmrb_layout_rect_t saved;   /* before the first operation */
    fmrb_layout_rect_t set;     /* what the last operation left */
} fmrb_layout_state_t;

/* The menu bar's height ($menu_bar_height of the kernel). */
#define FMRB_LAYOUT_MENU_BAR_H 13

/* The maximize button: its middle from the window's right edge and top, its
 * side, and how far from the middle a press still hits it. The close button's
 * middle is at 6 with the same reach, so the two do not overlap. */
#define FMRB_MAX_BTN_CX_OFFSET 17
#define FMRB_MAX_BTN_CY 5
#define FMRB_MAX_BTN_SIZE 7
#define FMRB_MAX_BTN_HIT_R 5

/* The rectangle a layout gives on a screen_w x screen_h screen (the part of it
 * that is shown: without the display margins), layout not NONE. */
fmrb_layout_rect_t fmrb_layout_rect(fmrb_layout_t layout, int screen_w, int screen_h);

/* How the window is laid out now: a window moved or resized since the last
 * operation (cur is not what it left) is as the user left it, NONE. */
fmrb_layout_t fmrb_layout_now(const fmrb_layout_state_t *st, fmrb_layout_rect_t cur);

/* What op makes of a window at cur: the layout it gets (*want) and its new
 * rectangle (*to). False when there is nothing to do. Changes nothing; the
 * caller places the window and reports with fmrb_layout_done. */
bool fmrb_layout_plan(const fmrb_layout_state_t *st, fmrb_layout_rect_t cur, fmrb_layout_op_t op,
                      int screen_w, int screen_h, fmrb_layout_t *want, fmrb_layout_rect_t *to);

/* The window at cur became want and is now at placed (what it really got: its
 * smallest size may be larger than what was asked). */
void fmrb_layout_done(fmrb_layout_state_t *st, fmrb_layout_rect_t cur, fmrb_layout_t want,
                      fmrb_layout_rect_t placed);

/* Whether (rx, ry), relative to a window of width w, hits the button. */
bool fmrb_layout_on_button(int rx, int ry, int w);

#ifdef __cplusplus
}
#endif
