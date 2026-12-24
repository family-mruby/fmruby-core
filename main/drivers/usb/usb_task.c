#include <stdio.h>
#include <string.h>
#include <inttypes.h>
#include <math.h>

#include "esp_attr.h"
#include "fmrb_hal.h"
#include "fmrb_rtos.h"
#include "fmrb_task_config.h"
#include "fmrb_log.h"
#include "fmrb_printf.h"
#include "usb_task.h"
#include "host_task.h"
#include "boot.h"
#include "fmrb_kernel.h"
#include "fmrb_msg.h"
#include "status_led.h"

#include "usb/usb_host.h"
#include "usb/hid_host.h"
#include "usb/hid_usage_keyboard.h"
#include "usb/hid_usage_mouse.h"
#ifdef CONFIG_IDF_TARGET_ESP32P4
#include "hal/usb_dwc_ll.h"
#endif
#include "hid_report_parser.h"
#include "hid_device_config.h"
#include "fmrb_keymap.h"

static const char *TAG = "usb_task";

#define MAX_HID_DEVICES 4
#define MAX_GAMEPAD_DEVICES 2
#define MAX_GAMEPAD_BUTTONS 16
#define MAX_GAMEPAD_AXES 6
#define HID_CALLBACK_MUTEX_TIMEOUT_MS 10  // Timeout for mutex in callbacks (10ms)

// Custom protocol ID for gamepad (not in standard HID protocol enum)
#define HID_PROTOCOL_GAMEPAD 0xFF

// Vendor/Product IDs for supported gamepads
#define VID_SONY 0x054C
#define PID_PS5_DUALSENSE 0x0CE6
#define VID_LOGITECH 0x046D
#define PID_LOGITECH_F310 0xC216
#define PID_LOGITECH_F710 0xC219

// Vendor/Product IDs for devices with known control transfer issues
#define VID_SIPEED 0x359F
#define PID_NANOKVM_USB 0x3302

// Gamepad axis indices
#define GAMEPAD_AXIS_LEFT_X 0
#define GAMEPAD_AXIS_LEFT_Y 1
#define GAMEPAD_AXIS_RIGHT_X 2
#define GAMEPAD_AXIS_RIGHT_Y 3
#define GAMEPAD_AXIS_L2 4
#define GAMEPAD_AXIS_R2 5

typedef struct {
    hid_host_device_handle_t handle;
    uint8_t proto;
    bool connected;
    uint16_t vid;  // Vendor ID
    uint16_t pid;  // Product ID
    uint8_t dev_addr;  // USB device address (to identify sibling interfaces)
    uint8_t report_copy_len;  // Bytes to copy from report (device-type specific)
    bool dump_mode;  // True when descriptor fetch failed - dump raw reports for debugging
    uint8_t dump_count;  // Number of reports dumped so far (to limit output)
    uint32_t generation;  // Generation counter (incremented on connect/disconnect)
    // Per-device state
    hid_keyboard_input_report_boot_t prev_kbd_report;
    struct {
        int cursor_x;
        int cursor_y;
        double accum_x;  // Fractional accumulator for scaled X
        double accum_y;  // Fractional accumulator for scaled Y
        uint8_t prev_buttons;
        bool initialized;  // True after first screen size is known
        bool wheel_hint_logged;  // The "this mouse has a wheel" line is said once
    } mouse_state;
    struct {
        int gamepad_id;  // 0 or 1
        uint16_t prev_buttons;  // Button state bitmask (16 bits)
        int16_t prev_axes[MAX_GAMEPAD_AXES];  // Previous axis values
        uint8_t prev_hat;  // Previous HAT switch value
    } gamepad_state;
    hid_mouse_report_layout_t report_layout;  // Parsed HID report layout for mouse
    hid_gamepad_report_layout_t gamepad_layout;  // Parsed gamepad report layout from TOML
} hid_device_info_t;

// Task handles and state
static fmrb_task_handle_t g_usb_lib_task_handle = NULL;
static fmrb_task_handle_t g_hid_task_handle = NULL;
static volatile int g_usb_running = 0;
static volatile int g_usb_lib_task_exited = 0;
static volatile int g_hid_task_exited = 0;

// Device tracking. PSRAM, like g_input_reports: the HID host driver calls us
// back in task context, and report bytes reach us through a stack copy, so
// nothing here is touched by an ISR or handed to the USB DMA.
EXT_RAM_BSS_ATTR static hid_device_info_t g_hid_devices[MAX_HID_DEVICES];
static fmrb_semaphore_t g_hid_devices_mutex = NULL;

// Raw report subscribers: per-slot PID that wants raw HID reports forwarded
// (0 = no subscriber). Used by the HID Inspector app to receive bytes even
// when normal interpretation fails. Protected by g_hid_devices_mutex.
static uint16_t g_raw_report_subscribers[MAX_HID_DEVICES] = {0};

// Per-slot last raw-forward tick, to rate-limit forwarding. A mouse can emit
// ~125 reports/s; forwarding all of them floods the subscriber's 32-deep
// message queue while it is busy drawing. ~15Hz is ample for the Inspector's
// human-driven diff sampling and keeps queue/GFX load low. Accessed only from
// the HID task loop.
static fmrb_tick_t g_raw_report_last_tick[MAX_HID_DEVICES] = {0};
#define RAW_REPORT_MIN_INTERVAL_MS 67  // ~15Hz

// Maximum raw report bytes forwarded to a subscriber. Mouse reports are far
// smaller; the cap keeps the msgpack payload within FMRB_MAX_MSG_PAYLOAD_SIZE.
#define RAW_REPORT_FORWARD_MAX 32

// Trailing-flush state for raw forwarding. Instead of dropping reports that
// arrive inside the rate-limit window (which loses the LAST report of a
// gesture — button release, final motion — so the Inspector shows a stale
// value), we keep the latest report per slot as "pending" and flush it from
// the HID task loop at the rate limit. The trailing report is therefore
// always delivered (within one loop iteration). Accessed only from the HID
// task, so no extra locking is needed beyond the subscriber-pid read.
static uint8_t  g_raw_pending[MAX_HID_DEVICES] = {0};
static uint16_t g_raw_pending_pid[MAX_HID_DEVICES] = {0};
static uint16_t g_raw_pending_vid[MAX_HID_DEVICES] = {0};
static uint16_t g_raw_pending_dev_pid[MAX_HID_DEVICES] = {0};
static uint8_t  g_raw_pending_len[MAX_HID_DEVICES] = {0};
static uint8_t  g_raw_pending_data[MAX_HID_DEVICES][RAW_REPORT_FORWARD_MAX];

// Input report structure for queueing raw reports from callback
typedef struct {
    int8_t slot_index;  // Device slot index (0-3), -1 if invalid
    uint32_t generation;  // Generation counter (to detect stale reports)
    uint8_t report_data[64];  // Reduced from 128 (max is PS5=64B)
    uint8_t report_len;  // Actual length copied
} hid_input_report_t;

// Input report ring buffer (for deferred processing from callbacks)
#define INPUT_REPORT_QUEUE_SIZE 16  // Large enough to avoid overflow under normal load
EXT_RAM_BSS_ATTR static hid_input_report_t g_input_reports[INPUT_REPORT_QUEUE_SIZE];
static volatile int g_input_report_head = 0;  // Write index
static volatile int g_input_report_tail = 0;  // Read index
static volatile bool g_input_report_overflow = false;  // Ring overflow flag

// ---- Input report health (doc/kanji_input/report/k3c_input_stall.md) -------
//
// A pointer that stops can stop before the host task: this task does not
// run, or a report is dropped here without a word. These count it, all in
// this task (the interface callback runs from hid_host_handle_events below),
// and input_health_tick says so at most every 5 s when something is off: a
// pass of this task's loop far over its 100 ms wait, reports dropped in the
// callback (device lock not taken in 1 ms), and mouse moves the host queue
// refused. The longest silence between two motion reports goes with it as
// context only: a hand at rest makes the same silence as a receiver that
// lost its mouse, so it is not a reason to log by itself.
#define USB_LOOP_SLOW_MS 300
#define MOUSE_GAP_IGNORE_MS 10000
EXT_RAM_BSS_ATTR static uint32_t s_mouse_motion_n, s_mouse_last_motion_ms, s_mouse_gap_max_ms;
EXT_RAM_BSS_ATTR static uint32_t s_usb_loop_last_ms, s_usb_loop_max_ms, s_usb_loop_max_end_ms;
EXT_RAM_BSS_ATTR static uint32_t s_usb_cb_drops, s_mouse_send_fails, s_input_health_ms;
static fmrb_spinlock_t g_input_report_spinlock = FMRB_SPINLOCK_INITIALIZER;

// Pending disconnect item with generation (to prevent slot reuse issues)
typedef struct {
    int8_t slot_index;   // Device slot index (0-3), -1 if invalid
    uint32_t generation; // Generation counter (must match to process)
} pending_disconnect_item_t;

// Pending disconnect ring buffer (for deferred cleanup from callbacks)
#define PENDING_DISCONNECT_QUEUE_SIZE 8  // Larger than MAX_HID_DEVICES to avoid overflow
static pending_disconnect_item_t g_pending_disconnects[PENDING_DISCONNECT_QUEUE_SIZE];
static volatile int g_pending_disconnect_head = 0;  // Write index
static volatile int g_pending_disconnect_tail = 0;  // Read index
static volatile bool g_pending_disconnect_overflow = false;  // Ring overflow flag
static volatile bool g_pending_disconnect_cleanup_needed = false;  // Full scan needed (mutex fail)
static fmrb_spinlock_t g_pending_disconnect_spinlock = FMRB_SPINLOCK_INITIALIZER;

// Pending protocol setup item (deferred from callback to task context)
// Used for both Boot devices (SET_PROTOCOL) and Non-boot mice (descriptor parse)
typedef struct {
    int8_t slot_index;   // Device slot index (0-3), -1 if invalid
    uint32_t generation; // Generation counter (must match to process)
    bool is_boot;        // true if Boot Interface device (needs SET_PROTOCOL(Boot))
    uint8_t proto;       // HID_PROTOCOL_KEYBOARD or HID_PROTOCOL_MOUSE
} pending_protocol_setup_item_t;

// Pending protocol setup ring buffer
#define PENDING_PROTOCOL_SETUP_QUEUE_SIZE 8
static pending_protocol_setup_item_t g_pending_protocol_setups[PENDING_PROTOCOL_SETUP_QUEUE_SIZE];
static volatile int g_pending_protocol_setup_head = 0;
static volatile int g_pending_protocol_setup_tail = 0;
static fmrb_spinlock_t g_pending_protocol_setup_spinlock = FMRB_SPINLOCK_INITIALIZER;

static void pending_protocol_setup_push(int8_t slot_index, uint32_t generation, bool is_boot, uint8_t proto)
{
    fmrb_enter_critical(&g_pending_protocol_setup_spinlock);
    int next_head = (g_pending_protocol_setup_head + 1) % PENDING_PROTOCOL_SETUP_QUEUE_SIZE;
    if (next_head != g_pending_protocol_setup_tail) {
        g_pending_protocol_setups[g_pending_protocol_setup_head].slot_index = slot_index;
        g_pending_protocol_setups[g_pending_protocol_setup_head].generation = generation;
        g_pending_protocol_setups[g_pending_protocol_setup_head].is_boot = is_boot;
        g_pending_protocol_setups[g_pending_protocol_setup_head].proto = proto;
        g_pending_protocol_setup_head = next_head;
    }
    fmrb_exit_critical(&g_pending_protocol_setup_spinlock);
}

static bool pending_protocol_setup_pop(pending_protocol_setup_item_t *item)
{
    fmrb_enter_critical(&g_pending_protocol_setup_spinlock);
    if (g_pending_protocol_setup_tail == g_pending_protocol_setup_head) {
        fmrb_exit_critical(&g_pending_protocol_setup_spinlock);
        return false;
    }
    *item = g_pending_protocol_setups[g_pending_protocol_setup_tail];
    g_pending_protocol_setup_tail = (g_pending_protocol_setup_tail + 1) % PENDING_PROTOCOL_SETUP_QUEUE_SIZE;
    fmrb_exit_critical(&g_pending_protocol_setup_spinlock);
    return true;
}

// Screen dimensions (shared for all mice). They follow the host's screen size,
// which the fullscreen high-resolution mode changes (doc/fullscreen_hires/).
static int g_screen_width = 0;
static int g_screen_height = 0;
static double g_mouse_scale_x = 1.0;
static double g_mouse_scale_y = 1.0;
// The screen mouse_scale_x/y are tuned for. On a larger screen the scale is
// multiplied by the ratio so the cursor keeps its on-screen speed: the
// system config's screen on Retro, Modern's standard 426x240 on Modern, so
// that the same hand movement crosses the same part of the monitor at either
// resolution Config offers (doc/modern_resolution) and in the fullscreen
// high-resolution mode. The setting itself stays as written. PSRAM: no new
// internal RAM statics.
EXT_RAM_BSS_ATTR static int g_base_width;
EXT_RAM_BSS_ATTR static int g_base_height;

// Forward declarations
static void usb_host_lib_task(void *arg);
static void hid_host_task(void *arg);
static void hid_host_interface_callback(hid_host_device_handle_t hid_device_handle,
                                         const hid_host_interface_event_t event,
                                         void *arg);

static void init_device_slots(void)
{
    for (int i = 0; i < MAX_HID_DEVICES; i++) {
        g_hid_devices[i].handle = NULL;
        g_hid_devices[i].proto = 0;
        g_hid_devices[i].connected = false;
        g_hid_devices[i].vid = 0;
        g_hid_devices[i].pid = 0;
        g_hid_devices[i].report_copy_len = 0;
        g_hid_devices[i].generation = 0;
        memset(&g_hid_devices[i].prev_kbd_report, 0, sizeof(hid_keyboard_input_report_boot_t));
        g_hid_devices[i].mouse_state.cursor_x = 0;
        g_hid_devices[i].mouse_state.cursor_y = 0;
        g_hid_devices[i].mouse_state.accum_x = 0.0;
        g_hid_devices[i].mouse_state.accum_y = 0.0;
        g_hid_devices[i].mouse_state.prev_buttons = 0;
        g_hid_devices[i].mouse_state.initialized = false;
        g_hid_devices[i].gamepad_state.gamepad_id = -1;
        g_hid_devices[i].gamepad_state.prev_buttons = 0;
        memset(g_hid_devices[i].gamepad_state.prev_axes, 0, sizeof(g_hid_devices[i].gamepad_state.prev_axes));
    }
}

// Push input report to ring buffer (called from callback - must be fast)
// IMPORTANT: No logging in this function (avoid callback bloat)
static void input_report_push(int8_t slot_index, uint32_t generation, const uint8_t *data, uint8_t len)
{
    // Critical section: update ring buffer atomically
    fmrb_enter_critical(&g_input_report_spinlock);

    int next_head = (g_input_report_head + 1) % INPUT_REPORT_QUEUE_SIZE;
    if (next_head == g_input_report_tail) {
        // Ring overflow - set flag (no logging here!)
        g_input_report_overflow = true;
    } else {
        // Copy report data to ring buffer
        g_input_reports[g_input_report_head].slot_index = slot_index;
        g_input_reports[g_input_report_head].generation = generation;
        g_input_reports[g_input_report_head].report_len = len;
        if (len > 0 && len <= sizeof(g_input_reports[g_input_report_head].report_data)) {
            memcpy(g_input_reports[g_input_report_head].report_data, data, len);
        }
        g_input_report_head = next_head;
    }

    fmrb_exit_critical(&g_input_report_spinlock);
}

// Pop input report from ring buffer (called from task context)
// Returns true if report was popped, false if ring is empty
static bool input_report_pop(hid_input_report_t *out_report)
{
    bool has_report = false;

    fmrb_enter_critical(&g_input_report_spinlock);

    if (g_input_report_tail != g_input_report_head) {
        // Copy report data from ring buffer
        memcpy(out_report, &g_input_reports[g_input_report_tail], sizeof(hid_input_report_t));
        g_input_report_tail = (g_input_report_tail + 1) % INPUT_REPORT_QUEUE_SIZE;
        has_report = true;
    }

    fmrb_exit_critical(&g_input_report_spinlock);

    return has_report;
}

// Check and clear input report overflow flag (called from task context)
static bool input_report_check_overflow(void)
{
    bool overflow = false;

    fmrb_enter_critical(&g_input_report_spinlock);
    overflow = g_input_report_overflow;
    g_input_report_overflow = false;
    fmrb_exit_critical(&g_input_report_spinlock);

    return overflow;
}

// Push slot_index+generation to pending disconnect ring (called from callback - must be fast)
// IMPORTANT: No logging in this function (avoid callback bloat)
static void pending_disconnect_push(int8_t slot_index, uint32_t generation)
{
    // Critical section: update ring buffer atomically
    fmrb_enter_critical(&g_pending_disconnect_spinlock);

    int next_head = (g_pending_disconnect_head + 1) % PENDING_DISCONNECT_QUEUE_SIZE;
    if (next_head == g_pending_disconnect_tail) {
        // Ring overflow - set flag to trigger full scan (no logging here!)
        g_pending_disconnect_overflow = true;
    } else {
        g_pending_disconnects[g_pending_disconnect_head].slot_index = slot_index;
        g_pending_disconnects[g_pending_disconnect_head].generation = generation;
        g_pending_disconnect_head = next_head;
    }

    fmrb_exit_critical(&g_pending_disconnect_spinlock);
}

// Pop disconnect item from pending disconnect ring (called from task context)
// Returns true if item was popped, false if ring is empty
static bool pending_disconnect_pop(pending_disconnect_item_t *out_item)
{
    bool has_item = false;

    fmrb_enter_critical(&g_pending_disconnect_spinlock);

    if (g_pending_disconnect_tail != g_pending_disconnect_head) {
        *out_item = g_pending_disconnects[g_pending_disconnect_tail];
        g_pending_disconnect_tail = (g_pending_disconnect_tail + 1) % PENDING_DISCONNECT_QUEUE_SIZE;
        has_item = true;
    }

    fmrb_exit_critical(&g_pending_disconnect_spinlock);

    return has_item;
}

// Check and clear overflow flag (called from task context)
static bool pending_disconnect_check_overflow(void)
{
    bool overflow = false;

    fmrb_enter_critical(&g_pending_disconnect_spinlock);
    overflow = g_pending_disconnect_overflow;
    g_pending_disconnect_overflow = false;
    fmrb_exit_critical(&g_pending_disconnect_spinlock);

    return overflow;
}

// Check and clear cleanup needed flag (called from task context)
static bool pending_disconnect_check_cleanup_needed(void)
{
    bool cleanup = false;

    fmrb_enter_critical(&g_pending_disconnect_spinlock);
    cleanup = g_pending_disconnect_cleanup_needed;
    g_pending_disconnect_cleanup_needed = false;
    fmrb_exit_critical(&g_pending_disconnect_spinlock);

    return cleanup;
}

// Request full cleanup scan (called from callback - must be fast)
static void pending_disconnect_request_cleanup(void)
{
    fmrb_enter_critical(&g_pending_disconnect_spinlock);
    g_pending_disconnect_cleanup_needed = true;
    fmrb_exit_critical(&g_pending_disconnect_spinlock);
}
// Snapshot connected devices for callers outside the USB task (e.g. Ruby
// FmrbApp.usb_devices). Uses a short mutex timeout so the Ruby VM is not
// blocked by transient HID activity.
int usb_task_get_device_info(fmrb_usb_device_info_t *out, int max_count)
{
    if (!out || max_count <= 0 || g_hid_devices_mutex == NULL) {
        return 0;
    }

    if (fmrb_semaphore_take(g_hid_devices_mutex, FMRB_MS_TO_TICKS(10)) != FMRB_TRUE) {
        return 0;
    }

    int written = 0;
    for (int i = 0; i < MAX_HID_DEVICES && written < max_count; i++) {
        if (!g_hid_devices[i].connected) continue;

        fmrb_usb_dev_type_t type;
        switch (g_hid_devices[i].proto) {
            case HID_PROTOCOL_KEYBOARD: type = FMRB_USB_DEV_TYPE_KEYBOARD; break;
            case HID_PROTOCOL_MOUSE:    type = FMRB_USB_DEV_TYPE_MOUSE;    break;
            case HID_PROTOCOL_GAMEPAD:  type = FMRB_USB_DEV_TYPE_GAMEPAD;  break;
            default:                    type = FMRB_USB_DEV_TYPE_OTHER;    break;
        }
        out[written].type     = (uint8_t)type;
        out[written].vid      = g_hid_devices[i].vid;
        out[written].pid      = g_hid_devices[i].pid;
        out[written].dev_addr = g_hid_devices[i].dev_addr;
        out[written].slot     = (int8_t)i;
        out[written].report_byte_len = g_hid_devices[i].report_layout.report_byte_len;
        out[written].layout_valid = (g_hid_devices[i].report_layout.x.found &&
                                     g_hid_devices[i].report_layout.y.found) ? 1 : 0;
        written++;
    }

    fmrb_semaphore_give(g_hid_devices_mutex);
    return written;
}

// Register/clear a raw-report subscriber PID for a device slot. Takes the
// device-list mutex so the dispatch loop sees a consistent value.
fmrb_err_t usb_task_subscribe_raw_reports(int8_t slot_index, uint16_t subscriber_pid)
{
    if (slot_index < 0 || slot_index >= MAX_HID_DEVICES || g_hid_devices_mutex == NULL) {
        return FMRB_ERR_INVALID_PARAM;
    }
    if (fmrb_semaphore_take(g_hid_devices_mutex, FMRB_MS_TO_TICKS(10)) != FMRB_TRUE) {
        return FMRB_ERR_TIMEOUT;
    }
    g_raw_report_subscribers[slot_index] = subscriber_pid;
    fmrb_semaphore_give(g_hid_devices_mutex);
    FMRB_LOGI(TAG, "Raw report subscribe: slot=%d pid=%d", slot_index, subscriber_pid);
    return FMRB_OK;
}

fmrb_err_t usb_task_unsubscribe_raw_reports(int8_t slot_index)
{
    if (slot_index < 0 || slot_index >= MAX_HID_DEVICES || g_hid_devices_mutex == NULL) {
        return FMRB_ERR_INVALID_PARAM;
    }
    if (fmrb_semaphore_take(g_hid_devices_mutex, FMRB_MS_TO_TICKS(10)) != FMRB_TRUE) {
        return FMRB_ERR_TIMEOUT;
    }
    g_raw_report_subscribers[slot_index] = 0;
    g_raw_pending[slot_index] = 0;
    fmrb_semaphore_give(g_hid_devices_mutex);
    FMRB_LOGI(TAG, "Raw report unsubscribe: slot=%d", slot_index);
    return FMRB_OK;
}

// Forward a raw HID report to a subscriber as an APP_CONTROL msgpack hash:
//   {"cmd":"hid_raw", "slot":i, "vid":v, "pid":p, "data":[b0,b1,...]}
// Each data byte is encoded as a uint8 (0xCC) for uniform sizing.
static void send_raw_report_to_subscriber(uint16_t pid, int8_t slot,
                                          uint16_t vid, uint16_t pid_dev,
                                          const uint8_t *data, uint8_t len)
{
    if (len > RAW_REPORT_FORWARD_MAX) {
        len = RAW_REPORT_FORWARD_MAX;
    }

    // Static (not on the caller's stack): fmrb_msg_t embeds a 176-byte payload
    // and this runs in the small (4KB) HID task. Only the single HID task calls
    // this, serialized within the dispatch loop, so reuse is safe. PSRAM:
    // fmrb_msg_send copies it into the queue.
    EXT_RAM_BSS_ATTR static fmrb_msg_t msg;
    msg.type = FMRB_MSG_TYPE_APP_CONTROL;
    msg.src_pid = PROC_ID_KERNEL;
    msg.size = 0;
    uint8_t *d = msg.data;
    size_t p = 0;

    d[p++] = 0x85;  // fixmap with 5 entries

    // "cmd" => "hid_raw"
    d[p++] = 0xA3; d[p++] = 'c'; d[p++] = 'm'; d[p++] = 'd';
    d[p++] = 0xA7; d[p++] = 'h'; d[p++] = 'i'; d[p++] = 'd';
    d[p++] = '_'; d[p++] = 'r'; d[p++] = 'a'; d[p++] = 'w';

    // "slot" => uint8
    d[p++] = 0xA4; d[p++] = 's'; d[p++] = 'l'; d[p++] = 'o'; d[p++] = 't';
    d[p++] = 0xCC; d[p++] = (uint8_t)slot;

    // "vid" => uint16
    d[p++] = 0xA3; d[p++] = 'v'; d[p++] = 'i'; d[p++] = 'd';
    d[p++] = 0xCD; d[p++] = (uint8_t)(vid >> 8); d[p++] = (uint8_t)(vid & 0xFF);

    // "pid" => uint16
    d[p++] = 0xA3; d[p++] = 'p'; d[p++] = 'i'; d[p++] = 'd';
    d[p++] = 0xCD; d[p++] = (uint8_t)(pid_dev >> 8); d[p++] = (uint8_t)(pid_dev & 0xFF);

    // "data" => array of uint8
    d[p++] = 0xA4; d[p++] = 'd'; d[p++] = 'a'; d[p++] = 't'; d[p++] = 'a';
    if (len <= 15) {
        d[p++] = (uint8_t)(0x90 | len);  // fixarray
    } else {
        d[p++] = 0xDC; d[p++] = 0x00; d[p++] = len;  // array16
    }
    for (uint8_t i = 0; i < len; i++) {
        d[p++] = 0xCC; d[p++] = data[i];
    }

    msg.size = (uint32_t)p;
    if (msg.size > FMRB_MAX_MSG_PAYLOAD_SIZE) {
        return;  // Should never happen given the cap, but stay safe
    }

    // Best-effort, fully non-blocking (timeout 0): the HID task must never
    // stall here. Reports are rate-limited by the caller, so a full queue is
    // rare; a dropped report is harmless for the Inspector's diff sampling.
    fmrb_msg_send((fmrb_proc_id_t)pid, &msg, 0);
}

static hid_device_info_t* find_empty_slot(void)
{
    for (int i = 0; i < MAX_HID_DEVICES; i++) {
        if (!g_hid_devices[i].connected) {
            return &g_hid_devices[i];
        }
    }
    return NULL;
}

// Clear a device slot (slot direct access version)
static void clear_slot(hid_device_info_t* device)
{
    int slot_index = (int)(device - g_hid_devices);
    if (slot_index >= 0 && slot_index < MAX_HID_DEVICES) {
        g_raw_report_subscribers[slot_index] = 0;  // Drop any raw subscriber
        g_raw_pending[slot_index] = 0;             // Drop any pending raw report
    }
    device->generation++;  // Increment generation on disconnect (invalidates queued reports)
    device->handle = NULL;
    device->proto = 0;
    device->connected = false;
    device->vid = 0;
    device->pid = 0;
    device->dev_addr = 0;
    device->report_copy_len = 0;
    device->dump_mode = false;
    device->dump_count = 0;
    memset(&device->prev_kbd_report, 0, sizeof(hid_keyboard_input_report_boot_t));
    device->mouse_state.cursor_x = 0;
    device->mouse_state.cursor_y = 0;
    device->mouse_state.accum_x = 0.0;
    device->mouse_state.accum_y = 0.0;
    device->mouse_state.prev_buttons = 0;
    device->mouse_state.initialized = false;
    device->gamepad_state.gamepad_id = -1;
    device->gamepad_state.prev_buttons = 0;
    memset(device->gamepad_state.prev_axes, 0, sizeof(device->gamepad_state.prev_axes));
    memset(&device->report_layout, 0, sizeof(device->report_layout));
}

// Check if device needs control transfer workaround (known broken devices)
static bool is_control_transfer_broken(uint16_t vid, uint16_t pid)
{
    return (vid == VID_SIPEED && pid == PID_NANOKVM_USB);
}

// Check if another active slot shares the same USB device address.
// Used to avoid closing a device handle when sibling interfaces are still active.
// Caller must hold g_hid_devices_mutex.
static bool has_sibling_interface(int slot_index, uint8_t dev_addr)
{
    if (dev_addr == 0) return false;
    for (int i = 0; i < MAX_HID_DEVICES; i++) {
        if (i == slot_index) continue;
        if (g_hid_devices[i].connected && g_hid_devices[i].dev_addr == dev_addr) {
            return true;
        }
    }
    return false;
}

// // Set fallback layout for nanoKVM-USB absolute pointer interface
// // Based on Interface 3 Report Descriptor:
// //   Report ID 0x02, Buttons 5-bit, X 13-bit abs 0-4095, Y 13-bit abs 0-4095, Wheel 8-bit
// static void set_nanokvm_mouse_layout(hid_mouse_report_layout_t *layout)
// {
//     memset(layout, 0, sizeof(*layout));
//     layout->valid = true;
//     layout->has_report_id = true;
//     layout->report_id = 0x02;
//     layout->buttons.bit_offset = 0;
//     layout->buttons.bit_size = 5;
//     layout->buttons.logical_min = 0;
//     layout->buttons.logical_max = 1;
//     layout->buttons.is_relative = false;
//     layout->buttons.found = true;
//     // 5-bit buttons + 3-bit padding = 8 bits
//     layout->x.bit_offset = 8;
//     layout->x.bit_size = 13;
//     layout->x.logical_min = 0;
//     layout->x.logical_max = 4095;
//     layout->x.is_relative = false;
//     layout->x.found = true;
//     // 13-bit X + 3-bit padding = 16 bits (offset 24)
//     layout->y.bit_offset = 24;
//     layout->y.bit_size = 13;
//     layout->y.logical_min = 0;
//     layout->y.logical_max = 4095;
//     layout->y.is_relative = false;
//     layout->y.found = true;
//     // 13-bit Y + 3-bit padding = 16 bits, then 8-bit wheel
//     layout->report_byte_len = 6;  // Excluding Report ID
// }

static bool is_gamepad_device(uint16_t vid, uint16_t pid)
{
    // Check for PS5 DualSense
    if (vid == VID_SONY && pid == PID_PS5_DUALSENSE) {
        return true;
    }

    // Check for known Logitech gamepads by PID
    if (vid == VID_LOGITECH) {
        if (pid == PID_LOGITECH_F310 || pid == PID_LOGITECH_F710) {
            return true;
        }
    }

    // Check TOML configuration
    hid_gamepad_report_layout_t layout;
    if (hid_device_config_find_gamepad(vid, pid, &layout)) {
        return true;
    }

    return false;
}

static bool key_in_report(uint8_t key, const hid_keyboard_input_report_boot_t *report)
{
    for (int i = 0; i < HID_KEYBOARD_KEY_MAX; i++) {
        if (report->key[i] == key) {
            return true;
        }
    }
    return false;
}

// Convert USB HID Boot Keyboard modifier byte to FMRB_KEYMAP_MOD_* bit layout.
// Required because the rest of the system (host_task.c hotkey check,
// fmrb_keymap_scancode_to_char) expects FMRB format, not raw HID bits.
static uint8_t usb_hid_mod_to_fmrb(uint8_t hid_mod)
{
    uint8_t f = 0;
    if (hid_mod & 0x01) f |= FMRB_KEYMAP_MOD_LCTRL;
    if (hid_mod & 0x02) f |= FMRB_KEYMAP_MOD_LSHIFT;
    if (hid_mod & 0x04) f |= FMRB_KEYMAP_MOD_LALT;
    if (hid_mod & 0x10) f |= FMRB_KEYMAP_MOD_RCTRL;
    if (hid_mod & 0x20) f |= FMRB_KEYMAP_MOD_RSHIFT;
    if (hid_mod & 0x40) f |= FMRB_KEYMAP_MOD_RALT;
    return f;
}

static void process_keyboard_report(hid_device_info_t *device, const uint8_t *data, size_t len)
{
    if (len < sizeof(hid_keyboard_input_report_boot_t)) {
        return;
    }

    const hid_keyboard_input_report_boot_t *report = (const hid_keyboard_input_report_boot_t *)data;
    uint8_t modifier = report->modifier.val;
    uint8_t mod_fmrb = usb_hid_mod_to_fmrb(modifier);

    // Detect modifier changes and generate events for individual modifier bits
    uint8_t mod_changed = modifier ^ device->prev_kbd_report.modifier.val;
    if (mod_changed) {
        static const uint8_t mod_scancodes[] = {
            HID_KEY_LEFT_CONTROL, HID_KEY_LEFT_SHIFT, HID_KEY_LEFT_ALT, HID_KEY_LEFT_GUI,
            HID_KEY_RIGHT_CONTROL, HID_KEY_RIGHT_SHIFT, HID_KEY_RIGHT_ALT, HID_KEY_RIGHT_GUI,
        };
        for (int i = 0; i < 8; i++) {
            if (mod_changed & (1 << i)) {
                if (modifier & (1 << i)) {
                    fmrb_host_send_key_down(mod_scancodes[i], mod_scancodes[i], mod_fmrb);
                } else {
                    fmrb_host_send_key_up(mod_scancodes[i], mod_scancodes[i], mod_fmrb);
                }
            }
        }
    }

    // Detect key releases (was in prev report, not in current)
    for (int i = 0; i < HID_KEYBOARD_KEY_MAX; i++) {
        uint8_t prev_key = device->prev_kbd_report.key[i];
        if (prev_key != HID_KEY_NO_PRESS && !key_in_report(prev_key, report)) {
            FMRB_LOGD(TAG, "Key UP: scancode=0x%02X modifier=0x%02X", prev_key, mod_fmrb);
            fmrb_host_send_key_up(prev_key, prev_key, mod_fmrb);
        }
    }

    // Detect key presses (in current report, not in prev)
    for (int i = 0; i < HID_KEYBOARD_KEY_MAX; i++) {
        uint8_t cur_key = report->key[i];
        if (cur_key != HID_KEY_NO_PRESS && !key_in_report(cur_key, &device->prev_kbd_report)) {
            FMRB_LOGD(TAG, "Key DOWN: scancode=0x%02X modifier=0x%02X", cur_key, mod_fmrb);
            fmrb_host_send_key_down(cur_key, cur_key, mod_fmrb);
        }
    }

    memcpy(&device->prev_kbd_report, report, sizeof(hid_keyboard_input_report_boot_t));
}

static bool ensure_screen_size(void)
{
    if (!fmrb_kernel_is_ready()) {
        return false;
    }

    if (g_base_width <= 0 || g_base_height <= 0) {
        const fmrb_system_config_t* conf = fmrb_kernel_get_config();
        if (!conf || conf->display_width <= 0 || conf->display_height <= 0) {
            return false;
        }
#if defined(FMRB_HW_FAMILY_MODERN)
        // The 16:9 screens scale from 426x240, so the pointer covers the same
        // distance on the monitor at either. The square one (480x480) is its
        // own base: measured against 426x240 its two axes would get two
        // different scales.
        if (conf->display_width == FMRB_MODERN_SQUARE_W &&
            conf->display_height == FMRB_MODERN_SQUARE_H) {
            g_base_width = conf->display_width;
            g_base_height = conf->display_height;
        } else {
            g_base_width = FMRB_MODERN_STD_W;
            g_base_height = FMRB_MODERN_STD_H;
        }
#else
        g_base_width = conf->display_width;
        g_base_height = conf->display_height;
#endif
        g_mouse_scale_x = conf->mouse_scale_x;
        g_mouse_scale_y = conf->mouse_scale_y;
        FMRB_LOGI(TAG, "Screen size acquired: %dx%d, mouse scale: %.2f/%.2f (for %dx%d)",
                  conf->display_width, conf->display_height, g_mouse_scale_x, g_mouse_scale_y,
                  g_base_width, g_base_height);
    }

    int w, h;
    fmrb_host_get_screen_size(&w, &h);
    if (w <= 0 || h <= 0) {
        const fmrb_system_config_t* conf = fmrb_kernel_get_config();
        w = conf->display_width;
        h = conf->display_height;
    }
    if (w != g_screen_width || h != g_screen_height) {
        // The screen changed size: keep every mouse's cursor at the same place
        // on the screen.
        if (g_screen_width > 0 && g_screen_height > 0) {
            for (int i = 0; i < MAX_HID_DEVICES; i++) {
                hid_device_info_t *d = &g_hid_devices[i];
                if (!d->mouse_state.initialized) continue;
                d->mouse_state.cursor_x = d->mouse_state.cursor_x * w / g_screen_width;
                d->mouse_state.cursor_y = d->mouse_state.cursor_y * h / g_screen_height;
            }
            FMRB_LOGI(TAG, "Screen size now %dx%d (was %dx%d)",
                      w, h, g_screen_width, g_screen_height);
        }
        g_screen_width = w;
        g_screen_height = h;
    }
    return true;
}

// Auto-detect Report Protocol format for boot mice that didn't get SET_PROTOCOL.
// When boot layout (3-byte, no report ID) is set but actual reports are longer
// and start with a constant byte matching the mouse protocol ID (0x02),
// reconfigure to Report Protocol layout with 12-bit X/Y packing.
static void auto_detect_mouse_report_format(hid_device_info_t *device, const uint8_t *data, size_t len)
{
    hid_mouse_report_layout_t *layout = &device->report_layout;

    // Only auto-detect for boot layout (no report ID, 3-byte report)
    if (layout->has_report_id || layout->report_byte_len != 3) {
        return;
    }

    // If report is longer than boot format and starts with 0x02 (mouse report ID),
    // switch to Report Protocol format
    if (len >= 6 && data[0] == 0x02) {
        int slot_index = (int)(device - g_hid_devices);
        FMRB_LOGI(TAG, "Auto-detected Report Protocol format for slot %d (report_id=0x%02X, len=%d)",
                  slot_index, data[0], (int)len);

        layout->has_report_id = true;
        layout->report_id = 0x02;
        // After stripping report ID:
        // Byte 0: Buttons (8 bits)
        // Byte 1: Reserved
        // Byte 2: X[7:0]
        // Byte 3: Y[3:0]<<4 | X[11:8]
        // Byte 4: Y[11:4]
        layout->buttons.bit_offset = 0;
        layout->buttons.bit_size = 8;
        layout->buttons.found = true;
        layout->x.bit_offset = 16;  // byte 2
        layout->x.bit_size = 12;    // 12-bit signed
        layout->x.logical_min = -2048;
        layout->x.logical_max = 2047;
        layout->x.is_relative = true;
        layout->x.found = true;
        layout->y.bit_offset = 28;  // byte 3 high nibble + byte 4
        layout->y.bit_size = 12;    // 12-bit signed
        layout->y.logical_min = -2048;
        layout->y.logical_max = 2047;
        layout->y.is_relative = true;
        layout->y.found = true;
        layout->report_byte_len = 7;  // 7 bytes after report ID
        device->report_copy_len = 8;

        FMRB_LOGI(TAG, "  X: offset=%d size=%d, Y: offset=%d size=%d",
                  layout->x.bit_offset, layout->x.bit_size,
                  layout->y.bit_offset, layout->y.bit_size);
    }
}

// Maximum number of raw reports to dump in dump mode
#define DUMP_MODE_MAX_REPORTS 50

static void mouse_note_motion(void)
{
    uint32_t now = (uint32_t)fmrb_hal_time_get_ms();
    uint32_t gap = now - s_mouse_last_motion_ms;
    if (s_mouse_motion_n > 0 && gap < MOUSE_GAP_IGNORE_MS && gap > s_mouse_gap_max_ms) {
        s_mouse_gap_max_ms = gap;
    }
    s_mouse_last_motion_ms = now;
    s_mouse_motion_n++;
}

static void input_health_tick(void)
{
    uint32_t now = (uint32_t)fmrb_hal_time_get_ms();
    if (s_usb_loop_last_ms != 0 && now - s_usb_loop_last_ms > s_usb_loop_max_ms) {
        s_usb_loop_max_ms = now - s_usb_loop_last_ms;
        s_usb_loop_max_end_ms = now;
    }
    s_usb_loop_last_ms = now;
    if (now - s_input_health_ms < 5000) return;
    if (s_usb_loop_max_ms >= USB_LOOP_SLOW_MS || s_usb_cb_drops || s_mouse_send_fails) {
        // "ended .. ago" dates the longest pass, so it can be matched with
        // other lines by the log's time (hw_proxy's slow ops, for one).
        FMRB_LOGI(TAG, "input health: loop max=%ums (ended %ums ago) cb drops=%u "
                  "mouse send fails=%u (motion=%u gap max=%ums)",
                  (unsigned)s_usb_loop_max_ms, (unsigned)(now - s_usb_loop_max_end_ms),
                  (unsigned)s_usb_cb_drops,
                  (unsigned)s_mouse_send_fails, (unsigned)s_mouse_motion_n,
                  (unsigned)s_mouse_gap_max_ms);
    }
    // The count restarts with the window; the last motion time is kept so a
    // silence across the window edge still counts once.
    s_mouse_motion_n = s_mouse_motion_n ? 1 : 0;
    s_mouse_gap_max_ms = 0;
    s_usb_loop_max_ms = 0;
    s_usb_cb_drops = 0;
    s_mouse_send_fails = 0;
    s_input_health_ms = now;
}

static void process_mouse_report(hid_device_info_t *device, const uint8_t *data, size_t len)
{
    // Dump mode: hex-dump raw reports for manual device configuration
    if (device->dump_mode) {
        if (device->dump_count < DUMP_MODE_MAX_REPORTS) {
            int slot_index = (int)(device - g_hid_devices);
            char hex[128];
            int pos = 0;
            int dump_len = (len > 32) ? 32 : (int)len;
            for (int i = 0; i < dump_len && pos < (int)sizeof(hex) - 3; i++) {
                pos += fmrb_snprintf(hex + pos, sizeof(hex) - pos, "%02X ", data[i]);
            }
            FMRB_LOGW(TAG, "DUMP slot=%d len=%d: %s", slot_index, (int)len, hex);
            device->dump_count++;
            if (device->dump_count == DUMP_MODE_MAX_REPORTS) {
                FMRB_LOGW(TAG, "DUMP slot=%d: reached %d reports, stopping dump",
                          slot_index, DUMP_MODE_MAX_REPORTS);
            }
        }
        return;
    }

    hid_mouse_report_layout_t *layout = &device->report_layout;
    if (!layout->valid) {
        return;
    }

    if (!ensure_screen_size()) {
        return;
    }

    // Auto-detect format mismatch on first reports
    auto_detect_mouse_report_format(device, data, len);

    // Dump raw report for debugging
    {
        int slot_index = (int)(device - g_hid_devices);
        char hex[64];
        int pos = 0;
        int dump_len = (len > 16) ? 16 : (int)len;
        for (int i = 0; i < dump_len && pos < (int)sizeof(hex) - 3; i++) {
            pos += fmrb_snprintf(hex + pos, sizeof(hex) - pos, "%02X ", data[i]);
        }
        FMRB_LOGD(TAG, "Mouse report slot=%d len=%d: %s", slot_index, (int)len, hex);
    }

    // Skip Report ID byte if present
    const uint8_t *report_data = data;
    size_t report_len = len;
    if (layout->has_report_id) {
        if (len < 1) return;
        if (data[0] != layout->report_id) return;  // Not our report
        report_data = data + 1;
        report_len = len - 1;
    }

    // Extract fields using parsed layout
    uint8_t buttons = 0;
    if (layout->buttons.found) {
        buttons = (uint8_t)hid_report_extract_field(report_data, report_len, &layout->buttons);
    }
    int32_t raw_x = hid_report_extract_field(report_data, report_len, &layout->x);
    int32_t raw_y = hid_report_extract_field(report_data, report_len, &layout->y);

    FMRB_LOGD(TAG, "  extracted: buttons=0x%02X raw_x=%"PRId32" raw_y=%"PRId32" %s",
              buttons, raw_x, raw_y, layout->x.is_relative ? "rel" : "abs");

    if (layout->x.is_relative) {
        // Relative coordinate device
        int dx = (int)raw_x;
        int dy = (int)raw_y;
        if (dx != 0 || dy != 0) mouse_note_motion();

        // Initialize cursor to center on first movement when screen size is known
        if (!device->mouse_state.initialized && g_screen_width > 0 && g_screen_height > 0) {
            device->mouse_state.cursor_x = g_screen_width / 2;
            device->mouse_state.cursor_y = g_screen_height / 2;
            device->mouse_state.initialized = true;
            FMRB_LOGI(TAG, "Mouse initialized at center (%d, %d)",
                     device->mouse_state.cursor_x, device->mouse_state.cursor_y);
        }

        // Apply mouse sensitivity with fractional accumulation
        // Scaled by the screen's size against the one mouse_scale is tuned
        // for (g_base_*), so the cursor crosses the screen at the same speed
        // at 640x360 as at 426x240.
        device->mouse_state.accum_x += dx * g_mouse_scale_x * g_screen_width / g_base_width;
        device->mouse_state.accum_y += dy * g_mouse_scale_y * g_screen_height / g_base_height;

        // Split into integer (pixel movement) and fractional (remainder) parts
        double ix, iy;
        device->mouse_state.accum_x = modf(device->mouse_state.accum_x, &ix);
        device->mouse_state.accum_y = modf(device->mouse_state.accum_y, &iy);
        dx = (int)ix;
        dy = (int)iy;

        // Update absolute cursor position from relative displacement
        if (dx != 0 || dy != 0) {
            device->mouse_state.cursor_x += dx;
            device->mouse_state.cursor_y += dy;

            // Clamp to screen bounds
            if (device->mouse_state.cursor_x < 0) device->mouse_state.cursor_x = 0;
            if (device->mouse_state.cursor_y < 0) device->mouse_state.cursor_y = 0;
            if (device->mouse_state.cursor_x >= g_screen_width) device->mouse_state.cursor_x = g_screen_width - 1;
            if (device->mouse_state.cursor_y >= g_screen_height) device->mouse_state.cursor_y = g_screen_height - 1;

            if (fmrb_host_send_mouse_move(device->mouse_state.cursor_x,
                                          device->mouse_state.cursor_y) != 0) {
                s_mouse_send_fails++;
            }
        }
    } else {
        // Absolute coordinate device: scale from [logical_min..logical_max] to screen
        int32_t range_x = layout->x.logical_max - layout->x.logical_min;
        int32_t range_y = layout->y.logical_max - layout->y.logical_min;
        if (range_x <= 0) range_x = 1;
        if (range_y <= 0) range_y = 1;

        int new_x = (int)((int64_t)(raw_x - layout->x.logical_min) * g_screen_width / range_x);
        int new_y = (int)((int64_t)(raw_y - layout->y.logical_min) * g_screen_height / range_y);

        // Clamp to screen bounds
        if (new_x < 0) new_x = 0;
        if (new_y < 0) new_y = 0;
        if (new_x >= g_screen_width) new_x = g_screen_width - 1;
        if (new_y >= g_screen_height) new_y = g_screen_height - 1;

        if (new_x != device->mouse_state.cursor_x || new_y != device->mouse_state.cursor_y) {
            device->mouse_state.cursor_x = new_x;
            device->mouse_state.cursor_y = new_y;
            mouse_note_motion();
            if (fmrb_host_send_mouse_move(new_x, new_y) != 0) s_mouse_send_fails++;
        }
        device->mouse_state.initialized = true;
    }

    // Wheel. Only for a device the config file named -- see wheel_enabled in
    // hid_report_parser.h. A mouse that reports a wheel but was not asked
    // about says so once, with the numbers needed to write the entry, and is
    // otherwise left exactly as it was.
    if (layout->wheel.found && !layout->wheel_enabled &&
        !device->mouse_state.wheel_hint_logged) {
        device->mouse_state.wheel_hint_logged = true;
        FMRB_LOGI(TAG, "Mouse VID=0x%04X PID=0x%04X reports a wheel "
                       "(offset=%u size=%u); add wheel = { offset = %u, size = %u, "
                       "min = -127, max = 127, relative = true } to "
                       HID_DEVICE_CONFIG_PATH " to use it",
                  device->vid, device->pid,
                  layout->wheel.bit_offset, layout->wheel.bit_size,
                  layout->wheel.bit_offset, layout->wheel.bit_size);
    }
    if (layout->wheel_enabled && layout->wheel.found) {
        int32_t notches = hid_report_extract_field(report_data, report_len, &layout->wheel);
        if (notches != 0) {
            if (notches > 127) notches = 127;
            if (notches < -127) notches = -127;
            FMRB_LOGD(TAG, "Mouse wheel %"PRId32" at (%d,%d)", notches,
                      device->mouse_state.cursor_x, device->mouse_state.cursor_y);
            fmrb_host_send_mouse_wheel(device->mouse_state.cursor_x,
                                       device->mouse_state.cursor_y, (int)notches);
        }
    }

    // Check button changes
    uint8_t changed = buttons ^ device->mouse_state.prev_buttons;

    if (changed) {
        // USB HID button bit layout differs from the SDL-style button number used
        // downstream. HID: bit0=Primary(Left), bit1=Secondary(Right), bit2=Tertiary(Middle).
        // SDL: 1=Left, 2=Middle, 3=Right. Map bit index -> SDL number.
        static const int usb_bit_to_sdl_btn[3] = { 1, 3, 2 };
        for (int btn = 0; btn < 3; btn++) {
            if (changed & (1 << btn)) {
                int state = (buttons & (1 << btn)) ? 1 : 0;
                int sdl_btn = usb_bit_to_sdl_btn[btn];
                FMRB_LOGD(TAG, "Mouse button %d %s at (%d,%d)",
                         sdl_btn, state ? "pressed" : "released",
                         device->mouse_state.cursor_x, device->mouse_state.cursor_y);
                fmrb_host_send_mouse_click(device->mouse_state.cursor_x, device->mouse_state.cursor_y, sdl_btn, state);
            }
        }
        device->mouse_state.prev_buttons = buttons;
    }
}

// Extract unsigned bits from report data at arbitrary bit offset
static uint32_t extract_bits(const uint8_t *data, size_t data_len, uint16_t bit_offset, uint8_t bit_size)
{
    if (bit_size == 0 || bit_size > 32) return 0;
    uint32_t result = 0;
    for (int i = 0; i < bit_size; i++) {
        uint16_t bit_pos = bit_offset + i;
        uint16_t byte_idx = bit_pos / 8;
        uint8_t bit_idx = bit_pos % 8;
        if (byte_idx >= data_len) break;
        if (data[byte_idx] & (1 << bit_idx)) {
            result |= (1U << i);
        }
    }
    return result;
}

static void process_gamepad_report(hid_device_info_t *device, const uint8_t *data, size_t len)
{
    int gamepad_id = device->gamepad_state.gamepad_id;
    if (gamepad_id < 0 || gamepad_id >= MAX_GAMEPAD_DEVICES) {
        return;
    }

    uint16_t buttons = 0;
    int16_t axes[MAX_GAMEPAD_AXES] = {0};

    const hid_gamepad_report_layout_t *layout = &device->gamepad_layout;

    if (layout->valid) {
        // TOML-configured gamepad: generic bit-field extraction
        if (len < layout->report_len) return;

        // Extract buttons
        if (layout->buttons_bit_size > 0) {
            buttons = (uint16_t)extract_bits(data, len,
                                             layout->buttons_bit_offset,
                                             layout->buttons_bit_size);
        }

        // Extract axes
        for (int a = 0; a < GAMEPAD_MAX_AXES; a++) {
            if (!layout->axes[a].found) continue;
            uint32_t raw = extract_bits(data, len,
                                        layout->axes[a].bit_offset,
                                        layout->axes[a].bit_size);
            axes[a] = (int16_t)((int32_t)raw - layout->axes[a].center);
        }

        // HAT switch -> D-pad buttons (bits 12-15: up, down, left, right)
        if (layout->has_hat) {
            uint8_t hat = (uint8_t)extract_bits(data, len,
                                                layout->hat_bit_offset,
                                                layout->hat_bit_size);
            // Convert HAT to direction bits
            uint16_t hat_buttons = 0;
            if (hat <= 7) {
                // HAT values: 0=N, 1=NE, 2=E, 3=SE, 4=S, 5=SW, 6=W, 7=NW
                static const uint16_t hat_map[8] = {
                    0x1000,         // 0: up
                    0x1000 | 0x8000, // 1: up+right
                    0x8000,         // 2: right
                    0x2000 | 0x8000, // 3: down+right
                    0x2000,         // 4: down
                    0x2000 | 0x4000, // 5: down+left
                    0x4000,         // 6: left
                    0x1000 | 0x4000, // 7: up+left
                };
                hat_buttons = hat_map[hat];
            }
            buttons |= hat_buttons;

            // Send HAT change events
            uint8_t prev_hat = device->gamepad_state.prev_hat;
            if (hat != prev_hat) {
                device->gamepad_state.prev_hat = hat;
            }
        }
    } else if (device->vid == VID_SONY && device->pid == PID_PS5_DUALSENSE) {
        // PS5 DualSense report format (64 bytes, USB mode)
        if (len < 10) return;
        axes[GAMEPAD_AXIS_LEFT_X] = (int16_t)((int)data[1] - 128);
        axes[GAMEPAD_AXIS_LEFT_Y] = (int16_t)((int)data[2] - 128);
        axes[GAMEPAD_AXIS_RIGHT_X] = (int16_t)((int)data[3] - 128);
        axes[GAMEPAD_AXIS_RIGHT_Y] = (int16_t)((int)data[4] - 128);
        axes[GAMEPAD_AXIS_L2] = data[5];
        axes[GAMEPAD_AXIS_R2] = data[6];
        buttons = ((uint16_t)data[8]) | (((uint16_t)data[9]) << 8);
    } else if (device->vid == VID_LOGITECH) {
        // Logitech gamepad report format (8 bytes)
        if (len < 6) return;
        axes[GAMEPAD_AXIS_LEFT_X] = (int8_t)data[0];
        axes[GAMEPAD_AXIS_LEFT_Y] = (int8_t)data[1];
        axes[GAMEPAD_AXIS_RIGHT_X] = (int8_t)data[2];
        axes[GAMEPAD_AXIS_RIGHT_Y] = (int8_t)data[3];
        buttons = ((uint16_t)data[4]) | (((uint16_t)data[5]) << 8);
        if (len >= 8) {
            axes[GAMEPAD_AXIS_L2] = data[6];
            axes[GAMEPAD_AXIS_R2] = data[7];
        }
    } else {
        return;  // Unknown format, skip
    }

    // Detect button changes
    uint16_t changed_buttons = buttons ^ device->gamepad_state.prev_buttons;
    if (changed_buttons) {
        for (int btn = 0; btn < MAX_GAMEPAD_BUTTONS; btn++) {
            if (changed_buttons & (1 << btn)) {
                int state = (buttons & (1 << btn)) ? 1 : 0;
                FMRB_LOGD(TAG, "Gamepad %d button %d %s", gamepad_id, btn, state ? "pressed" : "released");
                fmrb_host_send_gamepad_button(gamepad_id, btn, state);
            }
        }
        device->gamepad_state.prev_buttons = buttons;
    }

    // Detect axis changes (with deadzone of 5)
    const int deadzone = 5;
    for (int axis = 0; axis < MAX_GAMEPAD_AXES; axis++) {
        int16_t delta = axes[axis] - device->gamepad_state.prev_axes[axis];
        if (delta < 0) delta = -delta;
        if (delta > deadzone) {
            FMRB_LOGD(TAG, "Gamepad %d axis %d: %d", gamepad_id, axis, axes[axis]);
            fmrb_host_send_gamepad_axis(gamepad_id, axis, axes[axis]);
            device->gamepad_state.prev_axes[axis] = axes[axis];
        }
    }
}

#if defined(FMRB_MODERN_RESOLUTIONS)
// ---- The keys held when a keyboard comes up (doc/modern_resolution R2) ----
//
// A keyboard reports only when its keys change, so a modifier held since
// before it was enumerated (Shift held at power-on, the way back to the
// standard resolution) never shows up as an event. Each new boot keyboard is
// asked once for its current state with GET_REPORT, and a held modifier goes
// through the ordinary report handling, where it becomes a key down like a
// press. The key array is left empty: a letter held at boot is not typed.
//
// The request blocks until the transfer completes, and neither USB task can
// make it: the HID driver's callbacks run inside hid_host_handle_events,
// which dispatches the transfer's completion, and the USB Host Library task's
// usb_host_lib_handle_events is what processes the endpoint events. Made from
// either, it waits out its 5 s timeout (both seen on the P4-Nano). So a short
// task of its own asks, with its stack on PSRAM, and ends. Nothing in the boot
// path waits for it.
#define KBD_STATE_TASK_STACK_SIZE (3 * 1024)
#define KBD_STATE_TASK_PRIORITY   (4)
EXT_RAM_BSS_ATTR static uint32_t s_kbd_state_gen[MAX_HID_DEVICES];

static void kbd_state_task(void *arg)
{
    int slot = (int)(intptr_t)arg;
    uint32_t gen = s_kbd_state_gen[slot];

    hid_host_device_handle_t handle = NULL;
    if (g_usb_running && fmrb_semaphore_take(g_hid_devices_mutex, FMRB_MAX_DELAY) == FMRB_TRUE) {
        if (g_hid_devices[slot].connected && g_hid_devices[slot].generation == gen) {
            handle = g_hid_devices[slot].handle;
        }
        fmrb_semaphore_give(g_hid_devices_mutex);
    }
    if (handle != NULL) {
        uint8_t state[8] = {0};
        size_t len = sizeof(state);
        esp_err_t ret = hid_class_request_get_report(handle, HID_REPORT_TYPE_INPUT, 0, state, &len);
        if (ret != ESP_OK || len < sizeof(state)) {
            FMRB_LOGW(TAG, "Keyboard state at connect (slot %d): GET_REPORT failed (0x%x, %u bytes)",
                      slot, ret, (unsigned)len);
        } else {
            FMRB_LOGI(TAG, "Keyboard state at connect (slot %d): modifier=0x%02X", slot, state[0]);
            // Handled here under the device lock, as the HID task handles a
            // report, rather than queued for it: that task drains its queue
            // only between waits of up to 100 ms, and the display is
            // initialized about 0.1 s after this on the P4-Nano.
            if (state[0] != 0 &&
                fmrb_semaphore_take(g_hid_devices_mutex, FMRB_MAX_DELAY) == FMRB_TRUE) {
                hid_device_info_t *device = &g_hid_devices[slot];
                if (device->connected && device->generation == gen &&
                    device->proto == HID_PROTOCOL_KEYBOARD) {
                    uint8_t seed[8] = {0};
                    seed[0] = state[0];
                    process_keyboard_report(device, seed, sizeof(seed));
                }
                fmrb_semaphore_give(g_hid_devices_mutex);
            }
        }
    }
    fmrb_task_delete(NULL);
}

static void kbd_state_request(int slot_index, uint32_t generation)
{
    s_kbd_state_gen[slot_index] = generation;
    // The handle registers the task, which is how its own delete knows to
    // free a PSRAM (WithCaps) task.
    fmrb_task_handle_t handle = NULL;
    if (fmrb_task_create_ex(kbd_state_task, "kbd_state", KBD_STATE_TASK_STACK_SIZE,
                            (void *)(intptr_t)slot_index, KBD_STATE_TASK_PRIORITY, &handle,
                            FMRB_TASK_FLAG_PSRAM) != FMRB_PASS) {
        FMRB_LOGW(TAG, "Keyboard state at connect (slot %d): no task to ask with", slot_index);
    }
}
#endif

static void hid_host_interface_callback(hid_host_device_handle_t hid_device_handle,
                                         const hid_host_interface_event_t event,
                                         void *arg)
{
    // Guard against late callbacks after stop/uninstall (race condition safety)
    if (!g_usb_running || g_hid_devices_mutex == NULL) {
        return;  // USB stack is stopping or already stopped - ignore callback
    }

    switch (event) {
        case HID_HOST_INTERFACE_EVENT_INPUT_REPORT: {
            // IMPORTANT: No logging, short mutex only in this high-frequency callback
            // Strategy: Take mutex briefly to get slot_index/copy_len/generation, then release before USB call

            int8_t slot_idx = -1;
            uint8_t copy_len = 0;
            uint32_t generation = 0;

            // Short mutex acquisition to find slot index (timeout=1ms, fail fast)
            if (fmrb_semaphore_take(g_hid_devices_mutex, FMRB_MS_TO_TICKS(1)) == FMRB_TRUE) {
                // Linear search for device with matching handle
                for (int i = 0; i < MAX_HID_DEVICES; i++) {
                    if (g_hid_devices[i].handle == hid_device_handle && g_hid_devices[i].connected) {
                        slot_idx = (int8_t)i;
                        copy_len = g_hid_devices[i].report_copy_len;
                        generation = g_hid_devices[i].generation;
                        break;
                    }
                }
                fmrb_semaphore_give(g_hid_devices_mutex);
            }

            // If mutex failed or device not found, drop this report (no logging)
            if (slot_idx < 0 || copy_len == 0) {
                s_usb_cb_drops++;
                break;
            }

            // Now get report data outside mutex (USB call can be slow)
            uint8_t report_data[64];
            size_t report_len = 0;
            esp_err_t ret = hid_host_device_get_raw_input_report_data(
                hid_device_handle, report_data, sizeof(report_data), &report_len);

            if (ret == ESP_OK && report_len > 0) {
                // Push only the minimum needed (copy_len or actual len, whichever is smaller)
                uint8_t actual_copy = (report_len < copy_len) ? report_len : copy_len;
                input_report_push(slot_idx, generation, report_data, actual_copy);
            }
            break;
        }

        case HID_HOST_INTERFACE_EVENT_TRANSFER_ERROR:
            // Don't log in callback - too frequent during errors
            break;

        case HID_HOST_INTERFACE_EVENT_DISCONNECTED: {
            // DISCONNECTED cleanup - always defer to task context for proper stop/close
            // IMPORTANT: No logging in callback (avoid heavy operations)
            // This ensures hid_host_device_stop/close are called consistently

            // Find slot_index+generation with short mutex (1ms timeout)
            int8_t slot_idx = -1;
            uint32_t generation = 0;
            if (fmrb_semaphore_take(g_hid_devices_mutex, FMRB_MS_TO_TICKS(1)) == FMRB_TRUE) {
                for (int i = 0; i < MAX_HID_DEVICES; i++) {
                    if (g_hid_devices[i].handle == hid_device_handle &&
                        g_hid_devices[i].connected) {
                        slot_idx = (int8_t)i;
                        generation = g_hid_devices[i].generation;
                        break;
                    }
                }
                fmrb_semaphore_give(g_hid_devices_mutex);
            }

            // Push slot_index+generation to deferred queue if found, otherwise request full scan
            if (slot_idx >= 0) {
                pending_disconnect_push(slot_idx, generation);
            } else {
                // Mutex timeout or device not found - request full cleanup scan as safety net
                pending_disconnect_request_cleanup();
            }
            break;
        }

        default:
            // Don't log unknown events in callback
            break;
    }
}

static void hid_host_device_callback(hid_host_device_handle_t hid_device_handle,
                                      const hid_host_driver_event_t event,
                                      void *arg)
{
    switch (event) {
        case HID_HOST_DRIVER_EVENT_CONNECTED: {
            hid_host_dev_info_t dev_info;
            uint16_t vid = 0, pid = 0;
            if (hid_host_get_device_info(hid_device_handle, &dev_info) == ESP_OK) {
                vid = dev_info.VID;
                pid = dev_info.PID;
                FMRB_LOGI(TAG, "========================================");
                FMRB_LOGI(TAG, "HID Device Connected");
                FMRB_LOGI(TAG, "  VID: 0x%04X  PID: 0x%04X", vid, pid);
                // Print manufacturer string (wchar_t -> ASCII for logging)
                char str_buf[64];
                if (dev_info.iManufacturer[0] != 0) {
                    int j = 0;
                    for (int i = 0; i < HID_STR_DESC_MAX_LENGTH && dev_info.iManufacturer[i] != 0 && j < 62; i++) {
                        str_buf[j++] = (char)(dev_info.iManufacturer[i] & 0x7F);
                    }
                    str_buf[j] = '\0';
                    FMRB_LOGI(TAG, "  Manufacturer: %s", str_buf);
                }
                if (dev_info.iProduct[0] != 0) {
                    int j = 0;
                    for (int i = 0; i < HID_STR_DESC_MAX_LENGTH && dev_info.iProduct[i] != 0 && j < 62; i++) {
                        str_buf[j++] = (char)(dev_info.iProduct[i] & 0x7F);
                    }
                    str_buf[j] = '\0';
                    FMRB_LOGI(TAG, "  Product:      %s", str_buf);
                }
                if (dev_info.iSerialNumber[0] != 0) {
                    int j = 0;
                    for (int i = 0; i < HID_STR_DESC_MAX_LENGTH && dev_info.iSerialNumber[i] != 0 && j < 62; i++) {
                        str_buf[j++] = (char)(dev_info.iSerialNumber[i] & 0x7F);
                    }
                    str_buf[j] = '\0';
                    FMRB_LOGI(TAG, "  Serial:       %s", str_buf);
                }
            }

            hid_host_dev_params_t dev_params;
            uint8_t proto = 0;
            bool is_boot_device = false;
            bool is_gamepad = is_gamepad_device(vid, pid);
            bool is_nonboot_candidate = false;

            if (hid_host_device_get_params(hid_device_handle, &dev_params) == ESP_OK) {
                proto = dev_params.proto;
                const char* proto_name = "Unknown";
                const char* sub_class_name = "None";
                if (dev_params.sub_class == HID_SUBCLASS_BOOT_INTERFACE) {
                    is_boot_device = true;
                    sub_class_name = "Boot Interface";
                    if (proto == HID_PROTOCOL_KEYBOARD) {
                        proto_name = "Keyboard";
                    } else if (proto == HID_PROTOCOL_MOUSE) {
                        proto_name = "Mouse";
                    }
                } else if (is_gamepad) {
                    proto_name = "Gamepad";
                    sub_class_name = "Vendor Specific";
                    proto = HID_PROTOCOL_GAMEPAD;
                } else {
                    proto_name = "Non-Boot HID";
                    sub_class_name = (dev_params.sub_class == 0) ? "No SubClass" : "Unknown";
                    is_nonboot_candidate = true;
                }
                FMRB_LOGI(TAG, "  USB Addr:     %d", dev_params.addr);
                FMRB_LOGI(TAG, "  Interface:    %d", dev_params.iface_num);
                FMRB_LOGI(TAG, "  SubClass:     %s (%d)", sub_class_name, dev_params.sub_class);
                FMRB_LOGI(TAG, "  Protocol:     %s (%d)", proto_name, proto);
                FMRB_LOGI(TAG, "  Boot Device:  %s", is_boot_device ? "YES" : "NO");
                FMRB_LOGI(TAG, "========================================");
            }

            // Non-Boot, non-Gamepad devices: accept tentatively as mouse
            // Descriptor parsing in task context will verify and disconnect if not a mouse
            if (is_nonboot_candidate) {
                if (is_control_transfer_broken(vid, pid)) {
                    // Known broken device: skip non-boot interfaces (can't get descriptor)
                    FMRB_LOGI(TAG, "Ignoring non-boot interface on known device (VID=0x%04X)", vid);
                    return;
                }
                proto = HID_PROTOCOL_MOUSE;
                FMRB_LOGI(TAG, "Non-boot device accepted for descriptor parse");
            }

            // Protect device array access with mutex
            if (fmrb_semaphore_take(g_hid_devices_mutex, FMRB_MAX_DELAY) != FMRB_TRUE) {
                FMRB_LOGE(TAG, "Failed to acquire mutex for device connection");
                return;
            }

            hid_device_info_t* slot = find_empty_slot();
            if (slot == NULL) {
                FMRB_LOGW(TAG, "No empty slot for HID device");
                fmrb_semaphore_give(g_hid_devices_mutex);
                return;
            }

            slot->handle = hid_device_handle;
            slot->proto = proto;
            slot->connected = true;
            slot->vid = vid;
            slot->pid = pid;
            slot->dev_addr = dev_params.addr;
            slot->generation++;

            // Set report copy length based on device type
            if (proto == HID_PROTOCOL_KEYBOARD) {
                slot->report_copy_len = 8;
            } else if (proto == HID_PROTOCOL_MOUSE) {
                slot->report_copy_len = 16;  // Default, may be overridden by descriptor parse
            } else if (proto == HID_PROTOCOL_GAMEPAD) {
                // Check TOML config for report length
                hid_gamepad_report_layout_t gp_layout;
                if (hid_device_config_find_gamepad(vid, pid, &gp_layout)) {
                    slot->report_copy_len = gp_layout.report_len;
                    if (slot->report_copy_len > 64) slot->report_copy_len = 64;
                } else if (vid == VID_SONY && pid == PID_PS5_DUALSENSE) {
                    slot->report_copy_len = 64;
                } else if (vid == VID_LOGITECH) {
                    slot->report_copy_len = 8;
                } else {
                    slot->report_copy_len = 64;
                }
            } else {
                slot->report_copy_len = 0;
            }

            memset(&slot->prev_kbd_report, 0, sizeof(hid_keyboard_input_report_boot_t));
            slot->mouse_state.cursor_x = 0;
            slot->mouse_state.cursor_y = 0;
            slot->mouse_state.prev_buttons = 0;
            slot->mouse_state.initialized = false;

            // Boot mouse: layout stays invalid until SET_PROTOCOL(Boot) succeeds in task context
            // This prevents misinterpreting Report Protocol data as Boot format

            // Initialize gamepad state if it's a gamepad
            memset(&slot->gamepad_layout, 0, sizeof(slot->gamepad_layout));
            if (is_gamepad) {
                // Try to load TOML layout for this gamepad
                hid_device_config_find_gamepad(vid, pid, &slot->gamepad_layout);
                int free_id = -1;
                bool id_used[MAX_GAMEPAD_DEVICES] = {false, false};
                for (int i = 0; i < MAX_HID_DEVICES; i++) {
                    if (g_hid_devices[i].connected && i != (slot - g_hid_devices) &&
                        g_hid_devices[i].proto == HID_PROTOCOL_GAMEPAD) {
                        int gid = g_hid_devices[i].gamepad_state.gamepad_id;
                        if (gid >= 0 && gid < MAX_GAMEPAD_DEVICES) {
                            id_used[gid] = true;
                        }
                    }
                }
                for (int i = 0; i < MAX_GAMEPAD_DEVICES; i++) {
                    if (!id_used[i]) {
                        free_id = i;
                        break;
                    }
                }

                if (free_id >= 0) {
                    slot->gamepad_state.gamepad_id = free_id;
                    slot->gamepad_state.prev_buttons = 0;
                    slot->gamepad_state.prev_hat = 0x0F;  // Neutral
                    memset(slot->gamepad_state.prev_axes, 0, sizeof(slot->gamepad_state.prev_axes));
                    FMRB_LOGI(TAG, "Gamepad assigned ID: %d", free_id);
                } else {
                    FMRB_LOGW(TAG, "No free gamepad ID available (max %d)", MAX_GAMEPAD_DEVICES);
                    memset(slot, 0, sizeof(*slot));
                    slot->gamepad_state.gamepad_id = -1;
                    fmrb_semaphore_give(g_hid_devices_mutex);
                    return;
                }
            }

            int slot_index = (int)(slot - g_hid_devices);
            uint32_t slot_generation = slot->generation;

            fmrb_semaphore_give(g_hid_devices_mutex);

            // Open and start device
            const hid_host_device_config_t dev_config = {
                .callback = hid_host_interface_callback,
                .callback_arg = NULL
            };

            esp_err_t ret = hid_host_device_open(hid_device_handle, &dev_config);
            if (ret != ESP_OK) {
                FMRB_LOGE(TAG, "hid_host_device_open failed: 0x%x", ret);
                if (fmrb_semaphore_take(g_hid_devices_mutex, FMRB_MAX_DELAY) == FMRB_TRUE) {
                    if (g_hid_devices[slot_index].generation == slot_generation &&
                        g_hid_devices[slot_index].handle == hid_device_handle) {
                        clear_slot(&g_hid_devices[slot_index]);
                    }
                    fmrb_semaphore_give(g_hid_devices_mutex);
                }
                break;
            }

            // Look up TOML config once so we can decide whether to issue
            // SET_PROTOCOL(Boot) before starting interrupt IN.
            hid_mouse_report_layout_t cfg_layout;
            uint8_t cfg_copy_len = 0;
            bool toml_matched = (proto == HID_PROTOCOL_MOUSE) &&
                hid_device_config_find_mouse(vid, pid, &cfg_layout, &cfg_copy_len);

            // For Boot Interface mice without a TOML override, request standard
            // 3-byte Boot reports BEFORE starting interrupt IN polling. This is
            // the order the official HID test app uses (open -> set_protocol ->
            // start). Issuing the class request after device_start lets the
            // periodic interrupt IN transfers contend with EP0 on Low-speed
            // devices, which empirically causes the STATUS phase ACK to be
            // missed and the host to time out (even though the device has
            // accepted the request and switched modes).
            if (toml_matched && proto == HID_PROTOCOL_MOUSE &&
                hid_device_config_wants_report_protocol(vid, pid)) {
                // The config file asked for this one device's own format. A
                // Boot Interface mouse otherwise answers with 3 bytes and its
                // wheel is not among them.
                esp_err_t sp_ret = hid_class_request_set_protocol(hid_device_handle,
                                                                   HID_REPORT_PROTOCOL_REPORT);
                if (sp_ret == ESP_OK) {
                    FMRB_LOGI(TAG, "SET_PROTOCOL(Report) accepted for slot %d (pre-start)", slot_index);
                } else {
                    FMRB_LOGW(TAG, "SET_PROTOCOL(Report) failed for slot %d (0x%x), the device keeps its current mode",
                              slot_index, sp_ret);
                }
            } else if (!toml_matched && is_boot_device && proto == HID_PROTOCOL_MOUSE) {
                esp_err_t sp_ret = hid_class_request_set_protocol(hid_device_handle,
                                                                   HID_REPORT_PROTOCOL_BOOT);
                if (sp_ret == ESP_OK) {
                    FMRB_LOGI(TAG, "SET_PROTOCOL(Boot) accepted for slot %d (pre-start)", slot_index);
                } else {
                    FMRB_LOGW(TAG, "SET_PROTOCOL(Boot) failed for slot %d (0x%x), continuing with boot layout",
                              slot_index, sp_ret);
                }
            }

            ret = hid_host_device_start(hid_device_handle);
            if (ret != ESP_OK) {
                FMRB_LOGE(TAG, "hid_host_device_start failed: 0x%x", ret);
                hid_host_device_close(hid_device_handle);
                if (fmrb_semaphore_take(g_hid_devices_mutex, FMRB_MAX_DELAY) == FMRB_TRUE) {
                    if (g_hid_devices[slot_index].generation == slot_generation &&
                        g_hid_devices[slot_index].handle == hid_device_handle) {
                        clear_slot(&g_hid_devices[slot_index]);
                    }
                    fmrb_semaphore_give(g_hid_devices_mutex);
                }
                break;
            }

            // Mouse layout setup priority:
            // 1. TOML config file (hid_devices.toml) - user-defined per VID/PID
            // 2. Boot mouse: standard 3-byte boot layout (SET_PROTOCOL already
            //    issued before device_start above)
            // 3. Non-boot mouse: parse HID report descriptor in deferred worker
            if (proto == HID_PROTOCOL_MOUSE) {
                if (toml_matched) {
                    // TOML config matched - apply directly
                    if (fmrb_semaphore_take(g_hid_devices_mutex, FMRB_MAX_DELAY) == FMRB_TRUE) {
                        hid_device_info_t* device = &g_hid_devices[slot_index];
                        if (device->connected && device->generation == slot_generation) {
                            device->report_layout = cfg_layout;
                            device->report_copy_len = cfg_copy_len;
                            FMRB_LOGI(TAG, "TOML config layout applied for slot %d", slot_index);
                        }
                        fmrb_semaphore_give(g_hid_devices_mutex);
                    }
                } else if (is_boot_device) {
                    // SET_PROTOCOL(Boot) was already issued before device_start.
                    // Apply the standard 3-byte Boot Mouse layout to interpret
                    // incoming reports.
                    if (fmrb_semaphore_take(g_hid_devices_mutex, FMRB_MAX_DELAY) == FMRB_TRUE) {
                        hid_device_info_t* device = &g_hid_devices[slot_index];
                        if (device->connected && device->generation == slot_generation) {
                            hid_mouse_report_layout_t *layout = &device->report_layout;
                            layout->valid = true;
                            layout->has_report_id = false;
                            layout->report_id = 0;
                            layout->buttons.bit_offset = 0;
                            layout->buttons.bit_size = 8;
                            layout->buttons.logical_min = 0;
                            layout->buttons.logical_max = 1;
                            layout->buttons.is_relative = false;
                            layout->buttons.found = true;
                            layout->x.bit_offset = 8;
                            layout->x.bit_size = 8;
                            layout->x.logical_min = -127;
                            layout->x.logical_max = 127;
                            layout->x.is_relative = true;
                            layout->x.found = true;
                            layout->y.bit_offset = 16;
                            layout->y.bit_size = 8;
                            layout->y.logical_min = -127;
                            layout->y.logical_max = 127;
                            layout->y.is_relative = true;
                            layout->y.found = true;
                            layout->report_byte_len = 3;
                            device->report_copy_len = 8;
                            FMRB_LOGI(TAG, "Boot mouse layout applied for slot %d", slot_index);
                        }
                        fmrb_semaphore_give(g_hid_devices_mutex);
                    }
                } else if (!hid_device_config_skip_control_transfer(vid, pid)) {
                    // Non-boot, no config: schedule descriptor parse to learn the
                    // layout dynamically. If parse succeeds, the worker applies the
                    // resulting layout; if it fails, the worker disconnects the
                    // device (it's not a mouse-class HID we can drive).
                    FMRB_LOGI(TAG, "Non-boot mouse slot %d: scheduling descriptor parse (VID=0x%04X PID=0x%04X)",
                              slot_index, vid, pid);
                    pending_protocol_setup_push(slot_index, slot_generation, false, proto);
                }
            } else if (is_boot_device && proto == HID_PROTOCOL_KEYBOARD) {
                FMRB_LOGI(TAG, "Boot keyboard ready for slot %d", slot_index);
#if defined(FMRB_MODERN_RESOLUTIONS)
                if (!is_control_transfer_broken(vid, pid) &&
                    !hid_device_config_skip_control_transfer(vid, pid)) {
                    kbd_state_request(slot_index, slot_generation);
                }
#endif
            }

            FMRB_LOGI(TAG, "HID Device Connected (proto=%d, VID=0x%04X, PID=0x%04X)", proto, vid, pid);
            break;
        }

        default:
            FMRB_LOGW(TAG, "Unknown HID driver event: %d", event);
            break;
    }
}

static void usb_host_lib_task(void *arg)
{
    FMRB_LOGI(TAG, "USB Host Library task started");

    while (g_usb_running) {
        uint32_t event_flags;
        esp_err_t ret = usb_host_lib_handle_events(FMRB_MS_TO_TICKS(100), &event_flags);
        if (ret == ESP_OK) {
            if (event_flags & USB_HOST_LIB_EVENT_FLAGS_NO_CLIENTS) {
                FMRB_LOGI(TAG, "No more clients");
            }
            if (event_flags & USB_HOST_LIB_EVENT_FLAGS_ALL_FREE) {
                FMRB_LOGI(TAG, "All devices freed");
            }
        }
    }

    FMRB_LOGI(TAG, "USB Host Library task exiting");
    g_usb_lib_task_exited = 1;
    fmrb_task_delete(NULL);
}

static void hid_host_task(void *arg)
{
    FMRB_LOGI(TAG, "HID Host task started");

    while (g_usb_running) {
        esp_err_t ret = hid_host_handle_events(FMRB_MS_TO_TICKS(100));
        if (ret != ESP_OK && ret != ESP_ERR_TIMEOUT) {
            FMRB_LOGW(TAG, "HID host handle events error: %d", ret);
        }

        // Process input reports (deferred from callback)
        // This runs in task context, so we can use portMAX_DELAY and call process_* safely
        // Limit to 8 reports per loop to prevent starvation of other tasks
        const int max_reports_per_loop = 8;
        int reports_processed = 0;
        hid_input_report_t report;

        while (reports_processed < max_reports_per_loop && input_report_pop(&report)) {
            reports_processed++;

            // Validate slot_index range
            if (report.slot_index < 0 || report.slot_index >= MAX_HID_DEVICES) {
                continue;  // Invalid slot, skip
            }

            // Take mutex with FMRB_MAX_DELAY (safe in task context)
            if (fmrb_semaphore_take(g_hid_devices_mutex, FMRB_MAX_DELAY) == FMRB_TRUE) {
                hid_device_info_t* device = &g_hid_devices[report.slot_index];

                // Validate generation to detect stale reports (from disconnected devices)
                // This prevents race condition where disconnect happens after callback queued report
                if (device->connected && device->generation == report.generation) {
                    // If a subscriber (HID Inspector) is registered, stash the
                    // latest report as pending; the rate-limited flush below
                    // (run from this same task) delivers it. Keeping the latest
                    // rather than dropping guarantees the final report is sent.
                    uint16_t sub = g_raw_report_subscribers[report.slot_index];
                    if (sub != 0) {
                        int s = report.slot_index;
                        uint8_t l = report.report_len;
                        if (l > RAW_REPORT_FORWARD_MAX) l = RAW_REPORT_FORWARD_MAX;
                        g_raw_pending[s] = 1;
                        g_raw_pending_pid[s] = sub;
                        g_raw_pending_vid[s] = device->vid;
                        g_raw_pending_dev_pid[s] = device->pid;
                        g_raw_pending_len[s] = l;
                        memcpy(g_raw_pending_data[s], report.report_data, l);
                    }

                    // Call process_* functions (which call fmrb_host_send_*) in task context
                    if (device->proto == HID_PROTOCOL_KEYBOARD) {
                        process_keyboard_report(device, report.report_data, report.report_len);
                    } else if (device->proto == HID_PROTOCOL_MOUSE) {
                        process_mouse_report(device, report.report_data, report.report_len);
                    } else if (device->proto == HID_PROTOCOL_GAMEPAD) {
                        process_gamepad_report(device, report.report_data, report.report_len);
                    }
                }
                // If generation mismatch or device disconnected, silently drop the report

                fmrb_semaphore_give(g_hid_devices_mutex);
            }
        }

        // Trailing flush of pending raw reports at the rate limit. Sending the
        // latest pending here (instead of dropping in the loop above) ensures
        // the LAST report of a gesture reaches the subscriber.
        {
            fmrb_tick_t now = fmrb_task_get_tick_count();
            for (int s = 0; s < MAX_HID_DEVICES; s++) {
                if (!g_raw_pending[s]) continue;
                if ((now - g_raw_report_last_tick[s]) < FMRB_MS_TO_TICKS(RAW_REPORT_MIN_INTERVAL_MS)) {
                    continue;
                }
                uint16_t pid = g_raw_pending_pid[s];
                g_raw_pending[s] = 0;
                if (pid == 0) continue;
                g_raw_report_last_tick[s] = now;
                send_raw_report_to_subscriber(pid, (int8_t)s,
                                              g_raw_pending_vid[s], g_raw_pending_dev_pid[s],
                                              g_raw_pending_data[s], g_raw_pending_len[s]);
            }
        }

        input_health_tick();

        // Flush pending mouse moves that were rate-limited
        // Check for input report overflow and perform recovery
        if (input_report_check_overflow()) {
            FMRB_LOGW(TAG, "Input report queue overflow - performing device state reset");

            // Send "all release" events to prevent stuck keys/buttons
            if (fmrb_semaphore_take(g_hid_devices_mutex, FMRB_MAX_DELAY) == FMRB_TRUE) {
                for (int i = 0; i < MAX_HID_DEVICES; i++) {
                    if (!g_hid_devices[i].connected) {
                        continue;
                    }

                    if (g_hid_devices[i].proto == HID_PROTOCOL_KEYBOARD) {
                        // Send key-up for all previously pressed keys
                        for (int j = 0; j < HID_KEYBOARD_KEY_MAX; j++) {
                            uint8_t key = g_hid_devices[i].prev_kbd_report.key[j];
                            if (key != HID_KEY_NO_PRESS) {
                                fmrb_host_send_key_up(key, key, 0);
                            }
                        }
                        // Send modifier release
                        uint8_t mod = g_hid_devices[i].prev_kbd_report.modifier.val;
                        if (mod != 0) {
                            static const uint8_t mod_scancodes[] = {
                                HID_KEY_LEFT_CONTROL, HID_KEY_LEFT_SHIFT, HID_KEY_LEFT_ALT, HID_KEY_LEFT_GUI,
                                HID_KEY_RIGHT_CONTROL, HID_KEY_RIGHT_SHIFT, HID_KEY_RIGHT_ALT, HID_KEY_RIGHT_GUI,
                            };
                            for (int j = 0; j < 8; j++) {
                                if (mod & (1 << j)) {
                                    fmrb_host_send_key_up(mod_scancodes[j], mod_scancodes[j], 0);
                                }
                            }
                        }
                        memset(&g_hid_devices[i].prev_kbd_report, 0, sizeof(hid_keyboard_input_report_boot_t));

                    } else if (g_hid_devices[i].proto == HID_PROTOCOL_MOUSE) {
                        // Send mouse button release for all pressed buttons.
                        // Same USB-bit -> SDL-button mapping as the live path above.
                        static const int usb_bit_to_sdl_btn[3] = { 1, 3, 2 };
                        uint8_t buttons = g_hid_devices[i].mouse_state.prev_buttons;
                        for (int btn = 0; btn < 3; btn++) {
                            if (buttons & (1 << btn)) {
                                fmrb_host_send_mouse_click(
                                    g_hid_devices[i].mouse_state.cursor_x,
                                    g_hid_devices[i].mouse_state.cursor_y,
                                    usb_bit_to_sdl_btn[btn], 0);  // 0 = released
                            }
                        }
                        g_hid_devices[i].mouse_state.prev_buttons = 0;

                    } else if (g_hid_devices[i].proto == HID_PROTOCOL_GAMEPAD) {
                        // Send gamepad button release for all pressed buttons
                        int gamepad_id = g_hid_devices[i].gamepad_state.gamepad_id;
                        if (gamepad_id >= 0) {
                            uint16_t buttons = g_hid_devices[i].gamepad_state.prev_buttons;
                            for (int btn = 0; btn < MAX_GAMEPAD_BUTTONS; btn++) {
                                if (buttons & (1 << btn)) {
                                    fmrb_host_send_gamepad_button(gamepad_id, btn, 0);  // 0 = released
                                }
                            }
                            g_hid_devices[i].gamepad_state.prev_buttons = 0;

                            // Reset axes to center (0)
                            for (int axis = 0; axis < MAX_GAMEPAD_AXES; axis++) {
                                if (g_hid_devices[i].gamepad_state.prev_axes[axis] != 0) {
                                    fmrb_host_send_gamepad_axis(gamepad_id, axis, 0);
                                    g_hid_devices[i].gamepad_state.prev_axes[axis] = 0;
                                }
                            }
                        }
                    }
                }
                fmrb_semaphore_give(g_hid_devices_mutex);
            }
        }

        // Process pending mouse descriptor parse (deferred from callback)
        {
            pending_protocol_setup_item_t setup;
            while (g_usb_running && pending_protocol_setup_pop(&setup)) {
                if (setup.slot_index < 0 || setup.slot_index >= MAX_HID_DEVICES) continue;

                hid_host_device_handle_t handle = NULL;
                if (fmrb_semaphore_take(g_hid_devices_mutex, FMRB_MAX_DELAY) == FMRB_TRUE) {
                    hid_device_info_t* device = &g_hid_devices[setup.slot_index];
                    if (device->connected && device->generation == setup.generation &&
                        device->handle != NULL) {
                        handle = device->handle;
                    }
                    fmrb_semaphore_give(g_hid_devices_mutex);
                }
                if (handle == NULL) continue;

                // SET_PROTOCOL is no longer issued from this worker; for Boot
                // devices the callback path now handles it synchronously
                // before hid_host_device_start. Only non-boot devices reach
                // here, and they need descriptor parsing to learn their
                // report layout.
                FMRB_LOGI(TAG, "Parsing report descriptor for slot %d (proto=%d)",
                          setup.slot_index, setup.proto);

                // Retry descriptor fetch (composite devices may need time to settle)
                #define DESC_FETCH_MAX_RETRIES 3
                #define DESC_FETCH_RETRY_DELAY_MS 500
                size_t desc_len = 0;
                const uint8_t *desc = NULL;
                for (int retry = 0; retry < DESC_FETCH_MAX_RETRIES; retry++) {
                    if (retry > 0) {
                        FMRB_LOGI(TAG, "Retrying descriptor fetch for slot %d (attempt %d/%d)",
                                  setup.slot_index, retry + 1, DESC_FETCH_MAX_RETRIES);
                        fmrb_task_delay_ms(DESC_FETCH_RETRY_DELAY_MS);
                    }
                    desc = hid_host_get_report_descriptor(handle, &desc_len);
                    if (desc != NULL && desc_len > 0) break;
                }
                if (desc != NULL && desc_len > 0) {
                    FMRB_LOGI(TAG, "Report descriptor: %d bytes", (int)desc_len);
                    hid_mouse_report_layout_t parsed;
                    memset(&parsed, 0, sizeof(parsed));
                    if (hid_report_parse_mouse(desc, desc_len, &parsed)) {
                        if (fmrb_semaphore_take(g_hid_devices_mutex, FMRB_MAX_DELAY) == FMRB_TRUE) {
                            hid_device_info_t* device = &g_hid_devices[setup.slot_index];
                            if (device->connected && device->generation == setup.generation) {
                                device->report_layout = parsed;
                                uint8_t calc_len = (uint8_t)(parsed.report_byte_len +
                                                   (parsed.has_report_id ? 1 : 0));
                                if (calc_len > 64) calc_len = 64;
                                if (calc_len > device->report_copy_len) {
                                    device->report_copy_len = calc_len;
                                }
                                FMRB_LOGI(TAG, "Descriptor parse OK: slot=%d report_id=%s(%d) copy_len=%d %s",
                                          setup.slot_index,
                                          parsed.has_report_id ? "yes" : "no",
                                          parsed.report_id,
                                          device->report_copy_len,
                                          parsed.x.is_relative ? "rel" : "abs");
                                FMRB_LOGI(TAG, "  buttons: offset=%d size=%d",
                                          parsed.buttons.bit_offset, parsed.buttons.bit_size);
                                FMRB_LOGI(TAG, "  X: offset=%d size=%d range=[%d..%d]",
                                          parsed.x.bit_offset, parsed.x.bit_size,
                                          parsed.x.logical_min, parsed.x.logical_max);
                                FMRB_LOGI(TAG, "  Y: offset=%d size=%d range=[%d..%d]",
                                          parsed.y.bit_offset, parsed.y.bit_size,
                                          parsed.y.logical_min, parsed.y.logical_max);
                            }
                            fmrb_semaphore_give(g_hid_devices_mutex);
                        }
                    } else {
                        // Descriptor parse did not find mouse fields - this
                        // device is not a mouse-class HID we can drive.
                        FMRB_LOGI(TAG, "Descriptor parse: not a mouse (slot=%d), disconnecting", setup.slot_index);
                        goto disconnect_unparseable;
                    }
                } else {
                    // Failed to get descriptor at all (device unresponsive or
                    // control transfer broken). Without a descriptor we cannot
                    // determine the report layout for a non-boot device.
                    FMRB_LOGW(TAG, "No descriptor for non-boot mouse slot=%d, disconnecting",
                              setup.slot_index);
                    goto disconnect_unparseable;
                }

                if (false) {
                disconnect_unparseable:
                    if (fmrb_semaphore_take(g_hid_devices_mutex, FMRB_MAX_DELAY) == FMRB_TRUE) {
                        hid_device_info_t* device = &g_hid_devices[setup.slot_index];
                        if (device->connected && device->generation == setup.generation) {
                            hid_host_device_handle_t dh = device->handle;
                            bool sibling = has_sibling_interface(setup.slot_index, device->dev_addr);
                            clear_slot(device);
                            fmrb_semaphore_give(g_hid_devices_mutex);
                            if (sibling) {
                                FMRB_LOGI(TAG, "Sibling interface active, skipping device close for slot %d", setup.slot_index);
                            } else {
                                hid_host_device_stop(dh);
                                hid_host_device_close(dh);
                            }
                        } else {
                            fmrb_semaphore_give(g_hid_devices_mutex);
                        }
                    }
                }
            }
        }

        // Process pending disconnects (deferred from callback)
        // This runs in task context, so we can use portMAX_DELAY and call stop/close safely
        // Skip if USB is stopping (usb_task_stop will handle cleanup)
        pending_disconnect_item_t item;
        while (g_usb_running && pending_disconnect_pop(&item)) {
            // Validate slot_index
            if (item.slot_index < 0 || item.slot_index >= MAX_HID_DEVICES) {
                continue;  // Invalid slot, skip
            }

            // Get handle from slot with mutex, validate generation to prevent slot reuse issues
            hid_host_device_handle_t handle = NULL;
            if (fmrb_semaphore_take(g_hid_devices_mutex, FMRB_MAX_DELAY) == FMRB_TRUE) {
                hid_device_info_t* device = &g_hid_devices[item.slot_index];
                // Only process if generation matches (prevents processing wrong device after slot reuse)
                if (device->connected && device->generation == item.generation && device->handle != NULL) {
                    handle = device->handle;
                }
                fmrb_semaphore_give(g_hid_devices_mutex);
            }

            // If we got a valid handle, stop and close outside mutex (can be slow)
            if (handle != NULL) {
                FMRB_LOGI(TAG, "Processing deferred disconnect for slot %d gen %u", item.slot_index, item.generation);

                // Stop device with error checking
                esp_err_t ret = hid_host_device_stop(handle);
                if (ret != ESP_OK && ret != ESP_ERR_NOT_FOUND && ret != ESP_ERR_INVALID_STATE) {
                    FMRB_LOGW(TAG, "hid_host_device_stop failed: 0x%x", ret);
                }

                // Close device with error checking
                ret = hid_host_device_close(handle);
                if (ret != ESP_OK && ret != ESP_ERR_NOT_FOUND && ret != ESP_ERR_INVALID_STATE) {
                    FMRB_LOGW(TAG, "hid_host_device_close failed: 0x%x", ret);
                }

                // Then, clean up the device slot (inside mutex)
                if (fmrb_semaphore_take(g_hid_devices_mutex, FMRB_MAX_DELAY) == FMRB_TRUE) {
                    hid_device_info_t* device = &g_hid_devices[item.slot_index];
                    // Triple-check: generation + handle match (prevent slot reuse issues)
                    if (device->connected && device->generation == item.generation && device->handle == handle) {
                        FMRB_LOGI(TAG, "HID Device Disconnected (deferred, proto=%d)", device->proto);
                        clear_slot(device);  // This increments generation, invalidating queued reports
                    }
                    fmrb_semaphore_give(g_hid_devices_mutex);
                }
            }
        }

        // Check for cleanup needed flag (set when DISCONNECTED callback fails to get mutex)
        if (pending_disconnect_check_cleanup_needed()) {
            FMRB_LOGW(TAG, "Full cleanup scan requested (callback mutex timeout)");

            // 2-stage scan to avoid calling stop() inside mutex (prevents deadlock)
            // Stage 1: Collect candidates with mutex
            typedef struct {
                hid_host_device_handle_t handle;
                int8_t slot_idx;
                uint32_t generation;
            } cleanup_candidate_t;
            cleanup_candidate_t candidates[MAX_HID_DEVICES];
            int candidate_count = 0;

            if (fmrb_semaphore_take(g_hid_devices_mutex, FMRB_MAX_DELAY) == FMRB_TRUE) {
                for (int i = 0; i < MAX_HID_DEVICES; i++) {
                    if (g_hid_devices[i].connected && g_hid_devices[i].handle != NULL) {
                        candidates[candidate_count].handle = g_hid_devices[i].handle;
                        candidates[candidate_count].slot_idx = (int8_t)i;
                        candidates[candidate_count].generation = g_hid_devices[i].generation;
                        candidate_count++;
                    }
                }
                fmrb_semaphore_give(g_hid_devices_mutex);
            }

            // Stage 2: Call stop() and close() outside mutex (may block or trigger callbacks)
            // Stage 3: Verify generation match and clear slot inside mutex
            for (int i = 0; i < candidate_count; i++) {
                esp_err_t ret_stop = hid_host_device_stop(candidates[i].handle);
                esp_err_t ret_close = hid_host_device_close(candidates[i].handle);

                // If both stop and close indicate device is gone (NOT_FOUND or INVALID_STATE),
                // it's an orphaned device - clean up the slot
                bool is_orphan = (ret_stop == ESP_ERR_NOT_FOUND || ret_stop == ESP_ERR_INVALID_STATE) &&
                                 (ret_close == ESP_ERR_NOT_FOUND || ret_close == ESP_ERR_INVALID_STATE);

                if (is_orphan) {
                    // Device already gone - verify and clean up the slot
                    if (fmrb_semaphore_take(g_hid_devices_mutex, FMRB_MAX_DELAY) == FMRB_TRUE) {
                        hid_device_info_t* device = &g_hid_devices[candidates[i].slot_idx];
                        // Verify generation + handle match (prevent slot reuse issues)
                        if (device->connected &&
                            device->generation == candidates[i].generation &&
                            device->handle == candidates[i].handle) {
                            FMRB_LOGI(TAG, "Cleanup scan: slot %d orphaned, clearing", candidates[i].slot_idx);
                            clear_slot(device);
                        }
                        fmrb_semaphore_give(g_hid_devices_mutex);
                    }
                }
            }
        }

        // Check for ring overflow and do cleanup if needed
        if (pending_disconnect_check_overflow()) {
            FMRB_LOGW(TAG, "Pending disconnect overflow - cleaning up gamepad devices");

            // Clear the pending ring (we're doing cleanup, so discard all queued items)
            fmrb_enter_critical(&g_pending_disconnect_spinlock);
            g_pending_disconnect_head = 0;
            g_pending_disconnect_tail = 0;
            fmrb_exit_critical(&g_pending_disconnect_spinlock);

            // 3-stage cleanup: collect handles, stop/close outside mutex, clear slots
            typedef struct {
                hid_host_device_handle_t handle;
                int8_t slot_idx;
                uint32_t generation;
            } overflow_cleanup_t;
            overflow_cleanup_t oc_items[MAX_HID_DEVICES];
            int oc_count = 0;

            // Stage 1: collect gamepad handles with mutex
            if (fmrb_semaphore_take(g_hid_devices_mutex, FMRB_MAX_DELAY) == FMRB_TRUE) {
                for (int i = 0; i < MAX_HID_DEVICES; i++) {
                    if (g_hid_devices[i].connected &&
                        g_hid_devices[i].proto == HID_PROTOCOL_GAMEPAD &&
                        g_hid_devices[i].handle != NULL) {
                        oc_items[oc_count].handle = g_hid_devices[i].handle;
                        oc_items[oc_count].slot_idx = (int8_t)i;
                        oc_items[oc_count].generation = g_hid_devices[i].generation;
                        oc_count++;
                    }
                }
                fmrb_semaphore_give(g_hid_devices_mutex);
            }

            // Stage 2: stop/close outside mutex
            for (int i = 0; i < oc_count; i++) {
                hid_host_device_stop(oc_items[i].handle);
                hid_host_device_close(oc_items[i].handle);
            }

            // Stage 3: clear slots with mutex
            if (fmrb_semaphore_take(g_hid_devices_mutex, FMRB_MAX_DELAY) == FMRB_TRUE) {
                int cleared_count = 0;
                for (int i = 0; i < oc_count; i++) {
                    hid_device_info_t* device = &g_hid_devices[oc_items[i].slot_idx];
                    if (device->connected &&
                        device->generation == oc_items[i].generation &&
                        device->handle == oc_items[i].handle) {
                        clear_slot(device);
                        cleared_count++;
                    }
                }
                fmrb_semaphore_give(g_hid_devices_mutex);
                FMRB_LOGI(TAG, "Overflow cleanup: cleared %d gamepad slots", cleared_count);
            }
        }
    }

    FMRB_LOGI(TAG, "HID Host task exiting");
    g_hid_task_exited = 1;
    fmrb_task_delete(NULL);
}

#ifdef CONFIG_IDF_TARGET_ESP32P4
// Keep the P4's high-speed port at full speed. ESP-IDF's hub driver has no
// transaction translator, so behind a hub linked at high speed every full or
// low speed device (keyboards, mice, gamepads) is refused. A hub linked at
// full speed needs none. The speed is settled by the port reset, and every
// disconnection soft-resets the core, so the bit is set again before each port
// command (linked with --wrap in main/CMakeLists.txt).
esp_err_t __real_hcd_port_command(void *port_hdl, int command);
esp_err_t __wrap_hcd_port_command(void *port_hdl, int command);

esp_err_t __wrap_hcd_port_command(void *port_hdl, int command)
{
    usb_dwc_ll_hcfg_set_fsls_supp_only(&USB_DWC_HS);
    return __real_hcd_port_command(port_hdl, command);
}
#endif

fmrb_err_t usb_task_init(void)
{
    if (g_usb_running) {
        FMRB_LOGW(TAG, "USB task already initialized");
        return FMRB_OK;
    }

    // Create mutex for device array protection
    g_hid_devices_mutex = fmrb_semaphore_create_mutex();
    if (g_hid_devices_mutex == NULL) {
        FMRB_LOGE(TAG, "Failed to create mutex");
        return FMRB_ERR_FAILED;
    }

    init_device_slots();
    g_screen_width = 0;
    g_screen_height = 0;
    g_base_width = 0;
    g_base_height = 0;
    g_mouse_scale_x = 1.0;
    g_mouse_scale_y = 1.0;

    // Initialize input report ring buffer
    g_input_report_head = 0;
    g_input_report_tail = 0;
    g_input_report_overflow = false;

    // Initialize pending disconnect ring buffer
    g_pending_disconnect_head = 0;
    g_pending_disconnect_tail = 0;
    g_pending_disconnect_overflow = false;
    g_pending_disconnect_cleanup_needed = false;

    FMRB_LOGI(TAG, "Initializing USB Host...");

    // Keep root port unpowered at install time so the host does not probe
    // the bus while external Vbus is still off (or while a bus-powered hub
    // is still settling). Caller raises Vbus and then calls
    // usb_task_power_on_root_port() to trigger enumeration with a clean edge.
    const usb_host_config_t host_config = {
        .skip_phy_setup = false,
        .root_port_unpowered = true,
        .intr_flags = ESP_INTR_FLAG_LEVEL1,
    };
    esp_err_t ret = usb_host_install(&host_config);
    if (ret != ESP_OK) {
        FMRB_LOGE(TAG, "USB Host install failed: %d", ret);
        fmrb_semaphore_delete(g_hid_devices_mutex);
        g_hid_devices_mutex = NULL;
        return FMRB_ERR_FAILED;
    }
    FMRB_LOGI(TAG, "USB Host Library installed");

    const hid_host_driver_config_t hid_config = {
        .create_background_task = false,
        .task_priority = 5,
        .stack_size = 4096,
        .core_id = 0,
        .callback = hid_host_device_callback,
        .callback_arg = NULL
    };
    ret = hid_host_install(&hid_config);
    if (ret != ESP_OK) {
        FMRB_LOGE(TAG, "HID Host install failed: %d", ret);
        usb_host_uninstall();
        fmrb_semaphore_delete(g_hid_devices_mutex);
        g_hid_devices_mutex = NULL;
        return FMRB_ERR_FAILED;
    }
    FMRB_LOGI(TAG, "HID Host driver installed");

    usb_task_start();
    return FMRB_OK;
}

fmrb_err_t usb_task_power_on_root_port(void)
{
    esp_err_t ret = usb_host_lib_set_root_port_power(true);
    if (ret != ESP_OK) {
        FMRB_LOGE(TAG, "usb_host_lib_set_root_port_power failed: 0x%x", ret);
        return FMRB_ERR_FAILED;
    }
    FMRB_LOGI(TAG, "Root port power enabled (enumeration triggered)");
    return FMRB_OK;
}

void usb_task_start(void)
{
    if (g_usb_running) {
        FMRB_LOGW(TAG, "USB tasks already running");
        return;
    }

    g_usb_running = 1;
    g_usb_lib_task_exited = 0;
    g_hid_task_exited = 0;

    fmrb_base_type_t ret = fmrb_task_create_ex(
        usb_host_lib_task,
        "usb_host_lib",
        FMRB_USB_HOST_TASK_STACK_SIZE,
        NULL,
        FMRB_USB_HOST_TASK_PRIORITY,
        &g_usb_lib_task_handle,
        FMRB_USB_HOST_TASK_FLAGS
    );
    if (ret != FMRB_PASS) {
        FMRB_LOGE(TAG, "Failed to create USB host lib task");
        g_usb_running = 0;
        // No cleanup needed - USB stack not affected yet
        return;
    }

    ret = fmrb_task_create_ex(
        hid_host_task,
        "hid_host",
        FMRB_USB_HID_TASK_STACK_SIZE,
        NULL,
        FMRB_USB_HID_TASK_PRIORITY,
        &g_hid_task_handle,
        FMRB_USB_HID_TASK_FLAGS
    );
    if (ret != FMRB_PASS) {
        FMRB_LOGE(TAG, "Failed to create HID host task");
        g_usb_running = 0;

        // Clean up: usb_host_lib_task is already running, need to stop it
        // Wait for usb_host_lib_task to exit (it checks g_usb_running)
        int timeout_count = 0;
        const int max_timeout = 30;
        while (!g_usb_lib_task_exited && timeout_count < max_timeout) {
            fmrb_task_delay_ms(100);
            timeout_count++;
        }

        if (timeout_count >= max_timeout) {
            FMRB_LOGE(TAG, "Timeout waiting for USB lib task to exit during cleanup");
        }

        // Now safe to uninstall USB stack
        hid_host_uninstall();
        usb_host_uninstall();

        g_usb_lib_task_handle = NULL;
        g_hid_task_handle = NULL;
        return;
    }

    FMRB_LOGI(TAG, "USB HID Host tasks started");
}

void usb_task_stop(void)
{
    if (!g_usb_running) {
        return;
    }

    FMRB_LOGI(TAG, "Stopping USB HID Host...");
    g_usb_running = 0;

    int timeout_count = 0;
    const int max_timeout = 30;
    while ((!g_hid_task_exited || !g_usb_lib_task_exited) && timeout_count < max_timeout) {
        fmrb_task_delay_ms(100);
        timeout_count++;
    }

    if (timeout_count >= max_timeout) {
        FMRB_LOGE(TAG, "FATAL: Timeout waiting for tasks to exit (hid:%d, usb:%d)",
                  g_hid_task_exited, g_usb_lib_task_exited);
        FMRB_LOGE(TAG, "Cannot safely uninstall USB stack - tasks still running");
        FMRB_LOGE(TAG, "System is in inconsistent state - manual reset recommended");

        // Set LED to FATAL error state (blinking) to indicate critical failure
        status_led_set_error(FMRB_LED_STATUS_FATAL);

        // Do NOT proceed with uninstall if tasks are still running (Use-After-Free risk)
        // Do NOT delete mutex either - tasks are still using it (would cause NULL deref crash)
        // Just set FATAL LED and return - system will need manual reset
        return;
    }

    // Tasks have exited - safe to cleanup and uninstall
    // 2-stage cleanup to avoid calling stop/close inside mutex (prevents deadlock)
    // Stage 1: Collect devices to close with mutex
    typedef struct {
        hid_host_device_handle_t handle;
        int slot_idx;
    } cleanup_item_t;
    cleanup_item_t cleanup_items[MAX_HID_DEVICES];
    int cleanup_count = 0;

    if (g_hid_devices_mutex != NULL && fmrb_semaphore_take(g_hid_devices_mutex, portMAX_DELAY) == pdTRUE) {
        for (int i = 0; i < MAX_HID_DEVICES; i++) {
            if (g_hid_devices[i].connected && g_hid_devices[i].handle != NULL) {
                cleanup_items[cleanup_count].handle = g_hid_devices[i].handle;
                cleanup_items[cleanup_count].slot_idx = i;
                cleanup_count++;
            }
        }
        fmrb_semaphore_give(g_hid_devices_mutex);
    }

    // Stage 2: Call stop/close outside mutex (may trigger callbacks)
    for (int i = 0; i < cleanup_count; i++) {
        hid_host_device_stop(cleanup_items[i].handle);
        hid_host_device_close(cleanup_items[i].handle);
    }

    // Stage 3: Clear slots with mutex
    if (g_hid_devices_mutex != NULL && fmrb_semaphore_take(g_hid_devices_mutex, portMAX_DELAY) == pdTRUE) {
        for (int i = 0; i < cleanup_count; i++) {
            int idx = cleanup_items[i].slot_idx;
            if (g_hid_devices[idx].handle == cleanup_items[i].handle) {
                g_hid_devices[idx].handle = NULL;
                g_hid_devices[idx].connected = false;
            }
        }
        fmrb_semaphore_give(g_hid_devices_mutex);
    }

    hid_host_uninstall();
    usb_host_uninstall();

    // Clean up mutex
    if (g_hid_devices_mutex != NULL) {
        fmrb_semaphore_delete(g_hid_devices_mutex);
        g_hid_devices_mutex = NULL;
    }

    g_usb_lib_task_handle = NULL;
    g_hid_task_handle = NULL;
    FMRB_LOGI(TAG, "USB HID Host stopped");
}
