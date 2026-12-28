// M5Stack StackChan (K151): compile-time facts for the board display
// interface (board/board_display.h).
#pragma once

// The system I2C bus (G12/G11) carries the AXP2101 power manager, the AW9523B
// expander and the body's PY32 expander, which the board code drives through
// LovyanGFX's I2C helpers before the panel comes up (and the backlight after
// it), so the display side owns the bus and lends it out. The SPI panel keeps
// its frame in the controller: no frame buffer facts.
#define BOARD_DISPLAY_OWNS_I2C 1
