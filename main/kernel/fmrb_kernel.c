#include <stdint.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <picoruby.h>
#include "fmrb_log.h"
#include "fmrb_printf.h"
#include "fmrb_hal.h"
#include "fmrb_rtos.h"
#include "fmrb_mem.h"
#include "fmrb_msg.h"
#include "fmrb_task_config.h"
#include "fmrb_app.h"
#include "fmrb_kernel.h"
#include "fmrb_rtc.h"
#include "fmrb_platform_sys.h"
#include "fmrb_clipboard.h"
#include "boot.h"
#include "fmrb_transport.h"
#include "host/host_task.h"
#include "host/kanji_lookup.h"
#include "fmrb_toml.h"
#include "fmrb_audio.h"
#include "fmrb_file_transfer_msg.h"
#include "fmrb_link_cobs.h"
#include "picoruby_fmrb_const.h"
#include "fmrb_theme.h"
#include "fmrb_keymap.h"
#include "fmrb_debug.h"
#include "fmrb_mp.h"
#include "fmrb_attr.h"
#include "fmrb_gfx.h"
#include "fmrb_gfx_cmd.h"
#include "fmrb_secret_path.h"
#include "fmrb_sysinfo.h"
#include "fmrb_pin_assign.h"
#if defined(FMRB_HW_STACKCHAN)
#include "esp_attr.h"
#include "esp_system.h"
#endif

// Generated from kernel.rb (will be compiled by picorbc)
extern const uint8_t fmrb_kernel_irep[];

static const char *TAG = "kernel";

// Forward declarations
static bool init_hid_routing(void);

// System configuration (global, initialized once)
static fmrb_system_config_t g_system_config = {
    .system_name = "Family mruby OS",
    .display_width = 360,
    .display_height = 240,
    .display_margin_x = 0,
    .display_margin_y = 0,
    .default_user_app_width = 280,
    .default_user_app_height = 180,
    .display_mode = FMRB_DISPLAY_MODE_NTSC_IPC,
    .max_apps = FMRB_MAX_APPS,
    .app_spawn_margin_kb = FMRB_APP_SPAWN_MARGIN / 1024,
    .uart_stats = false,
    .partial_present = true,
    .ble_auto_start = true,
    .wifi_auto_start = false,
#if defined(FMRB_HW_NARYAV4) || defined(FMRB_HW_COREP4X)
    /* Boards that run on a cable: answer at once (doc/wifi_latency). */
    .wifi_power_save = false,
#else
    .wifi_power_save = true,
#endif
    .mouse_scale_x = 1.0,
    .mouse_scale_y = 1.0,
    /* One notch of the wheel moves three rows, the usual desktop default.
       Apps read it as FmrbConst::WHEEL_LINES. */
    .wheel_lines = 3,
#ifdef FMRB_NO_DESKTOP
    /* No desktop in this build (FMRB_DESKTOP=0, the Mini boards): with no
       system_conf at all it is the one-app boot too (see below). */
    .boot_mode = FMRB_BOOT_MODE_APP,
#else
    .boot_mode = FMRB_BOOT_MODE_DESKTOP,
#endif
    .startup_app_retries = 3,
    .language = "en"
};

// startup_app, by path. External RAM: read once at boot and then only by the
// kernel task, never from an ISR.
FMRB_EXT_RAM_BSS_ATTR static char g_startup_app[FMRB_MAX_PATH_LEN];

// Setup mode (doc/ruby_asterism/report/cf3.md): system_conf setup_mode, and
// why this boot is one (fmrb_setup_reason_t). External RAM for the same reason.
FMRB_EXT_RAM_BSS_ATTR static bool g_setup_capable;
FMRB_EXT_RAM_BSS_ATTR static uint8_t g_setup_reason;

// Parse keyboard_layout string to enum
static fmrb_keymap_layout_t parse_keyboard_layout(const char* layout_str)
{
    if (strcmp(layout_str, "us") == 0) {
        return FMRB_KEYMAP_LAYOUT_US;
    }
    return FMRB_KEYMAP_LAYOUT_JP;  // Default
}

// Parse display_mode string to enum
static fmrb_display_mode_t parse_display_mode(const char* mode_str)
{
    if (strcmp(mode_str, "ntsc_ipc") == 0) {
        return FMRB_DISPLAY_MODE_NTSC_IPC;
    } else if (strcmp(mode_str, "spi_direct") == 0) {
        return FMRB_DISPLAY_MODE_SPI_DIRECT;
    } else if (strcmp(mode_str, "headless") == 0) {
        return FMRB_DISPLAY_MODE_HEADLESS;
    } else if (strcmp(mode_str, "tab5_dsi") == 0) {
        return FMRB_DISPLAY_MODE_TAB5_DSI;
    } else if (strcmp(mode_str, "naryav4_hdmi") == 0) {
        return FMRB_DISPLAY_MODE_NARYAV4_HDMI;
    } else if (strcmp(mode_str, "corep4x_dsi") == 0) {
        return FMRB_DISPLAY_MODE_COREP4X_DSI;
    } else if (strcmp(mode_str, "sdl2") == 0) {
        return FMRB_DISPLAY_MODE_SDL2;
    } else if (strcmp(mode_str, "atom_display") == 0) {
        return FMRB_DISPLAY_MODE_ATOM_DISPLAY;
    }
    return FMRB_DISPLAY_MODE_NTSC_IPC;  // Default
}

// Name for the log line: the enum number alone tells the reader nothing, and an
// unrecognised mode_str silently becomes NTSC_IPC (see above), which is how a
// Modern board came to report NTSC in its boot log.
static const char *display_mode_name(fmrb_display_mode_t mode)
{
    switch (mode) {
    case FMRB_DISPLAY_MODE_NTSC_IPC:   return "ntsc_ipc";
    case FMRB_DISPLAY_MODE_SPI_DIRECT: return "spi_direct";
    case FMRB_DISPLAY_MODE_HEADLESS:   return "headless";
    case FMRB_DISPLAY_MODE_TAB5_DSI:   return "tab5_dsi";
    case FMRB_DISPLAY_MODE_NARYAV4_HDMI: return "naryav4_hdmi";
    case FMRB_DISPLAY_MODE_COREP4X_DSI: return "corep4x_dsi";
    case FMRB_DISPLAY_MODE_SDL2:       return "sdl2";
    case FMRB_DISPLAY_MODE_ATOM_DISPLAY: return "atom_display";
    default:                           return "unknown";
    }
}

// ---- Audio output settings (doc/reference/audio_output.md) ----
//
// Volume step n (1-10) plays at audio_level_min + (max - min) * n / 10 dB;
// step 0 is silence. The range defaults to 0 dB at the top and -50 dB at the
// bottom on every machine but the Tab5 (below) (user decision after hearing +32 dB on the ES8311:
// nothing is boosted above what the source already is), which makes the
// steps 5 dB apart: 7 = -15 dB, 10 = 0 dB. The volume defaults to 7.
// audio_level_min / audio_level_max in system_conf move the range, within
// what each output can do (AUDIO_LEVEL_HW_*).
#define AUDIO_LEVEL_DEFAULT_MIN_X10  (-500)
#define AUDIO_LEVEL_DEFAULT_MAX_X10  0
#if defined(FMRB_HW_NARYAV4)
// ES8311 DAC digital volume: 0x00 = -95.5 dB to 0xFF = +32 dB, 0.5 dB steps.
// Above 0 dB the chip amplifies digitally, so a loud mix clips there.
#define AUDIO_LEVEL_HW_MIN_X10  (-955)
#define AUDIO_LEVEL_HW_MAX_X10  320
#elif defined(FMRB_HW_TAB5)
// ES8388 DAC digital volume: 0x00 = 0 dB to 0xC0 = -96 dB, 0.5 dB steps.
#define AUDIO_LEVEL_HW_MIN_X10  (-960)
#define AUDIO_LEVEL_HW_MAX_X10  0
// The Tab5's own speaker is quiet: by ear, -15 dB (step 7 of the -50 dB
// range) was barely heard and -5 dB was right. Its range starts at
// -16.7 dB instead, so step 7 plays at -5 dB and 10 stays at 0 dB (user
// decision 2026-10-18). At 0 dB a computer's USB port alone may not carry
// the speaker: the board browned out there until it had a second supply.
#undef  AUDIO_LEVEL_DEFAULT_MIN_X10
#define AUDIO_LEVEL_DEFAULT_MIN_X10  (-167)
#else
// A software gain at the last output stage (graphics-audio on Retro and in
// the simulator, audio_p4 in the browser). Unity at the top: a gain above 1
// would only clip. The bottom of the default range, -50 dB, was measured in
// the simulator: a single APU voice peaks at 3072 (about -20 dBFS), so -50 dB
// leaves it about 10 LSB, faint but recognisable; the floor here only stops
// an override from asking for less than a 16-bit sample can carry.
#define AUDIO_LEVEL_HW_MIN_X10  (-960)
#define AUDIO_LEVEL_HW_MAX_X10  0
#endif

static int16_t audio_conf_level_x10(const toml_table_t *conf, const char *key, int16_t dflt)
{
    // Either spelling: "-20.5" is a TOML float, "-20" or "0" an integer.
    double db = dflt / 10.0;
    toml_datum_t d = toml_double_in(conf, key);
    if (d.ok) {
        db = d.u.d;
    } else {
        d = toml_int_in(conf, key);
        if (d.ok) db = (double)d.u.i;
    }
    int32_t x10 = (int32_t)(db * 10.0 + (db < 0 ? -0.5 : 0.5));
    if (x10 < AUDIO_LEVEL_HW_MIN_X10) x10 = AUDIO_LEVEL_HW_MIN_X10;
    if (x10 > AUDIO_LEVEL_HW_MAX_X10) x10 = AUDIO_LEVEL_HW_MAX_X10;
    return (int16_t)x10;
}

static void apply_audio_conf(const toml_table_t *conf)
{
    int16_t min_x10 = audio_conf_level_x10(conf, "audio_level_min", AUDIO_LEVEL_DEFAULT_MIN_X10);
    int16_t max_x10 = audio_conf_level_x10(conf, "audio_level_max", AUDIO_LEVEL_DEFAULT_MAX_X10);
    fmrb_audio_set_level_range(min_x10, max_x10);
    fmrb_audio_level_range(&min_x10, &max_x10);

    int vol = (int)fmrb_toml_get_int(conf, "audio_volume", FMRB_AUDIO_VOLUME_DEFAULT);
    if (vol < 0) vol = 0;
    if (vol > FMRB_AUDIO_VOLUME_MAX) vol = FMRB_AUDIO_VOLUME_MAX;
    fmrb_audio_set_volume_step((uint8_t)vol);
    fmrb_audio_set_muted(fmrb_toml_get_bool(conf, "audio_mute", false));
#if defined(FMRB_PLATFORM_NATIVE)
    // The OS holds the volume and the mute (the ALSA mixer, L6): the internal
    // stage stays at full and open, and system_conf's values are not used.
    int os_step = 0;
    bool os_muted = false;
    if (fmrb_platform_sys_volume_get(&os_step, &os_muted, FMRB_AUDIO_VOLUME_MAX)) {
        fmrb_audio_set_volume_step((uint8_t)FMRB_AUDIO_VOLUME_MAX);
        fmrb_audio_set_muted(false);
        FMRB_LOGI(TAG, "audio: the OS mixer holds the volume (%d/%d%s); internal at full",
                  os_step, FMRB_AUDIO_VOLUME_MAX, os_muted ? ", muted" : "");
    }
#endif
}

fmrb_err_t fmrb_kernel_load_audio_conf(void)
{
    char errbuf[64];
    toml_table_t *conf = fmrb_toml_load_file("/etc/system_conf.toml", errbuf, sizeof(errbuf));
    if (!conf) {
        conf = fmrb_toml_load_file("/etc/system_conf.factory.toml", errbuf, sizeof(errbuf));
    }
    if (!conf) {
        return FMRB_ERR_NOT_FOUND;
    }
    apply_audio_conf(conf);
    toml_free(conf);
    return FMRB_OK;
}

// The button, read at boot for the setup mode: held means low on every one of
// a few samples 10 ms apart (a bounce or a stray pulse is not a press).
// The mini boards (AtomS3R, StickS3) are what the setup mode is for (no
// keyboard to type on): on by default there, so a board whose /etc predates
// the key has it too.
#if defined(FMRB_HW_FAMILY_MINI)
#define SETUP_MODE_DEFAULT     true
#else
#define SETUP_MODE_DEFAULT     false
#endif
#define SETUP_BUTTON_SAMPLES   5
#define SETUP_BUTTON_SAMPLE_MS 10

static bool setup_button_held(void)
{
#if defined(FMRB_PIN_BUTTON_ENTER) && !defined(CONFIG_IDF_TARGET_LINUX)
    const int pin = (int)FMRB_PIN_BUTTON_ENTER;
    if (pin < 0) return false;
    // The board pulls it up (10 kOhm); the internal pull-up only adds to it.
    if (fmrb_hal_gpio_config(pin, FMRB_GPIO_MODE_INPUT, FMRB_GPIO_PULL_UP) != FMRB_OK) {
        return false;
    }
    for (int i = 0; i < SETUP_BUTTON_SAMPLES; i++) {
        if (i > 0) fmrb_task_delay_ms(SETUP_BUTTON_SAMPLE_MS);
        if (fmrb_hal_gpio_get_level(pin) != 0) return false;
    }
    return true;
#else
    return false;
#endif
}

#if defined(FMRB_HW_STACKCHAN)
// This board has no button to hold: its app asks on the screen, and the
// request is kept over the restart in RTC memory (not over a power cycle).
#define SETUP_ASKED_MAGIC 0x53455455u
RTC_NOINIT_ATTR static uint32_t s_setup_asked;

void fmrb_kernel_ask_setup(void)
{
    s_setup_asked = SETUP_ASKED_MAGIC;
}

static bool setup_asked(void)
{
    const bool asked = esp_reset_reason() == ESP_RST_SW && s_setup_asked == SETUP_ASKED_MAGIC;
    s_setup_asked = 0;
    return asked;
}
#else
static bool setup_asked(void)
{
    return false;
}
#endif

static bool __attribute__((unused)) wifi_settings_exist(void)
{
    fmrb_file_info_t info;
    return fmrb_hal_file_stat(FMRB_WIFI_TOML_HOME_PATH, &info) == FMRB_OK ||
           fmrb_hal_file_stat(FMRB_WIFI_TOML_ETC_PATH, &info) == FMRB_OK;
}

// Decided here, before the kernel task starts, so the kernel's Ruby (which
// app to start) and boot's radio step (BLE or WiFi) see the same answer.
static void decide_setup_mode(const toml_table_t *conf)
{
    g_setup_capable = fmrb_toml_get_bool(conf, "setup_mode", SETUP_MODE_DEFAULT);
    g_setup_reason = FMRB_SETUP_NONE;
    const bool asked = setup_asked();
    if (!g_setup_capable) return;
    bool button = setup_button_held();
#if defined(FMRB_HW_STOPWATCH)
    // The StopWatch never starts WiFi, so the absence of WiFi settings is
    // not a reason: only the button is. The other boards keep the rule.
    bool wifi = true;
#else
    bool wifi = wifi_settings_exist();
#endif
    fmrb_setup_reason_t reason = fmrb_setup_mode_reason(true, wifi, button, asked);
    g_setup_reason = (uint8_t)reason;
    if (reason != FMRB_SETUP_NONE) {
        g_system_config.boot_mode = FMRB_BOOT_MODE_SETUP;
        FMRB_LOGI(TAG, "setup mode: %s", fmrb_setup_reason_text(reason));
    } else {
#if defined(FMRB_HW_STOPWATCH)
        FMRB_LOGI(TAG, "setup mode: not entered (WiFi off, button up)");
#else
        FMRB_LOGI(TAG, "setup mode: not entered (WiFi settings present, button up)");
#endif
    }
}

#if defined(FMRB_PLATFORM_NATIVE)
// keyboard_layout = "auto": Linux's layout (native/sys/platform_sys_linux.c).
extern bool native_linux_keyboard_jp(char *how, size_t how_len);

// The native program's machine (fmrb_kernel.h). Native only, so a device's
// internal RAM does not carry it.
static fmrb_native_machine_conf_t g_native_machine = {
    .switcher_mod = FMRB_KEYMAP_MOD_LCTRL,
    .switcher_scancode = 0x2B,   // Tab
    .esc_long_ms = 1000,
};

void fmrb_kernel_set_native_machine(uint16_t screen_w, uint16_t screen_h,
                                    bool keys_desktop, bool esc_long_quits)
{
    g_native_machine.screen_w = screen_w;
    g_native_machine.screen_h = screen_h;
    g_native_machine.keys_desktop = keys_desktop;
    g_native_machine.esc_long_quits = esc_long_quits;
}

void fmrb_kernel_set_native_fullscreen(uint16_t width, uint16_t height)
{
    g_native_machine.fullscreen_w = width;
    g_native_machine.fullscreen_h = height;
}

const fmrb_native_machine_conf_t *fmrb_kernel_native_machine(void)
{
    return &g_native_machine;
}

// keys_switcher_key: "ctrl+tab", "alt+s", "ctrl+shift+f1" ... -- modifiers
// joined to one key name with '+'. The names are the keys' own (HID usages):
// they mean the same key whatever keyboard_layout says.
static const struct { const char *name; uint8_t usage; } k_switcher_keys[] = {
    { "tab", 0x2B }, { "space", 0x2C }, { "enter", 0x28 }, { "backspace", 0x2A },
    { "minus", 0x2D }, { "equal", 0x2E }, { "leftbracket", 0x2F },
    { "rightbracket", 0x30 }, { "backslash", 0x31 }, { "semicolon", 0x33 },
    { "quote", 0x34 }, { "comma", 0x36 }, { "period", 0x37 }, { "slash", 0x38 },
};

static bool parse_switcher_key(const char *spec, uint8_t *mod_out, uint8_t *usage_out)
{
    char buf[48];
    size_t len = strlen(spec);
    if (len == 0 || len >= sizeof(buf)) return false;
    for (size_t i = 0; i <= len; i++) {
        char c = spec[i];
        buf[i] = (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
    }
    uint8_t mod = 0;
    char *part = buf;
    for (;;) {
        char *plus = strchr(part, '+');
        if (plus == NULL) break;
        *plus = '\0';
        if (strcmp(part, "ctrl") == 0) mod |= FMRB_KEYMAP_MOD_LCTRL;
        else if (strcmp(part, "shift") == 0) mod |= FMRB_KEYMAP_MOD_LSHIFT;
        else if (strcmp(part, "alt") == 0) mod |= FMRB_KEYMAP_MOD_LALT;
        else return false;
        part = plus + 1;
    }
    uint8_t usage = 0;
    if (strlen(part) == 1 && part[0] >= 'a' && part[0] <= 'z') {
        usage = (uint8_t)(0x04 + (part[0] - 'a'));
    } else if (strlen(part) == 1 && part[0] >= '1' && part[0] <= '9') {
        usage = (uint8_t)(0x1E + (part[0] - '1'));
    } else if (strcmp(part, "0") == 0) {
        usage = 0x27;
    } else if (part[0] == 'f' && part[1] >= '1' && part[1] <= '9') {
        int n = atoi(part + 1);
        if (n >= 1 && n <= 12) usage = (uint8_t)(0x3A + n - 1);
    } else {
        for (size_t i = 0; i < sizeof(k_switcher_keys) / sizeof(k_switcher_keys[0]); i++) {
            if (strcmp(part, k_switcher_keys[i].name) == 0) {
                usage = k_switcher_keys[i].usage;
                break;
            }
        }
    }
    // A bare letter would take the letter away from every app.
    if (usage == 0 || mod == 0) return false;
    *mod_out = mod;
    *usage_out = usage;
    return true;
}

// The machine's screen over system_conf's, and the keys desktop's settings.
static void apply_native_machine(const toml_table_t *conf)
{
    if (g_native_machine.screen_w > 0 && g_native_machine.screen_h > 0) {
        if (g_system_config.display_width != g_native_machine.screen_w ||
            g_system_config.display_height != g_native_machine.screen_h) {
            FMRB_LOGI(TAG, "Display %ux%u from the machine definition (system_conf says %ux%u)",
                      (unsigned)g_native_machine.screen_w, (unsigned)g_native_machine.screen_h,
                      (unsigned)g_system_config.display_width, (unsigned)g_system_config.display_height);
        }
        g_system_config.display_width = g_native_machine.screen_w;
        g_system_config.display_height = g_native_machine.screen_h;
        g_system_config.display_margin_x = 0;
        g_system_config.display_margin_y = 0;
    }
    if (!g_native_machine.keys_desktop) return;
    const char *spec = fmrb_toml_get_string(conf, "keys_switcher_key", NULL);
    if (spec) {
        uint8_t mod = 0, usage = 0;
        if (parse_switcher_key(spec, &mod, &usage)) {
            g_native_machine.switcher_mod = mod;
            g_native_machine.switcher_scancode = usage;
        } else {
            FMRB_LOGW(TAG, "keys_switcher_key \"%s\" is not modifier+key; using ctrl+tab", spec);
        }
        fmrb_sys_free((void *)spec);
    }
    int ms = (int)fmrb_toml_get_int(conf, "keys_esc_long_ms", g_native_machine.esc_long_ms);
    if (ms < 300) ms = 300;
    if (ms > 5000) ms = 5000;
    g_native_machine.esc_long_ms = (uint16_t)ms;
    FMRB_LOGI(TAG, "Keys desktop: switcher key mod=0x%02x usage=0x%02x, Esc long %d ms%s",
              g_native_machine.switcher_mod, g_native_machine.switcher_scancode, ms,
              g_native_machine.esc_long_quits ? " (ends the program on the desktop)" : "");
}
#endif

// uart_log: what goes out on the serial line. The log buffer the log viewer
// reads takes its lines whatever the level here (fmrb_log.c). Without a UART
// driver each line spins until it is sent, and outside development nothing is
// connected, so "auto" (also a missing key: an update keeps the board's file)
// keeps a release firmware to warnings and errors. Applied once the
// configuration is read: the lines before it always go out.
static void apply_uart_log(toml_table_t *conf)
{
    char *mode = (char *)fmrb_toml_get_string(conf, "uart_log", NULL);
#if defined(FMRB_SERIAL_FS) && !defined(FMRB_DEV_REMOTE_CTL)
    bool warn_only = true;    // a release firmware on a board
#else
    bool warn_only = false;
#endif
    if (mode && strcmp(mode, "warn") == 0) {
        warn_only = true;
    } else if (mode && strcmp(mode, "all") == 0) {
        warn_only = false;
    } else if (mode && strcmp(mode, "auto") != 0) {
        FMRB_LOGW(TAG, "uart_log = \"%s\" is not all, warn or auto; using auto", mode);
    }
    if (mode) fmrb_sys_free(mode);
    if (warn_only) {
        FMRB_LOGI(TAG, "UART log: warnings and errors only from here (uart_log)");
        fmrb_log_level_set("*", FMRB_LOG_WARN);
    }
}

static bool read_system_config(void)
{
    const char *config_path = "/etc/system_conf.toml";
    const char *factory_path = "/etc/system_conf.factory.toml";

    FMRB_LOGI(TAG, "Loading system configuration from %s", config_path);

    // Load TOML file using helper function
    char errbuf[200];
    toml_table_t *conf = fmrb_toml_load_file(config_path, errbuf, sizeof(errbuf));

    if (!conf) {
        // Booting without a config leaves the machine unusable -- no desktop,
        // no radio, so no way in except USB. The live file can legitimately be
        // damaged (the desktop rewrites it, and power can go at any moment), so
        // fall back to the factory copy the firmware ships instead of refusing
        // to start. It is written once at build time and never at runtime.
        FMRB_LOGE(TAG, "Config load failed: %s", errbuf);
        FMRB_LOGW(TAG, "Falling back to factory settings (%s)", factory_path);
        conf = fmrb_toml_load_file(factory_path, errbuf, sizeof(errbuf));
        if (!conf) {
            FMRB_LOGE(TAG, "Factory config load failed too: %s", errbuf);
            return false;
        }
    }

    // Read system_name
    const char* system_name = fmrb_toml_get_string(conf, "system_name", g_system_config.system_name);
    if (system_name != g_system_config.system_name) {
        strncpy(g_system_config.system_name, system_name, sizeof(g_system_config.system_name) - 1);
        g_system_config.system_name[sizeof(g_system_config.system_name) - 1] = '\0';
        fmrb_sys_free((void*)system_name);
    }

    // Read display dimensions and margin
    g_system_config.display_width = (uint16_t)fmrb_toml_get_int(conf, "display_width",
                                                                 g_system_config.display_width);
    g_system_config.display_height = (uint16_t)fmrb_toml_get_int(conf, "display_height",
                                                                  g_system_config.display_height);
    g_system_config.display_margin_x = (uint8_t)fmrb_toml_get_int(conf, "display_margin_x",
                                                                    g_system_config.display_margin_x);
    g_system_config.display_margin_y = (uint8_t)fmrb_toml_get_int(conf, "display_margin_y",
                                                                    g_system_config.display_margin_y);
#if defined(FMRB_MODERN_RESOLUTIONS)
    // Modern is one of a few resolutions (Config's Resolution row writes the
    // two keys; fmrb_kernel_modern_resolution says which this machine has).
    // Anything else -- a hand-edited file, a size from another machine --
    // would come up at a size nothing was made for: the default one instead,
    // and the file as it is.
    if (!fmrb_kernel_modern_resolution(g_system_config.display_width,
                                       g_system_config.display_height)) {
        FMRB_LOGW(TAG, "display %ux%u is not a Modern resolution of this machine; using %dx%d",
                  (unsigned)g_system_config.display_width, (unsigned)g_system_config.display_height,
                  FMRB_MODERN_DEFAULT_W, FMRB_MODERN_DEFAULT_H);
        g_system_config.display_width = FMRB_MODERN_DEFAULT_W;
        g_system_config.display_height = FMRB_MODERN_DEFAULT_H;
    }
#endif

#if defined(FMRB_PLATFORM_NATIVE)
    apply_native_machine(conf);
#endif

    // Read default user app window size
    g_system_config.default_user_app_width = (uint16_t)fmrb_toml_get_int(conf, "default_user_app_width",
                                                                          g_system_config.default_user_app_width);
    g_system_config.default_user_app_height = (uint16_t)fmrb_toml_get_int(conf, "default_user_app_height",
                                                                           g_system_config.default_user_app_height);

    // Read display mode
    const char* display_mode_str = fmrb_toml_get_string(conf, "display_mode", "ntsc_ipc");
    g_system_config.display_mode = parse_display_mode(display_mode_str);
    if (display_mode_str != NULL && strcmp(display_mode_str, "ntsc_ipc") != 0) {
        fmrb_sys_free((void*)display_mode_str);
    }

    // How many app slots this machine will hand out. FMRB_MAX_APPS is the
    // static ceiling (every per-app array is sized by it); this is the policy
    // below it, so a build with room for many apps can still be run with few.
    // Out-of-range values are clamped rather than refused: a config that asks
    // for more than the firmware has is a setting to correct, not a reason to
    // refuse to boot.
    int max_apps = fmrb_toml_get_int(conf, "max_apps", g_system_config.max_apps);
    if (max_apps > FMRB_MAX_APPS) {
        FMRB_LOGW(TAG, "max_apps=%d exceeds the build ceiling %d; clamped",
                  max_apps, FMRB_MAX_APPS);
        max_apps = FMRB_MAX_APPS;
    }
    if (max_apps < PROC_ID_USER_APP0 + 1) {
        FMRB_LOGW(TAG, "max_apps=%d leaves no user app slot; raised to %d",
                  max_apps, PROC_ID_USER_APP0 + 1);
        max_apps = PROC_ID_USER_APP0 + 1;
    }
    g_system_config.max_apps = (uint8_t)max_apps;

    g_system_config.uart_stats = fmrb_toml_get_bool(conf, "uart_stats", g_system_config.uart_stats);
    fmrb_uart_stats_set(g_system_config.uart_stats);

    // Draw only what changed (true), or the whole frame every time. The host
    // task tells the display side when it is false. Not in Config.
    g_system_config.partial_present = fmrb_toml_get_bool(conf, "partial_present", g_system_config.partial_present);

    // BLE boot policy: true (default) keeps today's behavior; false leaves the
    // ~75 KB of internal RAM unclaimed until the desktop menu starts BLE by
    // hand (doc/reference/internal_ram_budget.md, D axis).
    g_system_config.ble_auto_start = fmrb_toml_get_bool(conf, "ble_auto_start", g_system_config.ble_auto_start);

    // WiFi boot policy: default OFF on every target. Turning it on also needs
    // credentials in /etc/wifi.toml. On retro (S3) WiFi and BLE are mutually
    // exclusive; boot resolves a both-on misconfiguration in favor of BLE.
    g_system_config.wifi_auto_start = fmrb_toml_get_bool(conf, "wifi_auto_start", g_system_config.wifi_auto_start);

    // WiFi power save (doc/wifi_latency): on, the radio sleeps between the
    // access point's beacons and what is sent to the board waits up to about
    // 100 ms. Changed live by Config.
    g_system_config.wifi_power_save = fmrb_toml_get_bool(conf, "wifi_power_save", g_system_config.wifi_power_save);

    // Single-app boot (doc/headless_s3/plan.md): boot_mode = "app" runs
    // startup_app alone instead of the desktop, and starts it again up to
    // startup_app_retries times when it dies. Anything but "app" is the
    // desktop, as before the key existed.
    {
        const char *mode = fmrb_toml_get_string(conf, "boot_mode", NULL);
        if (mode) {
            g_system_config.boot_mode = (strcmp(mode, "app") == 0)
                ? FMRB_BOOT_MODE_APP : FMRB_BOOT_MODE_DESKTOP;
            if (strcmp(mode, "app") != 0 && strcmp(mode, "desktop") != 0) {
                FMRB_LOGW(TAG, "boot_mode \"%s\" unknown, using desktop", mode);
            }
            fmrb_sys_free((void *)mode);
        }
        int retries = (int)fmrb_toml_get_int(conf, "startup_app_retries",
                                             g_system_config.startup_app_retries);
        if (retries < 0) retries = 0;
        if (retries > 100) retries = 100;
        g_system_config.startup_app_retries = (uint8_t)retries;
        const char *app = fmrb_toml_get_string(conf, "startup_app", NULL);
        if (app) {
            strncpy(g_startup_app, app, sizeof(g_startup_app) - 1);
            g_startup_app[sizeof(g_startup_app) - 1] = '\0';
            fmrb_sys_free((void *)app);
        }
#ifdef FMRB_NO_DESKTOP
        // A build without the desktop (FMRB_DESKTOP=0, the Mini boards) has
        // only the one-app boot: "desktop" (or no boot_mode) runs startup_app
        // alone, and an empty startup_app stops on the screen that says why
        // (the kernel's single-app boot), never on a desktop that is not there.
        if (g_system_config.boot_mode == FMRB_BOOT_MODE_DESKTOP) {
            FMRB_LOGW(TAG, "boot_mode desktop: the desktop is not in this build "
                           "(FMRB_DESKTOP=0); starting startup_app alone");
            g_system_config.boot_mode = FMRB_BOOT_MODE_APP;
        }
#endif
        if (g_system_config.boot_mode == FMRB_BOOT_MODE_APP) {
            FMRB_LOGI(TAG, "Boot mode: app (%s, %d retries)",
                      g_startup_app[0] ? g_startup_app : "<none>", retries);
        }
        // After boot_mode: the setup mode replaces whichever it was.
        decide_setup_mode(conf);
    }

    // Mute and volume (doc/reference/audio_output.md). Read here, before the host task
    // starts and long before the desktop's boot jingle; the host task hands
    // them to the audio side as soon as the link is up.
    apply_audio_conf(conf);

    // Read mouse sensitivity
    g_system_config.mouse_scale_x = fmrb_toml_get_double(conf, "mouse_scale_x", g_system_config.mouse_scale_x);
    g_system_config.mouse_scale_y = fmrb_toml_get_double(conf, "mouse_scale_y", g_system_config.mouse_scale_y);
    // Internal RAM floor for app spawning (app_internal_ram_available). The
    // built-in 30 KB is what keeps the drivers and the network stack able to
    // allocate; this key exists to adjust it per machine without a rebuild.
    // 0 is allowed and means "no floor" -- an experiment setting, not a
    // recommendation. Clamped so a typo in bytes-instead-of-KB cannot make
    // every spawn impossible.
    {
        int margin = (int)fmrb_toml_get_int(conf, "app_spawn_margin_kb",
                                            g_system_config.app_spawn_margin_kb);
        if (margin < 0) margin = 0;
        if (margin > 200) {
            FMRB_LOGW(TAG, "app_spawn_margin_kb=%d clamped to 200 (the key is in KB)", margin);
            margin = 200;
        }
        g_system_config.app_spawn_margin_kb = (uint16_t)margin;
    }

    {
        int wl = (int)fmrb_toml_get_int(conf, "wheel_lines", g_system_config.wheel_lines);
        if (wl < 1) wl = 1;
        if (wl > 20) wl = 20;
        g_system_config.wheel_lines = (uint8_t)wl;
        fmrb_wheel_lines_set(g_system_config.wheel_lines);
    }

    // Read timezone and apply
    const char *tz = fmrb_toml_get_string(conf, "timezone", NULL);
    if (tz) {
        setenv("TZ", tz, 1);
        tzset();
        FMRB_LOGI(TAG, "Timezone set to: %s", tz);
        fmrb_sys_free((void *)tz);
    } else {
        FMRB_LOGW(TAG, "Timezone not configured, logs will use UTC");
    }

    // Read UI language ("ja" / "en"); used by FmrbI18n in launcher and prebuilt apps
    const char *language_str = fmrb_toml_get_string(conf, "language", NULL);
    if (language_str) {
        strncpy(g_system_config.language, language_str, sizeof(g_system_config.language) - 1);
        g_system_config.language[sizeof(g_system_config.language) - 1] = '\0';
        FMRB_LOGI(TAG, "Language set to: %s", g_system_config.language);
        fmrb_sys_free((void *)language_str);
    } else {
        FMRB_LOGI(TAG, "Language not configured, using default: %s", g_system_config.language);
    }

    // Read keyboard layout and apply
    const char *kbd_layout_str = fmrb_toml_get_string(conf, "keyboard_layout", NULL);
#if defined(FMRB_PLATFORM_NATIVE)
    // "auto" (the native program's default, doc/linux_native L9d): the
    // layout Linux is set to, unless the user chose one in Config.
    if (kbd_layout_str && strcmp(kbd_layout_str, "auto") == 0) {
        char how[256];
        bool jp = native_linux_keyboard_jp(how, sizeof(how));
        fmrb_keymap_set_layout(jp ? FMRB_KEYMAP_LAYOUT_JP : FMRB_KEYMAP_LAYOUT_US);
        FMRB_LOGI(TAG, "Keyboard layout: auto -> %s (Linux's: %s)", jp ? "jp" : "us", how);
        fmrb_sys_free((void *)kbd_layout_str);
        kbd_layout_str = NULL;
    } else
#endif
    if (kbd_layout_str) {
        fmrb_keymap_layout_t layout = parse_keyboard_layout(kbd_layout_str);
        fmrb_keymap_set_layout(layout);
        FMRB_LOGI(TAG, "Keyboard layout set to: %s", kbd_layout_str);
        fmrb_sys_free((void *)kbd_layout_str);
    } else {
        FMRB_LOGI(TAG, "Keyboard layout not configured, using default (JP)");
    }

    // Kanji conversion (doc/kanji_input): where the dictionary is, and
    // whether to use it. On by default; it engages only when the file is
    // there, so a machine without an SD card or a dictionary types kana as
    // before. kanji_convert = false turns it off with the file in place.
    {
        const char *dict = fmrb_toml_get_string(conf, "kanji_dict", NULL);
        fmrb_kanji_lookup_configure(dict, fmrb_toml_get_bool(conf, "kanji_convert", true));
        if (dict) fmrb_sys_free((void *)dict);
    }

    // Log loaded configuration
    FMRB_LOGI(TAG, "System Name: %s", g_system_config.system_name);
    FMRB_LOGI(TAG, "Display: %dx%d", g_system_config.display_width, g_system_config.display_height);
    FMRB_LOGI(TAG, "Default User App Window: %dx%d",
              g_system_config.default_user_app_width, g_system_config.default_user_app_height);
    FMRB_LOGI(TAG, "Display Mode: %s (%d)",
              display_mode_name(g_system_config.display_mode),
              g_system_config.display_mode);
    FMRB_LOGI(TAG, "Max Apps: %d (build ceiling %d)",
              g_system_config.max_apps, FMRB_MAX_APPS);
    FMRB_LOGI(TAG, "App spawn margin: %u KB", (unsigned)g_system_config.app_spawn_margin_kb);
    FMRB_LOGI(TAG, "UART stats: %s", g_system_config.uart_stats ? "on" : "off");
    FMRB_LOGI(TAG, "Mouse Scale: x=%.2f, y=%.2f, wheel=%d rows",
              g_system_config.mouse_scale_x, g_system_config.mouse_scale_y,
              (int)g_system_config.wheel_lines);

    // Read [theme] section
    toml_table_t *theme_tab = toml_table_in(conf, "theme");
    if (theme_tab) {
        fmrb_theme_t theme = *fmrb_theme_get();  // Start from defaults
        theme.desktop_bg  = (uint8_t)fmrb_toml_get_int(theme_tab, "desktop_bg",  theme.desktop_bg);
        theme.menu_bg     = (uint8_t)fmrb_toml_get_int(theme_tab, "menu_bg",     theme.menu_bg);
        theme.window_bg   = (uint8_t)fmrb_toml_get_int(theme_tab, "window_bg",   theme.window_bg);
        theme.text        = (uint8_t)fmrb_toml_get_int(theme_tab, "text",        theme.text);
        theme.text_light  = (uint8_t)fmrb_toml_get_int(theme_tab, "text_light",  theme.text_light);
        theme.highlight   = (uint8_t)fmrb_toml_get_int(theme_tab, "highlight",   theme.highlight);
        theme.border      = (uint8_t)fmrb_toml_get_int(theme_tab, "border",      theme.border);
        theme.button      = (uint8_t)fmrb_toml_get_int(theme_tab, "button",      theme.button);
        theme.dir_color   = (uint8_t)fmrb_toml_get_int(theme_tab, "dir_color",   theme.dir_color);
        fmrb_theme_set(&theme);
        FMRB_LOGI(TAG, "Theme loaded from config");
    }

    // Dump full configuration for debugging
    FMRB_LOGI(TAG, "Full configuration:");
    dump_toml_table(conf, 0);

    FMRB_LOGI(TAG, "System configuration loaded successfully");
    apply_uart_log(conf);
    toml_free(conf);
    return true;
}


// Rewrite one top-level `key = value` line of system_conf.toml, in
// place, keeping every other line (comments, sections) as it was. A key that
// is not there yet goes in just before the first [section] header, where
// top-level keys must be. Written beside the file and renamed over it, as the
// desktop's Config dialog does: a reset between truncate and write must not
// cost the whole config.
fmrb_err_t fmrb_kernel_save_conf_value(const char *key, const char *value)
{
    static const char *path = "/etc/system_conf.toml";
    static const char *tmp_path = "/etc/system_conf.toml.tmp";
    if (!key || !key[0] || !value || !value[0]) {
        return FMRB_ERR_INVALID_PARAM;
    }

    fmrb_file_info_t info;
    if (fmrb_hal_file_stat(path, &info) != FMRB_OK || info.size == 0) {
        return FMRB_ERR_NOT_FOUND;
    }
    size_t in_len = info.size;
    size_t key_len = strlen(key);
    // Room for the file plus one new line ("key = value\n").
    size_t out_cap = in_len + key_len + strlen(value) + 8;
    char *in = (char *)fmrb_sys_malloc(in_len + 1);
    char *out = (char *)fmrb_sys_malloc(out_cap);
    if (!in || !out) {
        fmrb_sys_free(in);
        fmrb_sys_free(out);
        return FMRB_ERR_NO_MEMORY;
    }

    fmrb_err_t ret = FMRB_ERR_FAILED;
    fmrb_file_t f;
    size_t got = 0;
    if (fmrb_hal_file_open(path, FMRB_O_RDONLY, &f) != FMRB_OK) {
        goto done;
    }
    fmrb_err_t rret = fmrb_hal_file_read(f, in, in_len, &got);
    fmrb_hal_file_close(f);
    if (rret != FMRB_OK) {
        goto done;
    }
    in_len = got;
    in[in_len] = '\0';

    char line[64];
    int line_len = fmrb_snprintf(line, sizeof(line), "%s = %s", key, value);
    if (line_len <= 0 || line_len >= (int)sizeof(line)) {
        ret = FMRB_ERR_INVALID_PARAM;
        goto done;
    }

    size_t o = 0;
    bool written = false;
    bool in_section = false;
    size_t pos = 0;
    while (pos < in_len) {
        size_t end = pos;
        while (end < in_len && in[end] != '\n') end++;
        const char *ln = in + pos;
        size_t len = end - pos;
        bool has_nl = end < in_len;

        size_t i = 0;
        while (i < len && (ln[i] == ' ' || ln[i] == '\t')) i++;
        bool header = (i < len && ln[i] == '[');

        if (header && !in_section && !written) {
            memcpy(out + o, line, (size_t)line_len);
            o += (size_t)line_len;
            out[o++] = '\n';
            written = true;
        }
        if (header) {
            in_section = true;
        }

        bool replace = false;
        if (!in_section && !written && len - i >= key_len &&
            memcmp(ln + i, key, key_len) == 0) {
            size_t j = i + key_len;
            while (j < len && (ln[j] == ' ' || ln[j] == '\t')) j++;
            replace = (j < len && ln[j] == '=');
        }
        if (replace) {
            memcpy(out + o, line, (size_t)line_len);
            o += (size_t)line_len;
            written = true;
        } else {
            memcpy(out + o, ln, len);
            o += len;
        }
        if (has_nl) {
            out[o++] = '\n';
        }
        pos = has_nl ? end + 1 : end;
    }
    if (!written) {
        if (o > 0 && out[o - 1] != '\n') out[o++] = '\n';
        memcpy(out + o, line, (size_t)line_len);
        o += (size_t)line_len;
        out[o++] = '\n';
    }

    if (fmrb_hal_file_open(tmp_path, FMRB_O_WRONLY | FMRB_O_CREAT | FMRB_O_TRUNC, &f) != FMRB_OK) {
        goto done;
    }
    size_t put = 0;
    fmrb_err_t wret = fmrb_hal_file_write(f, out, o, &put);
    fmrb_hal_file_close(f);
    if (wret != FMRB_OK || put != o) {
        fmrb_hal_file_remove(tmp_path);
        goto done;
    }
    if (fmrb_hal_file_rename(tmp_path, path) != FMRB_OK) {
        fmrb_hal_file_remove(tmp_path);
        goto done;
    }
    FMRB_LOGI(TAG, "system_conf: %s", line);
    ret = FMRB_OK;

done:
    fmrb_sys_free(in);
    fmrb_sys_free(out);
    return ret;
}

// Send file command to host_task and wait for completion
static fmrb_err_t send_file_cmd(file_cmd_t *cmd, file_cmd_result_t *result, uint32_t timeout_ms)
{
    fmrb_err_t ret = fmrb_file_cmd_sync(cmd, result, timeout_ms);
    if (ret != FMRB_OK) return ret;
    return (result->result == 0) ? FMRB_OK : FMRB_ERR_FAILED;
}

// Calculate CRC32 of a local file
static uint32_t calc_file_crc32(const char *path, uint32_t *out_size)
{
    fmrb_file_t fh;
    uint32_t crc = 0;
    uint32_t total = 0;

    if (fmrb_hal_file_open(path, FMRB_O_RDONLY, &fh) != FMRB_OK) {
        if (out_size) *out_size = 0;
        return 0;
    }

    uint8_t buf[256];
    size_t bytes_read;
    while (fmrb_hal_file_read(fh, buf, sizeof(buf), &bytes_read) == FMRB_OK && bytes_read > 0) {
        crc = fmrb_link_crc32_update(crc, buf, bytes_read);
        total += bytes_read;
    }

    fmrb_hal_file_close(fh);
    if (out_size) *out_size = total;
    return crc;
}

// Serializes fmrb_kernel_sync_file. The boot-time [[sync_files]] pass runs on
// the kernel task and apps reach the same function through FmrbGfx#sync_file,
// so this keeps the large read buffer from being allocated by several tasks at
// once. Syncing is rare and slow, so a plain mutex is enough.
static fmrb_semaphore_t g_sync_file_mutex = NULL;

static bool init_file_sync(void)
{
    g_sync_file_mutex = fmrb_semaphore_create_mutex();
    if (!g_sync_file_mutex) {
        FMRB_LOGE(TAG, "Failed to create file sync mutex");
        return false;
    }
    return true;
}

// Body of fmrb_kernel_sync_file, called with g_sync_file_mutex held.
static fmrb_err_t sync_file_locked(const char *src, const char *dest)
{
    // Calculate local file CRC32 and size
    // fmrb_hal_file_open's build_path handles platform-specific prefix
    uint32_t local_size = 0;
    uint32_t local_crc = calc_file_crc32(src, &local_size);
    if (local_size == 0) {
        FMRB_LOGW(TAG, "File sync: source %s not found or empty", src);
        return FMRB_ERR_FAILED;
    }

    // Strip /flash/ prefix: WROVER's build_full_path prepends it
    const char *rel_dest = dest;
    if (strncmp(rel_dest, "/flash/", 7) == 0) {
        rel_dest += 7;
    } else if (rel_dest[0] == '/') {
        rel_dest += 1;
    }

    file_cmd_result_t result;

    // Query remote file status
    file_cmd_t cmd = {0};
    cmd.cmd_type = FILE_CMD_STATUS;
    cmd.path_len = (uint16_t)strlen(rel_dest);
    memcpy(cmd.path, rel_dest, cmd.path_len);

    fmrb_err_t ret = send_file_cmd(&cmd, &result, 5000);
    if (ret == FMRB_OK &&
        result.data.status.exists &&
        result.data.status.file_size == local_size &&
        result.data.status.checksum == local_crc) {
        FMRB_LOGI(TAG, "File sync: %s up-to-date (size=%lu, crc=0x%08lx)",
                   rel_dest, (unsigned long)local_size, (unsigned long)local_crc);
        return FMRB_OK;
    }

    // Transfer needed
    FMRB_LOGI(TAG, "File sync: transferring %s -> %s (%lu bytes)",
               src, rel_dest, (unsigned long)local_size);

    // Read entire file into memory
    uint8_t *file_data = (uint8_t *)fmrb_sys_malloc(local_size);
    if (!file_data) {
        FMRB_LOGE(TAG, "File sync: malloc failed for %lu bytes",
                   (unsigned long)local_size);
        return FMRB_ERR_NO_MEMORY;
    }

    fmrb_file_t fh;
    if (fmrb_hal_file_open(src, FMRB_O_RDONLY, &fh) != FMRB_OK) {
        fmrb_sys_free(file_data);
        return FMRB_ERR_FAILED;
    }
    size_t bytes_read;
    size_t offset = 0;
    while (fmrb_hal_file_read(fh, file_data + offset, 512, &bytes_read) == FMRB_OK && bytes_read > 0) {
        offset += bytes_read;
    }
    fmrb_hal_file_close(fh);

    // Send transfer command (host_task will chunk and send to WROVER)
    memset(&cmd, 0, sizeof(cmd));
    cmd.cmd_type = FILE_CMD_TRANSFER;
    cmd.path_len = (uint16_t)strlen(rel_dest);
    memcpy(cmd.path, rel_dest, cmd.path_len);
    cmd.params.transfer.data = file_data;  // Ownership transfers to host_task
    cmd.params.transfer.data_len = local_size;

    ret = send_file_cmd(&cmd, &result, 30000);  // 30s timeout for large files
    if (ret == FMRB_OK) {
        FMRB_LOGI(TAG, "File sync: transfer complete");
    } else {
        FMRB_LOGE(TAG, "File sync: transfer failed: %d", ret);
    }
    return ret;
}

/**
 * Public API: bring one file on the graphics side up to date.
 *
 * Skips the transfer when the remote copy already has the same size and
 * CRC32, which is what makes it safe to call on every boot and every app
 * start. Callers should use this rather than checking existence themselves:
 * an existence check leaves an edited asset stale forever.
 */
fmrb_err_t fmrb_kernel_sync_file(const char *src, const char *dest)
{
    if (!src || !dest) {
        return FMRB_ERR_INVALID_PARAM;
    }
    if (!g_sync_file_mutex) {
        return FMRB_ERR_INVALID_STATE;
    }

    if (fmrb_semaphore_take(g_sync_file_mutex, FMRB_TICK_MAX) != FMRB_PASS) {
        return FMRB_ERR_TIMEOUT;
    }
    fmrb_err_t ret = sync_file_locked(src, dest);
    fmrb_semaphore_give(g_sync_file_mutex);
    return ret;
}

// Public API: Get sync_files entries from system_conf.toml
int fmrb_kernel_get_sync_files(fmrb_sync_file_entry_t *entries, int max_entries)
{
    if (!entries || max_entries <= 0) {
        return 0;
    }

    const char *config_path = "/etc/system_conf.toml";
    char errbuf[200];

    toml_table_t *conf = fmrb_toml_load_file(config_path, errbuf, sizeof(errbuf));
    if (!conf) {
        return 0;
    }

    toml_array_t *sync_arr = toml_array_in(conf, "sync_files");
    if (!sync_arr) {
        toml_free(conf);
        return 0;
    }

    int n = toml_array_nelem(sync_arr);
    int count = 0;

    for (int i = 0; i < n && count < max_entries; i++) {
        const toml_table_t *entry = toml_table_at(sync_arr, i);
        if (!entry) continue;

        const char *src = fmrb_toml_get_string(entry, "src", NULL);
        const char *dest = fmrb_toml_get_string(entry, "dest", NULL);
        if (!src || !dest) continue;

        strncpy(entries[count].src, src, sizeof(entries[count].src) - 1);
        entries[count].src[sizeof(entries[count].src) - 1] = '\0';
        strncpy(entries[count].dest, dest, sizeof(entries[count].dest) - 1);
        entries[count].dest[sizeof(entries[count].dest) - 1] = '\0';
        count++;
    }

    toml_free(conf);
    return count;
}

// Helper: extract key-value pairs from a TOML table into fmrb_config_table_t
static void extract_table_kv(const toml_table_t *tab, fmrb_config_table_t *out)
{
    out->count = 0;
    const char *key;
    for (int i = 0; (key = toml_key_in(tab, i)) && out->count < FMRB_CONFIG_MAX_ENTRIES; i++) {
        fmrb_config_kv_t *kv = &out->kv[out->count];
        strncpy(kv->key, key, FMRB_CONFIG_KEY_MAX - 1);
        kv->key[FMRB_CONFIG_KEY_MAX - 1] = '\0';

        // Try string first, then int, then bool, then double
        toml_datum_t vs = toml_string_in(tab, key);
        if (vs.ok) {
            strncpy(kv->value, vs.u.s, FMRB_CONFIG_VAL_MAX - 1);
            kv->value[FMRB_CONFIG_VAL_MAX - 1] = '\0';
            fmrb_sys_free(vs.u.s);
            out->count++;
            continue;
        }
        toml_datum_t vi = toml_int_in(tab, key);
        if (vi.ok) {
            fmrb_snprintf(kv->value, FMRB_CONFIG_VAL_MAX, "%lld", (long long)vi.u.i);
            out->count++;
            continue;
        }
        toml_datum_t vb = toml_bool_in(tab, key);
        if (vb.ok) {
            strncpy(kv->value, vb.u.b ? "true" : "false", FMRB_CONFIG_VAL_MAX - 1);
            out->count++;
            continue;
        }
        toml_datum_t vd = toml_double_in(tab, key);
        if (vd.ok) {
            snprintf(kv->value, FMRB_CONFIG_VAL_MAX, "%g", vd.u.d);
            out->count++;
            continue;
        }
        // Skip nested tables/arrays (not supported in flat kv output)
    }
}

int fmrb_kernel_get_config_section(const char *section,
                                   fmrb_config_table_t *tables_out,
                                   int max_tables)
{
    if (!section || !tables_out || max_tables <= 0) {
        return 0;
    }

    const char *config_path = "/etc/system_conf.toml";
    char errbuf[200];
    toml_table_t *conf = fmrb_toml_load_file(config_path, errbuf, sizeof(errbuf));
    if (!conf) {
        return 0;
    }

    int result = 0;

    // Try as array-of-tables first ([[section]])
    toml_array_t *arr = toml_array_in(conf, section);
    if (arr) {
        int n = toml_array_nelem(arr);
        for (int i = 0; i < n && result < max_tables; i++) {
            const toml_table_t *entry = toml_table_at(arr, i);
            if (entry) {
                extract_table_kv(entry, &tables_out[result]);
                result++;
            }
        }
        toml_free(conf);
        return result;
    }

    // Try as single table ([section])
    toml_table_t *tab = toml_table_in(conf, section);
    if (tab) {
        extract_table_kv(tab, &tables_out[0]);
        result = 1;
    }

    toml_free(conf);
    return result;
}

/**
 * Initialize HAL layer and subsystems
 */
static bool init_hal(void)
{
    // Initialize HAL layer
    fmrb_err_t ret = fmrb_hal_init();
    if (ret != FMRB_OK) {
        FMRB_LOGE(TAG, "Failed to initialize HAL: %d", ret);
        return false;
    }
    FMRB_LOGI(TAG, "HAL initialized successfully");

    // Initialize message queue registry
    ret = fmrb_msg_init();
    if (ret != FMRB_OK) {
        FMRB_LOGE(TAG, "Failed to initialize message queue: %d", ret);
        return false;
    }
    FMRB_LOGI(TAG, "Message queue initialized");

    // Initialize transport (singleton)
    fmrb_transport_config_t transport_config = {
        .timeout_ms = 1000, //default timeout for sync messages (can be overridden per message)
        .enable_retransmit = true,
        .max_retries = 3,
        .window_size = 8
    };

    ret = fmrb_transport_init(&transport_config);
    if (ret != FMRB_OK) {
        FMRB_LOGE(TAG, "Failed to initialize Transport");
        return false;
    }

    // Note: Version check moved to host_task_init() after host_task starts

    return true;
}

/**
 * Start the kernel task
 */
#ifdef FMRB_KERNEL_ENGINE_SPINEL
/* Spinel engine (Phase 2 T2-5): the kernel VM is the Spinel-compiled combined
   kernel program (main/ruby/spinel/, generated by rake spinel:gen).
   It is spawned through the normal app path as a NATIVE task so it gets the
   same PROC_ID_KERNEL context, message queue and lifecycle the mruby kernel
   does. The program is a Spinel ext program with no entries: its init,
   Init_fmrb_kernel(), runs the Ruby top level (FmrbKernelImpl.new.start ->
   main_loop); the "main_loop started" boot marker awaited by
   tools/dev_run_check.sh is emitted from Ruby (fmrb_kernel.rb). The instance
   lives on POOL_ID_KERNEL (fmrb_app_run_spinel_vm). */
extern void Init_fmrb_kernel(void);

static void spinel_kernel_native(void *arg)
{
    fmrb_app_run_spinel_vm((fmrb_app_task_context_t *)arg, Init_fmrb_kernel, NULL);
}
#endif /* FMRB_KERNEL_ENGINE_SPINEL */

fmrb_err_t fmrb_kernel_start(void)
{
    FMRB_LOGI(TAG, "Starting Family mruby OS Kernel...");

    // Initialize app context management (first time only)
    static bool context_initialized = false;
    if (context_initialized) {
        return FMRB_ERR_INVALID_STATE;
    }

    if(!read_system_config()){
        return FMRB_ERR_FAILED;
    }
    fmrb_mem_log_boot_snapshot("system_config");
    if(!init_hal()){
        return FMRB_ERR_FAILED;
    }
    fmrb_mem_log_boot_snapshot("hal");
    if(!init_hid_routing()){
        return FMRB_ERR_FAILED;
    }
    if(!init_file_sync()){
        return FMRB_ERR_FAILED;
    }
    if (fmrb_clipboard_init() != FMRB_OK) {
        return FMRB_ERR_FAILED;
    }
    fmrb_mem_log_boot_snapshot("file_sync");
    if(!fmrb_app_init()){
        return FMRB_ERR_FAILED;
    }
    fmrb_mem_log_boot_snapshot("app_init");

    // MicroPython guest VM. Only the single-instance lock is set up here; the
    // runtime itself comes up per app. A Mini board's build has none
    // (FMRB_OTHER_LANGS=0).
#ifndef FMRB_NO_OTHER_LANGS
    if (fmrb_mp_init() != FMRB_OK) {
        return FMRB_ERR_FAILED;
    }
    fmrb_mem_log_boot_snapshot("mp_init");
#endif

    // Create host task
    int32_t result = fmrb_host_task_init();
    if (result < 0) {
        FMRB_LOGE(TAG, "Failed to start host task");
        return FMRB_ERR_FAILED;
    }

    int cnt = 0;
    while(!fmrb_host_is_ready())
    {
        FMRB_LOGI(TAG, "Waiting for host to be ready...");
        fmrb_task_delay_ms(100);
        if(cnt >= 30){
            FMRB_LOGE(TAG, "waiting host timeout!");
            return FMRB_ERR_FAILED;
        }
        cnt++;
    }
    fmrb_mem_log_boot_snapshot("host_ready");

#if defined(FMRB_SD_MOUNT_LATE) && FMRB_SD_MOUNT_LATE
    // The SD slot's power comes from the display's IO expander (CoreP4X), so
    // the card could not be mounted with the filesystem. The display is up
    // now. Before the kanji dictionary, which lives on the card.
    if (fmrb_hal_file_mount_sd_late() == FMRB_OK) {
        fmrb_mem_log_boot_snapshot("sd_mount");
    }
#endif

    // The kanji dictionary's task, when there is a dictionary (it logs its
    // own snapshot then).
    fmrb_kanji_lookup_start();

    // Set the clock before anything can report a time, i.e. before the kernel
    // task exists, but only once the host has answered: on Modern the RTC sits
    // on the display's I2C bus and is reached through the display task's I2C
    // service, which is not up until the display has initialized (calling
    // earlier failed every boot with "mediation unavailable"). A missing or
    // flat RTC is not fatal -- the system runs with whatever the clock says --
    // so the return value only decides whether to log.
    fmrb_err_t rtc_ret = fmrb_rtc_sync_system_clock();
    if (rtc_ret != FMRB_OK && rtc_ret != FMRB_ERR_NOT_SUPPORTED) {
        FMRB_LOGW(TAG, "Clock not set from RTC (err=%d); times will be wrong",
                  rtc_ret);
    }

    // Create kernel task using spawn API. The Spinel engine runs the same
    // PROC_ID_KERNEL slot as a NATIVE task (fmrb_kernel_entry); the mruby engine
    // runs the compiled kernel irep. Everything else (context, queue, window,
    // lifecycle) is identical so behavior stays in parity.
    fmrb_spawn_attr_t attr = {
        .app_id = PROC_ID_KERNEL,
        .type = APP_TYPE_KERNEL,
        .name = "fmrb_kernel",
#ifdef FMRB_KERNEL_ENGINE_SPINEL
        .vm_type = FMRB_VM_TYPE_NATIVE,
        .native_func = spinel_kernel_native,
#else
        .vm_type = FMRB_VM_TYPE_MRUBY,
        .load_mode = FMRB_LOAD_MODE_BYTECODE,
        .bytecode = fmrb_kernel_irep,
#endif
        .stack_words = FMRB_KERNEL_TASK_STACK_SIZE,
        .priority = FMRB_KERNEL_TASK_PRIORITY,
        .flags = FMRB_KERNEL_TASK_FLAGS,
        .core_affinity = -1,
        .headless = false,
        .rounded_corners = true
    };

    int32_t kernel_id;
    fmrb_err_t ret = fmrb_app_spawn(&attr, &kernel_id);
    if (ret != FMRB_OK) {
        FMRB_LOGE(TAG, "Failed to spawn kernel task: %d", ret);
        return FMRB_ERR_FAILED;
    }
    FMRB_LOGI(TAG, "Kernel task spawned successfully (id=%ld)", kernel_id);

    context_initialized = true;
    return FMRB_OK;
}

/**
 * Stop the kernel task
 */
void fmrb_kernel_stop(void)
{
    FMRB_LOGI(TAG, "Stopping kernel task...");

    // fmrb_app_kill() asks first and forces only after its grace period. The
    // kernel does not handle a "stop" addressed to itself, so this call always
    // waits out the grace (~1s) and then takes the forced path -- which still
    // releases the resources. Shutdown is that much slower; if it ever matters,
    // handle the self-stop in the kernel message loop.
    fmrb_app_kill(PROC_ID_KERNEL);

    FMRB_LOGI(TAG, "Kernel task stopped");
}

const char* fmrb_kernel_startup_app(void)
{
    return g_startup_app;
}

bool fmrb_kernel_setup_capable(void)
{
    return g_setup_capable;
}

int fmrb_kernel_setup_reason(void)
{
    return (int)g_setup_reason;
}

const fmrb_system_config_t* fmrb_kernel_get_config(void)
{
    return &g_system_config;
}

fmrb_err_t fmrb_kernel_set_wifi_power_save(bool on)
{
    g_system_config.wifi_power_save = on;
    return fmrb_platform_sys_wifi_power_save();
}

fmrb_err_t fmrb_kernel_set_ble_auto_start(bool on)
{
    g_system_config.ble_auto_start = on;
    return fmrb_platform_sys_ble_auto_start();
}

bool fmrb_kernel_modern_resolution(uint16_t width, uint16_t height)
{
    const bool square = width == FMRB_MODERN_SQUARE_W && height == FMRB_MODERN_SQUARE_H;
#if defined(FMRB_HW_COREP4X)
    // The 480x480 panel shown 1:1 is the only picture this board has.
    return square;
#else
    const bool wide = (width == FMRB_MODERN_STD_W && height == FMRB_MODERN_STD_H) ||
                      (width == FMRB_MODERN_HIGH_W && height == FMRB_MODERN_HIGH_H);
#if defined(CONFIG_IDF_TARGET_LINUX)
    // The Modern simulator stands in for every Modern board, the CoreP4X too.
    return wide || square;
#else
    (void)square;
    return wide;
#endif
#endif
}

void fmrb_kernel_force_standard_display(const char *why)
{
#if defined(FMRB_MODERN_RESOLUTIONS)
    if (g_system_config.display_width == FMRB_MODERN_DEFAULT_W &&
        g_system_config.display_height == FMRB_MODERN_DEFAULT_H) {
        FMRB_LOGI(TAG, "%s at boot: the screen is %dx%d already", why,
                  FMRB_MODERN_DEFAULT_W, FMRB_MODERN_DEFAULT_H);
        return;
    }
    FMRB_LOGW(TAG, "%s at boot: starting at %dx%d this time (system_conf says %ux%u, "
              "and is left as it is)", why, FMRB_MODERN_DEFAULT_W, FMRB_MODERN_DEFAULT_H,
              (unsigned)g_system_config.display_width, (unsigned)g_system_config.display_height);
    g_system_config.display_width = FMRB_MODERN_DEFAULT_W;
    g_system_config.display_height = FMRB_MODERN_DEFAULT_H;
#else
    (void)why;
#endif
}

void fmrb_kernel_fullscreen_size(uint16_t *width, uint16_t *height)
{
    *width = (uint16_t)(g_system_config.display_width - g_system_config.display_margin_x);
    *height = (uint16_t)(g_system_config.display_height - g_system_config.display_margin_y);
#if defined(FMRB_PLATFORM_NATIVE)
    if (g_native_machine.fullscreen_w > 0 && g_native_machine.fullscreen_h > 0) {
        *width = g_native_machine.fullscreen_w;
        *height = g_native_machine.fullscreen_h;
    }
#endif
}

// The halt screen: white on dark red, the 6x8 default font, wrapped at the
// screen width. Lines past the bottom are dropped (the serial log has the
// whole text).
#define HALT_CHAR_W  6
#define HALT_LINE_H  10
#define HALT_MARGIN  2
#define HALT_BG      0x80   // RGB332 dark red
#define HALT_FG      0xFF
#define SETUP_BG     0x02   // RGB332 dark blue
#if defined(FMRB_HW_STOPWATCH)
// The round 466x466 AMOLED: the corners are not on the glass and the 6x8
// font is under a millimetre tall, so the text is doubled and kept in the
// square inside the circle.
#define SCREEN_TEXT_SCALE 2
#define SCREEN_INSET_X    93
#define SCREEN_INSET_Y    100
#else
#define SCREEN_TEXT_SCALE 1
#define SCREEN_INSET_X    HALT_MARGIN
#define SCREEN_INSET_Y    HALT_MARGIN
#endif
// The setup mode's few lines fit in double size on the StackChan's 320x240;
// an app's error (the halt) may need the whole screen.
#if defined(FMRB_HW_STACKCHAN)
#define SETUP_TEXT_SCALE  2
#define SETUP_INSET       8
#endif

// The halt canvas while one is up (0 = none). Only the kernel task touches it.
// External RAM, like the startup_app path: internal RAM is the scarce one.
FMRB_EXT_RAM_BSS_ATTR static fmrb_canvas_handle_t s_halt_canvas;

static fmrb_err_t show_screen(const char *text, uint8_t bg, int scale, int inset_x, int inset_y)
{
    if (!text) return FMRB_ERR_INVALID_PARAM;
    fmrb_gfx_context_t gctx = fmrb_gfx_get_global_context();
    if (!gctx) return FMRB_ERR_INVALID_STATE;
    const int w = g_system_config.display_width;
    const int h = g_system_config.display_height;
    // A second halt (another app died before the first was cleared) redraws
    // the canvas already up rather than stacking a new one on top of it.
    fmrb_canvas_handle_t canvas = s_halt_canvas;
    // Above every app canvas (the desktop's overlays use 254 and below).
    if (canvas == 0 &&
        fmrb_gfx_create_canvas(gctx, w, h, 255, false, 0, &canvas) != FMRB_GFX_OK) {
        return FMRB_ERR_FAILED;
    }
    s_halt_canvas = canvas;
    gfx_cmd_t cmd;
    fmrb_gfx_cmd_clear(&cmd, canvas, bg);
    fmrb_gfx_submit_unmetered(&cmd);

    if (scale != 1) {
        fmrb_gfx_cmd_text_size(&cmd, canvas, scale);
        fmrb_gfx_submit_unmetered(&cmd);
    }
    int cols = (w - 2 * inset_x) / (HALT_CHAR_W * scale);
    if (cols < 1) cols = 1;
    if (cols > 79) cols = 79;
    char line[80];
    int y = inset_y;
    const char *p = text;
    while (*p && y + 8 * scale <= h - (inset_y - HALT_MARGIN)) {
        int n = 0;
        while (p[n] && p[n] != '\n' && n < cols) n++;
        // Break at the last space when the line is full and the word goes on.
        if (n == cols && p[n] && p[n] != '\n') {
            int b = n;
            while (b > 0 && p[b - 1] != ' ') b--;
            if (b > 0) n = b;
        }
        memcpy(line, p, (size_t)n);
        line[n] = '\0';
        fmrb_gfx_cmd_text(&cmd, canvas, inset_x, (int16_t)y, line,
                          HALT_FG, bg, false, FMRB_FONT_SIZE_SMALL, 0);
        fmrb_gfx_submit_unmetered(&cmd);
        y += HALT_LINE_H * scale;
        p += n;
        if (*p == '\n' || *p == ' ') p++;
    }
    fmrb_gfx_cmd_present(&cmd, canvas, 0, 0, 0);
    fmrb_gfx_submit_unmetered(&cmd);
    return FMRB_OK;
}

fmrb_err_t fmrb_kernel_show_halt(const char *text)
{
    return show_screen(text, HALT_BG, SCREEN_TEXT_SCALE, SCREEN_INSET_X, SCREEN_INSET_Y);
}

fmrb_err_t fmrb_kernel_show_setup(void)
{
    // The BLE name is "Family-mruby-" and the last three bytes of the BT
    // address (ble_task.c). Before BLE has synced the address comes from the
    // efuse, which is the same one on a chip with its own radio.
    char mac[18];
    char name[24] = "Family-mruby-?";
    if (fmrb_sysinfo_bt_mac_str(mac, sizeof(mac))) {
        snprintf(name, sizeof(name), "Family-mruby-%c%c%c%c%c%c",
                 mac[9], mac[10], mac[12], mac[13], mac[15], mac[16]);
        for (char *c = name + 13; *c; c++) {
            if (*c >= 'A' && *c <= 'F') *c = (char)(*c - 'A' + 'a');
        }
    }
    FMRB_EXT_RAM_BSS_ATTR static char text[256];   // off the kernel task stack
    snprintf(text, sizeof(text),
             // 20 columns and 12 rows on the 128x128 screen, 25 and 11 on the
             // StackChan's.
             "SETUP MODE\n"
             "%s\n"
             "\n"
             "BLE name:\n"
             "%s\n"
             "\n"
#if defined(FMRB_HW_STACKCHAN)
             "Connect the Family mruby\n"
             "Console and write the\n"
             "settings. Then click\n"
             "Reboot, or hold a finger\n"
             "on the screen.",
#else
             "Connect the Family\n"
             "mruby Console, write\n"
             "the settings, then\n"
             "press the button or\n"
             "click Reboot.",
#endif
             fmrb_setup_reason_text((fmrb_setup_reason_t)g_setup_reason), name);
    FMRB_LOGI(TAG, "setup mode screen: BLE name %s", name);
#if defined(FMRB_HW_STACKCHAN)
    return show_screen(text, SETUP_BG, SETUP_TEXT_SCALE, SETUP_INSET, SETUP_INSET);
#else
    return show_screen(text, SETUP_BG, SCREEN_TEXT_SCALE, SCREEN_INSET_X, SCREEN_INSET_Y);
#endif
}

bool fmrb_kernel_clear_halt(void)
{
    if (s_halt_canvas == 0) return false;
    fmrb_gfx_context_t gctx = fmrb_gfx_get_global_context();
    if (!gctx) return false;
    fmrb_canvas_handle_t canvas = s_halt_canvas;
    s_halt_canvas = 0;
    fmrb_gfx_delete_canvas(gctx, canvas);
    // Deleting a canvas does not by itself make the screen compose again;
    // without a present the halt stays on screen until the app presents.
    gfx_cmd_t cmd;
    fmrb_gfx_cmd_present(&cmd, 0, 0, 0, 0);
    fmrb_gfx_submit_unmetered(&cmd);
    return true;
}

// HID routing table (protected by mutex)
static fmrb_hid_routing_t g_hid_routing = {
    .target_pid = 0xFF,        // No target initially
    .focused_window = 0xFF,
    .routing_enabled = true
};

static fmrb_semaphore_t g_hid_routing_mutex = NULL;

// Initialize HID routing table
static bool init_hid_routing(void)
{
    g_hid_routing_mutex = fmrb_semaphore_create_mutex();
    if (!g_hid_routing_mutex) {
        FMRB_LOGE(TAG, "Failed to create HID routing mutex");
        return false;
    }
    FMRB_LOGI(TAG, "HID routing initialized");
    return true;
}

// Get HID routing table (for Host Task)
fmrb_err_t fmrb_kernel_get_hid_routing(fmrb_hid_routing_t *routing)
{
    if (!routing) {
        return FMRB_ERR_INVALID_PARAM;
    }

    fmrb_semaphore_take(g_hid_routing_mutex, FMRB_TICK_MAX);
    *routing = g_hid_routing;
    fmrb_semaphore_give(g_hid_routing_mutex);

    return FMRB_OK;
}

// Set HID target PID (for Kernel Ruby)
fmrb_err_t fmrb_kernel_set_hid_target(uint8_t target_pid)
{
    fmrb_semaphore_take(g_hid_routing_mutex, FMRB_TICK_MAX);
    g_hid_routing.target_pid = target_pid;
    fmrb_semaphore_give(g_hid_routing_mutex);

    FMRB_LOGD(TAG, "HID target set to PID=%d", target_pid);
    return FMRB_OK;
}

// Set focused window ID (for future use)
fmrb_err_t fmrb_kernel_set_focused_window(uint8_t window_id)
{
    fmrb_semaphore_take(g_hid_routing_mutex, FMRB_TICK_MAX);
    g_hid_routing.focused_window = window_id;
    fmrb_semaphore_give(g_hid_routing_mutex);

    FMRB_LOGI(TAG, "Focused window set to ID=%d", window_id);
    return FMRB_OK;
}

// Enable/disable HID routing
fmrb_err_t fmrb_kernel_enable_hid_routing(bool enable)
{
    fmrb_semaphore_take(g_hid_routing_mutex, FMRB_TICK_MAX);
    g_hid_routing.routing_enabled = enable;
    fmrb_semaphore_give(g_hid_routing_mutex);

    FMRB_LOGI(TAG, "HID routing %s", enable ? "enabled" : "disabled");
    return FMRB_OK;
}
