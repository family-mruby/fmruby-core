#pragma once

// Files over the serial console (doc/archive/serial_fs/plan.md). Built into the ESP32
// firmware only (FMRB_SERIAL_FS); the sim, the native and the browser builds
// have no console line to listen on.

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Look for a PC's hello on the console line and start a session when one
 * came. Cheap and non-blocking; app_main's task calls it every 100 ms once
 * the OS is up.
 */
void serial_fs_poll(void);

#ifdef __cplusplus
}
#endif
