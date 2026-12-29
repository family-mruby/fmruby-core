#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "fmrb_hal.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Display mode enumeration
 */
typedef enum {
    FMRB_DISPLAY_MODE_NTSC_IPC = 0,  // NTSC via IPC (SPI to WROVER)
    FMRB_DISPLAY_MODE_SPI_DIRECT,    // Direct SPI control
    FMRB_DISPLAY_MODE_HEADLESS,      // No display output
    FMRB_DISPLAY_MODE_TAB5_DSI,      // Tab5 MIPI-DSI panel, driven locally (Modern)
    FMRB_DISPLAY_MODE_NARYAV4_HDMI,  // NARYA v4 MIPI-DSI -> LT8912B -> HDMI (Modern)
    FMRB_DISPLAY_MODE_COREP4X_DSI,   // CoreP4X 480x480 MIPI-DSI panel, driven locally (Modern)
    FMRB_DISPLAY_MODE_SDL2,          // SDL2 window (Linux simulation)
    FMRB_DISPLAY_MODE_ATOM_DISPLAY,  // M5Stack ATOM Display (HDMI)
    FMRB_DISPLAY_MODE_MAX
} fmrb_display_mode_t;

/**
 * @brief What the machine runs at boot (system_conf boot_mode)
 */
typedef enum {
    FMRB_BOOT_MODE_DESKTOP = 0,  // "desktop": the desktop, launcher and windows
    FMRB_BOOT_MODE_APP = 1,      // "app": startup_app alone, full screen
    FMRB_BOOT_MODE_SETUP = 2,    // setup mode: BLE only, no app (not a system_conf
                                 // value; chosen at boot, see fmrb_kernel_setup_reason)
} fmrb_boot_mode_t;

/**
 * @brief System configuration structure loaded from /etc/system_conf.toml
 */
typedef struct {
    char system_name[64];                   // System name string
    uint16_t display_width;                 // Physical display width in pixels
    uint16_t display_height;                // Physical display height in pixels
    uint8_t display_margin_x;              // Horizontal margin (left+right) in pixels
    uint8_t display_margin_y;              // Vertical margin (top+bottom) in pixels
    uint16_t default_user_app_width;        // Default user app window width
    uint16_t default_user_app_height;       // Default user app window height
    fmrb_display_mode_t display_mode;       // Display output mode
    uint8_t max_apps;                       // Concurrent app ceiling (<= FMRB_MAX_APPS)
    uint16_t app_spawn_margin_kb;           // Internal RAM floor a spawn must leave standing (KB)
    bool uart_stats;                        // Log the periodic statistics
    bool ble_auto_start;                    // Start BLE at boot (false = manual via menu)
    bool wifi_auto_start;                   // Start WiFi STA at boot (needs /etc/wifi.toml creds)
    bool wifi_power_save;                   // WiFi modem sleep: less power, later receives
    bool partial_present;                   // Draw only what changed on the screen
    double mouse_scale_x;                   // Mouse X sensitivity multiplier
    double mouse_scale_y;                   // Mouse Y sensitivity multiplier
    uint8_t wheel_lines;                    // Rows one wheel notch scrolls
    uint8_t boot_mode;                      // fmrb_boot_mode_t
    uint8_t startup_app_retries;            // boot_mode app: restarts before giving up
    char language[8];                       // UI language code, e.g. "ja" or "en"
} fmrb_system_config_t;


/**
 * Start the Family mruby OS kernel task
 * @return FMRB_OK on success, FMRB_ERR_* on failure
 */
fmrb_err_t fmrb_kernel_start(void);

/**
 * Stop the kernel task
 */
void fmrb_kernel_stop(void);


const fmrb_system_config_t* fmrb_kernel_get_config(void);

/* WiFi power save (wifi_power_save): changes the running value and has the
 * station apply it. Not saved here: Config writes the file. */
fmrb_err_t fmrb_kernel_set_wifi_power_save(bool on);

/* The same for ble_auto_start: BLE starts or stops at once where the board can
 * (FMRB_ERR_NOT_SUPPORTED elsewhere: the next boot reads the file). */
fmrb_err_t fmrb_kernel_set_ble_auto_start(bool on);

/*
 * Modern's two screen resolutions (doc/modern_resolution). The standard one is
 * every Modern machine's default; the high one (2x on a 1280x720 output) is
 * chosen in Config. Each is also the screen the display switches to from the
 * other while a fullscreen app laid out for it is on top (fmrb_app_screen_mode_size:
 * doc/fullscreen_hires, doc/modern_resolution R1b).
 */
#define FMRB_MODERN_STD_W   426
#define FMRB_MODERN_STD_H   240
#define FMRB_MODERN_HIGH_W  640
#define FMRB_MODERN_HIGH_H  360
/*
 * The square screen of the M5Stack CoreP4X's 480x480 panel, shown 1:1
 * (doc/corep4x). It is that board's only resolution, and one the Modern
 * simulator can be set to; the 16:9 boards do not take it. No screen switches
 * from or to it: a fullscreen app gets this screen as it is.
 */
#define FMRB_MODERN_SQUARE_W 480
#define FMRB_MODERN_SQUARE_H 480

/*
 * The resolution a Modern machine starts at when system_conf names none of
 * its own, and the one Shift held at boot brings back: the standard one,
 * except on the CoreP4X, whose panel has only the square one.
 */
#if defined(FMRB_HW_COREP4X)
#define FMRB_MODERN_DEFAULT_W FMRB_MODERN_SQUARE_W
#define FMRB_MODERN_DEFAULT_H FMRB_MODERN_SQUARE_H
#else
#define FMRB_MODERN_DEFAULT_W FMRB_MODERN_STD_W
#define FMRB_MODERN_DEFAULT_H FMRB_MODERN_STD_H
#endif

/*
 * Whether this build takes its screen from the two Modern resolutions: the
 * Modern boards and the Modern simulator. Not the browser and native builds
 * (FMRB_PLATFORM_HOSTED): their screen is the page's or the machine's.
 */
#if defined(FMRB_HW_FAMILY_MODERN) && !defined(FMRB_PLATFORM_HOSTED)
#define FMRB_MODERN_RESOLUTIONS 1
#endif

/**
 * @brief Whether width x height is one of this machine's Modern resolutions:
 *        426x240 and 640x360 on the 16:9 boards, 480x480 on the CoreP4X,
 *        all three in the Modern simulator.
 */
bool fmrb_kernel_modern_resolution(uint16_t width, uint16_t height);

/**
 * @brief Boot this once at the default Modern resolution (FMRB_MODERN_DEFAULT_W/H), whatever
 *        system_conf says (the recovery key held at boot). The file is not
 *        changed. Only before the display is initialized; a no-op on builds
 *        without FMRB_MODERN_RESOLUTIONS.
 * @param why  what asked for it, for the log line
 */
void fmrb_kernel_force_standard_display(const char *why);

/**
 * @brief The size a fullscreen window gets: the display minus its margins,
 *        except on the native compositor machine with a screen larger than
 *        Modern's, where fullscreen apps keep Modern's 426x240 (L9d).
 */
void fmrb_kernel_fullscreen_size(uint16_t *width, uint16_t *height);

/**
 * @brief The startup_app path from system_conf ("" when none).
 *
 * Kept apart from fmrb_system_config_t so the path lives in external RAM.
 */
const char* fmrb_kernel_startup_app(void);

/**
 * @brief Whether system_conf has setup_mode = true (the board may boot into
 *        the setup mode, and starts BLE only then).
 */
bool fmrb_kernel_setup_capable(void);

/**
 * @brief Why this boot is the setup mode (an fmrb_setup_reason_t,
 *        fmrb_secret_path.h); FMRB_SETUP_NONE for every other boot.
 *        boot_mode is FMRB_BOOT_MODE_SETUP exactly when it is not NONE.
 */
int fmrb_kernel_setup_reason(void);

#if defined(FMRB_HW_STACKCHAN)
/**
 * @brief The next boot is the setup mode, if a restart is what comes next. That
 *        one boot only: the one after it is normal, and so is one after a
 *        power cycle.
 */
void fmrb_kernel_ask_setup(void);
#endif

/**
 * @brief The setup mode's screen: what the board is waiting for and how to
 *        leave. Drawn the way fmrb_kernel_show_halt() draws, in other colours.
 *        Kernel task only.
 */
fmrb_err_t fmrb_kernel_show_setup(void);

/**
 * @brief Cover the screen with a message and leave it there.
 *
 * For the single-app boot (boot_mode = "app") giving up on its app: there is
 * no desktop to show an error dialog, so the kernel draws one canvas of its
 * own over everything, through the ordinary link commands -- it works the
 * same with a local panel, a WROVER or the simulator. The text is wrapped to
 * the screen width; '\n' starts a new line.
 *
 * @return FMRB_OK, or FMRB_ERR_* when the canvas could not be made
 */
fmrb_err_t fmrb_kernel_show_halt(const char *text);

/**
 * @brief Take down the halt canvas fmrb_kernel_show_halt() put up, if any.
 *
 * Kernel task only (the same task that shows it).
 * @return true when there was one to take down
 */
bool fmrb_kernel_clear_halt(void);

/**
 * @brief Write one top-level key of /etc/system_conf.toml.
 *
 * The line becomes `key = value` (value written as given: "true", "7", a
 * quoted string...), replaced in place or added before the first [section]
 * when missing; everything else in the file is kept. Written to a temporary
 * file and renamed over the original. For settings changed at run time that
 * must survive a reboot, such as audio_mute and audio_volume.
 *
 * @return FMRB_OK, or FMRB_ERR_* when the file could not be read or written
 */
fmrb_err_t fmrb_kernel_save_conf_value(const char *key, const char *value);

/**
 * @brief Read the audio output settings (audio_mute, audio_volume,
 *        audio_level_min / max) from system_conf into fmrb_audio.
 *
 * The kernel does this as part of reading its config; the Modern audio task
 * calls it on its own earlier, because it makes its first sound (the boot
 * beep) before the kernel starts.
 */
fmrb_err_t fmrb_kernel_load_audio_conf(void);

/**
 * @brief HID routing table structure
 */
typedef struct {
    uint8_t target_pid;      // Target app PID for HID events (0xFF = none)
    uint8_t focused_window;  // Focused window ID (for future use)
    bool routing_enabled;    // Global enable/disable
} fmrb_hid_routing_t;

/**
 * @brief Get HID routing table (for Host Task)
 * @param routing Pointer to routing structure to fill
 * @return FMRB_OK on success
 */
fmrb_err_t fmrb_kernel_get_hid_routing(fmrb_hid_routing_t *routing);

/**
 * @brief Set HID target PID (for Kernel Ruby)
 * @param target_pid Target app PID (0xFF = none)
 * @return FMRB_OK on success
 */
fmrb_err_t fmrb_kernel_set_hid_target(uint8_t target_pid);

/**
 * @brief Set focused window ID (for future use)
 * @param window_id Window ID
 * @return FMRB_OK on success
 */
fmrb_err_t fmrb_kernel_set_focused_window(uint8_t window_id);

/**
 * @brief Enable/disable HID routing
 * @param enable true to enable, false to disable
 * @return FMRB_OK on success
 */
fmrb_err_t fmrb_kernel_enable_hid_routing(bool enable);

/**
 * @brief Sync file entry from system_conf.toml
 */
#define FMRB_SYNC_FILE_PATH_MAX 128

typedef struct {
    char src[FMRB_SYNC_FILE_PATH_MAX];
    char dest[FMRB_SYNC_FILE_PATH_MAX];
} fmrb_sync_file_entry_t;

/**
 * @brief Get sync_files configuration from system_conf.toml
 * @param entries Array to fill with sync file entries
 * @param max_entries Maximum number of entries to read
 * @return Number of entries read
 */
int fmrb_kernel_get_sync_files(fmrb_sync_file_entry_t *entries, int max_entries);

/**
 * @brief Bring one file on the graphics side up to date
 *
 * Compares the local size and CRC32 against the remote copy and transfers
 * only when they differ, so this is the call to use rather than checking
 * existence: an existence check leaves an edited asset stale forever.
 * Safe to call from any task; syncs are serialized.
 *
 * @param src Source path (local, e.g. "/usr/share/sounds/nsf/test.nsf")
 * @param dest Destination path (remote, e.g. "/flash/data/test.nsf")
 * @return FMRB_OK on success or if already up-to-date
 */
fmrb_err_t fmrb_kernel_sync_file(const char *src, const char *dest);

/**
 * @brief Config section key-value pair
 */
#define FMRB_CONFIG_MAX_ENTRIES 16
#define FMRB_CONFIG_KEY_MAX 32
#define FMRB_CONFIG_VAL_MAX 128

typedef struct {
    char key[FMRB_CONFIG_KEY_MAX];
    char value[FMRB_CONFIG_VAL_MAX];
} fmrb_config_kv_t;

typedef struct {
    fmrb_config_kv_t kv[FMRB_CONFIG_MAX_ENTRIES];
    int count;
} fmrb_config_table_t;

/**
 * @brief Read a TOML section from system_conf.toml
 * For [[array-of-tables]], each table fills one entry in tables_out (returns table count).
 * For [table], tables_out[0] is filled (returns 1).
 * @return Number of tables read, 0 if section not found
 */
int fmrb_kernel_get_config_section(const char *section,
                                   fmrb_config_table_t *tables_out,
                                   int max_tables);

#if defined(FMRB_PLATFORM_NATIVE)
/**
 * @brief What the native program's machine definition says about the screen
 *        and the desktop (doc/linux_native, L4), plus the keys desktop's
 *        settings from system_conf.
 *
 * The machine definition (native/machine) is read before the kernel starts,
 * and its screen wins over system_conf's display_width / display_height: the
 * user's /etc follows the user from one machine to another, the screen does
 * not. Native only -- nothing here exists on a device, the simulation or the
 * browser.
 */
typedef struct {
    uint16_t screen_w;          // base screen, 0 = system_conf decides
    uint16_t screen_h;
    uint16_t fullscreen_w;      // what a fullscreen app gets, 0 = the screen
    uint16_t fullscreen_h;
    bool keys_desktop;          // desktop.variant = "keys"
    bool esc_long_quits;        // system.exit_key = "esc_long"
    uint8_t switcher_mod;       // keys_switcher_key: FMRB_KEYMAP_MOD_* (either side)
    uint8_t switcher_scancode;  // keys_switcher_key: HID usage
    uint16_t esc_long_ms;       // keys_esc_long_ms
} fmrb_native_machine_conf_t;

/** Called by main_native.c before the kernel starts. */
void fmrb_kernel_set_native_machine(uint16_t screen_w, uint16_t screen_h,
                                    bool keys_desktop, bool esc_long_quits);

/** A fullscreen app's size when it is not the screen's (the compositor's
 *  wide screen, L9d); 0x0 = the screen. Before the kernel starts. */
void fmrb_kernel_set_native_fullscreen(uint16_t width, uint16_t height);

/** The values above, the system_conf part filled once the kernel read it. */
const fmrb_native_machine_conf_t *fmrb_kernel_native_machine(void);

/** Ask the native program to end, as its control socket's quit does
 *  (native/backend/main_native.c). */
void fmrb_native_request_quit(void);

/** True while an IME on the PC types for the apps (L12b; the main thread
 *  says so, native/backend/native_ime.c). Any task. */
bool fmrb_native_ime_present(void);

/** While one is: true when it types Japanese now (its mark on the kana
 *  indicator), false for letters (A). seq moves on every change. Any task. */
bool fmrb_native_ime_japanese(unsigned *seq);

/** The focused app's text cursor (frame coordinates, h the line height),
 *  or that it has none, for the main thread's IME. The host task. */
void fmrb_native_ime_publish_cursor(bool on, int fx, int fy, int h);
#endif

#ifdef __cplusplus
}
#endif
