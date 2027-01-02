/**
 * @file fmrb_spx_app.h
 * @brief Spinel FFI shim for FmrbApp: an mrb-free C ABI wrapping the same
 *        app-lifecycle / system-info operations the mruby FmrbApp binding uses
 *        (lib/gems/picoruby-fmrb-app/ports/esp32/app.c).
 *
 * See fmrb_spx_gfx.h for the shared return convention. Structured results cross
 * the boundary as fixed-layout little-endian byte buffers returned via :binstr
 * (byte length in sp_ffi_bin_len); an empty String means "nil".
 *
 * The message poll (fmrb_spx_app_recv_message) replaces FmrbApp#_spin: the
 * mruby _spin dispatched HID events by calling on_event() through mrb_funcall,
 * which Spinel cannot do (no C->Ruby call). The Spinel base class instead polls
 * one raw message here and parses/dispatches it in Ruby (see phase4.md T4-2).
 */
#ifndef FMRB_SPX_APP_H
#define FMRB_SPX_APP_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef FMRB_SPX_ERR
#define FMRB_SPX_ERR (-1)
#define FMRB_SPX_ERR_RANGE (-2)
#define FMRB_SPX_ERR_CAP (-3)
#endif

/* ---- instance lifecycle ------------------------------------------------- */

/**
 * @brief Initialize the app from its task context and create its canvas(es).
 *
 * Reproduces FmrbApp#_init: creates the main window canvas (and, for the
 * desktop, the background canvas) and stores their ids in the task context.
 * Returns a fixed 52-byte :binstr record the Ruby base class reads to set its
 * instance variables:
 *
 *   off  size  field
 *   0    32    name        (NUL-padded)
 *   32   1     fullscreen  (bool)
 *   33   1     rounded_corners (bool)
 *   34   1     platform    (0=linux, 1=esp32)
 *   35   1     headless    (bool)
 *   36   2     window_width  (u16 LE)
 *   38   2     window_height (u16 LE)
 *   40   2     pos_x         (u16 LE)
 *   42   2     pos_y         (u16 LE)
 *   44   1     has_canvas    (1 if a main canvas was created)
 *   45   1     has_bg        (1 if a background canvas was created)
 *   46   2     canvas_id     (u16 LE; valid only if has_canvas)
 *   48   2     bg_canvas_id  (u16 LE; valid only if has_bg)
 *   50   1     resizable   (bool: the kernel resizes it from its corner)
 *   51   1     frameless   (bool: window_frame = "none")
 */
#define FMRB_SPX_APP_INIT_RECORD_SIZE 52
const char *fmrb_spx_app_init(void);

/**
 * @brief Poll one message for this app (blocking up to @p timeout_ms).
 *
 * Returns the payload as a binary-safe :binstr (length in sp_ffi_bin_len) and
 * writes the message type / source pid to the out-params. On timeout the String
 * is empty and *type = -1.
 */
const char *fmrb_spx_app_recv_message(int timeout_ms, int *type, int *src_pid);

/** Release this app's canvas and message queue (FmrbApp#_cleanup). Returns 0. */
int fmrb_spx_app_cleanup(void);
/** Note that this app is ending because it meant to (fmrb_app.h
    expected_stop). Called from the Spinel base's FmrbApp#stop. Returns 0. */
int fmrb_spx_app_mark_expected_stop(void);

/** Send a message to another task. 1 on success, 0 if undelivered, neg on err. */
int fmrb_spx_app_send_message(int dest_pid, int msg_type, const char *data, int len);

/** which: 0 = pos_x, 1 = pos_y. Updates the context and returns 0 / neg. */
int fmrb_spx_app_set_window_param(int which, int value);
/** @brief Declare this app's hit shape (fmrb_app_set_hit_shape); len 0 withdraws. 1 ok, 0 refused. */
int fmrb_spx_app_set_hit_shape(const char *data, int len);
/** @brief Move / show / hide a hit-marked sprite's entries (fmrb_app_hit_shape_place_sprite). */
/* The maximize button of this app's frame (fmrb_app_layout.h): draw it over
 * the frame, its press and release, and after the window was moved. */
int fmrb_spx_app_max_button_draw(void);
int fmrb_spx_app_max_button_event(int down, int wx, int wy);
int fmrb_spx_app_max_button_refresh(void);
int fmrb_spx_app_hit_sprite_place(int sprite_id, int x, int y, int visible);

/** 1 if this app was loaded from a file (FMRB_LOAD_MODE_FILE), else 0. */
int fmrb_spx_app_is_file_app(void);

/** Create an extra canvas (FmrbApp#_create_canvas). Returns canvas id or neg. */
int fmrb_spx_app_create_canvas(int w, int h, int z_offset, int use_transparent, int transparent_color);

/** Delete an extra canvas owned by this app. Returns 0 / neg. */
int fmrb_spx_app_delete_canvas(int canvas_id);

/* ---- class: process / memory info --------------------------------------- */

/*
 * The records below (ps, heap_info, last_error, set_wallclock, wifi_info,
 * clear_cache, usb_devices) are the packed structs of
 * fmrb_gen/fmrb_spx_records.h, generated with their Spinel readers from
 * tools/boundary/spx_records.rb (doc/archive/app_base_unify B5).
 */

/** @brief Process list snapshot (FmrbApp.ps): N fmrb_spx_app_ps_t. */
const char *fmrb_spx_app_ps(void);

/** @brief System heap info (FmrbApp.heap_info): fmrb_spx_app_heap_info_t. */
const char *fmrb_spx_app_heap_info(void);

/**
 * @brief Last app error (FmrbApp.last_error): fmrb_spx_app_last_error_t;
 *        empty String when there is no error (Ruby returns nil).
 */
const char *fmrb_spx_app_last_error(void);

/* ---- class: configuration / clock --------------------------------------- */

/**
 * @brief Read a system_conf.toml section (FmrbApp.config). Returns an empty
 *        String (Ruby nil) when the section is absent, otherwise a packed
 *        :binstr the Ruby side parses into an Array of String=>String Hashes:
 *
 *        [table_count u8]
 *        repeat table_count times:
 *          [kv_count u8]
 *          repeat kv_count times:
 *            [key_len u8][key bytes][val_len u16 LE][val bytes]
 */
const char *fmrb_spx_app_config(const char *section, int len);

/**
 * @brief The machine's clipboard (fmrb_clipboard.h, L12a): its length in
 *        bytes and a piece of it (the generation and setting it are the app
 *        boundary's, fmrb_bnd_app_*).
 *
 * chunk returns, as a :binstr, up to FMRB_SPX_APP_CLIP_CHUNK bytes from byte
 * off, never past limit (> 0) cut before a character that would not fit
 * whole; empty past the end. The Ruby side reads it in pieces and checks the
 * generation around them.
 */
#define FMRB_SPX_APP_CLIP_CHUNK 4096
int fmrb_spx_app_clipboard_length(void);
const char *fmrb_spx_app_clipboard_chunk(int off, int limit);

/**
 * @brief FmrbFile.read (kind 0) and FmrbFile.list_raw (kind 1) in pieces: the
 *        boundary's Spinel adaptor gives at most 256 bytes.
 *
 * length answers the whole length, -1 for nil (no such file, a directory that
 * cannot be read). chunk answers up to FMRB_SPX_APP_CLIP_CHUNK bytes of it
 * from byte off (a :binstr, empty past the end).
 */
int fmrb_spx_file_length(int kind, const char *path, int len);
const char *fmrb_spx_file_chunk(int kind, const char *path, int len, int off);

/**
 * @brief Set the wall clock from LOCAL time fields (FmrbSystem.set_wallclock) and
 *        return the equivalent UTC fields (fmrb_spx_app_set_wallclock_t), or an
 *        empty String on failure.
 */
const char *fmrb_spx_app_set_wallclock(int year, int month, int day,
                                       int hour, int minute, int second);

/* ---- class: cursor / power ---------------------------------------------- */

int fmrb_spx_app_enable_cursor(void);            /**< returns 0 */
int fmrb_spx_app_set_cursor_visible(int visible);/**< returns 0 */
int fmrb_spx_app_reboot(void);                   /**< does not return */
int fmrb_spx_app_power_actions(void);            /**< FmrbSystem.power_actions as fmrb_sys_power_t bits */
int fmrb_spx_app_power(int action);              /**< FmrbSystem.power: one bit; 1 done, 0 not offered/failed */
int fmrb_spx_app_ble_start(void);                /**< manual BLE start; 1 on success */
int fmrb_spx_app_camera_in_use(void);            /**< FmrbSystem.camera_in_use?: 1 while an app has the camera */
int fmrb_spx_app_ble_state(void);                /**< FmrbSystem.ble_state (0 = off) */
int fmrb_spx_app_ble_settings_window(int seconds); /**< open/close the BLE settings window; seconds left */
int fmrb_spx_app_ble_settings_left(void);        /**< seconds left in the settings window (0 = closed) */
/** FmrbApp.app_meta(path): the merged .app.toml and "#---fmrb" comment,
 *  packed (:binstr, "" when the file is not an app; fmrb_app_meta.h). */
const char *fmrb_spx_app_meta(const char *path, int len);
/** @brief FmrbApp.move(pid, to): ask the kernel to move an app over Asterism
 *  (the caller hears "checkpoint_result"). :binstr, "" when asked, else why not. */
const char *fmrb_spx_app_move(int pid, const char *to, int len, int hold_ms);
/** @brief FmrbApp.checkpoint(pid, restart:): ask for an app's checkpoint image.
 *  :binstr, "" when asked, else why not. */
const char *fmrb_spx_app_checkpoint(int pid, int restart);
int fmrb_spx_app_set_audio_mute(int on);         /**< FmrbSystem.set_audio_mute */
int fmrb_spx_app_set_audio_volume(int step);     /**< FmrbSystem.set_audio_volume */
int fmrb_spx_app_preview_audio_volume(int step); /**< FmrbSystem.preview_audio_volume */
int fmrb_spx_app_audio_conf_saved(void);         /**< FmrbSystem.audio_conf_saved */
int fmrb_spx_app_remote_access(void);            /**< FmrbSystem.remote_access: -1 not here, 0 off, 1 on */
int fmrb_spx_app_remote_access_code(void);       /**< FmrbSystem.remote_access_code: the pairing number, -1 none, -2 locked */
int fmrb_spx_app_set_remote_access(int on);      /**< FmrbSystem.set_remote_access */
int fmrb_spx_app_set_remote_pairing(int on);     /**< FmrbSystem.set_remote_pairing: "Pair a PC" open or closed */
int fmrb_spx_app_remote_access_paired(void);     /**< FmrbSystem.remote_access_paired: PCs holding a token */
int fmrb_spx_app_revoke_remote_access(void);     /**< FmrbSystem.revoke_remote_access: 1 when saved */
/** @brief FmrbConst.bt_mac: "AA:BB:CC:DD:EE:FF" :binstr, or "-" until known. */
const char *fmrb_spx_app_bt_mac(void);
/** @brief FmrbConst.os_version_label: OS_VERSION, with "(dev <commit>)" on a trial browser build. :binstr */
const char *fmrb_spx_app_os_version_label(void);

/* ---- class: network / usb ----------------------------------------------- */

/**
 * @brief Network state (FmrbApp.wifi_info). Empty String (Ruby nil) on targets
 *        without networking (Retro), otherwise fmrb_spx_app_wifi_info_t.
 */
const char *fmrb_spx_app_wifi_info(void);

/**
 * @brief The Wi-Fi page's text (FmrbSystem.wifi_networks, fmrb_platform_sys.h
 *        wifi_list) as a :binstr; empty where Family mruby does not choose
 *        the network. A text longer than FMRB_SPX_APP_WIFI_LIST_MAX is cut
 *        after its last whole line. scan != 0 also asks for a scan.
 */
#define FMRB_SPX_APP_WIFI_LIST_MAX 2048
const char *fmrb_spx_app_wifi_networks(int scan);

/**
 * @brief Clear a cache directory on the graphics board (FmrbApp._clear_cache):
 *        fmrb_spx_app_clear_cache_t, always (never nil).
 */
const char *fmrb_spx_app_clear_cache(const char *path, int len);

/**
 * @brief Connected USB HID devices (FmrbApp.usb_devices): N
 *        fmrb_spx_app_usb_device_t (type is fmrb_usb_dev_type_t: 1=KBD
 *        2=MOUSE 3=GAMEPAD 4=OTHER).
 */
const char *fmrb_spx_app_usb_devices(void);

int fmrb_spx_app_hid_raw_subscribe(int slot);   /**< 1 ok / 0 fail */
int fmrb_spx_app_hid_raw_unsubscribe(int slot); /**< 1 ok / 0 fail */
int fmrb_spx_app_hid_config_reload(void);       /**< 1 ok / 0 fail */

/* ---- class: the calls the Spinel side lacked (doc/codebase_tidy T5) ------ */

/** @brief What fmrb_spx_app_linux_exit_code answers while the program runs. */
#define FMRB_SPX_APP_LINUX_RUNNING (-1000000)
/** @brief FmrbApp.linux_start: a handle, or -1 (why: fmrb_spx_app_linux_last_error). */
int fmrb_spx_app_linux_start(int has_cmd, const char *cmd, int clen, const char *cwd, int dlen,
                             int cols, int rows);
const char *fmrb_spx_app_linux_last_error(void); /**< why the last linux_start failed */
const char *fmrb_spx_app_linux_read(int id);     /**< output so far (:binstr) */
int fmrb_spx_app_linux_read_ended(void);         /**< 1 when the last read found the program ended */
int fmrb_spx_app_linux_write(int id, const char *str, int len); /**< bytes written, <0 error */
int fmrb_spx_app_linux_signal(int id, int sig);  /**< sig 0 int 1 term 2 kill 3 hup; 1 sent */
int fmrb_spx_app_linux_exit_code(int id);        /**< code, or FMRB_SPX_APP_LINUX_RUNNING */
int fmrb_spx_app_linux_resize(int id, int cols, int rows); /**< 1 done */
int fmrb_spx_app_linux_close(int id);            /**< returns 0 */
int fmrb_spx_app_wifi_connect(const char *ssid, int slen, const char *pw, int plen); /**< 1 done */
int fmrb_spx_app_wifi_disconnect(void);          /**< 1 done */
int fmrb_spx_app_wifi_forget(const char *ssid, int len); /**< 1 done */
int fmrb_spx_app_wifi_power_save(void);          /**< 1 on, 0 off (system_conf) */
int fmrb_spx_app_set_wifi_power_save(int on);    /**< 1 queued, 0 no station */
int fmrb_spx_app_ble_auto_start(void);           /**< 1 on, 0 off (system_conf) */
int fmrb_spx_app_set_ble_auto_start(int on);     /**< 1 under way, 0 at the next boot */
/* The ESP32-C6 beside a P4 (drivers/wifi/c6_link.h); without one -1, "", 0, 0.
 * Not on the S3. */
int fmrb_spx_app_c6_state(void);
const char *fmrb_spx_app_c6_version(void);
int fmrb_spx_app_c6_line(void);
int fmrb_spx_app_c6_notice(void);
/* The update of its firmware (drivers/wifi/c6_update.h); "" and 0 in a firmware
 * without it. */
const char *fmrb_spx_app_c6_update_file(void);
int fmrb_spx_app_c6_update_start(const char *version, int len); /**< 1 asked for */
const char *fmrb_spx_app_c6_update_status(void);
const char *fmrb_spx_app_c6_update_done(void);
int fmrb_spx_app_bt_power(int on);               /**< 1 done */
int fmrb_spx_app_bt_connect(const char *addr, int len, int on); /**< 1 done */

/** @brief Signal boot complete (status LED: fast-blink -> heartbeat). The mruby
 *  desktop calls FmrbKernel.boot_complete!; the Spinel desktop routes here.
 *  Returns 0. */
int fmrb_spx_app_boot_complete(void);

#ifdef __cplusplus
}
#endif

#endif /* FMRB_SPX_APP_H */
