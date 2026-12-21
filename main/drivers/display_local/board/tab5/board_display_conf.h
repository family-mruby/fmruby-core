// M5Stack Tab5: compile-time facts for the board display interface
// (board/board_display.h).
#pragma once

// The internal I2C bus (GPIO31/32): LovyanGFX drives it at register level for
// the touch panel, so the display side owns it and lends it out.
#define BOARD_DISPLAY_OWNS_I2C 1

// The DPI frame buffer the PPA writes: 720x1280 RGB565, native portrait. The
// landscape picture goes on rotated 90 degrees.
#define BOARD_DISPLAY_FB_W       720
#define BOARD_DISPLAY_FB_H       1280
#define BOARD_DISPLAY_FB_BPP     2
#define BOARD_DISPLAY_FB_ROTATED 1

// Canvas fills and the present's commit copy on the PPA (doc/line_batch_3d
// D1; board/naryav4/board_display_conf.h says what each value means). The
// P4-Nano's values, measured here too with rake regress:underrun: no
// underrun in any probe scene at 426x240 or 640x360, and every scene ran
// faster than on the CPU path.
#define BOARD_DISPLAY_PPA_CANVAS_OPS 1
#define BOARD_DISPLAY_PPA_CANVAS_BURST        16
#define BOARD_DISPLAY_PPA_CANVAS_BURST_SMALL  64
#define BOARD_DISPLAY_PPA_CANVAS_SMALL_BYTES  (256 * 1024)
#define BOARD_DISPLAY_PPA_FILL_MIN_PIXELS 4096
#define BOARD_DISPLAY_PPA_COPY_MIN_BYTES  16384
