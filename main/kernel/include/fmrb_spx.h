/**
 * @file fmrb_spx.h
 * @brief Spinel FFI shim: an mrb-free C ABI for the (future) Spinel-compiled
 *        kernel VM.
 *
 * Spinel-generated C cannot take an mrb_state and cannot receive C structs
 * through its FFI. This layer exposes the kernel's lower-level operations as
 * plain C functions that Spinel's `ffi_func` can call, sharing the same
 * underlying fmrb_* implementation as the mruby binding
 * (lib/gems/picoruby-fmrb-kernel/ports/esp32/kernel.c).
 *
 * Design (see doc/spinel_aot/phase1.md T1-5):
 * - Return convention: `int` where negative is an error (fmrb_err_t negated or
 *   a shim-local negative code) and >= 0 is a result/length. Booleans return
 *   1 (true) / 0 (false) / negative (error). Functions with no result return
 *   0 on success.
 * - Structured data crosses the boundary as a **fixed-layout little-endian
 *   byte buffer**, never a C struct. The Ruby side parses it with getbyte, as
 *   the kernel code already does for HID/msgpack payloads.
 * - Do NOT box the bytes into a symbol-keyed Hash on a hot path: that reintro-
 *   duces poly and loses Spinel's type specialization (Phase 0 finding). Read
 *   the buffer directly with getbyte where performance matters.
 */
#ifndef FMRB_SPX_H
#define FMRB_SPX_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Negative shim error codes (distinct from negated fmrb_err_t values). */
#define FMRB_SPX_ERR (-1)          /**< generic failure */
#define FMRB_SPX_ERR_RANGE (-2)    /**< argument out of range */
#define FMRB_SPX_ERR_CAP (-3)      /**< caller buffer too small */

/* The records fmrb_spx_windows_snapshot, fmrb_spx_app_info_snapshot and
   fmrb_spx_last_error return are packed structs generated with their Spinel
   readers from tools/boundary/spx_records.rb (SPX_KERNEL_RECORDS):
   fmrb_gen/fmrb_spx_records.h, fmrb_spx_kernel_*_t. */

/** @brief Monotonic milliseconds since boot (replaces Machine.board_millis). */
uint32_t fmrb_spx_board_millis(void);

/**
 * @brief Write a log line at the given level.
 * @param level 0=debug 1=info 2=warn 3=error (others treated as info)
 * @param msg   UTF-8 text (need not be NUL-terminated)
 * @param len   byte length of @p msg
 */
void fmrb_spx_log_write(int level, const char *msg, int len);

/**
 * @brief Poll one message for the kernel proc (blocking up to @p timeout_ms).
 *
 * Returns the payload as a binary-safe string (for Spinel's `:binstr` FFI
 * return: the byte count is published in sp_ffi_bin_len so embedded NUL bytes
 * survive). type/src_pid are written to the out-params. On timeout the return
 * is an empty string with *type = -1.
 *
 * @param timeout_ms max ms to wait for a message
 * @param[out] type     message type (fmrb_msg_type_t), or -1 on timeout
 * @param[out] src_pid  source proc id, or -1 on timeout
 * @return pointer to the payload bytes (valid until the next call); length is
 *         in sp_ffi_bin_len.
 */
const char *fmrb_spx_recv_message(int timeout_ms, int *type, int *src_pid);

/**
 * @brief Send a raw message (blocking up to 100 ms for queue space).
 * @return 1 on success, 0 if not delivered, negative on error.
 */
int fmrb_spx_send_raw(int dst_pid, int type, const uint8_t *data, int len);

/** @brief Non-blocking send (drops if the destination queue is full). */
int fmrb_spx_try_send_raw(int dst_pid, int type, const uint8_t *data, int len);

/**
 * @brief Snapshot the active window list as packed records.
 *
 * Returned as :binstr (a real String the Ruby side reads with getbyte; an
 * ffi_buffer would return a :ptr, which has no getbyte). The byte length is
 * count * sizeof(fmrb_spx_kernel_window_t), published in sp_ffi_bin_len. On
 * error the return is an empty string.
 * @return pointer to N fmrb_spx_kernel_window_t (length in sp_ffi_bin_len).
 */
const char *fmrb_spx_windows_snapshot(void);

/** @brief fmrb_app_window_list_gen, folded to a non-negative int. */
int fmrb_spx_window_list_gen(void);

/** @brief fmrb_app_window_hit_at: 1 when a press at window-relative (x, y)
 *  hits the window (its declared hit shape, or its rectangle), else 0. */
int fmrb_spx_window_hit(int pid, int x, int y);

int fmrb_spx_set_hid_target(int pid);        /**< 0 ok, negative error */
int fmrb_spx_set_focused_window(int win_id); /**< 0 ok, negative error */
int fmrb_spx_bring_to_front(int pid);        /**< 1 ok, 0 no, negative error */
int fmrb_spx_update_window_pos(int pid, int x, int y);   /**< 1/0/neg */
int fmrb_spx_update_window_size(int pid, int w, int h);  /**< 1/0/neg */
/** Maximize a window or put a maximized one back (fmrb_app_layout.h). 1/0 */
int fmrb_spx_toggle_window_max(int pid);
/** Switch a running app between windowed and fullscreen (no respawn). 1/0/neg */
int fmrb_spx_set_app_fullscreen(int pid, int on, int w, int h);
/** The screen the display switches to while app pid is the fullscreen top,
    as (w << 16 | h), or 0 when it does not switch
    (fmrb_app_pid_screen_mode_size). */
int fmrb_spx_screen_mode_size(int pid);
/** The size a fullscreen window of app pid gets (fmrb_app_fullscreen_size),
    as (w << 16 | h). */
int fmrb_spx_fullscreen_size(int pid);
/** SET_SCREEN_MODE for the app's main canvas (fmrb_app_set_screen_mode):
    the size fmrb_spx_screen_mode_size gave takes that screen, 0x0 gives the
    base screen back. 1/0/neg */
int fmrb_spx_set_app_screen_mode(int pid, int w, int h);
int fmrb_spx_suspend_app(int pid);           /**< 0 ok, negative error */
int fmrb_spx_resume_app(int pid);            /**< 0 ok, negative error */
int fmrb_spx_reap_app(int pid);              /**< 0 ok, negative error */
/** Note that this app is ending because the kernel asked it to
    (fmrb_app.h expected_stop). 0 ok, negative when the pid has no context. */
int fmrb_spx_mark_expected_stop(int pid);

/**
 * @brief Request spawning an app by name.
 * @return the new PID (>= 0) or negative on failure.
 */
int fmrb_spx_spawn_app_req(const char *name, int len);

/**
 * @brief Snapshot one app's info as a packed fmrb_spx_kernel_app_info_t
 *        (:binstr, length in sp_ffi_bin_len). Mirrors the mruby _get_app_info
 *        hash. When the pid has no context the return is an empty string and
 *        the Ruby side returns nil.
 */
const char *fmrb_spx_app_info_snapshot(int pid);

/**
 * @brief The last app error as a packed fmrb_spx_kernel_last_error_t (:binstr,
 *        length in sp_ffi_bin_len). Empty string when there is no error (Ruby
 *        returns nil).
 */
const char *fmrb_spx_last_error(void);

/** @brief Set the status-LED error pattern (FmrbConst::LED_ERR_*). Returns 0. */
int fmrb_spx_set_error_led(int level);

/** @brief Mark boot complete (status LED: boot blink -> heartbeat). Returns 0. */
int fmrb_spx_boot_complete(void);

/** @brief Signal the kernel is ready (boot handshake). Returns 0. */
int fmrb_spx_set_ready(void);

/** @brief Check the host protocol version. 1 ok / 0 fail / negative on error. */
int fmrb_spx_check_protocol_version(int timeout_ms);

/** @brief Check the graphics-audio firmware version. 1 ok / 0 fail / neg err. */
int fmrb_spx_check_ga_version(int timeout_ms);

/**
 * @brief Send the current wall-clock time (and TZ) to the host.
 * @return 1 on success, 0 if not delivered, negative on error.
 */
int fmrb_spx_sync_time_to_host(void);

/** @brief How many files system_conf.toml asks to sync. */
int fmrb_spx_sync_file_count(void);

/**
 * @brief One sync entry as a :binstr record: src (128, NUL-pad) then dest (128).
 * @return Empty string when the index has no entry.
 */
const char *fmrb_spx_sync_file_entry(int index);

/** @brief Sync one file to the host. 1 on success (or already current), else 0. */
int fmrb_spx_sync_file(const char *src, int src_len, const char *dest, int dest_len);

#ifdef __cplusplus
}
#endif

#endif /* FMRB_SPX_H */
