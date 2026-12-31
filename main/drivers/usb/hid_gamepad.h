#pragma once

// A USB gamepad's reports: where the buttons and axes are (from the device's
// report descriptor, or from a [[gamepad]] entry of /etc/hid_devices.toml),
// reading them out of one report, and the [[gamepad_map]] that puts them in
// another order. Plain C without the OS: test/hid_gamepad builds it on a PC.

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define GAMEPAD_MAX_AXES 6
#define GAMEPAD_MAX_BUTTONS 16

// Longest report that reaches the reader, the Report ID included.
#define GAMEPAD_MAX_REPORT_LEN 64

// Axis indices
#define GAMEPAD_AXIS_LEFT_X 0
#define GAMEPAD_AXIS_LEFT_Y 1
#define GAMEPAD_AXIS_RIGHT_X 2
#define GAMEPAD_AXIS_RIGHT_Y 3
#define GAMEPAD_AXIS_L2 4
#define GAMEPAD_AXIS_R2 5

// Vendor/Product IDs of the gamepads read without a layout
#define VID_SONY 0x054C
#define PID_PS5_DUALSENSE 0x0CE6
#define VID_LOGITECH 0x046D
#define PID_LOGITECH_F310 0xC216
#define PID_LOGITECH_F710 0xC219

typedef struct {
    uint16_t bit_offset;
    uint8_t bit_size;
    int16_t center;       // Center value (e.g. 128 for unsigned 0-255)
    bool found;
    // From a report descriptor: logical_min..logical_max becomes -128..127 and
    // center is not used. Otherwise the value is what was read, minus center.
    bool scaled;
    int32_t logical_min;
    int32_t logical_max;
} hid_gamepad_axis_info_t;

typedef struct {
    bool valid;
    uint16_t vid;
    uint16_t pid;
    char name[32];
    uint8_t report_len;   // Shorter reports are not read (Report ID included)
    // With a Report ID, reports of another ID are not read, and all the bit
    // offsets count from after it.
    bool has_report_id;
    uint8_t report_id;
    // Buttons bitmask field
    uint16_t buttons_bit_offset;
    uint8_t buttons_bit_size;
    // HAT switch field
    bool has_hat;
    uint16_t hat_bit_offset;
    uint8_t hat_bit_size;
    uint8_t hat_min;      // Value of "up"
    uint8_t hat_step;     // Eighths of a turn per value (0 is 1)
    // Axes: left_x, left_y, right_x, right_y, l2, r2
    hid_gamepad_axis_info_t axes[GAMEPAD_MAX_AXES];
} hid_gamepad_report_layout_t;

// The state of a pad: bit n of buttons is button n (FmrbConst::GP_*).
typedef struct {
    uint16_t buttons;
    int16_t axes[GAMEPAD_MAX_AXES];
} hid_gamepad_state_t;

// An axis pushed this far counts as pressed where a map uses it as a button.
#define GAMEPAD_AXIS_PRESSED 64

// A [[gamepad_map]] entry.
// buttons[n]: what button n is made from: 0..15 the pad's own button,
//   16 + 2 * axis the + side of an axis, 17 + 2 * axis its - side, -1 nothing.
// axes[n]: the axis that becomes axis n, or -(axis + 1) for it reversed.
typedef struct {
    bool valid;           // false: everything stays as the pad has it
    int8_t buttons[GAMEPAD_MAX_BUTTONS];
    int8_t axes[GAMEPAD_MAX_AXES];
} hid_gamepad_map_t;

/**
 * Build a gamepad's layout from its report descriptor.
 *
 * Takes the first Joystick or Game Pad collection with an X axis, a Y axis and
 * a button in one report. Of buttons listed in several groups only those that
 * follow each other without a gap are used.
 *
 * @return true if the descriptor describes a gamepad
 */
bool hid_gamepad_parse(const uint8_t *desc, size_t desc_len,
                       hid_gamepad_report_layout_t *out);

/**
 * Whether the pad is read without a layout.
 */
bool hid_gamepad_is_builtin(uint16_t vid, uint16_t pid);

/**
 * Read one report. A valid layout goes before the formats known by vid/pid.
 *
 * @return false if this is not a report of the pad's state
 */
bool hid_gamepad_read(const hid_gamepad_report_layout_t *layout, uint16_t vid, uint16_t pid,
                      const uint8_t *data, size_t len, hid_gamepad_state_t *out);

/**
 * Make a map from the values of a config file. A number that is missing (the
 * array is shorter) or out of range leaves that button or axis as it is.
 */
void hid_gamepad_map_set(hid_gamepad_map_t *map, const int64_t *buttons, int button_count,
                         const int64_t *axes, int axis_count);

/**
 * Put a pad's state in the order of the map. An invalid map changes nothing.
 */
void hid_gamepad_map_apply(const hid_gamepad_map_t *map, hid_gamepad_state_t *state);

#ifdef __cplusplus
}
#endif
