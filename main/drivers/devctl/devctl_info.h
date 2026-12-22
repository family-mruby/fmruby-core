#ifndef FMRB_DEVCTL_INFO_H
#define FMRB_DEVCTL_INFO_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief The answer of GET /app/list: every app's pid, name and state (as
 *        before), and its engine, pool and stack.
 *
 * {"apps":[{"pid","name","state","engine","mem_total","mem_used","mem_peak",
 * "mem_largest","mem_frag","stack_free","exc_hw","catch_hw","extra_canvases"}],
 * "took_us"}. Sizes in bytes; mem_peak and mem_largest are 0 for
 * an engine whose pool keeps no peak (Lua, BASIC, MicroPython, wasm).
 * @return the length written (buf is always terminated; a document that does
 *         not fit is cut short, never overrun)
 */
size_t devctl_info_apps_json(char *buf, size_t cap);

/**
 * @brief The answer of GET /sys/info: the machine as a whole.
 *
 * Versions and board, time since boot, internal RAM and PSRAM (free, lowest
 * free, largest block, total), the apps running against the slots, the
 * display's tables and last frame statistics (boards that draw for themselves:
 * "frames", [avg, max] and shown_us [median, p95, max]), every system task's
 * [name, stack, lowest free] and the WiFi signal.
 * with_fs adds the storage partition and the SD card; asking the filesystems
 * walks their metadata, so it is the caller's choice (?fs=1).
 * Nothing secret: no SSID, address, host or node name, key or token.
 * @return the length written (buf is always terminated)
 */
size_t devctl_info_sys_json(char *buf, size_t cap, bool with_fs);

#ifdef __cplusplus
}
#endif

#endif /* FMRB_DEVCTL_INFO_H */
