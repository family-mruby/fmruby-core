/*
 * fmrb_app_layout.h - maximizing a window, putting it on a half of the
 * screen, and back; and the maximize button of a resizable window's title bar
 * (doc/window_maximize/). The arithmetic is fmrb_layout_geom.h.
 *
 *   fmrb_app_layout_*       on any window, from any task: the kernel's router
 *                           (the button, a double-click on the title), the
 *                           native program's Super+arrows and its Linux
 *                           windows (native/backend/native_winops.c)
 *   fmrb_app_max_button_*   the calling app's own button, from its task: the
 *                           code that draws a window frame calls these, so the
 *                           picture is in one place for every engine
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "fmrb_layout_geom.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Maximize a window, put it on a half of the screen, or put it back
 *
 * Moves and resizes it in one step and tells its app ("resize", then "moved"
 * when the place changed). The place and size before the first operation are
 * kept with the app; a window moved or resized since is as the user left it
 * and forgets them. Not for a window that cannot be resized, a fullscreen one
 * or the desktop's.
 *
 * @param pid App slot id
 * @param why The cause, for the log
 * @return true when the window changed
 */
bool fmrb_app_layout_apply(int pid, fmrb_layout_op_t op, const char *why);

/** @brief How the window of app pid is laid out (FMRB_LAYOUT_NONE when it is
 *         as the user left it, and while it is fullscreen). */
fmrb_layout_t fmrb_app_layout_get(int pid);

/**
 * @brief Draw the calling app's maximize button over a frame just drawn
 *
 * Nothing when the window has none (not resizable, frameless, fullscreen, the
 * desktop, headless). A title that reaches the button is cut before it. The
 * caller presents.
 */
void fmrb_app_max_button_draw(void);

/**
 * @brief The left button went down (or up) at (wx, wy) of the calling app's
 *        window: show the button as pressed, or as it was
 *
 * Only the picture, and it is presented here; what the press does is the
 * kernel's.
 */
void fmrb_app_max_button_event(bool down, int wx, int wy);

/**
 * @brief Draw the button again when the window is no longer laid out as it
 *        was when it was drawn (a maximized window was moved), and present it
 */
void fmrb_app_max_button_refresh(void);

#ifdef __cplusplus
}
#endif
