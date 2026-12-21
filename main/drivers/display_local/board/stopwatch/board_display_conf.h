// M5Stack StopWatch: compile-time facts for the board display interface
// (board/board_display.h).
#pragma once

// The system I2C bus (G47/G48) carries the M5PM1 power manager and the
// M5IOE1 expander, which the board code drives through LovyanGFX's I2C
// helpers before the panel comes up, so the display side owns the bus and
// lends it out (apps reach the motor and the battery reading through it).
// The panel's frame buffer is LovyanGFX's own (Panel_AMOLED_Framebuffer in
// PSRAM), written by the CPU backend through the device: no frame buffer
// facts for a PPA.
#define BOARD_DISPLAY_OWNS_I2C 1

// The panel is round (466x466): the boot screen keeps inside the circle.
#define BOARD_DISPLAY_ROUND 1
