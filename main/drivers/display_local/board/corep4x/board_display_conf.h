// M5Stack CoreP4X: compile-time facts for the board display interface
// (board/board_display.h).
#pragma once

// The internal I2C bus (SDA G11 / SCL G9): LovyanGFX drives it at register
// level for the touch panel and the M5IOE1 expander, so the display side
// owns it and lends it out (as on the Tab5).
#define BOARD_DISPLAY_OWNS_I2C 1

// The DPI frame buffer the PPA writes: 480x480 RGB565. Square, so no 90
// degree turn; but the panel is mounted upside down (M5GFX configures it
// with offset_rotation 2), so the picture goes on turned 180 degrees.
#define BOARD_DISPLAY_FB_W           480
#define BOARD_DISPLAY_FB_H           480
#define BOARD_DISPLAY_FB_BPP         2
#define BOARD_DISPLAY_FB_ROTATED     0
#define BOARD_DISPLAY_FB_ROTATED_180 1
