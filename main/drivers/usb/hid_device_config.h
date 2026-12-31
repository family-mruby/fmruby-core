#ifndef HID_DEVICE_CONFIG_H
#define HID_DEVICE_CONFIG_H

#include <stdint.h>
#include <stdbool.h>
#include "hid_report_parser.h"
#include "hid_gamepad.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HID_DEVICE_CONFIG_PATH "/etc/hid_devices.toml"
#define HID_DEVICE_CONFIG_MAX_ENTRIES 16

/**
 * Initialize HID device configuration from TOML file.
 * Must be called after filesystem is mounted and before usb_task_init().
 * If the config file does not exist, logs a warning and continues.
 */
void hid_device_config_init(void);

/**
 * Read the TOML file again.
 *
 * The file is read in the calling task, so not to be called from the USB
 * tasks. The lookups below may go on meanwhile: they wait only while the new
 * tables take the place of the old ones. Without a file the tables are empty.
 *
 * @return false if the file could not be read or has a mistake: the tables
 *         stay as they were
 */
bool hid_device_config_reload(void);

/**
 * Look up a mouse layout by VID/PID.
 *
 * @param vid           USB Vendor ID
 * @param pid           USB Product ID
 * @param layout_out    Output: mouse report layout
 * @param copy_len_out  Output: report copy length (report_len + 1 if report_id)
 * @return true if a matching entry was found
 */
bool hid_device_config_find_mouse(uint16_t vid, uint16_t pid,
                                   hid_mouse_report_layout_t *layout_out,
                                   uint8_t *copy_len_out);

/**
 * Look up a gamepad layout by VID/PID.
 *
 * @param vid           USB Vendor ID
 * @param pid           USB Product ID
 * @param layout_out    Output: gamepad report layout
 * @return true if a matching entry was found
 */
bool hid_device_config_find_gamepad(uint16_t vid, uint16_t pid,
                                     hid_gamepad_report_layout_t *layout_out);

/**
 * Look up the order of a gamepad's buttons and axes ([[gamepad_map]]).
 *
 * @param vid      USB Vendor ID
 * @param pid      USB Product ID
 * @param map_out  Output: the map; not valid when there is no entry
 * @return true if a matching entry was found
 */
bool hid_device_config_find_gamepad_map(uint16_t vid, uint16_t pid,
                                        hid_gamepad_map_t *map_out);

/**
 * Check if control transfers should be skipped for this device.
 *
 * @param vid  USB Vendor ID
 * @param pid  USB Product ID
 * @return true if skip_control_transfer is set for this device
 */
bool hid_device_config_skip_control_transfer(uint16_t vid, uint16_t pid);

/**
 * Whether this device asked for Report Protocol (protocol = "report").
 *
 * A Boot Interface mouse reports 3 bytes and has no wheel in them, so a
 * device whose wheel is wanted has to be asked for its own format. Only a
 * device named in the config file is asked; the default stays Boot.
 *
 * @param vid USB Vendor ID
 * @param pid USB Product ID
 * @return true if the entry says protocol = "report"
 */
bool hid_device_config_wants_report_protocol(uint16_t vid, uint16_t pid);


#ifdef __cplusplus
}
#endif

#endif // HID_DEVICE_CONFIG_H
