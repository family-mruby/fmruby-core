/*
 * native_winops.h - the PC's ways to a window operation (doc/linux_native/,
 * L13). Maximizing, the left and right halves and back are every machine's
 * (fmrb_app_layout.h), and so are the title bar's maximize button and a
 * double-click on the title (the kernel's router); what is here is the PC's:
 *
 *   Super+arrows  on the window in front (the one with the keyboard): left
 *                 and right halves, up maximizes, down puts it back.
 *   a Linux window's own request (its maximize button): wl_bridge.c, on its
 *                 stand-in.
 *
 * Only where the machine definition says desktop.window_ops (the PC's
 * machines); elsewhere every call answers "not taken". Called from FreeRTOS
 * tasks (the input sources, the compositor's bridge).
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "fmrb_app_layout.h"

#ifdef __cplusplus
extern "C" {
#endif

/* main_native.c, before the machine starts. */
void native_winops_setup(bool enabled);
bool native_winops_enabled(void);

/* Do it on the window of app pid. why names the cause for the log. True when
 * the window changed. */
bool native_winops_apply(int pid, fmrb_layout_op_t op, const char *why);

/* On the window in front (the keyboard's), not the desktop's. */
bool native_winops_front(fmrb_layout_op_t op, const char *why);

/* A key on its way to Family mruby (HID usage): true when taken here (an
 * arrow with Super held, and its release). */
bool native_winops_key(uint8_t usage, bool down);

/* The arrow's operation (HID usage of an arrow key), 0 for another key. */
fmrb_layout_op_t native_winops_arrow(uint8_t usage);

#ifdef __cplusplus
}
#endif
