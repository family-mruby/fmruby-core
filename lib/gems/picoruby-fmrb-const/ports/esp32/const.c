#include <mruby.h>
#include <mruby/array.h>
#include <mruby/hash.h>
#include <string.h>
#include <stdio.h>

#include "sdkconfig.h"

#ifndef CONFIG_IDF_TARGET_LINUX
#include "esp_idf_version.h"
#include "esp_mac.h"
#include "esp_chip_info.h"
#include "esp_flash.h"
#include "esp_system.h"
#include "esp_app_desc.h"
#if CONFIG_SPIRAM
#include "esp_psram.h"
#endif
#endif

#include "fmrb.h"
#include "fmrb_app.h"
#include "fmrb_task_config.h"
#include "fmrb_sysinfo.h"
#include "fmrb_msg.h"
#include "fmrb_msg_payload.h"
#include "fmrb_hal_pin_manager.h"
#include "fmrb_pin_assign.h"
#include "fmrb_theme.h"
#include "fmrb_kernel.h"
#include "status_led.h"
#include "../../include/picoruby_fmrb_const.h"

/* Default theme (can be overridden by system_conf.toml before VMs start) */
static fmrb_theme_t g_theme = {
    .desktop_bg  = 0xF6,
    .menu_bg     = 0xC5,
    .window_bg   = 0xFF,
    .text        = 0x00,
    .text_light  = 0xFF,
    .highlight   = 0xEE,
    .border      = 0x60,
    .button      = 0x60,
    .dir_color   = 0x03,
};

void fmrb_theme_set(const fmrb_theme_t *theme)
{
    if (theme) {
        memcpy(&g_theme, theme, sizeof(fmrb_theme_t));
    }
}

const fmrb_theme_t* fmrb_theme_get(void)
{
    return &g_theme;
}

/* Rows one wheel notch scrolls. Same shape as the theme: a default here, the
   TOML loader overrides it before any VM starts, and every VM sees it as a
   constant. */
static uint8_t g_wheel_lines = 3;

void fmrb_wheel_lines_set(uint8_t lines)
{
    if (lines > 0) {
        g_wheel_lines = lines;
    }
}

uint8_t fmrb_wheel_lines_get(void)
{
    return g_wheel_lines;
}

// FmrbHw.pin_status(pin) -> Integer (usage type)
static mrb_value mrb_fmrb_hw_pin_status(mrb_state *mrb, mrb_value klass)
{
    mrb_int pin;
    mrb_get_args(mrb, "i", &pin);
    fmrb_pin_status_t st = fmrb_pin_manager_get_app_status(pin);
    return mrb_fixnum_value(st.usage);
}

// FmrbHw.pin_available?(pin) -> true/false
// A pin the system uses without the table holding it (fmrb_pin_assign.h) is
// not available either: GPIO refuses it.
static mrb_value mrb_fmrb_hw_pin_available_p(mrb_state *mrb, mrb_value klass)
{
    mrb_int pin;
    mrb_get_args(mrb, "i", &pin);
    return mrb_bool_value(fmrb_pin_manager_is_available(pin) &&
                          !fmrb_pin_manager_is_gpio_reserved(pin));
}

// FmrbHw.pin_status_all -> Array of Integer (index=pin, value=usage)
static mrb_value mrb_fmrb_hw_pin_status_all(mrb_state *mrb, mrb_value klass)
{
    mrb_value ary = mrb_ary_new_capa(mrb, FMRB_PIN_MAX);
    for (int i = 0; i < FMRB_PIN_MAX; i++) {
        fmrb_pin_status_t st = fmrb_pin_manager_get_app_status(i);
        mrb_ary_push(mrb, ary, mrb_fixnum_value(st.usage));
    }
    return ary;
}

// FmrbHw.pin_count -> Integer
static mrb_value mrb_fmrb_hw_pin_count(mrb_state *mrb, mrb_value klass)
{
    return mrb_fixnum_value(FMRB_PIN_MAX);
}

#ifndef CONFIG_IDF_TARGET_LINUX
static const char* reset_reason_str(esp_reset_reason_t r)
{
    switch (r) {
        case ESP_RST_POWERON:   return "POWERON";
        case ESP_RST_EXT:       return "EXT";
        case ESP_RST_SW:        return "SW";
        case ESP_RST_PANIC:     return "PANIC";
        case ESP_RST_INT_WDT:   return "INT_WDT";
        case ESP_RST_TASK_WDT:  return "TASK_WDT";
        case ESP_RST_WDT:       return "WDT";
        case ESP_RST_DEEPSLEEP: return "DEEPSLEEP";
        case ESP_RST_BROWNOUT:  return "BROWNOUT";
        case ESP_RST_SDIO:      return "SDIO";
        case ESP_RST_USB:       return "USB";
        case ESP_RST_JTAG:      return "JTAG";
        case ESP_RST_EFUSE:     return "EFUSE";
        case ESP_RST_PWR_GLITCH:return "PWR_GLITCH";
        case ESP_RST_CPU_LOCKUP:return "CPU_LOCKUP";
        case ESP_RST_UNKNOWN:
        default:                return "UNKNOWN";
    }
}

static const char* chip_model_str(esp_chip_model_t m)
{
    switch (m) {
        case CHIP_ESP32:    return "ESP32";
        case CHIP_ESP32S2:  return "ESP32-S2";
        case CHIP_ESP32S3:  return "ESP32-S3";
        case CHIP_ESP32C3:  return "ESP32-C3";
        case CHIP_ESP32H2:  return "ESP32-H2";
        case CHIP_ESP32C2:  return "ESP32-C2";
        case CHIP_ESP32C6:  return "ESP32-C6";
        case CHIP_ESP32P4:  return "ESP32-P4";
        default:            return "UNKNOWN";
    }
}
#endif

// Helper: define a single integer constant on a module.
static inline void define_int_const(mrb_state *mrb, struct RClass *m,
                                    const char *name, mrb_int v)
{
    mrb_define_const(mrb, m, name, mrb_fixnum_value(v));
}

// Define USB HID keyboard Usage ID constants (KEY_*).
// Match ev[:scancode] (uniform) and ev[:keycode] for non-letter keys.
// For letter keys (A-Z, 0-9), ev[:keycode] is platform-dependent (ASCII on
// SDL2) -- match against ev[:scancode] for portability.
static void define_key_constants(mrb_state *mrb, struct RClass *m)
{
    // Letters: A-Z = 0x04-0x1D
    define_int_const(mrb, m, "KEY_A", 0x04);
    define_int_const(mrb, m, "KEY_B", 0x05);
    define_int_const(mrb, m, "KEY_C", 0x06);
    define_int_const(mrb, m, "KEY_D", 0x07);
    define_int_const(mrb, m, "KEY_E", 0x08);
    define_int_const(mrb, m, "KEY_F", 0x09);
    define_int_const(mrb, m, "KEY_G", 0x0A);
    define_int_const(mrb, m, "KEY_H", 0x0B);
    define_int_const(mrb, m, "KEY_I", 0x0C);
    define_int_const(mrb, m, "KEY_J", 0x0D);
    define_int_const(mrb, m, "KEY_K", 0x0E);
    define_int_const(mrb, m, "KEY_L", 0x0F);
    define_int_const(mrb, m, "KEY_M", 0x10);
    define_int_const(mrb, m, "KEY_N", 0x11);
    define_int_const(mrb, m, "KEY_O", 0x12);
    define_int_const(mrb, m, "KEY_P", 0x13);
    define_int_const(mrb, m, "KEY_Q", 0x14);
    define_int_const(mrb, m, "KEY_R", 0x15);
    define_int_const(mrb, m, "KEY_S", 0x16);
    define_int_const(mrb, m, "KEY_T", 0x17);
    define_int_const(mrb, m, "KEY_U", 0x18);
    define_int_const(mrb, m, "KEY_V", 0x19);
    define_int_const(mrb, m, "KEY_W", 0x1A);
    define_int_const(mrb, m, "KEY_X", 0x1B);
    define_int_const(mrb, m, "KEY_Y", 0x1C);
    define_int_const(mrb, m, "KEY_Z", 0x1D);

    // Number row: 1-9, 0 = 0x1E-0x27
    define_int_const(mrb, m, "KEY_1", 0x1E);
    define_int_const(mrb, m, "KEY_2", 0x1F);
    define_int_const(mrb, m, "KEY_3", 0x20);
    define_int_const(mrb, m, "KEY_4", 0x21);
    define_int_const(mrb, m, "KEY_5", 0x22);
    define_int_const(mrb, m, "KEY_6", 0x23);
    define_int_const(mrb, m, "KEY_7", 0x24);
    define_int_const(mrb, m, "KEY_8", 0x25);
    define_int_const(mrb, m, "KEY_9", 0x26);
    define_int_const(mrb, m, "KEY_0", 0x27);

    // Common keys
    define_int_const(mrb, m, "KEY_ENTER",     0x28);
    define_int_const(mrb, m, "KEY_ESC",       0x29);
    define_int_const(mrb, m, "KEY_BACKSPACE", 0x2A);
    define_int_const(mrb, m, "KEY_TAB",       0x2B);
    define_int_const(mrb, m, "KEY_SPACE",     0x2C);
    define_int_const(mrb, m, "KEY_KP_ENTER",  0x58);  // keypad Enter

    // Punctuation (US layout names)
    define_int_const(mrb, m, "KEY_MINUS",     0x2D);
    define_int_const(mrb, m, "KEY_EQUAL",     0x2E);
    define_int_const(mrb, m, "KEY_LBRACKET",  0x2F);
    define_int_const(mrb, m, "KEY_RBRACKET",  0x30);
    define_int_const(mrb, m, "KEY_BACKSLASH", 0x31);
    define_int_const(mrb, m, "KEY_SEMICOLON", 0x33);
    define_int_const(mrb, m, "KEY_QUOTE",     0x34);
    define_int_const(mrb, m, "KEY_GRAVE",     0x35);
    define_int_const(mrb, m, "KEY_COMMA",     0x36);
    define_int_const(mrb, m, "KEY_PERIOD",    0x37);
    define_int_const(mrb, m, "KEY_SLASH",     0x38);

    define_int_const(mrb, m, "KEY_CAPSLOCK", 0x39);

    // Function keys F1-F12
    define_int_const(mrb, m, "KEY_F1",  0x3A);
    define_int_const(mrb, m, "KEY_F2",  0x3B);
    define_int_const(mrb, m, "KEY_F3",  0x3C);
    define_int_const(mrb, m, "KEY_F4",  0x3D);
    define_int_const(mrb, m, "KEY_F5",  0x3E);
    define_int_const(mrb, m, "KEY_F6",  0x3F);
    define_int_const(mrb, m, "KEY_F7",  0x40);
    define_int_const(mrb, m, "KEY_F8",  0x41);
    define_int_const(mrb, m, "KEY_F9",  0x42);
    define_int_const(mrb, m, "KEY_F10", 0x43);
    define_int_const(mrb, m, "KEY_F11", 0x44);
    define_int_const(mrb, m, "KEY_F12", 0x45);

    // System keys
    define_int_const(mrb, m, "KEY_PRINTSCREEN", 0x46);
    define_int_const(mrb, m, "KEY_SCROLLLOCK",  0x47);
    define_int_const(mrb, m, "KEY_PAUSE",       0x48);

    // Navigation cluster
    define_int_const(mrb, m, "KEY_INSERT", 0x49);
    define_int_const(mrb, m, "KEY_HOME",   0x4A);
    define_int_const(mrb, m, "KEY_PGUP",   0x4B);
    define_int_const(mrb, m, "KEY_DELETE", 0x4C);
    define_int_const(mrb, m, "KEY_END",    0x4D);
    define_int_const(mrb, m, "KEY_PGDN",   0x4E);

    // Arrow keys
    define_int_const(mrb, m, "KEY_RIGHT", 0x4F);
    define_int_const(mrb, m, "KEY_LEFT",  0x50);
    define_int_const(mrb, m, "KEY_DOWN",  0x51);
    define_int_const(mrb, m, "KEY_UP",    0x52);

    define_int_const(mrb, m, "KEY_NUMLOCK", 0x53);

    // Modifier keys (as keycodes; for masks use MOD_* below)
    define_int_const(mrb, m, "KEY_LCTRL",  0xE0);
    define_int_const(mrb, m, "KEY_LSHIFT", 0xE1);
    define_int_const(mrb, m, "KEY_LALT",   0xE2);
    define_int_const(mrb, m, "KEY_LMETA",  0xE3);
    define_int_const(mrb, m, "KEY_RCTRL",  0xE4);
    define_int_const(mrb, m, "KEY_RSHIFT", 0xE5);
    define_int_const(mrb, m, "KEY_RALT",   0xE6);
    define_int_const(mrb, m, "KEY_RMETA",  0xE7);
}

// Define modifier-mask constants (MOD_*) for ev[:modifier].
// Values mirror FMRB_KEYMAP_MOD_* in main/drivers/usb/fmrb_keymap.h.
static void define_mod_constants(mrb_state *mrb, struct RClass *m)
{
    define_int_const(mrb, m, "MOD_LSHIFT", 0x01);
    define_int_const(mrb, m, "MOD_RSHIFT", 0x02);
    define_int_const(mrb, m, "MOD_LCTRL",  0x04);
    define_int_const(mrb, m, "MOD_RCTRL",  0x08);
    define_int_const(mrb, m, "MOD_LALT",   0x10);
    define_int_const(mrb, m, "MOD_RALT",   0x20);
    // Left|Right composite masks for "any side"
    define_int_const(mrb, m, "MOD_SHIFT",  0x03);
    define_int_const(mrb, m, "MOD_CTRL",   0x0C);
    define_int_const(mrb, m, "MOD_ALT",    0x30);
}

// Define gamepad button/axis index constants (GP_*).
// Button bit indices come from the project's canonical mapping documented in
// flash/etc/hid_devices.toml (HORI PAD layout, used as the reference order).
static void define_gamepad_constants(mrb_state *mrb, struct RClass *m)
{
    // Face buttons
    define_int_const(mrb, m, "GP_SQUARE",   0);
    define_int_const(mrb, m, "GP_CROSS",    1);
    define_int_const(mrb, m, "GP_CIRCLE",   2);
    define_int_const(mrb, m, "GP_TRIANGLE", 3);

    // Shoulders / triggers
    define_int_const(mrb, m, "GP_L1", 4);
    define_int_const(mrb, m, "GP_R1", 5);
    define_int_const(mrb, m, "GP_L2", 6);
    define_int_const(mrb, m, "GP_R2", 7);

    // System buttons
    define_int_const(mrb, m, "GP_SELECT", 8);
    define_int_const(mrb, m, "GP_START",  9);

    // Stick clicks
    define_int_const(mrb, m, "GP_L3", 10);
    define_int_const(mrb, m, "GP_R3", 11);

    // D-pad (synthesized from HAT)
    define_int_const(mrb, m, "GP_UP",    12);
    define_int_const(mrb, m, "GP_DOWN",  13);
    define_int_const(mrb, m, "GP_LEFT",  14);
    define_int_const(mrb, m, "GP_RIGHT", 15);

    // Axes for ev[:axis] on :gamepad_axis events
    define_int_const(mrb, m, "GP_AXIS_LX", 0);
    define_int_const(mrb, m, "GP_AXIS_LY", 1);
    define_int_const(mrb, m, "GP_AXIS_RX", 2);
    define_int_const(mrb, m, "GP_AXIS_RY", 3);
}

// FmrbConst.bt_mac -> "AA:BB:CC:DD:EE:FF", or "-" when it is not known yet.
//
// The address a machine advertises with is not always in its own efuse: the
// Modern board's radio is a separate chip reached over SDIO, so the BT MAC
// belongs to that chip and only the BLE host can say what it is, once it has
// synced. Hence a method rather than the frozen MAC_ADDRESS constant, which
// still reports what efuse had at start-up.
static mrb_value mrb_fmrb_const_bt_mac(mrb_state *mrb, mrb_value self)
{
    (void)self;
    char buf[18] = {0};
#ifdef CONFIG_IDF_TARGET_LINUX
    snprintf(buf, sizeof(buf), "-");
#else
    fmrb_sysinfo_bt_mac_str(buf, sizeof(buf));
#endif
    return mrb_str_new_cstr(mrb, buf);
}

// FmrbConst.os_version_label -> OS_VERSION as shown to people. A trial
// build of the browser studio adds "(dev <commit>)"; everything else returns
// OS_VERSION itself. Checks against a version keep using OS_VERSION.
static mrb_value mrb_fmrb_const_os_version_label(mrb_state *mrb, mrb_value self)
{
    (void)self;
    return mrb_str_new_cstr(mrb, fmrb_sysinfo_os_version_label());
}

void mrb_picoruby_fmrb_const_init_impl(mrb_state *mrb)
{
    // Define FmrbConst module
    struct RClass *const_module = mrb_define_module(mrb, "FmrbConst");
    // Asked, not frozen: on a machine whose radio is a separate chip the
    // Bluetooth address is not known until BLE syncs, which is well after this
    // runs. MAC_ADDRESS below is what efuse could tell at start-up.
    mrb_define_module_function(mrb, const_module, "bt_mac", mrb_fmrb_const_bt_mac, MRB_ARGS_NONE());
    mrb_define_module_function(mrb, const_module, "os_version_label",
                               mrb_fmrb_const_os_version_label, MRB_ARGS_NONE());

    // Platform constants
#ifdef CONFIG_IDF_TARGET_LINUX
    mrb_define_const(mrb, const_module, "PLATFORM", mrb_str_new_cstr(mrb, "linux"));
#else
    mrb_define_const(mrb, const_module, "PLATFORM", mrb_str_new_cstr(mrb, "esp32"));
#endif

    // Board identity (from FMRB_HW_* macros, see fmrb_hw_defines.cmake).
    // Finer-grained than PLATFORM/CHIP_MODEL: lets apps pick board-specific
    // wiring (e.g. GPIO numbers) without guessing from the chip model.
#if defined(__EMSCRIPTEN__)
    // The browser is its own machine: the wasm build shares the Linux port,
    // so PLATFORM cannot tell the two apart and BOARD is what says which.
    mrb_define_const(mrb, const_module, "BOARD", mrb_str_new_cstr(mrb, "wasm"));
#elif defined(CONFIG_IDF_TARGET_LINUX)
    mrb_define_const(mrb, const_module, "BOARD", mrb_str_new_cstr(mrb, "linux"));
#elif defined(FMRB_HW_TAB5)
    mrb_define_const(mrb, const_module, "BOARD", mrb_str_new_cstr(mrb, "tab5"));
#elif defined(FMRB_HW_NARYAV4)
    mrb_define_const(mrb, const_module, "BOARD", mrb_str_new_cstr(mrb, "naryav4"));
#elif defined(FMRB_HW_COREP4X)
    mrb_define_const(mrb, const_module, "BOARD", mrb_str_new_cstr(mrb, "corep4x"));
#elif defined(FMRB_HW_ATOM_DISPLAY)
    mrb_define_const(mrb, const_module, "BOARD", mrb_str_new_cstr(mrb, "atom_display"));
#elif defined(FMRB_HW_ATOMS3R)
    mrb_define_const(mrb, const_module, "BOARD", mrb_str_new_cstr(mrb, "atoms3r"));
#elif defined(FMRB_HW_STICKS3)
    mrb_define_const(mrb, const_module, "BOARD", mrb_str_new_cstr(mrb, "sticks3"));
#elif defined(FMRB_HW_STOPWATCH)
    mrb_define_const(mrb, const_module, "BOARD", mrb_str_new_cstr(mrb, "stopwatch"));
#elif defined(FMRB_HW_STACKCHAN)
    mrb_define_const(mrb, const_module, "BOARD", mrb_str_new_cstr(mrb, "stackchan"));
#else
    mrb_define_const(mrb, const_module, "BOARD", mrb_str_new_cstr(mrb, "narya_v3"));
#endif

    // Whether this is the native Linux program (doc/linux_native): BOARD is
    // "linux" there as in the sim (they share the Linux port and most of its
    // behaviour), so this is what tells the two apart (e.g. the Asterism
    // profile's host: "native" here, "sim" in the sim).
#if defined(FMRB_PLATFORM_NATIVE)
    mrb_define_const(mrb, const_module, "NATIVE", mrb_true_value());
#else
    mrb_define_const(mrb, const_module, "NATIVE", mrb_false_value());
#endif

    // Which machine family this build is, or -- in the simulator -- stands
    // in for: "modern" (ESP32-P4) or "retro" (ESP32-S3 + WROVER). BOARD says
    // which board; this says which habits, for the things the two families
    // differ on regardless of board. Fonts are the first: the display's flash
    // decides what can be drawn (FmrbGfx::FONT_AVAILABLE).
#if defined(FMRB_HW_FAMILY_MODERN)
    mrb_define_const(mrb, const_module, "HW_FAMILY", mrb_str_new_cstr(mrb, "modern"));
#elif defined(FMRB_HW_FAMILY_MINI)
    // A small single-app machine (AtomS3R, StickS3): an S3 like Retro, but it draws
    // on its own panel and has no WROVER.
    mrb_define_const(mrb, const_module, "HW_FAMILY", mrb_str_new_cstr(mrb, "mini"));
#else
    mrb_define_const(mrb, const_module, "HW_FAMILY", mrb_str_new_cstr(mrb, "retro"));
#endif

    // Whether this build carries the efontJA fonts (FMRB_FONT_JA, default on).
    // Without them set_font(:ja, ...) selects misaki 8 (FmrbGfx.resolve_font).
#if defined(FMRB_NO_FONT_JA)
    mrb_define_const(mrb, const_module, "FONT_JA", mrb_false_value());
#else
    mrb_define_const(mrb, const_module, "FONT_JA", mrb_true_value());
#endif

    // Process ID constants
    mrb_define_const(mrb, const_module, "PROC_ID_KERNEL", mrb_fixnum_value(PROC_ID_KERNEL));
    mrb_define_const(mrb, const_module, "PROC_ID_HOST", mrb_fixnum_value(PROC_ID_HOST));
    mrb_define_const(mrb, const_module, "PROC_ID_SYSTEM_APP", mrb_fixnum_value(PROC_ID_SYSTEM_APP));
    mrb_define_const(mrb, const_module, "PROC_ID_USER_APP0", mrb_fixnum_value(PROC_ID_USER_APP0));
    mrb_define_const(mrb, const_module, "PROC_ID_USER_APP1", mrb_fixnum_value(PROC_ID_USER_APP1));
    mrb_define_const(mrb, const_module, "PROC_ID_USER_APP2", mrb_fixnum_value(PROC_ID_USER_APP2));
    mrb_define_const(mrb, const_module, "PROC_ID_USER_APP3", mrb_fixnum_value(PROC_ID_USER_APP3));
    mrb_define_const(mrb, const_module, "PROC_ID_USER_APP4", mrb_fixnum_value(PROC_ID_USER_APP4));

    // Process state constants
    mrb_define_const(mrb, const_module, "PROC_STATE_FREE", mrb_fixnum_value(PROC_STATE_FREE));
    mrb_define_const(mrb, const_module, "PROC_STATE_INIT", mrb_fixnum_value(PROC_STATE_INIT));
    mrb_define_const(mrb, const_module, "PROC_STATE_RUNNING", mrb_fixnum_value(PROC_STATE_RUNNING));
    mrb_define_const(mrb, const_module, "PROC_STATE_SUSPENDED", mrb_fixnum_value(PROC_STATE_SUSPENDED));
    mrb_define_const(mrb, const_module, "PROC_STATE_STOPPING", mrb_fixnum_value(PROC_STATE_STOPPING));

    // Message type constants
    mrb_define_const(mrb, const_module, "MSG_TYPE_APP_CONTROL", mrb_fixnum_value(FMRB_MSG_TYPE_APP_CONTROL));
    mrb_define_const(mrb, const_module, "MSG_TYPE_APP_GFX", mrb_fixnum_value(FMRB_MSG_TYPE_APP_GFX));
    mrb_define_const(mrb, const_module, "MSG_TYPE_APP_AUDIO", mrb_fixnum_value(FMRB_MSG_TYPE_APP_AUDIO));
    mrb_define_const(mrb, const_module, "MSG_TYPE_HID_EVENT", mrb_fixnum_value(FMRB_MSG_TYPE_HID_EVENT));

    // App control message subtypes
    mrb_define_const(mrb, const_module, "APP_CTRL_SPAWN", mrb_fixnum_value(FMRB_APP_CTRL_SPAWN));
    mrb_define_const(mrb, const_module, "APP_CTRL_KILL", mrb_fixnum_value(FMRB_APP_CTRL_KILL));
    mrb_define_const(mrb, const_module, "APP_CTRL_SUSPEND", mrb_fixnum_value(FMRB_APP_CTRL_SUSPEND));
    mrb_define_const(mrb, const_module, "APP_CTRL_RESUME", mrb_fixnum_value(FMRB_APP_CTRL_RESUME));

    // Path length constant
    mrb_define_const(mrb, const_module, "MAX_PATH_LEN", mrb_fixnum_value(FMRB_MAX_PATH_LEN));

    // Version constants (from fmrb.h)
    mrb_define_const(mrb, const_module, "OS_VERSION",   mrb_str_new_cstr(mrb, FMRB_OS_VERSION));
    mrb_define_const(mrb, const_module, "GA_VERSION",   mrb_str_new_cstr(mrb, FMRB_GA_VERSION));
    mrb_define_const(mrb, const_module, "LINK_VERSION", mrb_fixnum_value(FMRB_LINK_VERSION));

    // WiFi-capable target (Narya S3 / P4; the Linux sim reports host network
    // state through FmrbApp.wifi_info, so it counts). Gates the desktop's
    // network menu without guessing from CHIP_MODEL, which cannot tell
    // Narya from ATOM (both ESP32-S3).
#if defined(FMRB_HAS_WIFI) || defined(CONFIG_IDF_TARGET_LINUX)
    mrb_define_const(mrb, const_module, "HAS_WIFI", mrb_true_value());
#else
    mrb_define_const(mrb, const_module, "HAS_WIFI", mrb_false_value());
#endif

    // When this firmware was built. On a device the answer comes from the app
    // description, which the build system writes afresh every link -- __DATE__
    // would be the day this file happened to be recompiled, which with an
    // incremental build can be weeks ago. Off-device there is no such record,
    // so the compile date is the best available and its staleness is bounded
    // by the same rebuild that produced the bundle.
#if defined(CONFIG_IDF_TARGET_LINUX)
    mrb_define_const(mrb, const_module, "BUILD_DATE",
                     mrb_str_new_cstr(mrb, __DATE__ " " __TIME__));
#else
    {
        const esp_app_desc_t *desc = esp_app_get_description();
        char buf[40];
        snprintf(buf, sizeof(buf), "%s %s", desc->date, desc->time);
        mrb_define_const(mrb, const_module, "BUILD_DATE", mrb_str_new_cstr(mrb, buf));
    }
#endif

    // System info constants (frozen at init)
#ifdef CONFIG_IDF_TARGET_LINUX
    mrb_define_const(mrb, const_module, "IDF_VERSION",   mrb_str_new_cstr(mrb, "-"));
    mrb_define_const(mrb, const_module, "MAC_ADDRESS",   mrb_str_new_cstr(mrb, "-"));
    mrb_define_const(mrb, const_module, "CHIP_MODEL",    mrb_str_new_cstr(mrb, "linux"));
    mrb_define_const(mrb, const_module, "CHIP_REVISION", mrb_str_new_cstr(mrb, "-"));
    mrb_define_const(mrb, const_module, "CHIP_CORES",    mrb_fixnum_value(0));
    mrb_define_const(mrb, const_module, "FLASH_SIZE_MB", mrb_fixnum_value(0));
    mrb_define_const(mrb, const_module, "PSRAM_SIZE_MB", mrb_fixnum_value(0));
    mrb_define_const(mrb, const_module, "RESET_REASON",  mrb_str_new_cstr(mrb, "-"));
#else
    // IDF version (build-time string, e.g. "v5.5.4")
    mrb_define_const(mrb, const_module, "IDF_VERSION",
                     mrb_str_new_cstr(mrb, IDF_VER));

    // MAC address (BLE, formatted "AA:BB:CC:DD:EE:FF").
    // ESP32-S3 derives per-interface MACs from a single base MAC
    // (WiFi STA = base, SoftAP = base+1, BLE = base+2, Eth = base+3),
    // so reading WIFI_STA would show a value that differs from the BLE
    // device-name suffix by 2 in the last byte. WiFi is disabled in this
    // build, so the BLE MAC is the relevant one to display in About.
    {
        uint8_t mac[6] = {0};
        char mac_str[18] = {0};
        if (esp_read_mac(mac, ESP_MAC_BT) == ESP_OK) {
            snprintf(mac_str, sizeof(mac_str), "%02X:%02X:%02X:%02X:%02X:%02X",
                     mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
        } else {
            snprintf(mac_str, sizeof(mac_str), "??:??:??:??:??:??");
        }
        mrb_define_const(mrb, const_module, "MAC_ADDRESS",
                         mrb_str_new_cstr(mrb, mac_str));
    }

    // Chip info: model / revision / cores
    {
        esp_chip_info_t info;
        esp_chip_info(&info);
        char rev_str[16];
        // info.revision is encoded as major*100 + minor (IDF v5.x)
        snprintf(rev_str, sizeof(rev_str), "v%d.%d",
                 info.revision / 100, info.revision % 100);
        mrb_define_const(mrb, const_module, "CHIP_MODEL",
                         mrb_str_new_cstr(mrb, chip_model_str(info.model)));
        mrb_define_const(mrb, const_module, "CHIP_REVISION",
                         mrb_str_new_cstr(mrb, rev_str));
        mrb_define_const(mrb, const_module, "CHIP_CORES",
                         mrb_fixnum_value(info.cores));
    }

    // Flash size (MB, rounded down)
    {
        uint32_t flash_bytes = 0;
        if (esp_flash_get_size(NULL, &flash_bytes) != ESP_OK) {
            flash_bytes = 0;
        }
        mrb_define_const(mrb, const_module, "FLASH_SIZE_MB",
                         mrb_fixnum_value(flash_bytes / (1024 * 1024)));
    }

    // PSRAM size (MB)
    {
        size_t psram_bytes = 0;
#if CONFIG_SPIRAM
        psram_bytes = esp_psram_get_size();
#endif
        mrb_define_const(mrb, const_module, "PSRAM_SIZE_MB",
                         mrb_fixnum_value((mrb_int)(psram_bytes / (1024 * 1024))));
    }

    // Reset reason
    mrb_define_const(mrb, const_module, "RESET_REASON",
                     mrb_str_new_cstr(mrb, reset_reason_str(esp_reset_reason())));
#endif

    // Status LED error pattern constants
    mrb_define_const(mrb, const_module, "LED_ERR_NONE",              mrb_fixnum_value(FMRB_LED_STATUS_NONE));
    mrb_define_const(mrb, const_module, "LED_ERR_FATAL",             mrb_fixnum_value(FMRB_LED_STATUS_FATAL));
    mrb_define_const(mrb, const_module, "LED_ERR_VERSION_MISMATCH",  mrb_fixnum_value(FMRB_LED_STATUS_VERSION_MISMATCH));

    // UI language code (from system_conf.toml, e.g. "ja" / "en")
    {
        const fmrb_system_config_t *sys_cfg = fmrb_kernel_get_config();
        const char *lang = (sys_cfg && sys_cfg->language[0]) ? sys_cfg->language : "en";
        mrb_define_const(mrb, const_module, "LANGUAGE", mrb_str_new_cstr(mrb, lang));
    }

    // Theme color constants (from g_theme, possibly overridden by system_conf.toml)
    const fmrb_theme_t *t = fmrb_theme_get();
    mrb_define_const(mrb, const_module, "THEME_DESKTOP_BG", mrb_fixnum_value(t->desktop_bg));
    mrb_define_const(mrb, const_module, "THEME_MENU_BG", mrb_fixnum_value(t->menu_bg));
    mrb_define_const(mrb, const_module, "THEME_WINDOW_BG", mrb_fixnum_value(t->window_bg));
    mrb_define_const(mrb, const_module, "THEME_TEXT", mrb_fixnum_value(t->text));
    mrb_define_const(mrb, const_module, "THEME_TEXT_LIGHT", mrb_fixnum_value(t->text_light));
    mrb_define_const(mrb, const_module, "THEME_HIGHLIGHT", mrb_fixnum_value(t->highlight));
    mrb_define_const(mrb, const_module, "THEME_BORDER", mrb_fixnum_value(t->border));
    mrb_define_const(mrb, const_module, "THEME_BUTTON", mrb_fixnum_value(t->button));
    mrb_define_const(mrb, const_module, "THEME_DIR_COLOR", mrb_fixnum_value(t->dir_color));
    // Rows one wheel notch scrolls (system_conf.toml wheel_lines).
    mrb_define_const(mrb, const_module, "WHEEL_LINES", mrb_fixnum_value(fmrb_wheel_lines_get()));

    // Input constants: USB HID keycodes, modifier masks, gamepad buttons/axes
    define_key_constants(mrb, const_module);
    define_mod_constants(mrb, const_module);
    define_gamepad_constants(mrb, const_module);

    // Define FmrbHw module for hardware resource management
    struct RClass *hw_module = mrb_define_module(mrb, "FmrbHw");

    // Pin usage type constants
    mrb_define_const(mrb, hw_module, "PIN_UNUSED",    mrb_fixnum_value(FMRB_PIN_UNUSED));
    mrb_define_const(mrb, hw_module, "PIN_SYSTEM_EXCLUSIVE", mrb_fixnum_value(FMRB_PIN_SYSTEM_EXCLUSIVE));
    mrb_define_const(mrb, hw_module, "PIN_USER_GPIO", mrb_fixnum_value(FMRB_PIN_USER_GPIO));
    mrb_define_const(mrb, hw_module, "PIN_USER_I2C",  mrb_fixnum_value(FMRB_PIN_USER_I2C));
    mrb_define_const(mrb, hw_module, "PIN_USER_RMT",  mrb_fixnum_value(FMRB_PIN_USER_RMT));
    mrb_define_const(mrb, hw_module, "PIN_USER_SPI",  mrb_fixnum_value(FMRB_PIN_USER_SPI));
    mrb_define_const(mrb, hw_module, "PIN_USER_PWM",  mrb_fixnum_value(FMRB_PIN_USER_PWM));
    mrb_define_const(mrb, hw_module, "PIN_USER_UART", mrb_fixnum_value(FMRB_PIN_USER_UART));

#ifndef CONFIG_IDF_TARGET_LINUX
    // I2C bus pin assignments (ESP32 only)
    mrb_define_const(mrb, hw_module, "PIN_I2C1_SDA", mrb_fixnum_value(FMRB_PIN_I2C1_SDA));
    mrb_define_const(mrb, hw_module, "PIN_I2C1_SCL", mrb_fixnum_value(FMRB_PIN_I2C1_SCL));
    mrb_define_const(mrb, hw_module, "PIN_I2C2_SDA", mrb_fixnum_value(FMRB_PIN_I2C2_SDA));
    mrb_define_const(mrb, hw_module, "PIN_I2C2_SCL", mrb_fixnum_value(FMRB_PIN_I2C2_SCL));
#endif

    // Class methods
    mrb_define_class_method(mrb, hw_module, "pin_status", mrb_fmrb_hw_pin_status, MRB_ARGS_REQ(1));
    mrb_define_class_method(mrb, hw_module, "pin_available?", mrb_fmrb_hw_pin_available_p, MRB_ARGS_REQ(1));
    mrb_define_class_method(mrb, hw_module, "pin_status_all", mrb_fmrb_hw_pin_status_all, MRB_ARGS_NONE());
    mrb_define_class_method(mrb, hw_module, "pin_count", mrb_fmrb_hw_pin_count, MRB_ARGS_NONE());
}
