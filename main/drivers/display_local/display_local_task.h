#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "fmrb_err.h"

#ifdef __cplusplus
extern "C" {
#endif

// Family mruby Modern (ESP32-P4 / Tab5) local display task.
// Renders the gfx command stream (received over the in-process local link)
// to the Tab5 MIPI-DSI panel. Replaces the WROVER/NTSC path of the Retro build.

/**
 * @brief Initialize the Modern display task (Tab5 MIPI-DSI).
 * @return FMRB_OK on success, error code otherwise.
 */
fmrb_err_t display_local_task_init(void);

/**
 * @brief Deinitialize the Modern display task.
 * @return FMRB_OK on success.
 */
fmrb_err_t display_local_task_deinit(void);

/**
 * @brief Check if the LGFX display is initialized and ready.
 * @return true if g_lcd.init() has completed successfully.
 */
bool display_local_is_ready(void);

/**
 * @brief Read touch coordinates from the GT911 touch panel.
 *
 * Wraps LovyanGFX g_lcd.getTouch() for cross-file access.
 * Coordinates are in panel space (after rotation).
 *
 * @param out_x Pointer to receive X coordinate
 * @param out_y Pointer to receive Y coordinate
 * @return Number of touch points detected (0 or 1)
 */
int display_local_get_touch(int16_t *out_x, int16_t *out_y);

/**
 * @brief Poll the headphone jack and gate the speaker amp (PI4IO #1).
 *
 * Called from the touch task loop. Serialized with all other bus
 * traffic by the internal I2C service mutex.
 */
void display_local_poll_headphone(void);

/**
 * @brief Shared-bus I2C service (Tab5 internal bus, GPIO31/32).
 *
 * LovyanGFX drives this I2C controller at register level, so runtime
 * access from other modules must go through these wrappers: they use
 * lgfx's I2C path and serialize against the GT911 touch reads with an
 * internal mutex. Callable from any task once the display is ready
 * (returns FMRB_ERR_INVALID_STATE before that). len is limited to 255
 * bytes per transaction.
 */
fmrb_err_t display_local_i2c_write(uint8_t addr, const uint8_t *data,
                                size_t len, uint32_t freq);
fmrb_err_t display_local_i2c_read(uint8_t addr, uint8_t *data,
                               size_t len, uint32_t freq);
fmrb_err_t display_local_i2c_write_reg8(uint8_t addr, uint8_t reg,
                                     uint8_t value, uint32_t freq);

/**
 * @brief Captured frame descriptor for the remote-desktop stream.
 */
typedef struct {
    const uint16_t *pixels;   // RGB565 non-swapped, width x height
    uint16_t width, height;
    uint32_t seq;             // increments per captured frame
} display_local_capture_frame_t;

/**
 * @brief Enable/disable per-frame capture of the composited framebuffer.
 *
 * While enabled, render_frame copies each composited RGB565 frame (426x240,
 * or 640x360 in the fullscreen high-resolution mode) into an internal double
 * buffer (PSRAM, DMA-capable) sized for the larger. Single reader.
 */
fmrb_err_t display_local_capture_enable(bool enable);

/**
 * @brief Wait for a captured frame newer than min_seq and lock it.
 *
 * On FMRB_OK the frame stays valid until display_local_capture_release().
 * out->width/height are that frame's own size, which changes with the
 * screen mode; encode with them, not with a fixed size.
 * Returns FMRB_ERR_TIMEOUT when no such frame arrived in timeout_ms
 * (the caller may re-acquire with min_seq=0 to resend the last frame).
 */
fmrb_err_t display_local_capture_acquire(uint32_t min_seq, uint32_t timeout_ms,
                                      display_local_capture_frame_t *out);

/**
 * @brief Unlock the frame returned by display_local_capture_acquire().
 */
void display_local_capture_release(void);

/**
 * @brief Request one re-render (e.g. so a fresh capture exists on connect).
 */
void display_local_capture_kick(void);

/**
 * @brief Current cursor position/visibility in framebuffer coordinates
 *        (426x240, or 640x360 in the fullscreen high-resolution mode).
 *
 * The cursor is not part of the captured framebuffer (it is patched into
 * the DSI buffer directly); remote clients draw it themselves.
 */
void display_local_get_cursor(int *x, int *y, bool *visible);

/**
 * @brief Cursor latency instrumentation (doc/archive/p4_cursor_lag/): the host calls
 *        stamp just before sending CURSOR_SET_POSITION, unstamp if that send
 *        failed, and send_time with how long the send blocked (us).
 */
void display_local_cursor_stamp(void);
void display_local_cursor_unstamp(void);
void display_local_cursor_send_time(uint32_t us);

/** How many of the display's tables are taken, against their sizes. */
typedef struct {
    uint16_t canvases, canvases_max;
    uint16_t images, images_max;                     // PNG images (FmrbGfx image)
    uint16_t sprite_images, sprite_images_max;
    uint16_t sprite_instances, sprite_instances_max;
} display_local_usage_t;

/**
 * @brief Count the taken entries of the canvas, image and sprite tables.
 *
 * Called from another task (the remote control's /sys/info) without the
 * display task's lock: each count is a walk over flags, so a figure may be
 * one off while an app is making or freeing something, never unsafe.
 */
void display_local_usage(display_local_usage_t *out);

/** The frame statistics of the last closed window (5 s or more of renders). */
typedef struct {
    uint32_t closed_ms;             // when it closed (tick time), 0 = none yet
    uint32_t frames;
    uint32_t render_avg_ms, render_max_ms;
    uint32_t frame_avg_us, frame_max_us;                 // clear to panel
    uint32_t shown_median_us, shown_p95_us, shown_max_us; // between renders
} display_local_stats_t;

/**
 * @brief The latest window, kept whether or not uart_stats logs it.
 *
 * Read from another task without a lock: a read just as a window closes may
 * mix two windows' figures. An idle screen closes none (see closed_ms).
 */
void display_local_stats(display_local_stats_t *out);

#ifdef __cplusplus
}
#endif
