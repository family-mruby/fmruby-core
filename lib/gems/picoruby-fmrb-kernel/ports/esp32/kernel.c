#include <mruby.h>
#include <mruby/value.h>
#include <mruby/class.h>
#include <mruby/variable.h>
#include <mruby/string.h>
#include <mruby/hash.h>
#include <mruby/array.h>
#include <string.h>
#include <stdlib.h>
#include <sys/time.h>
#include "hal.h"
#include "task.h"
#include "fmrb_kernel.h"
#include "fmrb_app.h"
#include "fmrb_app_layout.h"
#include "fmrb_rtos.h"
#include "fmrb_msg.h"
#include "fmrb_msg_payload.h"
#include "fmrb_hid_msg.h"
#include "fmrb_task_config.h"
#include "fmrb_log.h"
#include "fmrb_transport.h"
#include "status_led.h"
#include "boot.h"
#include "hal.h"

static const char* TAG = "kernel";

// Kernel#_init() - Initialize kernel handler
// Sets @tick, @max_app_num instance variables. The message queue is created
// at task spawn time in fmrb_app.c (before the RUNNING state transition) so
// senders cannot race ahead of the queue's existence.
static mrb_value mrb_kernel_handler_init(mrb_state *mrb, mrb_value self)
{
    // Set @tick instance variable (default 33ms)
    mrb_iv_set(mrb, self, mrb_intern_cstr(mrb, "@tick"),
               mrb_fixnum_value(33));

    // Set @max_app_num instance variable. The configured ceiling, not the
    // build one: system_conf.toml's max_apps is what a spawn is measured
    // against (main/app/fmrb_app.c).
    const fmrb_system_config_t *sys_config = fmrb_kernel_get_config();
    int max_apps = sys_config ? sys_config->max_apps : FMRB_MAX_APPS;
    mrb_iv_set(mrb, self, mrb_intern_cstr(mrb, "@max_app_num"),
               mrb_fixnum_value(max_apps));

    // Set @max_path_len instance variable
    mrb_iv_set(mrb, self, mrb_intern_cstr(mrb, "@max_path_len"),
               mrb_fixnum_value(FMRB_MAX_PATH_LEN));

    FMRB_LOGI(TAG, "Kernel handler initialized: tick=%d, max_apps=%d",
             33, max_apps);

    return mrb_nil_value();
}

// Kernel#_poll_message(timeout_ms) -> {type:, src_pid:, data:} | nil
// Receive ONE message for the kernel proc, blocking up to timeout_ms. Returns a
// hash (symbol keys, matching the Spinel base layer) or nil on timeout/error.
// The Ruby main_loop drives dispatch (control inversion): it calls msg_handler
// itself instead of C funcalling back into Ruby, so the mruby and Spinel kernels
// share one main_loop source.
static mrb_value mrb_kernel_handler_poll_message(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_int timeout_ms;
    mrb_get_args(mrb, "i", &timeout_ms);

    // A full collection asked for from outside (the debug server's "gc"),
    // before the wait, where GC.start could run as well.
    fmrb_app_task_context_t *gc_ctx = fmrb_current();
    uint32_t gc_seq;
    if (fmrb_app_gc_take(gc_ctx, &gc_seq)) {
        mrb_full_gc(mrb);
        fmrb_app_gc_finish(gc_ctx, gc_seq);
    }

    // fmrb_msg_receive takes milliseconds (applies MS_TO_TICKS internally).
    fmrb_msg_t msg;
    fmrb_err_t ret = fmrb_msg_receive(PROC_ID_KERNEL, &msg,
                                      (uint32_t)(timeout_ms < 0 ? 0 : timeout_ms));
    if (ret != FMRB_OK) {
        // Timeout or receive error: no message this poll.
        if (ret != FMRB_ERR_TIMEOUT) {
            FMRB_LOGW(TAG, "Kernel message receive error: %d", ret);
        }
        return mrb_nil_value();
    }

    // Build Ruby hash: {type: int, src_pid: int, data: string}
    mrb_value hash = mrb_hash_new(mrb);
    mrb_hash_set(mrb, hash, mrb_symbol_value(mrb_intern_cstr(mrb, "type")),
                 mrb_fixnum_value(msg.type));
    mrb_hash_set(mrb, hash, mrb_symbol_value(mrb_intern_cstr(mrb, "src_pid")),
                 mrb_fixnum_value(msg.src_pid));
    mrb_hash_set(mrb, hash, mrb_symbol_value(mrb_intern_cstr(mrb, "data")),
                 mrb_str_new(mrb, (const char*)msg.data, msg.size));
    return hash;
}

// Kernel#_spawn_app_req(app_name) -> Integer (PID) or nil
// Spawn application by name, returns PID on success or nil on failure.
// On failure @last_spawn_err carries the fmrb_err.h code (0 on success) so the
// kernel can tell the user why instead of guessing; the Spinel port sets the
// same ivar from Ruby.
static mrb_value mrb_kernel_handler_spawn_app_req(mrb_state *mrb, mrb_value self)
{
    const char *app_name;
    mrb_get_args(mrb, "z", &app_name);

    FMRB_LOGI(TAG, "Spawning app: %s", app_name);

    int32_t new_pid = -1;
    fmrb_err_t result = fmrb_app_spawn_app(app_name, &new_pid);
    mrb_iv_set(mrb, self, mrb_intern_lit(mrb, "@last_spawn_err"),
               mrb_fixnum_value(result == FMRB_OK ? 0 : (mrb_int)result));

    if (result == FMRB_OK) {
        FMRB_LOGI(TAG, "App %s spawned successfully with PID %d", app_name, new_pid);
        return mrb_fixnum_value(new_pid);
    } else {
        FMRB_LOGE(TAG, "Failed to spawn app: %s (error=%d)", app_name, result);
        return mrb_nil_value();
    }
}

static mrb_value mrb_kernel_set_ready(mrb_state *mrb, mrb_value self)
{
    fmrb_kernel_set_ready();
    return mrb_nil_value();
}

// Kernel#check_protocol_version(timeout_ms = 5000) -> bool
// Check protocol version with host
static mrb_value mrb_kernel_check_protocol_version(mrb_state *mrb, mrb_value self)
{
    mrb_int timeout_ms = 5000;  // Default 5 seconds
    mrb_get_args(mrb, "|i", &timeout_ms);

    FMRB_LOGI(TAG, "Checking protocol version (timeout=%d ms)...", (int)timeout_ms);

    fmrb_err_t ret = fmrb_transport_check_version((uint32_t)timeout_ms);

    if (ret == FMRB_OK) {
        FMRB_LOGI(TAG, "Protocol version check succeeded");
        return mrb_true_value();
    } else {
        FMRB_LOGE(TAG, "Protocol version check failed: %d", ret);
        return mrb_false_value();
    }
}

// Kernel#check_ga_version(timeout_ms = 5000) -> bool
// Check Graphics-Audio firmware version with host
static mrb_value mrb_kernel_check_ga_version(mrb_state *mrb, mrb_value self)
{
    mrb_int timeout_ms = 5000;
    mrb_get_args(mrb, "|i", &timeout_ms);

    FMRB_LOGI(TAG, "Checking GA firmware version (timeout=%d ms)...", (int)timeout_ms);

    fmrb_err_t ret = fmrb_transport_check_ga_version((uint32_t)timeout_ms);

    if (ret == FMRB_OK) {
        FMRB_LOGI(TAG, "GA version check succeeded");
        return mrb_true_value();
    } else {
        FMRB_LOGE(TAG, "GA version check failed: %d", ret);
        return mrb_false_value();
    }
}

// Kernel#_set_error_led(level) -> nil
// Set the Status LED error pattern (see FmrbConst::LED_ERR_*).
static mrb_value mrb_kernel_set_error_led(mrb_state *mrb, mrb_value self)
{
    mrb_int level;
    mrb_get_args(mrb, "i", &level);
    status_led_set_error((int)level);
    return mrb_nil_value();
}

// FmrbKernel.boot_complete! -> nil
// Signal that the desktop boot animation has finished and the system is
// fully interactive. Switches the green status LED from the fast boot
// blink to the slow heartbeat. Callable from any mruby VM (class method)
// since the status_led state is process-global.
static mrb_value mrb_kernel_boot_complete(mrb_state *mrb, mrb_value self)
{
    status_led_set_boot_complete();
    return mrb_nil_value();
}

// FmrbKernel#_set_hid_target(pid) - Set HID event target app
static mrb_value mrb_kernel_set_hid_target(mrb_state *mrb, mrb_value self)
{
    mrb_int pid;
    mrb_get_args(mrb, "i", &pid);

    if (pid < 0 || pid > 255) {
        mrb_raise(mrb, E_ARGUMENT_ERROR, "Invalid PID");
    }

    fmrb_err_t ret = fmrb_kernel_set_hid_target((uint8_t)pid);
    if (ret != FMRB_OK) {
        mrb_raise(mrb, E_RUNTIME_ERROR, "Failed to set HID target");
    }

    return mrb_nil_value();
}

// FmrbKernel#_set_focused_window(window_id) - Set focused window ID
static mrb_value mrb_kernel_set_focused_window(mrb_state *mrb, mrb_value self)
{
    mrb_int window_id;
    mrb_get_args(mrb, "i", &window_id);

    if (window_id < 0 || window_id > 255) {
        mrb_raise(mrb, E_ARGUMENT_ERROR, "Invalid window ID");
    }

    fmrb_err_t ret = fmrb_kernel_set_focused_window((uint8_t)window_id);
    if (ret != FMRB_OK) {
        mrb_raise(mrb, E_RUNTIME_ERROR, "Failed to set focused window");
    }

    return mrb_nil_value();
}

// FmrbKernel#_get_window_list() -> Array of hashes
// Returns list of active windows with position and size info
static mrb_value mrb_kernel_get_window_list(mrb_state *mrb, mrb_value self)
{
    fmrb_window_info_t windows[FMRB_MAX_APPS];
    int32_t count = fmrb_app_get_window_list(windows, FMRB_MAX_APPS);

    // Create Ruby array
    mrb_value array = mrb_ary_new_capa(mrb, count);

    for (int32_t i = 0; i < count; i++) {
        // Create hash for each window: {pid:, app_name:, x:, y:, width:, height:, z_order:}
        mrb_value hash = mrb_hash_new(mrb);
        mrb_hash_set(mrb, hash, mrb_symbol_value(mrb_intern_cstr(mrb, "pid")),
                     mrb_fixnum_value(windows[i].pid));
        mrb_hash_set(mrb, hash, mrb_symbol_value(mrb_intern_cstr(mrb, "app_name")),
                     mrb_str_new_cstr(mrb, windows[i].app_name));
        mrb_hash_set(mrb, hash, mrb_symbol_value(mrb_intern_cstr(mrb, "x")),
                     mrb_fixnum_value(windows[i].x));
        mrb_hash_set(mrb, hash, mrb_symbol_value(mrb_intern_cstr(mrb, "y")),
                     mrb_fixnum_value(windows[i].y));
        mrb_hash_set(mrb, hash, mrb_symbol_value(mrb_intern_cstr(mrb, "width")),
                     mrb_fixnum_value(windows[i].width));
        mrb_hash_set(mrb, hash, mrb_symbol_value(mrb_intern_cstr(mrb, "height")),
                     mrb_fixnum_value(windows[i].height));
        mrb_hash_set(mrb, hash, mrb_symbol_value(mrb_intern_cstr(mrb, "z_order")),
                     mrb_fixnum_value(windows[i].z_order));
        mrb_hash_set(mrb, hash, mrb_symbol_value(mrb_intern_cstr(mrb, "fullscreen")),
                     mrb_bool_value(windows[i].fullscreen));
        mrb_hash_set(mrb, hash, mrb_symbol_value(mrb_intern_cstr(mrb, "resizable")),
                     mrb_bool_value(windows[i].resizable));
        mrb_hash_set(mrb, hash, mrb_symbol_value(mrb_intern_cstr(mrb, "min_width")),
                     mrb_fixnum_value(windows[i].min_width));
        mrb_hash_set(mrb, hash, mrb_symbol_value(mrb_intern_cstr(mrb, "min_height")),
                     mrb_fixnum_value(windows[i].min_height));
        mrb_hash_set(mrb, hash, mrb_symbol_value(mrb_intern_cstr(mrb, "frameless")),
                     mrb_bool_value(windows[i].frameless));
        mrb_hash_set(mrb, hash, mrb_symbol_value(mrb_intern_cstr(mrb, "drag")),
                     mrb_fixnum_value(windows[i].drag));

        mrb_ary_push(mrb, array, hash);
    }

    return array;
}

// FmrbKernel#_window_hit?(pid, x, y) -> bool: a press at window-relative
// (x, y) hits this window -- inside the hit shape a frameless window declared,
// or anywhere in its rectangle (fmrb_app_window_hit_at). No round trip.
static mrb_value mrb_kernel_window_hit(mrb_state *mrb, mrb_value self)
{
    mrb_int pid, x, y;
    mrb_get_args(mrb, "iii", &pid, &x, &y);
    if (pid < 0 || pid > 0xFF) return mrb_true_value();
    return mrb_bool_value(
        fmrb_app_window_hit_at((uint8_t)pid, (int16_t)x, (int16_t)y));
}

// FmrbKernel#_window_list_gen() -> Integer: changes whenever a window's
// place changes, an app's own move included (fmrb_app_window_list_gen).
static mrb_value mrb_kernel_window_list_gen(mrb_state *mrb, mrb_value self)
{
    (void)mrb; (void)self;
    return mrb_fixnum_value((mrb_int)(fmrb_app_window_list_gen() & 0x3FFFFFFFu));
}

// Internal helper shared by _send_raw_message / _try_send_raw_message.
// timeout_ms: ticks to wait for queue space. Use 0 for non-blocking send.
static mrb_value kernel_send_raw_message_impl(mrb_state *mrb, mrb_value self, uint32_t timeout_ms)
{
    mrb_int dest_pid, msg_type;
    mrb_value data_val;
    mrb_get_args(mrb, "iiS", &dest_pid, &msg_type, &data_val);

    // Get binary data
    const char* data_ptr = RSTRING_PTR(data_val);
    mrb_int data_len = RSTRING_LEN(data_val);

    if (data_len > FMRB_MAX_MSG_PAYLOAD_SIZE) {
        mrb_raisef(mrb, E_ARGUMENT_ERROR, "Message data too large: %d bytes (max %d)",
                   data_len, FMRB_MAX_MSG_PAYLOAD_SIZE);
    }

    // Create message
    fmrb_msg_t msg = {
        .type = (uint8_t)msg_type,
        .src_pid = PROC_ID_KERNEL,
        .size = (uint16_t)data_len
    };
    memcpy(msg.data, data_ptr, data_len);

    // Send message
    fmrb_err_t ret = fmrb_msg_send((uint8_t)dest_pid, &msg, timeout_ms);

    return mrb_bool_value(ret == FMRB_OK);
}

// FmrbKernel#_send_raw_message(dest_pid, msg_type, data) -> bool
// Send raw binary message to another process (blocking up to 100 ms)
static mrb_value mrb_kernel_send_raw_message(mrb_state *mrb, mrb_value self)
{
    return kernel_send_raw_message_impl(mrb, self, 100);
}

// FmrbKernel#_try_send_raw_message(dest_pid, msg_type, data) -> bool
// Non-blocking variant: returns false immediately if the destination queue
// is full. Use for high-rate, drop-tolerant messages such as resize-preview
// updates, where blocking the kernel for 100 ms per send causes the router
// to fall behind the mouse cursor.
static mrb_value mrb_kernel_try_send_raw_message(mrb_state *mrb, mrb_value self)
{
    return kernel_send_raw_message_impl(mrb, self, 0);
}

// FmrbKernel#_bring_to_front(pid) -> bool
// Bring window to front
static mrb_value mrb_kernel_bring_to_front(mrb_state *mrb, mrb_value self)
{
    mrb_int pid;
    mrb_get_args(mrb, "i", &pid);

    if (pid < 0 || pid > 255) {
        mrb_raise(mrb, E_ARGUMENT_ERROR, "Invalid PID");
    }

    fmrb_err_t ret = fmrb_app_bring_to_front((uint8_t)pid);
    return mrb_bool_value(ret == FMRB_OK);
}

// FmrbKernel#_update_window_position(pid, x, y) -> bool
// Update window position for drag and drop
static mrb_value mrb_kernel_update_window_position(mrb_state *mrb, mrb_value self)
{
    mrb_int pid, x, y;
    mrb_get_args(mrb, "iii", &pid, &x, &y);

    if (pid < 0 || pid > 255) {
        mrb_raise(mrb, E_ARGUMENT_ERROR, "Invalid PID");
    }

    if (x < 0 || x > 65535 || y < 0 || y > 65535) {
        mrb_raise(mrb, E_ARGUMENT_ERROR, "Invalid position");
    }

    fmrb_err_t ret = fmrb_app_update_window_position((uint8_t)pid, (uint16_t)x, (uint16_t)y);
    return mrb_bool_value(ret == FMRB_OK);
}

// Single-app boot (system_conf boot_mode / startup_app / startup_app_retries).
// FmrbKernel#_boot_mode -> 0 desktop, 1 app, 2 setup (fmrb_boot_mode_t)
static mrb_value mrb_kernel_boot_mode(mrb_state *mrb, mrb_value self)
{
    const fmrb_system_config_t *conf = fmrb_kernel_get_config();
    return mrb_fixnum_value(conf ? conf->boot_mode : FMRB_BOOT_MODE_DESKTOP);
}

// FmrbKernel#_startup_app_retries -> Integer
static mrb_value mrb_kernel_startup_app_retries(mrb_state *mrb, mrb_value self)
{
    const fmrb_system_config_t *conf = fmrb_kernel_get_config();
    return mrb_fixnum_value(conf ? conf->startup_app_retries : 0);
}

// FmrbKernel#_startup_app -> String ("" when none)
static mrb_value mrb_kernel_startup_app(mrb_state *mrb, mrb_value self)
{
    return mrb_str_new_cstr(mrb, fmrb_kernel_startup_app());
}

// FmrbKernel#_screen_width / _screen_height -> the size a fullscreen window
// gets (fmrb_kernel_fullscreen_size): the display minus its margins, or
// Modern's screen on the native compositor's wide one.
static mrb_value mrb_kernel_screen_width(mrb_state *mrb, mrb_value self)
{
    uint16_t w = 0, h = 0;
    fmrb_kernel_fullscreen_size(&w, &h);
    return mrb_fixnum_value(w);
}

static mrb_value mrb_kernel_screen_height(mrb_state *mrb, mrb_value self)
{
    uint16_t w = 0, h = 0;
    fmrb_kernel_fullscreen_size(&w, &h);
    return mrb_fixnum_value(h);
}

// FmrbKernel#_display_width -> the whole panel, margins included: the width
// the halt screen is drawn at (fmrb_kernel_show_halt).
static mrb_value mrb_kernel_display_width(mrb_state *mrb, mrb_value self)
{
    const fmrb_system_config_t *conf = fmrb_kernel_get_config();
    return mrb_fixnum_value(conf ? conf->display_width : 0);
}

// FmrbKernel#_show_halt(text) -> true/false
static mrb_value mrb_kernel_show_halt(mrb_state *mrb, mrb_value self)
{
    const char *text;
    mrb_get_args(mrb, "z", &text);
    return mrb_bool_value(fmrb_kernel_show_halt(text) == FMRB_OK);
}

// FmrbKernel#_show_setup() -> true/false (the setup mode's screen)
static mrb_value mrb_kernel_show_setup(mrb_state *mrb, mrb_value self)
{
    return mrb_bool_value(fmrb_kernel_show_setup() == FMRB_OK);
}

// FmrbKernel#_clear_halt() -> true when a halt screen was taken down
static mrb_value mrb_kernel_clear_halt(mrb_state *mrb, mrb_value self)
{
    return mrb_bool_value(fmrb_kernel_clear_halt());
}

// FmrbKernel#_get_sync_files() -> Array of Hashes [{src: "...", dest: "..."}, ...]
static mrb_value mrb_kernel_get_sync_files(mrb_state *mrb, mrb_value self)
{
    fmrb_sync_file_entry_t entries[8];
    int count = fmrb_kernel_get_sync_files(entries, 8);

    mrb_value array = mrb_ary_new_capa(mrb, count);
    for (int i = 0; i < count; i++) {
        mrb_value hash = mrb_hash_new(mrb);
        mrb_hash_set(mrb, hash, mrb_symbol_value(mrb_intern_cstr(mrb, "src")),
                     mrb_str_new_cstr(mrb, entries[i].src));
        mrb_hash_set(mrb, hash, mrb_symbol_value(mrb_intern_cstr(mrb, "dest")),
                     mrb_str_new_cstr(mrb, entries[i].dest));
        mrb_ary_push(mrb, array, hash);
    }
    return array;
}

// FmrbKernel#_sync_file(src, dest) -> true/false
static mrb_value mrb_kernel_sync_file(mrb_state *mrb, mrb_value self)
{
    const char *src, *dest;
    mrb_get_args(mrb, "zz", &src, &dest);

    fmrb_err_t ret = fmrb_kernel_sync_file(src, dest);
    return mrb_bool_value(ret == FMRB_OK);
}

// FmrbKernel#_update_window_size(pid, width, height) -> bool
// Update window size for resize operation
static mrb_value mrb_kernel_update_window_size(mrb_state *mrb, mrb_value self)
{
    mrb_int pid, width, height;
    mrb_get_args(mrb, "iii", &pid, &width, &height);

    if (pid < 0 || pid > 255) {
        mrb_raise(mrb, E_ARGUMENT_ERROR, "Invalid PID");
    }

    if (width < 0 || width > 65535 || height < 0 || height > 65535) {
        mrb_raise(mrb, E_ARGUMENT_ERROR, "Invalid size");
    }

    fmrb_err_t ret = fmrb_app_update_window_size((uint8_t)pid, (uint16_t)width, (uint16_t)height);
    return mrb_bool_value(ret == FMRB_OK);
}

// FmrbKernel#_toggle_window_max(pid) -> bool
// Maximize a window, or put a maximized one back (fmrb_app_layout.h).
static mrb_value mrb_kernel_toggle_window_max(mrb_state *mrb, mrb_value self)
{
    mrb_int pid;
    mrb_get_args(mrb, "i", &pid);
    return mrb_bool_value(fmrb_app_layout_apply((int)pid, FMRB_LAYOUT_DO_TOGGLE, "its title bar"));
}

// FmrbKernel#_set_app_fullscreen(pid, on, width, height) -> bool
// Switch a running app between windowed and fullscreen (no respawn).
static mrb_value mrb_kernel_set_app_fullscreen(mrb_state *mrb, mrb_value self)
{
    mrb_int pid, width, height;
    mrb_bool on;
    mrb_get_args(mrb, "ibii", &pid, &on, &width, &height);

    if (pid < 0 || pid > 255) {
        mrb_raise(mrb, E_ARGUMENT_ERROR, "Invalid PID");
    }
    if (width < 0 || width > 65535 || height < 0 || height > 65535) {
        mrb_raise(mrb, E_ARGUMENT_ERROR, "Invalid size");
    }

    fmrb_err_t ret = fmrb_app_set_fullscreen((uint8_t)pid, on ? true : false,
                                            (uint16_t)width, (uint16_t)height);
    return mrb_bool_value(ret == FMRB_OK);
}

// FmrbKernel#_screen_mode_size(pid) -> [w, h] or nil
// The screen the display switches to while the app is the fullscreen top
// (fmrb_app_pid_screen_mode_size). nil means it keeps the base screen.
static mrb_value mrb_kernel_screen_mode_size(mrb_state *mrb, mrb_value self)
{
    mrb_int pid;
    mrb_get_args(mrb, "i", &pid);
    uint16_t w = 0, h = 0;
    if (pid < 0 || pid > 255 || !fmrb_app_pid_screen_mode_size((uint8_t)pid, &w, &h)) {
        return mrb_nil_value();
    }
    mrb_value ary = mrb_ary_new_capa(mrb, 2);
    mrb_ary_push(mrb, ary, mrb_fixnum_value(w));
    mrb_ary_push(mrb, ary, mrb_fixnum_value(h));
    return ary;
}

// FmrbKernel#_fullscreen_size(pid) -> [w, h]
// The size a fullscreen window of the app gets (fmrb_app_fullscreen_size).
static mrb_value mrb_kernel_fullscreen_size(mrb_state *mrb, mrb_value self)
{
    mrb_int pid;
    mrb_get_args(mrb, "i", &pid);
    uint16_t w = 0, h = 0;
    fmrb_app_fullscreen_size((uint8_t)(pid < 0 || pid > 255 ? 255 : pid), &w, &h);
    mrb_value ary = mrb_ary_new_capa(mrb, 2);
    mrb_ary_push(mrb, ary, mrb_fixnum_value(w));
    mrb_ary_push(mrb, ary, mrb_fixnum_value(h));
    return ary;
}

// FmrbKernel#_set_app_screen_mode(pid, width, height) -> bool
// Give the app's main canvas the screen _screen_mode_size gave, or give the
// base screen back (0, 0). See fmrb_app_set_screen_mode for the order to keep with
// the resize.
static mrb_value mrb_kernel_set_app_screen_mode(mrb_state *mrb, mrb_value self)
{
    mrb_int pid, width, height;
    mrb_get_args(mrb, "iii", &pid, &width, &height);
    if (pid < 0 || pid > 255) {
        mrb_raise(mrb, E_ARGUMENT_ERROR, "Invalid PID");
    }
    if (width < 0 || width > 65535 || height < 0 || height > 65535) {
        mrb_raise(mrb, E_ARGUMENT_ERROR, "Invalid size");
    }
    fmrb_err_t ret = fmrb_app_set_screen_mode((uint8_t)pid, (uint16_t)width, (uint16_t)height);
    return mrb_bool_value(ret == FMRB_OK);
}

// FmrbKernel#_mark_expected_stop(pid) -> true/false
// Note that this app is ending because it was asked to, before the kernel
// asks it. See fmrb_app.h expected_stop.
static mrb_value mrb_kernel_mark_expected_stop(mrb_state *mrb, mrb_value self)
{
    mrb_int pid;
    mrb_get_args(mrb, "i", &pid);
    return mrb_bool_value(fmrb_app_mark_expected_stop((int32_t)pid));
}

// FmrbKernel#_get_app_info(pid) -> Hash or nil
// Returns { load_mode: Int, path: String, name: String }
static mrb_value mrb_kernel_get_app_info(mrb_state *mrb, mrb_value self)
{
    mrb_int pid;
    mrb_get_args(mrb, "i", &pid);

    fmrb_app_task_context_t *ctx = fmrb_app_get_context_by_id((int32_t)pid);
    if (!ctx) {
        return mrb_nil_value();
    }

    mrb_value hash = mrb_hash_new_capa(mrb, 4);
    mrb_hash_set(mrb, hash, mrb_symbol_value(mrb_intern_cstr(mrb, "load_mode")),
                 mrb_fixnum_value(ctx->load_mode));
    mrb_hash_set(mrb, hash, mrb_symbol_value(mrb_intern_cstr(mrb, "name")),
                 mrb_str_new_cstr(mrb, ctx->app_name));
    mrb_hash_set(mrb, hash, mrb_symbol_value(mrb_intern_cstr(mrb, "fullscreen")),
                 mrb_bool_value(ctx->fullscreen));
    mrb_hash_set(mrb, hash, mrb_symbol_value(mrb_intern_cstr(mrb, "fullscreen_switchable")),
                 mrb_bool_value(ctx->fullscreen_switchable));
    // headless is default_window_mode = "background": no canvas is ever
    // created, so such an app neither reports itself started nor deserves a
    // starting indicator.
    mrb_hash_set(mrb, hash, mrb_symbol_value(mrb_intern_cstr(mrb, "headless")),
                 mrb_bool_value(ctx->headless));
    // Whether this app is ending (or ended) because it was asked to. Read at
    // exit, before the slot is reaped, to tell a kill from a crash.
    mrb_hash_set(mrb, hash, mrb_symbol_value(mrb_intern_cstr(mrb, "expected_stop")),
                 mrb_bool_value(ctx->expected_stop));

    if (ctx->load_mode == FMRB_LOAD_MODE_FILE && ctx->load_data) {
        mrb_hash_set(mrb, hash, mrb_symbol_value(mrb_intern_cstr(mrb, "path")),
                     mrb_str_new_cstr(mrb, (const char *)ctx->load_data));
    } else if (ctx->load_mode == FMRB_LOAD_MODE_BYTECODE && ctx->filepath[0] != '\0') {
        // a built-in app's builtin_path (default/transfer)
        mrb_hash_set(mrb, hash, mrb_symbol_value(mrb_intern_cstr(mrb, "path")),
                     mrb_str_new_cstr(mrb, ctx->filepath));
    }

    // Expose VM type as a symbol so the kernel can route behavior per runtime
    const char *vm_sym = "native";
    switch (ctx->vm_type) {
        case FMRB_VM_TYPE_MRUBY:       vm_sym = "mruby"; break;
        case FMRB_VM_TYPE_LUA:         vm_sym = "lua";   break;
        case FMRB_VM_TYPE_BASIC:       vm_sym = "basic"; break;
        case FMRB_VM_TYPE_MICROPYTHON: vm_sym = "micropython"; break;
        case FMRB_VM_TYPE_WASM:        vm_sym = "wasm"; break;
        default: break;
    }
    mrb_hash_set(mrb, hash, mrb_symbol_value(mrb_intern_cstr(mrb, "vm_type")),
                 mrb_symbol_value(mrb_intern_cstr(mrb, vm_sym)));

    return hash;
}


// FmrbKernel#_get_last_error -> Hash {name:, error:} or nil
static mrb_value mrb_kernel_get_last_error(mrb_state *mrb, mrb_value self)
{
    const char *name = fmrb_app_get_last_error_name();
    const char *msg = fmrb_app_get_last_error_msg();

    if (name[0] == '\0') {
        return mrb_nil_value();
    }

    mrb_value hash = mrb_hash_new_capa(mrb, 2);
    mrb_hash_set(mrb, hash, mrb_symbol_value(mrb_intern_cstr(mrb, "name")),
                 mrb_str_new_cstr(mrb, name));
    mrb_hash_set(mrb, hash, mrb_symbol_value(mrb_intern_cstr(mrb, "error")),
                 mrb_str_new_cstr(mrb, msg));
    return hash;
}

// Kernel#_suspend_app(pid) -> true/false
static mrb_value mrb_kernel_suspend_app(mrb_state *mrb, mrb_value self)
{
    mrb_int pid;
    mrb_get_args(mrb, "i", &pid);
    return fmrb_app_suspend((int32_t)pid) ? mrb_true_value() : mrb_false_value();
}

// Kernel#_resume_app(pid) -> true/false
static mrb_value mrb_kernel_resume_app(mrb_state *mrb, mrb_value self)
{
    mrb_int pid;
    mrb_get_args(mrb, "i", &pid);
    return fmrb_app_resume((int32_t)pid) ? mrb_true_value() : mrb_false_value();
}

// Kernel#_reap_app(pid) -> true/false
// Delete the FreeRTOS task associated with pid after the app has self-cleaned
// and parked itself. Idempotent: true if already reaped.
static mrb_value mrb_kernel_reap_app(mrb_state *mrb, mrb_value self)
{
    mrb_int pid;
    mrb_get_args(mrb, "i", &pid);
    return fmrb_app_reap((int32_t)pid) ? mrb_true_value() : mrb_false_value();
}

// FmrbKernel#_sync_time_to_host() -> true/false
// Send current system time (and TZ) to graphics-audio side via CONTROL SET_TIME
static mrb_value mrb_kernel_sync_time_to_host(mrb_state *mrb, mrb_value self)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);

    fmrb_control_set_time_t cmd = {
        .tv_sec = (int64_t)tv.tv_sec,
        .tv_usec = (int32_t)tv.tv_usec
    };
    memset(cmd.tz, 0, sizeof(cmd.tz));
    const char *tz = getenv("TZ");
    if (tz) {
        strncpy(cmd.tz, tz, sizeof(cmd.tz) - 1);
    }

    fmrb_err_t ret = fmrb_transport_send(
        FMRB_LINK_TYPE_CONTROL,
        FMRB_LINK_CONTROL_SET_TIME,
        (const uint8_t*)&cmd,
        sizeof(cmd),
        FMRB_TRANSPORT_TIMEOUT_DEFAULT
    );

    return (ret == FMRB_OK) ? mrb_true_value() : mrb_false_value();
}

// ---- Kernel.send_message / receive_message / broadcast_message -------------
// The task-queue messages on the Kernel module. They live here, beside the
// other message code, so they use the body's fmrb_msg_t (fmrb_msg.h): the
// queue item is that struct, and a smaller private copy of it made a receive
// write past its local and shifted a sender's size and data by the src_pid
// field. The data stays limited to 64 bytes as these methods always said.
#define KERNEL_MSG_DATA_MAX 64

// Task ids these methods accept: the body's process ids, 0 up to PROC_ID_MAX
// (FMRB_MAX_APPS, the same ceiling the queue registry checks in fmrb_msg.c).
static void kernel_msg_check_task_id(mrb_state *mrb, mrb_int task_id)
{
    if (task_id < 0 || task_id >= PROC_ID_MAX) {
        mrb_raisef(mrb, E_ARGUMENT_ERROR, "Invalid task ID (must be 0-%d)",
                   (int)PROC_ID_MAX - 1);
    }
}

// Fill a message from Ruby arguments; the sender is the calling app.
static void kernel_msg_fill(mrb_state *mrb, fmrb_msg_t *msg, mrb_int msg_type,
                            const char *data, mrb_int data_len)
{
    if (data_len > KERNEL_MSG_DATA_MAX) {
        mrb_raise(mrb, E_ARGUMENT_ERROR, "Message data too large (max 64 bytes)");
    }
    fmrb_app_task_context_t *ctx = fmrb_current();
    memset(msg, 0, sizeof(*msg));
    msg->type = (fmrb_msg_type_t)msg_type;
    msg->src_pid = ctx ? ctx->app_id : PROC_ID_KERNEL;
    msg->size = (uint32_t)data_len;
    memcpy(msg->data, data, (size_t)data_len);
}

// Kernel.send_message(task_id, type, data, timeout_ms = 100) -> bool
static mrb_value mrb_kernel_mod_send_message(mrb_state *mrb, mrb_value self)
{
    mrb_int task_id, msg_type;
    char *data;
    mrb_int data_len;
    mrb_int timeout_ms = 100;
    mrb_get_args(mrb, "iis|i", &task_id, &msg_type, &data, &data_len, &timeout_ms);
    kernel_msg_check_task_id(mrb, task_id);

    fmrb_msg_t msg;
    kernel_msg_fill(mrb, &msg, msg_type, data, data_len);
    fmrb_err_t ret = fmrb_msg_send((fmrb_proc_id_t)task_id, &msg, (uint32_t)timeout_ms);
    return mrb_bool_value(ret == FMRB_OK);
}

// Kernel.receive_message(task_id, timeout_ms = 1000) -> [type, data] or nil
static mrb_value mrb_kernel_mod_receive_message(mrb_state *mrb, mrb_value self)
{
    mrb_int task_id;
    mrb_int timeout_ms = 1000;
    mrb_get_args(mrb, "i|i", &task_id, &timeout_ms);
    kernel_msg_check_task_id(mrb, task_id);

    fmrb_msg_t msg;
    fmrb_err_t ret = fmrb_msg_receive((fmrb_proc_id_t)task_id, &msg, (uint32_t)timeout_ms);
    if (ret == FMRB_ERR_TIMEOUT) {
        return mrb_nil_value();
    } else if (ret != FMRB_OK) {
        mrb_raisef(mrb, E_RUNTIME_ERROR, "Failed to receive message: %d", (int)ret);
    }
    uint32_t size = msg.size;
    if (size > FMRB_MAX_MSG_PAYLOAD_SIZE) size = FMRB_MAX_MSG_PAYLOAD_SIZE;

    mrb_value ary = mrb_ary_new_capa(mrb, 2);
    mrb_ary_push(mrb, ary, mrb_fixnum_value((mrb_int)msg.type));
    mrb_ary_push(mrb, ary, mrb_str_new(mrb, (const char *)msg.data, size));
    return ary;
}

// Kernel.broadcast_message(type, data, timeout_ms = 10) -> Integer
static mrb_value mrb_kernel_mod_broadcast_message(mrb_state *mrb, mrb_value self)
{
    mrb_int msg_type;
    char *data;
    mrb_int data_len;
    mrb_int timeout_ms = 10;
    mrb_get_args(mrb, "is|i", &msg_type, &data, &data_len, &timeout_ms);

    fmrb_msg_t msg;
    kernel_msg_fill(mrb, &msg, msg_type, data, data_len);
    return mrb_fixnum_value(fmrb_msg_broadcast(&msg, (uint32_t)timeout_ms));
}

// Kernel.message_queue_exists?(task_id) -> bool
static mrb_value mrb_kernel_mod_message_queue_exists(mrb_state *mrb, mrb_value self)
{
    mrb_int task_id;
    mrb_get_args(mrb, "i", &task_id);
    kernel_msg_check_task_id(mrb, task_id);
    return mrb_bool_value(fmrb_msg_queue_exists((fmrb_proc_id_t)task_id));
}

// Called from the gem's init (src/picoruby_fmrb_kernel.c).
void mrb_fmrb_kernel_msg_init(mrb_state *mrb)
{
    struct RClass *kernel_module = mrb->kernel_module;
    // The task ids, taken from the body's process ids (fmrb_task_config.h)
    mrb_define_const(mrb, kernel_module, "MSG_TASK_KERNEL", mrb_fixnum_value(PROC_ID_KERNEL));
    mrb_define_const(mrb, kernel_module, "MSG_TASK_HOST", mrb_fixnum_value(PROC_ID_HOST));
    mrb_define_const(mrb, kernel_module, "MSG_TASK_SYSTEM", mrb_fixnum_value(PROC_ID_SYSTEM_APP));
    mrb_define_module_function(mrb, kernel_module, "send_message", mrb_kernel_mod_send_message, MRB_ARGS_ARG(3, 1));
    mrb_define_module_function(mrb, kernel_module, "receive_message", mrb_kernel_mod_receive_message, MRB_ARGS_ARG(1, 1));
    mrb_define_module_function(mrb, kernel_module, "broadcast_message", mrb_kernel_mod_broadcast_message, MRB_ARGS_ARG(2, 1));
    mrb_define_module_function(mrb, kernel_module, "message_queue_exists?", mrb_kernel_mod_message_queue_exists, MRB_ARGS_REQ(1));
}

void mrb_fmrb_kernel_init(mrb_state *mrb)
{
    // Define FmrbKernel class
    struct RClass *handler_class = mrb_define_class(mrb, "FmrbKernel", mrb->object_class);
    mrb_define_method(mrb, handler_class, "_set_ready", mrb_kernel_set_ready, MRB_ARGS_NONE());
    mrb_define_method(mrb, handler_class, "_init", mrb_kernel_handler_init, MRB_ARGS_NONE());
    mrb_define_method(mrb, handler_class, "_poll_message", mrb_kernel_handler_poll_message, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, handler_class, "_spawn_app_req", mrb_kernel_handler_spawn_app_req, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, handler_class, "check_protocol_version", mrb_kernel_check_protocol_version, MRB_ARGS_OPT(1));
    mrb_define_method(mrb, handler_class, "check_ga_version", mrb_kernel_check_ga_version, MRB_ARGS_OPT(1));
    mrb_define_method(mrb, handler_class, "_set_error_led", mrb_kernel_set_error_led, MRB_ARGS_REQ(1));
    mrb_define_class_method(mrb, handler_class, "boot_complete!", mrb_kernel_boot_complete, MRB_ARGS_NONE());
    mrb_define_method(mrb, handler_class, "_get_window_list", mrb_kernel_get_window_list, MRB_ARGS_NONE());
    mrb_define_method(mrb, handler_class, "_window_list_gen", mrb_kernel_window_list_gen, MRB_ARGS_NONE());
    mrb_define_method(mrb, handler_class, "_window_hit?", mrb_kernel_window_hit, MRB_ARGS_REQ(3));
    mrb_define_method(mrb, handler_class, "_set_hid_target", mrb_kernel_set_hid_target, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, handler_class, "_set_focused_window", mrb_kernel_set_focused_window, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, handler_class, "_send_raw_message", mrb_kernel_send_raw_message, MRB_ARGS_REQ(3));
    mrb_define_method(mrb, handler_class, "_try_send_raw_message", mrb_kernel_try_send_raw_message, MRB_ARGS_REQ(3));
    mrb_define_method(mrb, handler_class, "_bring_to_front", mrb_kernel_bring_to_front, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, handler_class, "_update_window_position", mrb_kernel_update_window_position, MRB_ARGS_REQ(3));
    mrb_define_method(mrb, handler_class, "_update_window_size", mrb_kernel_update_window_size, MRB_ARGS_REQ(3));
    mrb_define_method(mrb, handler_class, "_toggle_window_max", mrb_kernel_toggle_window_max, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, handler_class, "_set_app_fullscreen", mrb_kernel_set_app_fullscreen, MRB_ARGS_REQ(4));
    mrb_define_method(mrb, handler_class, "_screen_mode_size", mrb_kernel_screen_mode_size, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, handler_class, "_fullscreen_size", mrb_kernel_fullscreen_size, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, handler_class, "_set_app_screen_mode", mrb_kernel_set_app_screen_mode, MRB_ARGS_REQ(3));
    mrb_define_method(mrb, handler_class, "_get_sync_files", mrb_kernel_get_sync_files, MRB_ARGS_NONE());
    mrb_define_method(mrb, handler_class, "_sync_file", mrb_kernel_sync_file, MRB_ARGS_REQ(2));
    mrb_define_method(mrb, handler_class, "_get_app_info", mrb_kernel_get_app_info, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, handler_class, "_mark_expected_stop", mrb_kernel_mark_expected_stop, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, handler_class, "_get_last_error", mrb_kernel_get_last_error, MRB_ARGS_NONE());
    mrb_define_method(mrb, handler_class, "_suspend_app", mrb_kernel_suspend_app, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, handler_class, "_resume_app", mrb_kernel_resume_app, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, handler_class, "_reap_app", mrb_kernel_reap_app, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, handler_class, "_sync_time_to_host", mrb_kernel_sync_time_to_host, MRB_ARGS_NONE());
    mrb_define_method(mrb, handler_class, "_boot_mode", mrb_kernel_boot_mode, MRB_ARGS_NONE());
    mrb_define_method(mrb, handler_class, "_startup_app_retries", mrb_kernel_startup_app_retries, MRB_ARGS_NONE());
    mrb_define_method(mrb, handler_class, "_startup_app", mrb_kernel_startup_app, MRB_ARGS_NONE());
    mrb_define_method(mrb, handler_class, "_show_halt", mrb_kernel_show_halt, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, handler_class, "_clear_halt", mrb_kernel_clear_halt, MRB_ARGS_NONE());
    mrb_define_method(mrb, handler_class, "_show_setup", mrb_kernel_show_setup, MRB_ARGS_NONE());
    mrb_define_method(mrb, handler_class, "_screen_width", mrb_kernel_screen_width, MRB_ARGS_NONE());
    mrb_define_method(mrb, handler_class, "_screen_height", mrb_kernel_screen_height, MRB_ARGS_NONE());
    mrb_define_method(mrb, handler_class, "_display_width", mrb_kernel_display_width, MRB_ARGS_NONE());

    // Note: Constants now defined in FmrbConst module (picoruby-fmrb-const gem)
}

void mrb_fmrb_kernel_final(mrb_state *mrb)
{
    // Cleanup if needed
}
