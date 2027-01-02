// NARYA v4: compile-time facts for the board display interface
// (board/board_display.h).
#pragma once

#include "naryav4_hdmi_mode.h"

// The board's one I2C bus: the display creates it (the HDMI bridge is the
// first thing on it that has to answer) and lends it out.
#define BOARD_DISPLAY_OWNS_I2C 1

// The DPI frame buffer the PPA writes: 1280x720 RGB888 (the LT8912B takes
// nothing else), already landscape. A trial mode has 800 lines.
#define BOARD_DISPLAY_FB_W       NARYAV4_HDMI_W
#define BOARD_DISPLAY_FB_H       NARYAV4_HDMI_H
#define BOARD_DISPLAY_FB_BPP     3
#define BOARD_DISPLAY_FB_ROTATED 0

// Canvas fills and the present's commit copy go through the PPA (fill, and
// SRM at 1:1) while the display task sleeps, instead of the CPU of core 1,
// which the apps share (doc/line_batch_3d D1). A board without these keeps
// the CPU path. The values are the display path's own (panel, bridge, PSRAM,
// clocks): measured on this board at 426x240 and 640x360 with
// rake regress:underrun, and to be measured again on any other board.
#define BOARD_DISPLAY_PPA_CANVAS_OPS 1
// Burst length (bytes) of the engine's PSRAM traffic for these: _SMALL for
// a canvas buffer of at most BOARD_DISPLAY_PPA_CANVAS_SMALL_BYTES (426x240
// is 204 KB), the other for larger ones (640x360 is 460 KB). A long job at
// a long burst starves the scan-out: at 128 a 640x360 canvas gives a DSI
// underrun (a blue frame on HDMI) about once a frame, at 64 a few a minute,
// at 32 a few when apps open and close, at 16 none. A 426x240 canvas has
// none at 64 (a few at 128), and its line scenes tend to run faster there
// than at 16, where the slower engine holds the PSRAM longer.
#define BOARD_DISPLAY_PPA_CANVAS_BURST        16
#define BOARD_DISPLAY_PPA_CANVAS_BURST_SMALL  64
#define BOARD_DISPLAY_PPA_CANVAS_SMALL_BYTES  (256 * 1024)
// Below these the CPU is quicker: a fill of fewer pixels, a copy of fewer
// bytes.
#define BOARD_DISPLAY_PPA_FILL_MIN_PIXELS 4096
#define BOARD_DISPLAY_PPA_COPY_MIN_BYTES  16384
