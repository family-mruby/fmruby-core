#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fmrb_task_config.h"
#include "fmrb_hal.h"
#include "fmrb_rtos.h"
#include "fmrb_log.h"
#include "fmrb_printf.h"
#include "fmrb_msg.h"
#include "fmrb_hid_msg.h"
#include "host_task.h"
#include "fmrb_platform_sys.h"
#include "fmrb_gfx.h"
#include "fmrb_gfx_cmd.h"
#include "fmrb_audio.h"
#include "audio_commands.h"
#include "fmrb_kernel.h"
#include "boot.h"
#include "fmrb_transport.h"
#include "fmrb_link_protocol.h"
#include "fmrb_keymap.h"
#include "fmrb_kana.h"
#include "host_kanji.h"
#include "host_internal.h"
#include "kanji_lookup.h"
#include "status_led.h"
#include "fmrb_file_transfer_msg.h"
#if defined(FMRB_HAS_LOCAL_DISPLAY) || defined(FMRB_PLATFORM_HOSTED)
#include "host_file_local.h"
#include "display_local_task.h"   // cursor latency instrumentation
#endif
#include "fmrb_mem.h"
#include "fmrb_app.h"
#include "fmrb_debug.h"
#include "fmrb_attr.h"
#if defined(FMRB_PLATFORM_WASM)
#include "input_wasm.h"
#endif

static const char *TAG = "host";

// Screen size the input coordinates are in, packed (width << 16 | height) so
// the input tasks read it in one load; 0 = the base screen from the system
// config. Written by the kernel task (fmrb_app_set_screen_mode), read by the
// input sources a few times per event. PSRAM: the internal RAM budget has no
// room for new statics.
FMRB_EXT_RAM_BSS_ATTR static volatile uint32_t g_screen_size_packed;

void fmrb_host_set_screen_size(uint16_t width, uint16_t height)
{
    g_screen_size_packed = ((uint32_t)width << 16) | height;
}

void fmrb_host_get_screen_size(int *width, int *height)
{
    uint32_t packed = g_screen_size_packed;
    int w = (int)(packed >> 16);
    int h = (int)(packed & 0xFFFF);
    if (w == 0 || h == 0) {
        const fmrb_system_config_t *conf = fmrb_kernel_get_config();
        w = conf ? conf->display_width : 0;
        h = conf ? conf->display_height : 0;
    }
    if (width)  *width = w;
    if (height) *height = h;
}

static bool g_cursor_shown = false;
// Gates the auto-show on first mouse event. Stays false until system_desktop
// finishes its boot animation (calls fmrb_host_enable_cursor via FmrbApp.enable_cursor).
static bool g_cursor_enabled = false;
// A running app hid the cursor (fmrb_app_sync_cursor).
static bool g_cursor_hidden = false;
// The platform draws a cursor of its own in its place (the native
// compositor, over another program's window).
static bool g_cursor_replaced = false;

// Mouse move leading + trailing throttle state.
// Without trailing flush, the very last position before the cursor stops can be
// dropped (it falls inside the active window with no follow-up event to push
// it through), leaving the on-screen cursor a few pixels off from where the
// user actually stopped. The pending slot stores the latest dropped (x,y) so
// it can be sent once the window expires.
#define MOUSE_MOVE_THROTTLE_MS 33  // 30Hz, matches WROVER 30fps render loop
static fmrb_semaphore_t g_mouse_throttle_mutex = NULL;
static uint32_t g_mouse_last_send_ms = 0;
static int g_mouse_pending_x = 0;
static int g_mouse_pending_y = 0;
static bool g_mouse_pending_valid = false;

static void fmrb_host_flush_pending_mouse_move(void);
static void host_send_cursor_visible(bool visible);

void fmrb_host_enable_cursor(void)
{
    g_cursor_enabled = true;
}

static void host_apply_cursor(void)
{
    host_send_cursor_visible(g_cursor_shown && !g_cursor_hidden && !g_cursor_replaced);
}

void fmrb_host_set_cursor_hidden(bool hidden)
{
    if (g_cursor_hidden == hidden) return;
    g_cursor_hidden = hidden;
    host_apply_cursor();
}

void fmrb_host_set_cursor_visible(bool visible)
{
    g_cursor_replaced = !visible;
    if (visible) g_cursor_shown = true;
    host_apply_cursor();
}

// Text committed by an IME outside Family mruby: the PC's on the native
// program (doc/linux_native L12b), the browser's on the browser build
// (doc/kanji_input K4). The apps' text cursors are kept for it too.
#if defined(FMRB_PLATFORM_NATIVE) || defined(FMRB_PLATFORM_WASM)
#define HOST_TEXT_IN 1
#endif

#if defined(HOST_TEXT_IN)
// Bytes of committed text per host message (a longer text takes several,
// in order on the same queue).
#define HOST_TEXT_CHUNK 16
#endif

// Host message types
typedef enum {
    HOST_MSG_HID_KEY_DOWN = 1,
    HOST_MSG_HID_KEY_UP = 2,
    HOST_MSG_HID_MOUSE_MOVE = 3,
    HOST_MSG_HID_MOUSE_CLICK = 4,
    HOST_MSG_HID_GAMEPAD_BUTTON = 7,
    HOST_MSG_HID_GAMEPAD_AXIS = 8,
    HOST_MSG_HID_MOUSE_WHEEL = 9,
#if defined(HOST_TEXT_IN)
    HOST_MSG_HID_TEXT = 10,      // text committed by the PC's / browser's IME
#endif
    HOST_MSG_KANJI_RESULT = 11,  // the kanji lookup task answered (doc/kanji_input)
} host_msg_type_t;

// Host message structure (now uses HAL message format)
typedef struct {
    host_msg_type_t type;
    union {
        struct {
            int key_code;
            int scancode;
            int modifier;
            // Decode with the US table regardless of the keyboard_layout
            // setting. Set for the Tab5 built-in keyboard, whose HID mode
            // already resolves its legends (Sym layer included) to US HID
            // codes; every other source leaves this 0 and follows the setting.
            int force_us;
        } key;
        struct {
            int x;
            int y;
        } mouse_move;
        struct {
            int x;
            int y;
            int button;
            int state;  // 1=pressed, 0=released
        } mouse_click;
        struct {
            int x;
            int y;
            int delta;  // notches, positive = away from the user
        } mouse_wheel;
        struct {
            int gamepad_id;  // 0-1
            int button_num;  // 0-15
            int state;       // 1=pressed, 0=released
        } gamepad_button;
        struct {
            int gamepad_id;  // 0-1
            int axis_num;    // 0-5
            int value;       // -128 to 127 (sticks) or 0 to 255 (triggers)
        } gamepad_axis;
#if defined(HOST_TEXT_IN)
        struct {
            int len;
            char bytes[HOST_TEXT_CHUNK];
        } text;
#endif
        struct {
            uint32_t seq;
        } kanji;
        gfx_cmd_t gfx;
    } data;
} host_message_t;

// Host task handle
static fmrb_task_handle_t g_host_task_handle = 0;

// HOST message queue flow control semaphore
// Limits GFX commands to prevent queue overflow and reserve space for HID events
static fmrb_semaphore_t g_host_gfx_queue_semaphore = NULL;

// Task configuration (queue size defined in fmrb_task_config.h)

// Timing statistics for GFX pipeline
static uint32_t g_gfx_total_cmds = 0;       // Total commands since last stats log
static uint32_t g_gfx_present_count = 0;     // Number of PRESENT calls since last stats log
static uint64_t g_gfx_stats_last_us = 0;     // Last stats log time
#define GFX_STATS_INTERVAL_US (5000000ULL)    // Log stats every 5 seconds

// Cumulative GFX counters exposed to Ruby apps (e.g. MonitorApp). Written only
// from the Host Task (gfx_stats_update), read from arbitrary tasks. Aligned
// 32-bit reads/writes are atomic on ESP32 / Linux, so volatile is sufficient.
// Callers compute rate = (now - prev) / dt; they may wrap modulo 2^32 but
// deltas over reasonable sample intervals stay well within range.
static volatile uint32_t g_gfx_cum_cmds = 0;
static volatile uint32_t g_gfx_cum_presents = 0;

// Forward declarations (implemented in picoruby-fmrb-app)
// extern int fmrb_app_dispatch_update(uint32_t delta_time_ms);
// extern int fmrb_app_dispatch_key_down(int key_code);
// extern int fmrb_app_dispatch_key_up(int key_code);
// extern int fmrb_app_dispatch_mouse_move(int x, int y);
// extern int fmrb_app_dispatch_mouse_click(int x, int y, int button);

// Internal forward declarations
static void host_task_process_host_message(const host_message_t *msg);
static void host_task_process_message(const fmrb_msg_t *hal_msg);

/**
 * Initialize Graphics Audio layer and subsystems
 */
#ifdef CONFIG_IDF_TARGET_LINUX
// The display capabilities graphics-audio announced in its INIT_DISPLAY ACK
// (FMRB_LINK_DISPLAY_CAP_*); 0 for one that sends the status byte alone.
static volatile uint8_t g_display_caps;

uint8_t fmrb_host_display_caps(void)
{
    return g_display_caps;
}
#endif

// Callback for INIT_DISPLAY async response
static void init_display_response_cb(uint8_t status, const uint8_t *payload,
                                      uint32_t payload_len, void *user_data) {
    volatile bool *flag = (volatile bool *)user_data;
#ifdef CONFIG_IDF_TARGET_LINUX
    // [status][caps]: the caps byte is absent from a graphics-audio that
    // predates it, which then has none. Set before the flag releases the
    // poller.
    g_display_caps = (payload && payload_len >= 2) ? payload[1] : 0;
    *flag = true;
    FMRB_LOGI(TAG, "INIT_DISPLAY ACK received (status=%u, display caps=0x%02x)",
              status, g_display_caps);
#else
    *flag = true;
    FMRB_LOGI(TAG, "INIT_DISPLAY ACK received (status=%u)", status);
#endif
}

// The output settings as one SET_OUTPUT command (doc/reference/audio_output.md).
static void host_audio_output_cmd(fmrb_audio_output_cmd_t *out)
{
    int16_t min_x10, max_x10;
    fmrb_audio_level_range(&min_x10, &max_x10);
    uint8_t step = fmrb_audio_volume_step();
    out->cmd_type = FMRB_AUDIO_CMD_SET_OUTPUT;
    out->muted = fmrb_audio_is_muted() ? 1 : 0;
    out->volume = step;
    out->level_db_x10 = fmrb_audio_step_db_x10(step, min_x10, max_x10);
}

#if defined(FMRB_MODERN_RESOLUTIONS)
// The way back from a resolution the screen cannot show (doc/modern_resolution):
// Shift held while the machine starts boots it at the standard resolution
// once. Whether Shift is down, from the modifier byte every key event
// carries, whichever key the event is for. A Shift held since before the
// keyboard came up makes no event by itself (a keyboard reports changes
// only); the USB task asks a new keyboard for its state with GET_REPORT and
// turns a held modifier into a key down (usb_task.c), so it lands here like
// a press. Pressing Shift repeatedly during boot works too. Read once, just
// before the display is initialized; the keyboard has been enumerated by
// then (about 0.3 s before INIT_DISPLAY on the P4-Nano), so nothing waits
// for it. Written by the input tasks before the host queue exists, which is
// why it is set here and not in the queue's consumer. PSRAM: no new internal RAM statics.
FMRB_EXT_RAM_BSS_ATTR static volatile bool s_shift_down;
#endif

static int init_gfx_audio(void)
{
#if defined(FMRB_MODERN_RESOLUTIONS)
    if (s_shift_down) {
        fmrb_kernel_force_standard_display("Shift held");
    }
#endif
    const fmrb_system_config_t* conf = fmrb_kernel_get_config();

    // Initialize Graphics subsystem (this initializes the transport layer)
    fmrb_gfx_config_t gfx_config = {
        .screen_width = conf->display_width,
        .screen_height = conf->display_height,
        .bits_per_pixel = 8,
        .double_buffered = false
    };

    fmrb_gfx_err_t gfx_ret = fmrb_gfx_init(&gfx_config);
    if (gfx_ret != FMRB_GFX_OK) {
        FMRB_LOGE(TAG, "Failed to initialize Graphics: %d", gfx_ret);
        return -1;
    } else {
        FMRB_LOGI(TAG, "Graphics transport initialized: %dx%d", gfx_config.screen_width, gfx_config.screen_height);

        // Get the graphics context which contains the transport handle
        fmrb_gfx_context_t ctx = fmrb_gfx_get_global_context();
        if (!ctx) {
            FMRB_LOGE(TAG, "Failed to get global graphics context");
            return -1;
        }

        // Send display initialization command to host
        // This tells the host to create the SDL2 window with the specified resolution
        fmrb_control_init_display_t init_cmd = {
            .width = conf->display_width,
            .height = conf->display_height,
            .color_depth = 8,  // RGB332
            .margin_x = conf->display_margin_x,
            .margin_y = conf->display_margin_y,
            // The display side picks the sprite limits of this family
            // (graphics-audio's Linux build serves both simulators).
#if defined(FMRB_HW_FAMILY_MODERN)
            .flags = FMRB_LINK_DISPLAY_INIT_MODERN
#else
            .flags = 0
#endif
        };

        FMRB_LOGI(TAG, "Sending display initialization to host: %dx%d, %d-bit",
                  init_cmd.width, init_cmd.height, init_cmd.color_depth);

        // Send INIT_DISPLAY with async + manual polling.
        // Cannot use send_sync here because host_task main loop is not running yet,
        // so fmrb_transport_process() would never be called to receive the ACK.
        static volatile bool s_init_display_ack = false;
        s_init_display_ack = false;

        fmrb_err_t ret = fmrb_transport_send_async(
            FMRB_LINK_TYPE_CONTROL,
            FMRB_LINK_CONTROL_INIT_DISPLAY,
            (const uint8_t*)&init_cmd,
            sizeof(init_cmd),
            init_display_response_cb,
            (void*)&s_init_display_ack,
            15000  // 15 second slot timeout
        );

        if (ret != FMRB_OK) {
            FMRB_LOGE(TAG, "Failed to send display init command: %d", ret);
            return -1;
        }

        FMRB_LOGI(TAG, "Display init command sent, polling for ACK...");

        // Poll for ACK while calling fmrb_transport_process() to receive responses
        fmrb_tick_t start_tick = fmrb_task_get_tick_count();
        fmrb_tick_t timeout_ticks = FMRB_MS_TO_TICKS(10000);
        while (!s_init_display_ack) {
            fmrb_transport_process();
            fmrb_task_delay(FMRB_MS_TO_TICKS(10));
            if ((fmrb_task_get_tick_count() - start_tick) > timeout_ticks) {
                FMRB_LOGE(TAG, "INIT_DISPLAY ACK timeout");
                return -1;
            }
        }

        FMRB_LOGI(TAG, "Display initialization confirmed by host");

        // The display side draws only what changed unless told otherwise.
        if (!conf->partial_present) {
            fmrb_link_graphics_partial_present_t whole = { .on = 0 };
            ret = fmrb_transport_send(FMRB_LINK_TYPE_GRAPHICS, FMRB_LINK_GFX_SET_PARTIAL_PRESENT,
                                      (const uint8_t *)&whole, sizeof(whole),
                                      FMRB_TRANSPORT_TIMEOUT_DEFAULT);
            FMRB_LOGI(TAG, "partial_present = false: asked the display for whole frames (%d)", ret);
        }

        FMRB_LOGI(TAG, "Graphics fully initialized: %dx%d", gfx_config.screen_width, gfx_config.screen_height);
    }

    // Tell the audio side the output settings now that the link is up (the
    // INIT_DISPLAY exchange above is the connection). Sent whatever they are:
    // the backend keeps its own copy across reboots, and this corrects it.
    {
        fmrb_audio_output_cmd_t out;
        host_audio_output_cmd(&out);
        fmrb_transport_send(FMRB_LINK_TYPE_AUDIO, 0, (const uint8_t *)&out,
                            sizeof(out), FMRB_TRANSPORT_TIMEOUT_DEFAULT);
        FMRB_LOGI(TAG, "Audio output: volume %u (%d.%d dB)%s", out.volume,
                  out.level_db_x10 / 10, abs(out.level_db_x10 % 10),
                  out.muted ? ", muted" : "");
    }

    FMRB_LOGI(TAG, "Host task initialized");
    return 0;
}

// host_task-internal cursor control. The cursor is driven by host_task
// itself in response to HID events, so we cannot route this through the
// host_task GFX queue (would self-enqueue) and we do not want it to wait
// behind queued GFX batches. Goes out as a fire-and-forget transport_send.
static void host_send_cursor_visible(bool visible) {
    fmrb_link_graphics_cursor_visible_t cmd = { .visible = visible };
    fmrb_err_t ret = fmrb_transport_send(
        FMRB_LINK_TYPE_GRAPHICS,
        FMRB_LINK_GFX_CURSOR_SET_VISIBLE,
        (const uint8_t *)&cmd, sizeof(cmd),
        FMRB_TRANSPORT_TIMEOUT_DEFAULT);
    if (ret != FMRB_OK) {
        FMRB_LOGW(TAG, "cursor_visible send failed: %d", ret);
    }
}

static void host_send_cursor_position(int32_t x, int32_t y) {
    fmrb_link_graphics_cursor_position_t cmd = { .x = x, .y = y };
#if defined(FMRB_HAS_LOCAL_DISPLAY) || defined(FMRB_PLATFORM_HOSTED)
    display_local_cursor_stamp();
    uint32_t t0 = (uint32_t)fmrb_hal_time_get_us();
#endif
    fmrb_err_t ret = fmrb_transport_send(
        FMRB_LINK_TYPE_GRAPHICS,
        FMRB_LINK_GFX_CURSOR_SET_POSITION,
        (const uint8_t *)&cmd, sizeof(cmd),
        FMRB_TRANSPORT_TIMEOUT_DEFAULT);
#if defined(FMRB_HAS_LOCAL_DISPLAY) || defined(FMRB_PLATFORM_HOSTED)
    display_local_cursor_send_time((uint32_t)fmrb_hal_time_get_us() - t0);
    if (ret != FMRB_OK) display_local_cursor_unstamp();
#endif
    if (ret != FMRB_OK) {
        FMRB_LOGW(TAG, "cursor_position send failed: %d", ret);
    }
}

// Maximum batch size for GFX commands
#define GFX_BATCH_MAX 16

// Payload buffer for batch entries (stack-allocated, shared across batch)
// Each entry needs at most sizeof(fmrb_link_graphics_text_t) + 255 bytes
#define GFX_BATCH_PAYLOAD_BUF_SIZE 512

// Convert a gfx_cmd_t to batch entry (sub_cmd + payload).
// payload_buf must be at least GFX_BATCH_PAYLOAD_BUF_SIZE bytes.
// Returns payload size, or -1 on error.
static int gfx_cmd_to_batch_entry(const gfx_cmd_t *cmd,
                                   uint8_t *sub_cmd_out,
                                   uint8_t *payload_buf) {
    switch (cmd->cmd_type) {
        case GFX_CMD_CLEAR: {
            fmrb_link_graphics_clear_t c = {
                .canvas_id = cmd->canvas_id,
                .x = 0, .y = 0, .width = 0, .height = 0,
                .color = cmd->params.clear.color
            };
            *sub_cmd_out = FMRB_LINK_GFX_FILL_SCREEN;
            memcpy(payload_buf, &c, sizeof(c));
            return sizeof(c);
        }
        case GFX_CMD_PIXEL: {
            fmrb_link_graphics_pixel_t c = {
                .canvas_id = cmd->canvas_id,
                .x = cmd->params.pixel.x,
                .y = cmd->params.pixel.y,
                .color = cmd->params.pixel.color
            };
            *sub_cmd_out = FMRB_LINK_GFX_DRAW_PIXEL;
            memcpy(payload_buf, &c, sizeof(c));
            return sizeof(c);
        }
        case GFX_CMD_LINE: {
            fmrb_link_graphics_line_t c = {
                .canvas_id = cmd->canvas_id,
                .x1 = cmd->params.line.x1,
                .y1 = cmd->params.line.y1,
                .x2 = cmd->params.line.x2,
                .y2 = cmd->params.line.y2,
                .color = cmd->params.line.color
            };
            *sub_cmd_out = FMRB_LINK_GFX_DRAW_LINE;
            memcpy(payload_buf, &c, sizeof(c));
            return sizeof(c);
        }
        case GFX_CMD_RECT: {
            fmrb_link_graphics_rect_t c = {
                .canvas_id = cmd->canvas_id,
                .x = cmd->params.rect.rect.x,
                .y = cmd->params.rect.rect.y,
                .width = cmd->params.rect.rect.width,
                .height = cmd->params.rect.rect.height,
                .color = cmd->params.rect.color,
                .filled = cmd->params.rect.filled
            };
            *sub_cmd_out = cmd->params.rect.filled ? FMRB_LINK_GFX_FILL_RECT : FMRB_LINK_GFX_DRAW_RECT;
            memcpy(payload_buf, &c, sizeof(c));
            return sizeof(c);
        }
        case GFX_CMD_CIRCLE: {
            fmrb_link_graphics_circle_t c = {
                .canvas_id = cmd->canvas_id,
                .x = cmd->params.circle.x,
                .y = cmd->params.circle.y,
                .radius = cmd->params.circle.radius,
                .color = cmd->params.circle.color
            };
            *sub_cmd_out = cmd->params.circle.filled ? FMRB_LINK_GFX_FILL_CIRCLE : FMRB_LINK_GFX_DRAW_CIRCLE;
            memcpy(payload_buf, &c, sizeof(c));
            return sizeof(c);
        }
        case GFX_CMD_ROUND_RECT: {
            fmrb_link_graphics_round_rect_t c = {
                .canvas_id = cmd->canvas_id,
                .x = cmd->params.round_rect.x,
                .y = cmd->params.round_rect.y,
                .width = cmd->params.round_rect.w,
                .height = cmd->params.round_rect.h,
                .radius = cmd->params.round_rect.radius,
                .color = cmd->params.round_rect.color
            };
            *sub_cmd_out = cmd->params.round_rect.filled ? FMRB_LINK_GFX_FILL_ROUND_RECT : FMRB_LINK_GFX_DRAW_ROUND_RECT;
            memcpy(payload_buf, &c, sizeof(c));
            return sizeof(c);
        }
        case GFX_CMD_ELLIPSE: {
            fmrb_link_graphics_ellipse_t c = {
                .canvas_id = cmd->canvas_id,
                .x = cmd->params.ellipse.x,
                .y = cmd->params.ellipse.y,
                .rx = cmd->params.ellipse.rx,
                .ry = cmd->params.ellipse.ry,
                .color = cmd->params.ellipse.color
            };
            *sub_cmd_out = cmd->params.ellipse.filled ? FMRB_LINK_GFX_FILL_ELLIPSE : FMRB_LINK_GFX_DRAW_ELLIPSE;
            memcpy(payload_buf, &c, sizeof(c));
            return sizeof(c);
        }
        case GFX_CMD_TRIANGLE: {
            fmrb_link_graphics_triangle_t c = {
                .canvas_id = cmd->canvas_id,
                .x0 = cmd->params.triangle.x0,
                .y0 = cmd->params.triangle.y0,
                .x1 = cmd->params.triangle.x1,
                .y1 = cmd->params.triangle.y1,
                .x2 = cmd->params.triangle.x2,
                .y2 = cmd->params.triangle.y2,
                .color = cmd->params.triangle.color
            };
            *sub_cmd_out = cmd->params.triangle.filled ? FMRB_LINK_GFX_FILL_TRIANGLE : FMRB_LINK_GFX_DRAW_TRIANGLE;
            memcpy(payload_buf, &c, sizeof(c));
            return sizeof(c);
        }
        case GFX_CMD_ARC: {
            fmrb_link_graphics_arc_t c = {
                .canvas_id = cmd->canvas_id,
                .x = cmd->params.arc.x,
                .y = cmd->params.arc.y,
                .r0 = cmd->params.arc.r0,
                .r1 = cmd->params.arc.r1,
                .angle0 = cmd->params.arc.angle0,
                .angle1 = cmd->params.arc.angle1,
                .color = cmd->params.arc.color
            };
            *sub_cmd_out = cmd->params.arc.filled ? FMRB_LINK_GFX_FILL_ARC : FMRB_LINK_GFX_DRAW_ARC;
            memcpy(payload_buf, &c, sizeof(c));
            return sizeof(c);
        }
        case GFX_CMD_TEXT_SIZE: {
            fmrb_link_graphics_text_size_t c = {
                .canvas_id = cmd->canvas_id,
                .size = cmd->params.text_size.size
            };
            *sub_cmd_out = FMRB_LINK_GFX_SET_TEXT_SIZE;
            memcpy(payload_buf, &c, sizeof(c));
            return sizeof(c);
        }
        case GFX_CMD_SET_FONT: {
            fmrb_link_graphics_set_font_t c = {
                .canvas_id = cmd->canvas_id,
                .family = cmd->params.set_font.family,
                .size = cmd->params.set_font.size
            };
            *sub_cmd_out = FMRB_LINK_GFX_SET_FONT;
            memcpy(payload_buf, &c, sizeof(c));
            return sizeof(c);
        }
        case GFX_CMD_BLEND_RECT: {
            fmrb_link_graphics_blend_rect_t c = {
                .canvas_id = cmd->canvas_id,
                .x = cmd->params.blend_rect.rect.x,
                .y = cmd->params.blend_rect.rect.y,
                .width = cmd->params.blend_rect.rect.width,
                .height = cmd->params.blend_rect.rect.height,
                .color = cmd->params.blend_rect.color,
                .mode = cmd->params.blend_rect.mode
            };
            *sub_cmd_out = FMRB_LINK_GFX_BLEND_RECT;
            memcpy(payload_buf, &c, sizeof(c));
            return sizeof(c);
        }
        case GFX_CMD_LINES: {
            const uint8_t n = cmd->params.lines.count;
            const bool per_line = cmd->params.lines.per_line != 0;
            if (n > (per_line ? FMRB_GFX_LINES_EACH_MAX : FMRB_GFX_LINES_MAX)) {
                return -1;
            }
            fmrb_link_graphics_lines_t h = {
                .canvas_id = cmd->canvas_id,
                .count = n,
                .color = cmd->params.lines.color,
                .per_line = per_line ? 1 : 0
            };
            memcpy(payload_buf, &h, sizeof(h));
            uint8_t *p = payload_buf + sizeof(h);
            const int16_t *xy = per_line ? cmd->params.lines.u.each.xy : cmd->params.lines.u.xy;
            for (int i = 0; i < 4 * n; i++) {
                const uint16_t v = (uint16_t)xy[i];
                *p++ = (uint8_t)(v & 0xFF);
                *p++ = (uint8_t)(v >> 8);
            }
            if (per_line) {
                memcpy(p, cmd->params.lines.u.each.colors, n);
                p += n;
            }
            *sub_cmd_out = FMRB_LINK_GFX_DRAW_LINES;
            return (int)(p - payload_buf);
        }
        case GFX_CMD_TRIANGLES: {
            const uint8_t n = cmd->params.triangles.count;
            const bool per_tri = cmd->params.triangles.per_tri != 0;
            if (n > (per_tri ? FMRB_GFX_TRIANGLES_EACH_MAX : FMRB_GFX_TRIANGLES_MAX)) {
                return -1;
            }
            fmrb_link_graphics_triangles_t h = {
                .canvas_id = cmd->canvas_id,
                .count = n,
                .color = cmd->params.triangles.color,
                .per_tri = per_tri ? 1 : 0
            };
            memcpy(payload_buf, &h, sizeof(h));
            uint8_t *p = payload_buf + sizeof(h);
            const int16_t *xy = per_tri ? cmd->params.triangles.u.each.xy : cmd->params.triangles.u.xy;
            for (int i = 0; i < 6 * n; i++) {
                const uint16_t v = (uint16_t)xy[i];
                *p++ = (uint8_t)(v & 0xFF);
                *p++ = (uint8_t)(v >> 8);
            }
            if (per_tri) {
                memcpy(p, cmd->params.triangles.u.each.colors, n);
                p += n;
            }
            *sub_cmd_out = FMRB_LINK_GFX_FILL_TRIANGLES;
            return (int)(p - payload_buf);
        }
        case GFX_CMD_TEXT: {
            size_t text_len = strlen(cmd->params.text.text);
            if (text_len > 255) text_len = 255;
            size_t total = sizeof(fmrb_link_graphics_text_t) + text_len;
            fmrb_link_graphics_text_t *t = (fmrb_link_graphics_text_t *)payload_buf;
            t->canvas_id = cmd->canvas_id;
            t->x = cmd->params.text.x;
            t->y = cmd->params.text.y;
            t->color = cmd->params.text.color;
            t->bg_color = cmd->params.text.bg_color;
            t->bg_transparent = cmd->params.text.bg_transparent ? 1 : 0;
            t->hybrid_mode = cmd->params.text.hybrid_mode;
            t->text_len = text_len;
            memcpy(payload_buf + sizeof(fmrb_link_graphics_text_t), cmd->params.text.text, text_len);
            *sub_cmd_out = FMRB_LINK_GFX_DRAW_STRING;
            return (int)total;
        }
        case GFX_CMD_PRESENT: {
            fmrb_link_graphics_push_canvas_t c = {
                .canvas_id = cmd->canvas_id,
                .dest_canvas_id = FMRB_CANVAS_RENDER,
                .x = cmd->params.present.x,
                .y = cmd->params.present.y,
                .transparent_color = cmd->params.present.transparent_color,
                .use_transparency = (cmd->params.present.transparent_color != 0xFF) ? 1 : 0
            };
            *sub_cmd_out = FMRB_LINK_GFX_PUSH_CANVAS;
            memcpy(payload_buf, &c, sizeof(c));
            return sizeof(c);
        }
        case GFX_CMD_DRAW_IMAGE: {
            fmrb_link_graphics_draw_image_t c = {
                .canvas_id = cmd->canvas_id,
                .image_id = cmd->params.draw_image.image_id,
                .x = cmd->params.draw_image.x,
                .y = cmd->params.draw_image.y,
                .flags = cmd->params.draw_image.flags,
                .scale_x_fp8 = cmd->params.draw_image.scale_x_fp8,
                .scale_y_fp8 = cmd->params.draw_image.scale_y_fp8
            };
            *sub_cmd_out = FMRB_LINK_GFX_DRAW_IMAGE;
            memcpy(payload_buf, &c, sizeof(c));
            return sizeof(c);
        }
        case GFX_CMD_DELETE_IMAGE: {
            fmrb_link_graphics_delete_image_t c = {
                .image_id = cmd->params.delete_image.image_id
            };
            *sub_cmd_out = FMRB_LINK_GFX_DELETE_IMAGE;
            memcpy(payload_buf, &c, sizeof(c));
            return sizeof(c);
        }
        case GFX_CMD_SET_OUTPUT_LEVEL: {
            uint8_t level = cmd->params.set_output_level.level;
            *sub_cmd_out = FMRB_LINK_GFX_SET_OUTPUT_LEVEL;
            memcpy(payload_buf, &level, sizeof(level));
            return sizeof(level);
        }
        case GFX_CMD_SET_CHROMA_LEVEL: {
            uint8_t level = cmd->params.set_chroma_level.level;
            *sub_cmd_out = FMRB_LINK_GFX_SET_CHROMA_LEVEL;
            memcpy(payload_buf, &level, sizeof(level));
            return sizeof(level);
        }
        case GFX_CMD_CREATE_CANVAS: {
            fmrb_link_graphics_create_canvas_t c = {
                .canvas_id = 0,
                .width = cmd->params.create_canvas.width,
                .height = cmd->params.create_canvas.height,
                .z_order = cmd->params.create_canvas.z_order,
                .use_transparent = cmd->params.create_canvas.use_transparent,
                .transparent_color = cmd->params.create_canvas.transparent_color
            };
            *sub_cmd_out = FMRB_LINK_GFX_CREATE_CANVAS;
            memcpy(payload_buf, &c, sizeof(c));
            return sizeof(c);
        }
        case GFX_CMD_GET_PIXEL: {
            fmrb_link_graphics_get_pixel_t c = {
                .canvas_id = cmd->canvas_id,
                .x = cmd->params.get_pixel.x,
                .y = cmd->params.get_pixel.y,
            };
            *sub_cmd_out = FMRB_LINK_GFX_GET_PIXEL;
            memcpy(payload_buf, &c, sizeof(c));
            return sizeof(c);
        }
        case GFX_CMD_DELETE_MASK: {
            fmrb_link_graphics_delete_mask_t c = {
                .mask_id = cmd->params.delete_mask.mask_id,
            };
            *sub_cmd_out = FMRB_LINK_GFX_DELETE_MASK;
            memcpy(payload_buf, &c, sizeof(c));
            return sizeof(c);
        }
        case GFX_CMD_DRAW_IMAGE_MASKED: {
            fmrb_link_graphics_draw_image_masked_t c = {
                .canvas_id = cmd->canvas_id,
                .image_id = cmd->params.draw_image_masked.image_id,
                .mask_id = cmd->params.draw_image_masked.mask_id,
                .x = cmd->params.draw_image_masked.x,
                .y = cmd->params.draw_image_masked.y,
            };
            *sub_cmd_out = FMRB_LINK_GFX_DRAW_IMAGE_MASKED;
            memcpy(payload_buf, &c, sizeof(c));
            return sizeof(c);
        }
        case GFX_CMD_DRAW_TILE: {
            fmrb_link_graphics_draw_tile_t c = {
                .canvas_id = cmd->canvas_id,
                .image_id  = cmd->params.draw_tile.image_id,
                .src_x     = cmd->params.draw_tile.src_x,
                .src_y     = cmd->params.draw_tile.src_y,
                .w         = cmd->params.draw_tile.w,
                .h         = cmd->params.draw_tile.h,
                .dst_x     = cmd->params.draw_tile.dst_x,
                .dst_y     = cmd->params.draw_tile.dst_y,
            };
            *sub_cmd_out = FMRB_LINK_GFX_DRAW_TILE;
            memcpy(payload_buf, &c, sizeof(c));
            return sizeof(c);
        }
        case GFX_CMD_DRAW_TILE_SCALED: {
            fmrb_link_graphics_draw_tile_scaled_t c = {
                .canvas_id = cmd->canvas_id,
                .image_id  = cmd->params.draw_tile_scaled.image_id,
                .src_x     = cmd->params.draw_tile_scaled.src_x,
                .src_y     = cmd->params.draw_tile_scaled.src_y,
                .w         = cmd->params.draw_tile_scaled.w,
                .h         = cmd->params.draw_tile_scaled.h,
                .dst_x     = cmd->params.draw_tile_scaled.dst_x,
                .dst_y     = cmd->params.draw_tile_scaled.dst_y,
                .scale     = cmd->params.draw_tile_scaled.scale,
                .flags     = 0,
                .clip_x    = cmd->params.draw_tile_scaled.clip_x,
                .clip_y    = cmd->params.draw_tile_scaled.clip_y,
                .clip_w    = cmd->params.draw_tile_scaled.clip_w,
                .clip_h    = cmd->params.draw_tile_scaled.clip_h,
            };
            *sub_cmd_out = FMRB_LINK_GFX_DRAW_TILE_SCALED;
            memcpy(payload_buf, &c, sizeof(c));
            return sizeof(c);
        }
        case GFX_CMD_SPRITE_IMAGE_DATA: {
            size_t n = (size_t)cmd->params.sprite_image_data.w * cmd->params.sprite_image_data.h;
            if (n > FMRB_GFX_SPRITE_DATA_CHUNK) {
                FMRB_LOGE(TAG, "SPRITE_IMAGE_DATA: %zu pixels exceed a chunk", n);
                return -1;
            }
            fmrb_link_graphics_sprite_image_data_t hdr = {
                .image_id = cmd->params.sprite_image_data.image_id,
                .x = cmd->params.sprite_image_data.x,
                .y = cmd->params.sprite_image_data.y,
                .w = cmd->params.sprite_image_data.w,
                .h = cmd->params.sprite_image_data.h,
            };
            memcpy(payload_buf, &hdr, sizeof(hdr));
            memcpy(payload_buf + sizeof(hdr), cmd->params.sprite_image_data.pixels, n);
            *sub_cmd_out = FMRB_LINK_GFX_SPRITE_IMAGE_DATA;
            return (int)(sizeof(hdr) + n);
        }
        case GFX_CMD_CREATE_SPRITE_IMAGE: {
            fmrb_link_graphics_create_sprite_image_t c = {
                .canvas_id = cmd->canvas_id,
                .width = cmd->params.create_sprite_image.width,
                .height = cmd->params.create_sprite_image.height,
                .transparent_color = cmd->params.create_sprite_image.transparent_color,
                .use_transparent = cmd->params.create_sprite_image.use_transparent
            };
            *sub_cmd_out = FMRB_LINK_GFX_CREATE_SPRITE_IMAGE;
            memcpy(payload_buf, &c, sizeof(c));
            return sizeof(c);
        }
        case GFX_CMD_SET_SPRITE_IMAGE_TARGET: {
            fmrb_link_graphics_set_sprite_image_target_t c = {
                .image_id = cmd->params.set_sprite_image_target.image_id,
                .canvas_id = cmd->canvas_id
            };
            *sub_cmd_out = FMRB_LINK_GFX_SET_SPRITE_IMAGE_TARGET;
            memcpy(payload_buf, &c, sizeof(c));
            return sizeof(c);
        }
        case GFX_CMD_SET_SPRITE_IMAGE_TRANSPARENT: {
            fmrb_link_graphics_set_sprite_image_transparent_t c = {
                .image_id = cmd->params.set_sprite_image_transparent.image_id,
                .transparent_color = cmd->params.set_sprite_image_transparent.transparent_color,
                .use_transparent = cmd->params.set_sprite_image_transparent.use_transparent
            };
            *sub_cmd_out = FMRB_LINK_GFX_SET_SPRITE_IMAGE_TRANSPARENT;
            memcpy(payload_buf, &c, sizeof(c));
            return sizeof(c);
        }
        case GFX_CMD_DELETE_SPRITE_IMAGE: {
            fmrb_link_graphics_delete_sprite_image_t c = {
                .image_id = cmd->params.delete_sprite_image.image_id
            };
            *sub_cmd_out = FMRB_LINK_GFX_DELETE_SPRITE_IMAGE;
            memcpy(payload_buf, &c, sizeof(c));
            return sizeof(c);
        }
        case GFX_CMD_LOAD_SPRITE_IMAGE_BMP: {
            size_t path_len = strnlen(cmd->params.load_sprite_image_bmp.path,
                                     sizeof(cmd->params.load_sprite_image_bmp.path));
            size_t total = sizeof(fmrb_link_graphics_load_sprite_image_bmp_t) + path_len;
            if (total > GFX_BATCH_PAYLOAD_BUF_SIZE) {
                FMRB_LOGE(TAG, "LOAD_SPRITE_IMAGE_BMP: payload %zu exceeds buf %d",
                          total, GFX_BATCH_PAYLOAD_BUF_SIZE);
                return -1;
            }
            fmrb_link_graphics_load_sprite_image_bmp_t hdr = {
                .image_id = cmd->params.load_sprite_image_bmp.image_id,
                .path_len = (uint16_t)path_len,
            };
            memcpy(payload_buf, &hdr, sizeof(hdr));
            if (path_len > 0) {
                memcpy(payload_buf + sizeof(hdr),
                       cmd->params.load_sprite_image_bmp.path, path_len);
            }
            *sub_cmd_out = FMRB_LINK_GFX_LOAD_SPRITE_IMAGE_BMP;
            return (int)total;
        }
        case GFX_CMD_EXPORT_FRAME: {
            size_t path_len = strnlen(cmd->params.export_frame.path,
                                      sizeof(cmd->params.export_frame.path));
            size_t total = sizeof(fmrb_link_graphics_export_frame_t) + path_len;
            if (total > GFX_BATCH_PAYLOAD_BUF_SIZE) {
                FMRB_LOGE(TAG, "EXPORT_FRAME: payload %zu exceeds buf %d",
                          total, GFX_BATCH_PAYLOAD_BUF_SIZE);
                return -1;
            }
            fmrb_link_graphics_export_frame_t hdr = {
                .path_len = (uint16_t)path_len,
            };
            memcpy(payload_buf, &hdr, sizeof(hdr));
            if (path_len > 0) {
                memcpy(payload_buf + sizeof(hdr),
                       cmd->params.export_frame.path, path_len);
            }
            *sub_cmd_out = FMRB_LINK_GFX_EXPORT_FRAME;
            return (int)total;
        }
        case GFX_CMD_DELETE_SPRITE_INSTANCE: {
            fmrb_link_graphics_delete_sprite_instance_t c = {
                .instance_id = cmd->params.delete_sprite_instance.instance_id
            };
            *sub_cmd_out = FMRB_LINK_GFX_DELETE_SPRITE_INSTANCE;
            memcpy(payload_buf, &c, sizeof(c));
            return sizeof(c);
        }
        case GFX_CMD_SPRITE_INSTANCE_MOVE: {
            fmrb_link_graphics_sprite_instance_move_t c = {
                .instance_id = cmd->params.sprite_instance_move.instance_id,
                .x = cmd->params.sprite_instance_move.x,
                .y = cmd->params.sprite_instance_move.y
            };
            *sub_cmd_out = FMRB_LINK_GFX_SPRITE_INSTANCE_MOVE;
            memcpy(payload_buf, &c, sizeof(c));
            return sizeof(c);
        }
        case GFX_CMD_SPRITE_INSTANCE_SET_VISIBLE: {
            fmrb_link_graphics_sprite_instance_set_visible_t c = {
                .instance_id = cmd->params.sprite_instance_set_visible.instance_id,
                .visible = cmd->params.sprite_instance_set_visible.visible
            };
            *sub_cmd_out = FMRB_LINK_GFX_SPRITE_INSTANCE_SET_VISIBLE;
            memcpy(payload_buf, &c, sizeof(c));
            return sizeof(c);
        }
        case GFX_CMD_SPRITE_INSTANCE_SET_FRAME: {
            fmrb_link_graphics_sprite_instance_set_frame_t c = {
                .instance_id = cmd->params.sprite_instance_set_frame.instance_id,
                .frame_index = cmd->params.sprite_instance_set_frame.frame_index
            };
            *sub_cmd_out = FMRB_LINK_GFX_SPRITE_INSTANCE_SET_FRAME;
            memcpy(payload_buf, &c, sizeof(c));
            return sizeof(c);
        }
        case GFX_CMD_SET_SPRITE_SOURCE: {
            fmrb_link_graphics_set_sprite_source_t c = {
                .instance_id = cmd->params.set_sprite_source.instance_id,
                .x = cmd->params.set_sprite_source.x,
                .y = cmd->params.set_sprite_source.y,
                .w = cmd->params.set_sprite_source.w,
                .h = cmd->params.set_sprite_source.h
            };
            *sub_cmd_out = FMRB_LINK_GFX_SET_SPRITE_SOURCE;
            memcpy(payload_buf, &c, sizeof(c));
            return sizeof(c);
        }
        case GFX_CMD_SET_SPRITE_Z: {
            fmrb_link_graphics_set_sprite_z_t c = {
                .instance_id = cmd->params.set_sprite_z.instance_id,
                .z = cmd->params.set_sprite_z.z
            };
            *sub_cmd_out = FMRB_LINK_GFX_SET_SPRITE_Z;
            memcpy(payload_buf, &c, sizeof(c));
            return sizeof(c);
        }
        case GFX_CMD_SET_CANVAS_VISIBLE: {
            fmrb_link_graphics_set_canvas_visible_t c = {
                .canvas_id = cmd->canvas_id,
                .visible = cmd->params.set_canvas_visible.visible
            };
            *sub_cmd_out = FMRB_LINK_GFX_SET_CANVAS_VISIBLE;
            memcpy(payload_buf, &c, sizeof(c));
            return sizeof(c);
        }
        case GFX_CMD_DELETE_ALL_SPRITES: {
            fmrb_link_graphics_delete_all_sprites_t c = {
                .canvas_id = cmd->canvas_id
            };
            *sub_cmd_out = FMRB_LINK_GFX_DELETE_ALL_SPRITES;
            memcpy(payload_buf, &c, sizeof(c));
            return sizeof(c);
        }
        case GFX_CMD_DELETE_CANVAS: {
            fmrb_link_graphics_delete_canvas_t c = {
                .canvas_id = cmd->canvas_id
            };
            *sub_cmd_out = FMRB_LINK_GFX_DELETE_CANVAS;
            memcpy(payload_buf, &c, sizeof(c));
            return sizeof(c);
        }
        case GFX_CMD_SET_COMPOSITE_REGIONS: {
            uint8_t count = cmd->params.set_composite_regions.count;
            if (count > FMRB_LINK_MAX_COMPOSITE_REGIONS) {
                count = FMRB_LINK_MAX_COMPOSITE_REGIONS;
            }
            fmrb_link_graphics_set_composite_regions_t c;
            memset(&c, 0, sizeof(c));
            c.canvas_id = cmd->canvas_id;
            c.count = count;
            for (uint8_t i = 0; i < count; i++) {
                const fmrb_gfx_composite_region_t *r =
                    &cmd->params.set_composite_regions.regions[i];
                c.regions[i].src_x = r->src_x;
                c.regions[i].src_y = r->src_y;
                c.regions[i].dst_x = r->dst_x;
                c.regions[i].dst_y = r->dst_y;
                c.regions[i].w = r->w;
                c.regions[i].h = r->h;
                c.regions[i].use_transparent = r->use_transparent;
            }
            *sub_cmd_out = FMRB_LINK_GFX_SET_COMPOSITE_REGIONS;
            size_t payload_size =
                offsetof(fmrb_link_graphics_set_composite_regions_t, regions)
                + (size_t)count * sizeof(fmrb_link_graphics_composite_region_t);
            memcpy(payload_buf, &c, payload_size);
            return (int)payload_size;
        }
        case GFX_CMD_SET_CANVAS_VIEWPORT: {
            fmrb_link_graphics_set_canvas_viewport_t c = {
                .canvas_id = cmd->canvas_id,
                .src_x = cmd->params.set_canvas_viewport.src_x,
                .src_y = cmd->params.set_canvas_viewport.src_y,
                .view_w = cmd->params.set_canvas_viewport.view_w,
                .view_h = cmd->params.set_canvas_viewport.view_h,
            };
            *sub_cmd_out = FMRB_LINK_GFX_SET_CANVAS_VIEWPORT;
            memcpy(payload_buf, &c, sizeof(c));
            return sizeof(c);
        }
        case GFX_CMD_SET_SPRITE_CLIP: {
            fmrb_link_graphics_set_sprite_clip_t c = {
                .canvas_id = cmd->canvas_id,
                .x = cmd->params.set_sprite_clip.x,
                .y = cmd->params.set_sprite_clip.y,
                .w = cmd->params.set_sprite_clip.w,
                .h = cmd->params.set_sprite_clip.h,
            };
            *sub_cmd_out = FMRB_LINK_GFX_SET_SPRITE_CLIP;
            memcpy(payload_buf, &c, sizeof(c));
            return sizeof(c);
        }
        case GFX_CMD_CREATE_SPRITE_INSTANCE: {
            fmrb_link_graphics_create_sprite_instance_t c;
            memset(&c, 0, sizeof(c));
            c.canvas_id = cmd->canvas_id;
            c.frame_count = cmd->params.create_sprite_instance.frame_count;
            memcpy(c.image_ids, cmd->params.create_sprite_instance.image_ids,
                   sizeof(uint16_t) * c.frame_count);
            c.x = cmd->params.create_sprite_instance.x;
            c.y = cmd->params.create_sprite_instance.y;
            c.z_order = cmd->params.create_sprite_instance.z_order;
            *sub_cmd_out = FMRB_LINK_GFX_CREATE_SPRITE_INSTANCE;
            memcpy(payload_buf, &c, sizeof(c));
            return sizeof(c);
        }
        case GFX_CMD_DEFINE_PROG: {
            uint16_t bc_len = cmd->params.define_prog.bytecode_len;
            uint16_t st_len = cmd->params.define_prog.strtable_len;
            size_t total = sizeof(fmrb_link_graphics_define_prog_t) + bc_len + st_len;
            if (total > GFX_BATCH_PAYLOAD_BUF_SIZE) {
                FMRB_LOGE(TAG, "DEFINE_PROG: payload %zu exceeds buf %d",
                          total, GFX_BATCH_PAYLOAD_BUF_SIZE);
                return -1;
            }
            fmrb_link_graphics_define_prog_t hdr = {
                .canvas_id = cmd->canvas_id,
                .bytecode_len = bc_len,
                .strtable_len = st_len,
            };
            memcpy(payload_buf, &hdr, sizeof(hdr));
            if (!cmd->sync) return -1;   // the program is in there
            memcpy(payload_buf + sizeof(hdr), cmd->sync->data, (size_t)bc_len + st_len);
            *sub_cmd_out = FMRB_LINK_GFX_DEFINE_PROG;
            return (int)total;
        }
        case GFX_CMD_EXEC_PROG: {
            uint8_t reg_count = cmd->params.exec_prog.reg_count;
            if (reg_count > 16) {
                FMRB_LOGE(TAG, "EXEC_PROG: reg_count %u exceeds inline limit", reg_count);
                return -1;
            }
            size_t total = sizeof(fmrb_link_graphics_exec_prog_t)
                         + (size_t)reg_count * 3;
            if (total > GFX_BATCH_PAYLOAD_BUF_SIZE) {
                FMRB_LOGE(TAG, "EXEC_PROG: payload %zu exceeds buf %d",
                          total, GFX_BATCH_PAYLOAD_BUF_SIZE);
                return -1;
            }
            fmrb_link_graphics_exec_prog_t hdr = {
                .canvas_id = cmd->canvas_id,
                .prog_id = cmd->params.exec_prog.prog_id,
                .reg_count = reg_count,
            };
            memcpy(payload_buf, &hdr, sizeof(hdr));
            if (reg_count > 0) {
                memcpy(payload_buf + sizeof(hdr),
                       cmd->params.exec_prog.reg_updates, (size_t)reg_count * 3);
            }
            *sub_cmd_out = FMRB_LINK_GFX_EXEC_PROG;
            return (int)total;
        }
        case GFX_CMD_DELETE_PROG: {
            fmrb_link_graphics_delete_prog_t c = {
                .prog_id = cmd->params.delete_prog.prog_id
            };
            *sub_cmd_out = FMRB_LINK_GFX_DELETE_PROG;
            memcpy(payload_buf, &c, sizeof(c));
            return sizeof(c);
        }
        default:
            return -1;
    }
}

// How long the display may take over a command that has an answer. Longer than
// any caller waits: the late answer is what tells that something was made for
// nobody (gfx_undo_unclaimed), and one that never comes gives the slot back.
#define GFX_SYNC_ANSWER_MS 30000

// The display made what a command asked for after its app had given up on it
// (and may have ended). Nobody knows the id, so nobody would ever delete it.
static void gfx_undo_unclaimed(uint8_t made_by, fmrb_canvas_handle_t canvas_id,
                               const uint8_t *response, uint16_t len)
{
    gfx_cmd_t undo;
    memset(&undo, 0, sizeof(undo));
    undo.canvas_id = canvas_id;
    uint16_t id = 0;
    if (len >= sizeof(id)) memcpy(&id, response, sizeof(id));
    switch (made_by) {
        case GFX_CMD_CREATE_CANVAS:
            if (len < sizeof(id) || id == FMRB_CANVAS_SCREEN || id == FMRB_CANVAS_INVALID) return;
            undo.cmd_type = GFX_CMD_DELETE_CANVAS;
            undo.canvas_id = id;
            break;
        case GFX_CMD_CREATE_SPRITE_IMAGE:
            if (id == 0) return;
            undo.cmd_type = GFX_CMD_DELETE_SPRITE_IMAGE;
            undo.params.delete_sprite_image.image_id = id;
            break;
        case GFX_CMD_CREATE_SPRITE_INSTANCE:
            if (id == 0) return;
            undo.cmd_type = GFX_CMD_DELETE_SPRITE_INSTANCE;
            undo.params.delete_sprite_instance.instance_id = id;
            break;
        case GFX_CMD_DEFINE_PROG:
            id = (len > 0) ? response[0] : FMRB_GFX_VM_INVALID_PROG_ID;
            if (id == FMRB_GFX_VM_INVALID_PROG_ID) return;
            undo.cmd_type = GFX_CMD_DELETE_PROG;
            undo.params.delete_prog.prog_id = (uint8_t)id;
            break;
        default:
            return;
    }
    FMRB_LOGW(TAG, "Graphics command %d answered too late, id %u deleted", (int)made_by, id);
    host_send_gfx_list(&undo, 1);
}

// Callback for sync GFX command response (called from transport layer context),
// also when there was none (status not 0, no payload).
static void gfx_sync_response_cb(uint8_t status, const uint8_t *payload,
                                  uint32_t payload_len, void *user_data) {
    gfx_cmd_sync_ctx_t *sc = (gfx_cmd_sync_ctx_t *)user_data;
    uint8_t made_by = sc->cmd_type;
    fmrb_canvas_handle_t canvas_id = sc->canvas_id;
    uint8_t response[GFX_SYNC_RESPONSE_MAX] = {0};
    uint16_t len = 0;
    if (payload) {
        len = (payload_len < sizeof(response)) ? (uint16_t)payload_len : (uint16_t)sizeof(response);
        memcpy(response, payload, len);
    }

    sc->result = (status == 0) ? 0 : -1;
    sc->response_len = len;
    memcpy(sc->response, response, sizeof(response));
    if (!fmrb_reply_done(sc) && status == 0) {
        gfx_undo_unclaimed(made_by, canvas_id, response, len);
    }
}

// Update GFX statistics
static void gfx_stats_update(int cmd_count, int present_count) {
    g_gfx_total_cmds += cmd_count;
    g_gfx_present_count += present_count;
    // Monotonic counters queried by apps like MonitorApp
    g_gfx_cum_cmds += (uint32_t)cmd_count;
    g_gfx_cum_presents += (uint32_t)present_count;

    fmrb_time_t now_us = fmrb_hal_time_get_us();
    if (g_gfx_stats_last_us == 0) {
        g_gfx_stats_last_us = now_us;
    } else if ((now_us - g_gfx_stats_last_us) >= GFX_STATS_INTERVAL_US) {
        uint64_t elapsed_us = now_us - g_gfx_stats_last_us;
        float elapsed_s = (float)elapsed_us / 1000000.0f;
        if (fmrb_uart_stats_enabled()) {
            FMRB_LOGI(TAG, "GFX STATS: %.1f cmds/s, %.1f presents/s",
                     (float)g_gfx_total_cmds / elapsed_s,
                     (float)g_gfx_present_count / elapsed_s);
        }
        g_gfx_total_cmds = 0;
        g_gfx_present_count = 0;
        g_gfx_stats_last_us = now_us;
    }
}

// ============================================================
// File Transfer State Machine
// ============================================================

// Chunk size derived from SPI frame capacity.
// fmrb_link_file_transfer_data_t header (6 bytes) + msgpack array/bin headers (~10 bytes)
// + COBS overhead (~2 bytes) must fit within FMRB_LINK_FRAME_MAX_DATA.
#define FILE_TRANSFER_OVERHEAD 18
#define FILE_TRANSFER_CHUNK_SIZE (FMRB_LINK_FRAME_MAX_DATA - FILE_TRANSFER_OVERHEAD)

// File transfer state (one active transfer at a time)
typedef struct {
    bool active;
    char path[120];
    uint16_t path_len;
    uint8_t *data;
    uint32_t total_len;
    uint32_t offset;
    file_cmd_result_t *cmd_result;  // the answer, NULL when nobody waits
} file_transfer_state_t;

// PSRAM: only the host task touches it; the path is copied into a stack
// payload and the data sits in its own heap block before anything is sent.
FMRB_EXT_RAM_BSS_ATTR static file_transfer_state_t g_file_transfer;

// Send BEGIN command for file transfer
static fmrb_err_t file_transfer_send_begin(file_transfer_state_t *ft)
{
    size_t payload_len = sizeof(fmrb_link_file_transfer_begin_t) + ft->path_len;
    uint8_t payload_buf[sizeof(fmrb_link_file_transfer_begin_t) + 120];

    fmrb_link_file_transfer_begin_t *hdr = (fmrb_link_file_transfer_begin_t *)payload_buf;
    hdr->total_size = ft->total_len;
    hdr->path_len = ft->path_len;
    memcpy(payload_buf + sizeof(fmrb_link_file_transfer_begin_t), ft->path, ft->path_len);

    return fmrb_transport_send(
        FMRB_LINK_TYPE_FILE_TRANSFER,
        FMRB_LINK_FILE_TRANSFER_BEGIN,
        payload_buf, payload_len,
        5000);
}

// Send one DATA chunk for file transfer
static fmrb_err_t file_transfer_send_chunk(file_transfer_state_t *ft)
{
    uint32_t remaining = ft->total_len - ft->offset;
    uint16_t chunk_len = (remaining > FILE_TRANSFER_CHUNK_SIZE)
                         ? FILE_TRANSFER_CHUNK_SIZE : (uint16_t)remaining;

    size_t payload_len = sizeof(fmrb_link_file_transfer_data_t) + chunk_len;
    // Allocate on stack for small chunks
    uint8_t *payload_buf = (uint8_t *)fmrb_sys_malloc(payload_len);
    if (!payload_buf) {
        FMRB_LOGE(TAG, "file_transfer: chunk alloc failed (%u bytes)", (unsigned)payload_len);
        return FMRB_ERR_NO_MEMORY;
    }

    fmrb_link_file_transfer_data_t *hdr = (fmrb_link_file_transfer_data_t *)payload_buf;
    hdr->offset = ft->offset;
    hdr->chunk_len = chunk_len;
    memcpy(payload_buf + sizeof(fmrb_link_file_transfer_data_t),
           ft->data + ft->offset, chunk_len);

    fmrb_err_t ret = fmrb_transport_send(
        FMRB_LINK_TYPE_FILE_TRANSFER,
        FMRB_LINK_FILE_TRANSFER_DATA,
        payload_buf, payload_len,
        5000);

    fmrb_sys_free(payload_buf);

    if (ret == FMRB_OK) {
        ft->offset += chunk_len;
    }
    return ret;
}

// Send END command for file transfer
static fmrb_err_t file_transfer_send_end(file_transfer_state_t *ft)
{
    fmrb_link_file_transfer_end_t end_cmd = {
        .total_size = ft->total_len,
        .checksum = 0  // TODO: CRC32 calculation
    };

    return fmrb_transport_send(
        FMRB_LINK_TYPE_FILE_TRANSFER,
        FMRB_LINK_FILE_TRANSFER_END,
        (const uint8_t *)&end_cmd, sizeof(end_cmd),
        5000);
}

// Complete file transfer (success or failure)
static void file_transfer_complete(file_transfer_state_t *ft, int32_t result)
{
    // Free the file data buffer (ownership was transferred from caller)
    if (ft->data) {
        fmrb_sys_free(ft->data);
        ft->data = NULL;
    }
    ft->active = false;
    // Write result and signal completion to caller
    if (ft->cmd_result) {
        ft->cmd_result->result = result;
        fmrb_reply_done(ft->cmd_result);
        ft->cmd_result = NULL;
    }
}

// Process one step of file transfer (called from main loop)
// Returns true if transfer is active (more work to do)
static bool file_transfer_process_step(void)
{
    file_transfer_state_t *ft = &g_file_transfer;
    if (!ft->active) {
        return false;
    }

    if (ft->offset == 0) {
        // Send BEGIN
        fmrb_err_t ret = file_transfer_send_begin(ft);
        if (ret != FMRB_OK) {
            FMRB_LOGE(TAG, "file_transfer: BEGIN failed: %d", ret);
            file_transfer_complete(ft, -1);
            return false;
        }
        FMRB_LOGI(TAG, "file_transfer: BEGIN sent, path=%.*s, size=%u",
                  (int)ft->path_len, ft->path, (unsigned)ft->total_len);
    }

    if (ft->offset < ft->total_len) {
        // Send one chunk
        fmrb_err_t ret = file_transfer_send_chunk(ft);
        if (ret != FMRB_OK) {
            FMRB_LOGE(TAG, "file_transfer: DATA chunk failed at offset %u: %d",
                      (unsigned)ft->offset, ret);
            file_transfer_complete(ft, -2);
            return false;
        }
    }

    if (ft->offset >= ft->total_len) {
        // Send END
        fmrb_err_t ret = file_transfer_send_end(ft);
        if (ret != FMRB_OK) {
            FMRB_LOGE(TAG, "file_transfer: END failed: %d", ret);
            file_transfer_complete(ft, -3);
            return false;
        }
        FMRB_LOGI(TAG, "file_transfer: complete, %u bytes transferred", (unsigned)ft->total_len);
        file_transfer_complete(ft, 0);
        return false;
    }

    return true;  // More chunks to send
}

// Start a new file transfer from a FILE_CMD_TRANSFER message
static void file_transfer_start(const file_cmd_t *cmd)
{
#if defined(FMRB_HAS_LOCAL_DISPLAY) || defined(FMRB_PLATFORM_HOSTED)
    // Modern: "GA storage" is the core's own /flash LittleFS. Write the
    // file locally instead of streaming it over the link (there is no
    // link receiver, and none is needed).
    fmrb_err_t ret = host_file_local_write(cmd->path, cmd->path_len,
                                           cmd->params.transfer.data,
                                           cmd->params.transfer.data_len);
    if (cmd->params.transfer.data) {
        fmrb_sys_free(cmd->params.transfer.data);
    }
    if (cmd->result) {
        cmd->result->result = (ret == FMRB_OK) ? 0 : -1;
        fmrb_reply_done(cmd->result);
    }
    return;
#endif
    file_transfer_state_t *ft = &g_file_transfer;

    if (ft->active) {
        FMRB_LOGE(TAG, "file_transfer: already active, rejecting new transfer");
        fmrb_sys_free(cmd->params.transfer.data);   // ours, like the one below
        if (cmd->result) {
            cmd->result->result = -4;
            fmrb_reply_done(cmd->result);
        }
        return;
    }

    ft->active = true;
    ft->path_len = cmd->path_len;
    memcpy(ft->path, cmd->path, cmd->path_len);
    ft->data = cmd->params.transfer.data;
    ft->total_len = cmd->params.transfer.data_len;
    ft->offset = 0;
    ft->cmd_result = cmd->result;

    FMRB_LOGI(TAG, "file_transfer: starting, path=%.*s, size=%u",
              (int)ft->path_len, ft->path, (unsigned)ft->total_len);
}

// Callback for FILE_CMD_STATUS async response (runs in host_task context)
static void file_status_response_cb(uint8_t status, const uint8_t *payload,
                                     uint32_t payload_len, void *user_data) {
    file_cmd_result_t *result = (file_cmd_result_t *)user_data;
    if (!result) return;

    if (status == 0 && payload_len >= sizeof(fmrb_link_file_transfer_status_resp_t)) {
        const fmrb_link_file_transfer_status_resp_t *resp =
            (const fmrb_link_file_transfer_status_resp_t *)payload;
        result->data.status.exists = resp->exists;
        result->data.status.file_size = resp->file_size;
        result->data.status.checksum = resp->checksum;
        result->result = 0;
    } else {
        result->data.status.exists = 0;
        result->data.status.file_size = 0;
        result->data.status.checksum = 0;
        result->result = -1;
    }
    fmrb_reply_done(result);
}

// Handle FILE_CMD_STATUS asynchronously (non-blocking for host_task)
static void file_transfer_handle_status(const file_cmd_t *cmd)
{
#if defined(FMRB_HAS_LOCAL_DISPLAY) || defined(FMRB_PLATFORM_HOSTED)
    uint8_t exists = 0;
    uint32_t size = 0;
    uint32_t checksum = 0;
    host_file_local_status(cmd->path, cmd->path_len, &exists, &size, &checksum);
    if (cmd->result) {
        cmd->result->data.status.exists = exists;
        cmd->result->data.status.file_size = size;
        cmd->result->data.status.checksum = checksum;  // same CRC the WROVER reports
        cmd->result->result = 0;
        fmrb_reply_done(cmd->result);
    }
    return;
#endif
    size_t payload_len = sizeof(fmrb_link_file_transfer_status_t) + cmd->path_len;
    uint8_t payload_buf[sizeof(fmrb_link_file_transfer_status_t) + 120];

    fmrb_link_file_transfer_status_t *hdr = (fmrb_link_file_transfer_status_t *)payload_buf;
    hdr->path_len = cmd->path_len;
    memcpy(payload_buf + sizeof(fmrb_link_file_transfer_status_t), cmd->path, cmd->path_len);

    fmrb_err_t ret = fmrb_transport_send_async(
        FMRB_LINK_TYPE_FILE_TRANSFER,
        FMRB_LINK_FILE_TRANSFER_STATUS,
        payload_buf, payload_len,
        file_status_response_cb, cmd->result,
        5000);

    if (ret != FMRB_OK && cmd->result) {
        // Send failed: signal caller immediately
        cmd->result->result = -1;
        fmrb_reply_done(cmd->result);
    }
    // On success: callback will answer cmd->result when the response arrives
}

// Handle FILE_CMD_DELETE synchronously
static void file_transfer_handle_delete(const file_cmd_t *cmd)
{
#if defined(FMRB_HAS_LOCAL_DISPLAY) || defined(FMRB_PLATFORM_HOSTED)
    fmrb_err_t local_ret = host_file_local_delete(cmd->path, cmd->path_len);
    if (cmd->result) {
        cmd->result->result = (local_ret == FMRB_OK) ? 0 : -1;
        fmrb_reply_done(cmd->result);
    }
    return;
#endif
    size_t payload_len = sizeof(fmrb_link_file_transfer_delete_t) + cmd->path_len;
    uint8_t payload_buf[sizeof(fmrb_link_file_transfer_delete_t) + 120];

    fmrb_link_file_transfer_delete_t *hdr = (fmrb_link_file_transfer_delete_t *)payload_buf;
    hdr->path_len = cmd->path_len;
    memcpy(payload_buf + sizeof(fmrb_link_file_transfer_delete_t), cmd->path, cmd->path_len);

    fmrb_err_t ret = fmrb_transport_send(
        FMRB_LINK_TYPE_FILE_TRANSFER,
        FMRB_LINK_FILE_TRANSFER_DELETE,
        payload_buf, payload_len,
        5000);

    if (cmd->result) {
        cmd->result->result = (ret == FMRB_OK) ? 0 : -1;
        fmrb_reply_done(cmd->result);
    }
}

// Callback for FILE_CMD_RMDIR async response (runs in host_task context)
static void file_rmdir_response_cb(uint8_t status, const uint8_t *payload,
                                   uint32_t payload_len, void *user_data) {
    file_cmd_result_t *result = (file_cmd_result_t *)user_data;
    if (!result) return;

    if (status == 0 && payload_len >= sizeof(fmrb_link_file_transfer_rmdir_resp_t)) {
        const fmrb_link_file_transfer_rmdir_resp_t *resp =
            (const fmrb_link_file_transfer_rmdir_resp_t *)payload;
        result->data.rmdir.deleted_count = resp->deleted_count;
        result->data.rmdir.remote_status = resp->status;
        result->result = (resp->status == 0) ? 0 : -2;
    } else {
        result->data.rmdir.deleted_count = 0;
        result->data.rmdir.remote_status = 0xFF;
        result->result = -1;
    }
    fmrb_reply_done(result);
}

// Handle FILE_CMD_RMDIR asynchronously: WROVER walks the tree and replies with
// a count. The walk can take a moment on a populated cache, so allow a longer
// transport timeout than DELETE.
static void file_transfer_handle_rmdir(const file_cmd_t *cmd)
{
#if defined(FMRB_HAS_LOCAL_DISPLAY) || defined(FMRB_PLATFORM_HOSTED)
    uint32_t deleted = 0;
    uint8_t status = 0;
    fmrb_err_t local_ret = host_file_local_rmdir(cmd->path, cmd->path_len,
                                                 &deleted, &status);
    if (cmd->result) {
        cmd->result->data.rmdir.deleted_count = deleted;
        cmd->result->data.rmdir.remote_status = status;
        cmd->result->result = (local_ret == FMRB_OK) ? 0 : -2;
        fmrb_reply_done(cmd->result);
    }
    return;
#endif
    size_t payload_len = sizeof(fmrb_link_file_transfer_rmdir_t) + cmd->path_len;
    uint8_t payload_buf[sizeof(fmrb_link_file_transfer_rmdir_t) + 120];

    fmrb_link_file_transfer_rmdir_t *hdr = (fmrb_link_file_transfer_rmdir_t *)payload_buf;
    hdr->path_len = cmd->path_len;
    memcpy(payload_buf + sizeof(fmrb_link_file_transfer_rmdir_t), cmd->path, cmd->path_len);

    fmrb_err_t ret = fmrb_transport_send_async(
        FMRB_LINK_TYPE_FILE_TRANSFER,
        FMRB_LINK_FILE_TRANSFER_RMDIR,
        payload_buf, payload_len,
        file_rmdir_response_cb, cmd->result,
        15000);

    if (ret != FMRB_OK && cmd->result) {
        cmd->result->result = -1;
        fmrb_reply_done(cmd->result);
    }
}

// Process a FILE_TRANSFER message from the queue
static void host_task_process_file_transfer(const fmrb_msg_t *msg)
{
    file_cmd_t *cmd = (file_cmd_t *)msg->data;

    switch (cmd->cmd_type) {
        case FILE_CMD_TRANSFER:
            file_transfer_start(cmd);
            break;
        case FILE_CMD_STATUS:
            file_transfer_handle_status(cmd);
            break;
        case FILE_CMD_DELETE:
            file_transfer_handle_delete(cmd);
            break;
        case FILE_CMD_RMDIR:
            file_transfer_handle_rmdir(cmd);
            break;
        default:
            FMRB_LOGW(TAG, "Unknown file command type: %d", cmd->cmd_type);
            break;
    }
}

/**
 * Process GFX command messages with batch optimization.
 *
 * Drains all pending GFX messages from the queue and sends them
 * via fmrb_transport_send_batch() to pack multiple commands into
 * minimal SPI frames.
 */
static void host_task_process_gfx_batch(const fmrb_msg_t *first_msg)
{
    // Collect GFX commands into batch
    gfx_cmd_t cmds[GFX_BATCH_MAX];
    int count = 0;
    // Slots to give back. Counted as commands arrive because the sync command
    // below is accounted for without ever being stored in cmds[].
    int metered = 0;
    gfx_cmd_t *pending_sync_cmd = NULL;  // Sync command found during batching

    // First message is already received
    gfx_cmd_t *first_cmd = (gfx_cmd_t *)first_msg->data;
    if (first_cmd->sync != NULL) {
        // First command is sync - no batch, handle directly
        pending_sync_cmd = first_cmd;
        goto handle_sync;
    }
    if (!first_cmd->unmetered) metered++;
    cmds[count++] = *first_cmd;

    // Drain additional GFX messages (non-blocking)
    // Stop at sync command - don't skip past it
    fmrb_msg_t next;
    while (count < GFX_BATCH_MAX &&
           fmrb_msg_receive(PROC_ID_HOST, &next, 0) == FMRB_OK) {
        if (next.type == FMRB_MSG_TYPE_APP_GFX) {
            gfx_cmd_t *queued = (gfx_cmd_t *)next.data;
            if (queued->sync != NULL) {
                // Sync command: stop batching, save for after batch send
                // Copy sync pointer before next.data gets reused
                // PSRAM: read back by this task alone, into a stack payload.
                FMRB_EXT_RAM_BSS_ATTR static gfx_cmd_t s_sync_cmd_buf;
                s_sync_cmd_buf = *queued;
                pending_sync_cmd = &s_sync_cmd_buf;
                break;
            }
            if (!queued->unmetered) metered++;
            cmds[count++] = *queued;
        } else {
            // Non-GFX message: process it immediately, stop batching
            host_task_process_message(&next);
            break;
        }
    }

    // Convert all commands to batch entries
    fmrb_transport_batch_entry_t entries[GFX_BATCH_MAX];
    uint8_t payload_bufs[GFX_BATCH_MAX][GFX_BATCH_PAYLOAD_BUF_SIZE];
    int batch_count = 0;
    int present_count = 0;

    for (int i = 0; i < count; i++) {
        uint8_t sub_cmd;
        int payload_len = gfx_cmd_to_batch_entry(&cmds[i], &sub_cmd, payload_bufs[batch_count]);
        if (payload_len < 0) {
            FMRB_LOGW(TAG, "Unknown GFX command type: %d", cmds[i].cmd_type);
            continue;
        }
        entries[batch_count].link_type = FMRB_LINK_TYPE_GRAPHICS;
        entries[batch_count].sub_cmd = sub_cmd;
        entries[batch_count].payload = payload_bufs[batch_count];
        entries[batch_count].payload_len = (uint32_t)payload_len;
        batch_count++;

        if (cmds[i].cmd_type == GFX_CMD_PRESENT) {
            present_count++;
        }
    }

    // Send batch
    if (batch_count > 0) {
        fmrb_err_t ret = fmrb_transport_send_batch(
            entries, batch_count,
            FMRB_TRANSPORT_TIMEOUT_DEFAULT);

        if (ret != FMRB_OK) {
            FMRB_LOGE(TAG, "Batch send failed: %d (count=%d)", ret, batch_count);
        }

        gfx_stats_update(batch_count, present_count);

        if (batch_count > 1) {
        }
    }

    // Handle pending sync command (after batch is sent, so order is preserved)
handle_sync:
    if (pending_sync_cmd != NULL) {
        uint8_t sub_cmd;
        uint8_t sync_payload[GFX_BATCH_PAYLOAD_BUF_SIZE];
        gfx_cmd_sync_ctx_t *sc = pending_sync_cmd->sync;
        int payload_len = gfx_cmd_to_batch_entry(pending_sync_cmd, &sub_cmd, sync_payload);
        sc->cmd_type = (uint8_t)pending_sync_cmd->cmd_type;
        sc->canvas_id = pending_sync_cmd->canvas_id;

        if (payload_len < 0 || fmrb_reply_abandoned(sc)) {
            // Its app got tired of waiting while the batch above was sent:
            // not worth starting.
            FMRB_LOGW(TAG, "Sync GFX command %d not sent (%s)", (int)sc->cmd_type,
                      payload_len < 0 ? "bad command" : "nobody waits");
            fmrb_reply_done(sc);   // result is still -1
        } else {
            fmrb_err_t ret = fmrb_transport_send_async(
                FMRB_LINK_TYPE_GRAPHICS | FMRB_LINK_FLAG_ACK_REQUIRED,
                sub_cmd,
                sync_payload,
                (uint32_t)payload_len,
                gfx_sync_response_cb,
                sc,
                GFX_SYNC_ANSWER_MS
            );
            if (ret != FMRB_OK) {
                FMRB_LOGE(TAG, "Sync GFX send_async failed: %d", ret);
                fmrb_reply_done(sc);
            }
        }
        // Count sync command for semaphore release
        count++;
        if (!pending_sync_cmd->unmetered) metered++;
    }

    // Give back one slot per command that took one. Commands marked unmetered
    // were queued by a task that never took a slot (see
    // fmrb_gfx_submit_unmetered), so giving for them would mint a slot that
    // was never reserved and loosen the HID reservation.
    if (g_host_gfx_queue_semaphore) {
        for (int i = 0; i < metered; i++) {
            fmrb_semaphore_give(g_host_gfx_queue_semaphore);
        }
    }
}

/**
 * Process a host message
 */
// ---- Committed text (doc/kanji_input K4c, and K3c for the devices) ----------
//
// Text goes to the focused app as one synthetic key press per byte: scancode
// and keycode zero, so apps that filter on 32..126 or on scancodes ignore
// these, which is what makes a composition invisible to everything except
// text input. It comes from three places: kana composed here (the romaji
// layer), a kanji commit (host_kanji.c), and, on the native and browser
// builds, an IME outside Family mruby (HOST_MSG_HID_TEXT).
//
// The host task must not wait on the app's queue (64 deep): the app empties
// it only between its frames, and a frame waits on this task (drawing,
// presenting). Waiting here made the two wait on each other until the 200 ms
// send timed out and a byte was lost -- a 162-byte commit lost a third of its
// bytes, and the whole machine stood still meanwhile. So the bytes wait here
// instead and go out as the app's queue takes them, a few each pass of the
// loop (host_text_pump).
//
// Keys typed after the text wait for it (host_text_pending defers them like
// a kanji lookup does), and the key that produced the text, if it still has
// to reach the app itself (a vowel's own event, its character cleared), waits
// behind the text in s_text_tail. So a key is only processed with the buffer
// empty, and one key's text (a few bytes; a kanji commit, at most a reading)
// always fits.
//
// On the native and browser builds the IME's producer (the input task,
// fmrb_host_send_text) counts the bytes it has handed over and waits while
// this buffer could not take a chunk more, so a commit of any length arrives
// whole and in order.
#define HOST_TEXT_FIFO 2048
// No byte taken for this long: the app is wedged, the rest is dropped (so the
// keys held behind it and the producer are not held forever).
#define HOST_TEXT_STALL_MS 2000

// PSRAM: the internal RAM budget has no room for new statics.
FMRB_EXT_RAM_BSS_ATTR static uint8_t s_text_fifo[HOST_TEXT_FIFO];
FMRB_EXT_RAM_BSS_ATTR static uint32_t s_text_head, s_text_count;
FMRB_EXT_RAM_BSS_ATTR static uint32_t s_text_progress_ms;
// The app the text in the buffer is for: the one in front when it came. If
// another app comes to the front before it has all gone out, the rest is
// dropped (the user's decision, doc/kanji_input K6): it was typed for the
// app that is no longer in front, and the new one did not ask for it.
FMRB_EXT_RAM_BSS_ATTR static uint8_t s_text_pid;
// The key event that goes out after the text (s_text_tail_set).
FMRB_EXT_RAM_BSS_ATTR static fmrb_hid_key_event_t s_text_tail;
FMRB_EXT_RAM_BSS_ATTR static bool s_text_tail_set;
#if defined(HOST_TEXT_IN)
// Bytes in the buffer or on their way to it, not yet sent on or dropped:
// the IME's producer (another task) waits on it.
static uint32_t s_text_inflight;

static void host_text_reserve(uint32_t n)
{
    __atomic_fetch_add(&s_text_inflight, n, __ATOMIC_ACQ_REL);
}

static void host_text_settle(uint32_t n)
{
    __atomic_fetch_sub(&s_text_inflight, n, __ATOMIC_ACQ_REL);
}
#else
// Only this task fills the buffer on the devices: nothing to count. (The
// atomics would also link the IRAM-resident atomic helpers on the S3.)
static inline void host_text_reserve(uint32_t n) { (void)n; }
static inline void host_text_settle(uint32_t n) { (void)n; }
#endif

static bool host_text_pending(void)
{
    return s_text_count > 0 || s_text_tail_set;
}

static void host_text_drop_all(const char *why)
{
    if (s_text_count == 0 && !s_text_tail_set) return;
    FMRB_LOGW(TAG, "%u bytes of text%s dropped: %s", (unsigned)s_text_count,
              s_text_tail_set ? " and a key" : "", why);
    host_text_settle(s_text_count);
    s_text_head = 0;
    s_text_count = 0;
    s_text_tail_set = false;
}

// The app in front (0xFF when none takes the keys).
static uint8_t host_text_front(void)
{
    fmrb_hid_routing_t routing;
    if (fmrb_kernel_get_hid_routing(&routing) != FMRB_OK || !routing.routing_enabled) {
        return 0xFF;
    }
    return routing.target_pid;
}

// Bytes already reserved (host_text_reserve), for the app in front now.
// Control characters are left out (an IME's text); a byte that does not fit
// is dropped with a log line, which the deferral above keeps from happening.
static void host_text_append(const char *bytes, int len)
{
    uint8_t front = host_text_front();
    if (host_text_pending() && front != s_text_pid) {
        host_text_drop_all("the front app changed");
    }
    if (!host_text_pending()) s_text_pid = front;
    if (s_text_count == 0) s_text_progress_ms = (uint32_t)fmrb_hal_time_get_ms();
    uint32_t skipped = 0, full = 0;
    for (int i = 0; i < len; i++) {
        uint8_t b = (uint8_t)bytes[i];
        if (b < 0x20 || b == 0x7F) {
            skipped++;
        } else if (s_text_count >= HOST_TEXT_FIFO) {
            full++;
        } else {
            s_text_fifo[(s_text_head + s_text_count) % HOST_TEXT_FIFO] = b;
            s_text_count++;
        }
    }
    if (full) FMRB_LOGW(TAG, "text buffer full: %u bytes dropped", (unsigned)full);
    if (skipped + full) host_text_settle(skipped + full);
}

// As much as the focused app's queue takes now, without waiting.
static void host_text_pump(void)
{
    if (!host_text_pending()) return;
    fmrb_hid_routing_t routing;
    if (fmrb_kernel_get_hid_routing(&routing) != FMRB_OK ||
        !routing.routing_enabled || routing.target_pid == 0xFF) {
        host_text_drop_all("no app has the keyboard");
        return;
    }
    if (routing.target_pid != s_text_pid) {
        host_text_drop_all("the front app changed");
        return;
    }
    fmrb_app_task_context_t *ctx = fmrb_app_get_context_by_id(routing.target_pid);
    if (ctx == NULL || ctx->state != PROC_STATE_RUNNING) {
        host_text_drop_all("the app with the keyboard is not running");
        return;
    }
    fmrb_msg_t msg = {
        .type = FMRB_MSG_TYPE_HID_EVENT,
        .src_pid = PROC_ID_HOST,
        .size = sizeof(fmrb_hid_key_event_t)
    };
    fmrb_hid_key_event_t *e = (fmrb_hid_key_event_t *)msg.data;
    e->subtype = HID_MSG_KEY_DOWN;
    e->keycode = 0;
    e->scancode = 0;
    e->modifier = 0;
    uint32_t sent = 0;
    bool moved = false;
    while (s_text_count > 0) {
        e->character = (char)s_text_fifo[s_text_head];
        if (fmrb_msg_send(routing.target_pid, &msg, 0) != FMRB_OK) break;
        s_text_head = (s_text_head + 1) % HOST_TEXT_FIFO;
        s_text_count--;
        sent++;
    }
    if (s_text_count == 0 && s_text_tail_set) {
        *e = s_text_tail;
        if (fmrb_msg_send(routing.target_pid, &msg, 0) == FMRB_OK) {
            s_text_tail_set = false;
            moved = true;
        }
    }
    uint32_t now = (uint32_t)fmrb_hal_time_get_ms();
    if (sent || moved) {
        if (sent) host_text_settle(sent);
        s_text_progress_ms = now;
    } else if (now - s_text_progress_ms > HOST_TEXT_STALL_MS) {
        host_text_drop_all("the app took none for 2 s");
    }
    if (s_text_count == 0) s_text_head = 0;
}

// Text made in this task (composed kana, a kanji commit), sent on at once as
// far as the app's queue takes it.
static void host_text_put(const char *bytes, size_t len)
{
    if (len == 0) return;
    host_text_reserve((uint32_t)len);
    host_text_append(bytes, (int)len);
    host_text_pump();
}

// The key event that must follow the text now in the buffer.
static void host_text_hold_key(const fmrb_hid_key_event_t *e)
{
    if (s_text_count == 0) s_text_pid = host_text_front();
    if (s_text_count == 0) s_text_progress_ms = (uint32_t)fmrb_hal_time_get_ms();
    s_text_tail = *e;
    s_text_tail_set = true;
}

void host_send_text_bytes(uint8_t pid, const char *bytes, size_t len)
{
    // The text follows the keyboard, as keys do: pid is the focused app.
    (void)pid;
    host_text_put(bytes, len);
}

void host_send_gfx_list(const gfx_cmd_t *cmds, int count)
{
    // The conversion line (host_kanji.c) is drawn by this task itself, so its
    // commands skip the queue and go out the way a batch does.
    fmrb_transport_batch_entry_t entries[GFX_BATCH_MAX];
    FMRB_EXT_RAM_BSS_ATTR static uint8_t s_payload[GFX_BATCH_MAX][GFX_BATCH_PAYLOAD_BUF_SIZE];
    int done = 0;
    while (done < count) {
        int n = 0;
        int presents = 0;
        while (done < count && n < GFX_BATCH_MAX) {
            uint8_t sub_cmd;
            int len = gfx_cmd_to_batch_entry(&cmds[done], &sub_cmd, s_payload[n]);
            if (len >= 0) {
                entries[n].link_type = FMRB_LINK_TYPE_GRAPHICS;
                entries[n].sub_cmd = sub_cmd;
                entries[n].payload = s_payload[n];
                entries[n].payload_len = (uint32_t)len;
                if (cmds[done].cmd_type == GFX_CMD_PRESENT) presents++;
                n++;
            }
            done++;
        }
        if (n > 0) {
            fmrb_err_t ret = fmrb_transport_send_batch(entries, (size_t)n,
                                                       FMRB_TRANSPORT_TIMEOUT_DEFAULT);
            if (ret != FMRB_OK) {
                FMRB_LOGE(TAG, "conversion line: batch send failed: %d", ret);
            }
            gfx_stats_update(n, presents);
        }
    }
}

fmrb_err_t host_send_gfx_async(const gfx_cmd_t *cmd,
                               fmrb_transport_response_cb_t cb, void *user)
{
    uint8_t sub_cmd;
    uint8_t payload[GFX_BATCH_PAYLOAD_BUF_SIZE];
    int len = gfx_cmd_to_batch_entry(cmd, &sub_cmd, payload);
    if (len < 0) return FMRB_ERR_INVALID_PARAM;
    return fmrb_transport_send_async(FMRB_LINK_TYPE_GRAPHICS | FMRB_LINK_FLAG_ACK_REQUIRED,
                                     sub_cmd, payload, (uint32_t)len, cb, user, 5000);
}

// ---- Keys held back while a kanji lookup is out (doc/kanji_input K3) --------
//
// A lookup takes the SD card a few milliseconds on another task. Keys typed
// meanwhile wait here, in order, and run once the answer is in, so that a
// fast "Space Enter" acts on the candidates and not on the bare reading.

#define KANJI_DEFER_MAX 128

typedef struct {
    host_msg_type_t type;
    int key_code;
    int scancode;
    int modifier;
    int force_us;
} host_deferred_key_t;

FMRB_EXT_RAM_BSS_ATTR static host_deferred_key_t s_deferred[KANJI_DEFER_MAX];
FMRB_EXT_RAM_BSS_ATTR static uint8_t s_deferred_head;
FMRB_EXT_RAM_BSS_ATTR static uint8_t s_deferred_count;

static void host_defer_key(const host_message_t *msg)
{
    if (s_deferred_count >= KANJI_DEFER_MAX) {
        FMRB_LOGW(TAG, "key dropped while a kanji lookup is out (sc=0x%02x)",
                  msg->data.key.scancode);
        return;
    }
    host_deferred_key_t *d = &s_deferred[(s_deferred_head + s_deferred_count) % KANJI_DEFER_MAX];
    d->type = msg->type;
    d->key_code = msg->data.key.key_code;
    d->scancode = msg->data.key.scancode;
    d->modifier = msg->data.key.modifier;
    d->force_us = msg->data.key.force_us;
    s_deferred_count++;
}

static void host_task_process_host_message(const host_message_t *msg);

static void host_replay_deferred_keys(void)
{
    while (s_deferred_count > 0 && !host_kanji_waiting() && !host_text_pending()) {
        host_deferred_key_t d = s_deferred[s_deferred_head];
        s_deferred_head = (uint8_t)((s_deferred_head + 1) % KANJI_DEFER_MAX);
        s_deferred_count--;
        host_message_t m;
        memset(&m, 0, sizeof(m));
        m.type = d.type;
        m.data.key.key_code = d.key_code;
        m.data.key.scancode = d.scancode;
        m.data.key.modifier = d.modifier;
        m.data.key.force_us = d.force_us;
        host_task_process_host_message(&m);
    }
}

static void host_send_kana_mode(uint8_t target_pid, uint8_t mode)
{
    fmrb_msg_t msg = {
        .type = FMRB_MSG_TYPE_HID_EVENT,
        .src_pid = PROC_ID_HOST,
        .size = sizeof(fmrb_hid_kana_mode_event_t)
    };
    fmrb_hid_kana_mode_event_t *e = (fmrb_hid_kana_mode_event_t *)msg.data;
    e->subtype = HID_MSG_KANA_MODE;
    e->mode = mode;
    fmrb_msg_send(target_pid, &msg, 200);
}

#if defined(FMRB_PLATFORM_NATIVE)
// ---- The PC's IME (doc/linux_native, L12b) ---------------------------------
//
// On a PC (the compositor, the SDL window) Linux's IME types for the Family
// mruby apps too. The main thread says when one is there
// (fmrb_native_ime_present). While it is, Family mruby's own kana input steps
// aside: the composer is not fed, the clickable indicators cannot turn it
// on, and the apps' indicators follow what the IME types: FMRB_KANA_MODE_IME
// (the IME's mark) while it types Japanese, FMRB_KANA_OFF (A) while it
// types letters (fmrb_native_ime_japanese: fcitx5 asked over D-Bus, or the
// keys' signs; doc/kanji_input). The IME's
// committed text comes in as HOST_MSG_HID_TEXT and leaves as the same
// one-byte key events a composed kana does (host_text_pump).
//
// The apps that take text say where their cursor is (FmrbApp.set_text_cursor,
// canvas coordinates). The focused app's, in frame coordinates, goes to the
// main thread (fmrb_native_ime_publish_cursor), which puts the IME's
// candidates and the text being composed there.
//
// Native only: the devices, the simulation and the browser keep their kana
// input as it is. (The browser build shares the text and the cursors below,
// doc/kanji_input K4, and s_ime_on, but only for the indicators: see the
// browser's ime_tick.)
#endif

#if defined(HOST_TEXT_IN)
// Native: an IME is there. Browser: the page saw the browser's IME compose
// last (doc/kanji_input K4b) -- the indicators show the IME's mark, kana
// input is untouched.
static bool s_ime_on;
// Per app slot, the context generation told the IME's mode (0 none).
static uint32_t s_ime_told_gen[FMRB_MAX_APPS];
#endif

#if defined(FMRB_PLATFORM_NATIVE)
// While the PC's IME is there: it types Japanese (its mark) or letters (A).
static bool s_ime_ja;
static unsigned s_ime_ja_seq;
#endif

#if defined(HOST_TEXT_IN)
// What the indicators show while s_ime_on.
static uint8_t ime_shown_mode(void)
{
#if defined(FMRB_PLATFORM_NATIVE)
    return s_ime_ja ? FMRB_KANA_MODE_IME : (uint8_t)FMRB_KANA_OFF;
#else
    return FMRB_KANA_MODE_IME;
#endif
}
#endif

#if defined(HOST_TEXT_IN)
// The apps' text cursors, for an IME outside Family mruby (the PC's, the
// browser's): the focused app's goes out in frame coordinates every
// IME_CURSOR_POLL_MS, and the IME puts its candidates (and, on the PC, the
// text being composed) there.
#define IME_CURSOR_POLL_MS 20

typedef struct {
    uint32_t gen;       // the app's context generation when it was set
    int16_t x, y, h;    // canvas coordinates, h the line height
    bool on;
} host_text_cursor_t;

static host_text_cursor_t s_text_cursor[FMRB_MAX_APPS];
static uint32_t s_ime_cursor_ms;
#endif

// Tell the focused app and the kernel (which passes it to the desktop) what
// kana input is doing now. Both indicators are drawn from this.
static void host_broadcast_kana_mode(void)
{
    uint8_t mode = (uint8_t)fmrb_kana_get_mode();
#if defined(HOST_TEXT_IN)
    if (s_ime_on) mode = ime_shown_mode();
#endif
    fmrb_hid_routing_t routing;
    if (fmrb_kernel_get_hid_routing(&routing) == FMRB_OK &&
        routing.routing_enabled && routing.target_pid != 0xFF) {
        host_send_kana_mode(routing.target_pid, mode);
    }
    host_send_kana_mode(0, mode);
}

// ---- Mute and volume (doc/reference/audio_output.md) -------------------------------------
//
// Applying is immediate; saving is not. A write to flash shows on the
// NARYAv4's HDMI output as a blue flicker, so the setters only note what has
// to reach system_conf and the host task writes it once, AUDIO_SAVE_DELAY_MS
// after the last change: a burst of toggles costs one write. The Config
// dialog previews the volume without asking for a save at all, and writes
// the file itself on Save. A power cut inside the delay loses that last
// change; a reboot through FmrbSystem.reboot flushes it first.
#define AUDIO_SAVE_DELAY_MS 2000

// PSRAM: the internal RAM budget has no room for new statics.
FMRB_EXT_RAM_BSS_ATTR static volatile bool s_audio_save_due;
FMRB_EXT_RAM_BSS_ATTR static volatile fmrb_tick_t s_audio_save_at;
FMRB_EXT_RAM_BSS_ATTR static volatile bool s_audio_commit_mute;     // to be in the file
FMRB_EXT_RAM_BSS_ATTR static volatile uint8_t s_audio_commit_volume;
FMRB_EXT_RAM_BSS_ATTR static bool s_audio_saved_mute;               // in the file now
FMRB_EXT_RAM_BSS_ATTR static uint8_t s_audio_saved_volume;
FMRB_EXT_RAM_BSS_ATTR static fmrb_semaphore_t s_audio_save_lock;

// What the file holds after boot: the kernel read it before this task started.
static void host_audio_save_init(void)
{
    s_audio_saved_mute = s_audio_commit_mute = fmrb_audio_is_muted();
    s_audio_saved_volume = s_audio_commit_volume = fmrb_audio_volume_step();
    s_audio_save_due = false;
    s_audio_save_lock = fmrb_semaphore_create_mutex();
}

static void host_audio_request_save(void)
{
    s_audio_save_at = fmrb_task_get_tick_count() + FMRB_MS_TO_TICKS(AUDIO_SAVE_DELAY_MS);
    s_audio_save_due = true;
}

// Write what differs from the file. Host task (on the deadline) or a task
// about to reboot; never the display task.
static void host_audio_save_now(void)
{
    if (!s_audio_save_lock) return;
    fmrb_semaphore_take(s_audio_save_lock, FMRB_MAX_DELAY);
    s_audio_save_due = false;
    bool mute = s_audio_commit_mute;
    uint8_t vol = s_audio_commit_volume;
    if (mute != s_audio_saved_mute) {
        if (fmrb_kernel_save_conf_value("audio_mute", mute ? "true" : "false") == FMRB_OK) {
            s_audio_saved_mute = mute;
        } else {
            FMRB_LOGW(TAG, "audio mute: not saved to system_conf");
        }
    }
    if (vol != s_audio_saved_volume) {
        char v[4];
        fmrb_snprintf(v, sizeof(v), "%u", (unsigned)vol);
        if (fmrb_kernel_save_conf_value("audio_volume", v) == FMRB_OK) {
            s_audio_saved_volume = vol;
        } else {
            FMRB_LOGW(TAG, "audio volume: not saved to system_conf");
        }
    }
    fmrb_semaphore_give(s_audio_save_lock);
}

// From the host loop: save once the last change is AUDIO_SAVE_DELAY_MS old.
static void host_audio_save_tick(void)
{
    if (!s_audio_save_due) return;
    if ((int32_t)(fmrb_task_get_tick_count() - s_audio_save_at) < 0) return;
    host_audio_save_now();
}

void fmrb_host_audio_flush_save(void)
{
    if (s_audio_save_due) {
        host_audio_save_now();
    }
}

// Queue the current output settings for the host task, behind every audio
// command already waiting, so they keep their order. Nothing else changes:
// whatever is playing keeps playing at the backend's last output stage.
static void host_audio_send_output(void)
{
    fmrb_msg_t msg = {
        .type = FMRB_MSG_TYPE_APP_AUDIO,
        .src_pid = PROC_ID_HOST,
        .size = sizeof(fmrb_audio_output_cmd_t),
    };
    fmrb_audio_output_cmd_t out;
    host_audio_output_cmd(&out);
    memcpy(msg.data, &out, sizeof(out));
    if (fmrb_msg_send(PROC_ID_HOST, &msg, 200) != FMRB_OK) {
        FMRB_LOGW(TAG, "audio output: command not queued");
    }
}

static int host_audio_clamp_step(int step)
{
    if (step < 0) return 0;
    if (step > FMRB_AUDIO_VOLUME_MAX) return FMRB_AUDIO_VOLUME_MAX;
    return step;
}

// With the OS holding the volume (fmrb_platform_sys: the native program's
// ALSA mixer, L6) the four calls below move the OS's own value and the
// internal stage stays at full; nothing is saved to system_conf, the OS keeps
// it. Everywhere else there is no OS volume and they work as before.
void fmrb_host_set_audio_mute(bool on)
{
    if (fmrb_platform_sys_mute_set(on)) {
        FMRB_LOGI(TAG, "audio mute=%s (the OS mixer)", on ? "on" : "off");
        return;
    }
    fmrb_audio_set_muted(on);
    host_audio_send_output();
    FMRB_LOGI(TAG, "audio mute=%s", on ? "on" : "off");
    s_audio_commit_mute = on;
    host_audio_request_save();
}

void fmrb_host_set_audio_volume(int step)
{
    step = host_audio_clamp_step(step);
    if (fmrb_platform_sys_volume_set(step, FMRB_AUDIO_VOLUME_MAX)) {
        FMRB_LOGI(TAG, "audio volume=%d (the OS mixer)", step);
        return;
    }
    fmrb_audio_set_volume_step((uint8_t)step);
    host_audio_send_output();
    FMRB_LOGI(TAG, "audio volume=%d", step);
    s_audio_commit_volume = (uint8_t)step;
    host_audio_request_save();
}

void fmrb_host_preview_audio_volume(int step)
{
    step = host_audio_clamp_step(step);
    if (fmrb_platform_sys_volume_set(step, FMRB_AUDIO_VOLUME_MAX)) {
        FMRB_LOGI(TAG, "audio volume=%d (preview, the OS mixer)", step);
        return;
    }
    fmrb_audio_set_volume_step((uint8_t)step);
    host_audio_send_output();
    FMRB_LOGI(TAG, "audio volume=%d (preview)", step);
}

void fmrb_host_audio_conf_written(void)
{
    if (!s_audio_save_lock) return;
    fmrb_semaphore_take(s_audio_save_lock, FMRB_MAX_DELAY);
    bool mute = fmrb_audio_is_muted();
    uint8_t vol = fmrb_audio_volume_step();
    s_audio_commit_mute = s_audio_saved_mute = mute;
    s_audio_commit_volume = s_audio_saved_volume = vol;
    s_audio_save_due = false;
    fmrb_semaphore_give(s_audio_save_lock);
}

int fmrb_host_audio_volume(void)
{
    int step = 0;
    if (fmrb_platform_sys_volume_get(&step, NULL, FMRB_AUDIO_VOLUME_MAX)) return step;
    return fmrb_audio_volume_step();
}

bool fmrb_host_audio_muted(void)
{
    bool muted = false;
    if (fmrb_platform_sys_volume_get(NULL, &muted, FMRB_AUDIO_VOLUME_MAX)) return muted;
    return fmrb_audio_is_muted();
}

void fmrb_host_set_kana_mode(uint8_t mode)
{
    if (mode >= FMRB_KANA_MODE_COUNT) {
        return;
    }
    // Called from an app task (the clickable mode indicators), not from
    // host_task. Only a plain enum store, and the message sends below are the
    // same ones every app already makes.
#if defined(FMRB_PLATFORM_NATIVE)
    if (s_ime_on) {
        // The PC's IME has the text input: kana input stays off, and the
        // asker hears so again.
        FMRB_LOGI(TAG, "kana mode=%d asked while the PC's IME types: ignored", mode);
        host_broadcast_kana_mode();
        return;
    }
#elif defined(FMRB_PLATFORM_WASM)
    // Asking Family mruby's kana input for a mode says the user is using it
    // now, not the browser's IME: the indicator shows the mode asked for
    // until the browser's IME composes again (doc/kanji_input K4b).
    s_ime_on = false;
#endif
    fmrb_kana_set_mode((fmrb_kana_mode_t)mode);
    FMRB_LOGI(TAG, "kana mode=%d (set by app)", mode);
    host_broadcast_kana_mode();
}

void fmrb_host_set_text_cursor(int x, int y, int h)
{
#if defined(HOST_TEXT_IN)
    // From the app's own task: its slot only. The host task reads it with
    // the generation, so a slot taken over by a new app is not believed.
    fmrb_app_task_context_t *ctx = fmrb_current();
    if (ctx == NULL || ctx->app_id >= FMRB_MAX_APPS) return;
    host_text_cursor_t *c = &s_text_cursor[ctx->app_id];
#if defined(FMRB_PLATFORM_NATIVE)
    if (c->gen != ctx->gen) {
        // Its first cursor: the app is set up by now, so it is told the
        // IME's mode again (a word sent while it started may have been
        // overwritten by its own start).
        s_ime_told_gen[ctx->app_id] = 0;
    }
#endif
    c->gen = ctx->gen;
    c->x = (int16_t)x;
    c->y = (int16_t)y;
    c->h = (int16_t)(h > 0 ? h : 0);
    c->on = h > 0;
#else
    (void)x;
    (void)y;
    (void)h;
#endif
}

#if defined(HOST_TEXT_IN)
// The focused app's text cursor in frame coordinates, false when it has
// none (it never said, said off, or is not running).
static bool ime_focused_cursor(uint8_t pid, int *fx, int *fy, int *h)
{
    if (pid >= FMRB_MAX_APPS) return false;
    host_text_cursor_t c = s_text_cursor[pid];
    if (!c.on) return false;
    fmrb_app_task_context_t *ctx = fmrb_app_get_context_by_id(pid);
    if (ctx == NULL || ctx->gen != c.gen || ctx->state != PROC_STATE_RUNNING) return false;
    static fmrb_window_info_t list[FMRB_MAX_APPS];
    int n = fmrb_app_get_window_list(list, FMRB_MAX_APPS);
    for (int i = 0; i < n; i++) {
        if (list[i].pid != pid) continue;
        *fx = list[i].x + c.x;
        *fy = list[i].y + c.y;
        *h = c.h;
        return true;
    }
    return false;
}

// The focused app's text cursor, or that it has none, every
// IME_CURSOR_POLL_MS (the IME's candidates go there).
static void ime_publish_focused_cursor(int target)
{
    uint32_t now = (uint32_t)fmrb_hal_time_get_ms();
    if (now - s_ime_cursor_ms < IME_CURSOR_POLL_MS) return;
    s_ime_cursor_ms = now;
    int fx = 0, fy = 0, h = 0;
    bool has = target >= 0 && ime_focused_cursor((uint8_t)target, &fx, &fy, &h);
#if defined(FMRB_PLATFORM_NATIVE)
    fmrb_native_ime_publish_cursor(has, fx, fy, h);
#else
    fmrb_wasm_ime_publish_cursor(has, fx, fy, h);
#endif
}

// The focused app hears the mode as it is now: an app that came to the front
// (or started) after the IME did has its indicator, and the desktop's, show
// the IME's mark too; one told so before the IME went is told the kana mode again.
static void ime_tell_focused(int target)
{
    if (target < 0 || target >= FMRB_MAX_APPS) return;
    fmrb_app_task_context_t *ctx = fmrb_app_get_context_by_id((uint8_t)target);
    if (ctx == NULL || ctx->state != PROC_STATE_RUNNING) return;
    if (s_ime_on && s_ime_told_gen[target] != ctx->gen) {
        s_ime_told_gen[target] = ctx->gen;
        uint8_t mode = ime_shown_mode();
        host_send_kana_mode((uint8_t)target, mode);
        host_send_kana_mode(0, mode);
        FMRB_LOGI(TAG, "PID %d told an IME types (its kana indicator shows %s)", target,
                  mode == FMRB_KANA_MODE_IME ? "the IME's mark" : "A");
    } else if (!s_ime_on && s_ime_told_gen[target] != 0) {
        s_ime_told_gen[target] = 0;
        uint8_t mode = (uint8_t)fmrb_kana_get_mode();
        host_send_kana_mode((uint8_t)target, mode);
        host_send_kana_mode(0, mode);
    }
}
#endif

#if defined(FMRB_PLATFORM_WASM)
// The browser's IME (doc/kanji_input K4): the page puts a text area at the
// focused app's cursor while it has one, and what the browser's IME commits
// there comes in as HOST_MSG_HID_TEXT. Family mruby's own kana input is left
// as it is.
//
// The page cannot read whether the browser's IME is on; it guesses (K4b): a
// composition starting in the text area says it is, a printable key the IME
// did not take says it is not. Each guess comes as a record with a new
// sequence; while the last one says "on", the apps are told
// FMRB_KANA_MODE_IME as on the native program (their indicators show the
// IME's mark). Only
// the indicators: the composer is fed and the indicators can be clicked as
// before, and either of those (or the kana keys) puts the indicator back to
// Family mruby's own mode until the next composition.
static uint32_t s_ime_guess_seq;

static void ime_tick(void)
{
    uint32_t seq;
    bool on = fmrb_wasm_ime_guess(&seq);
    if (seq != s_ime_guess_seq) {
        s_ime_guess_seq = seq;
        if (on != s_ime_on) {
            s_ime_on = on;
            FMRB_LOGI(TAG, "the browser's IME %s", on ? "composes: kana indicator shows the IME"
                                                       : "lets keys through: kana indicator back");
            host_broadcast_kana_mode();
        }
    }
    fmrb_hid_routing_t routing;
    if (fmrb_kernel_get_hid_routing(&routing) != FMRB_OK) return;
    int target = (routing.routing_enabled && routing.target_pid != 0xFF) ? routing.target_pid : -1;
    ime_tell_focused(target);
    ime_publish_focused_cursor(target);
}
#endif

#if defined(FMRB_PLATFORM_NATIVE)
// From the host loop: the IME coming and going, what it types, the focused
// app told, the focused app's cursor handed to the main thread.
static void ime_tick(void)
{
    unsigned seq;
    bool ja = fmrb_native_ime_japanese(&seq);
    if (seq != s_ime_ja_seq) {
        s_ime_ja_seq = seq;
        if (ja != s_ime_ja) {
            s_ime_ja = ja;
            FMRB_LOGI(TAG, "the PC's IME types %s: kana indicator shows %s", ja ? "Japanese" : "letters",
                      ja ? "the IME's mark" : "A");
            if (s_ime_on) {
                // Every app hears it again when it comes to the front.
                memset(s_ime_told_gen, 0, sizeof(s_ime_told_gen));
                host_broadcast_kana_mode();
            }
        }
    }
    bool on = fmrb_native_ime_present();
    if (on != s_ime_on) {
        s_ime_on = on;
        if (on) {
            // Whatever kana input was doing, it stops (pending romaji too).
            fmrb_kana_set_mode(FMRB_KANA_OFF);
            FMRB_LOGI(TAG, "the PC's IME types for the apps: Family mruby's kana input steps aside");
        } else {
            FMRB_LOGI(TAG, "no IME on the PC any more: Family mruby's kana input is back");
        }
        host_broadcast_kana_mode();
    }
    fmrb_hid_routing_t routing;
    if (fmrb_kernel_get_hid_routing(&routing) != FMRB_OK) return;
    int target = (routing.routing_enabled && routing.target_pid != 0xFF) ? routing.target_pid : -1;
    ime_tell_focused(target);
    ime_publish_focused_cursor(target);
}
#endif

#if defined(FMRB_PLATFORM_NATIVE)
static bool keys_host_control(const fmrb_msg_t *m);
#endif

static void host_task_process_message(const fmrb_msg_t *hal_msg)
{
    // Check if it's a GFX message first - use batch processing
    if (hal_msg->type == FMRB_MSG_TYPE_APP_GFX) {
        host_task_process_gfx_batch(hal_msg);
        return;
    }

    // File transfer message
    if (hal_msg->type == FMRB_MSG_TYPE_FILE_TRANSFER) {
        host_task_process_file_transfer(hal_msg);
        return;
    }

    // Audio message from kernel
    if (hal_msg->type == FMRB_MSG_TYPE_APP_AUDIO) {
        if (hal_msg->size > 0) {
            uint8_t cmd_type = hal_msg->data[0];
            // 0x09=note_on, 0x0A=note_off are high-frequency; demote to DEBUG
            if (cmd_type == 0x09 || cmd_type == 0x0A) {
                FMRB_LOGD(TAG, "Audio command: cmd_type=0x%02x, size=%lu",
                          cmd_type, (unsigned long)hal_msg->size);
            } else {
                FMRB_LOGI(TAG, "Audio command: cmd_type=0x%02x, size=%lu",
                          cmd_type, (unsigned long)hal_msg->size);
            }
            fmrb_transport_send(
                FMRB_LINK_TYPE_AUDIO, 0,
                hal_msg->data, hal_msg->size,
                FMRB_TRANSPORT_TIMEOUT_DEFAULT);
        }
        return;
    }

#if defined(FMRB_PLATFORM_NATIVE)
    if (hal_msg->type == FMRB_MSG_TYPE_APP_CONTROL) {
        if (!keys_host_control(hal_msg)) {
            FMRB_LOGW(TAG, "APP_CONTROL from PID %d to the host: ignored", hal_msg->src_pid);
        }
        return;
    }
#endif

    // Otherwise, extract host_message_t (for HID messages)
    host_message_t *msg = (host_message_t *)hal_msg->data;
    host_task_process_host_message(msg);
}

#if defined(FMRB_PLATFORM_NATIVE)
// ---- Keyboard-only desktop (doc/linux_native, L4) -------------------------
//
// With the keys desktop (machine definition desktop.variant = "keys") two
// keys belong to the machine rather than to the app in front:
//
//   - the switcher key (system_conf keys_switcher_key, Ctrl+Tab unless set)
//     opens the switcher: the kernel's cycle_focus, as Ctrl+Tab is on the
//     mouse desktop. It replaces the fixed Ctrl+Tab / Ctrl+comma pair there.
//   - Esc is held back until it is released or held long enough. Released
//     sooner than keys_esc_long_ms, it goes to the app as a press and a
//     release, the app's ordinary "back". Held that long, it closes the app
//     in front (the kernel's Ctrl+Q path). While the desktop itself has the
//     keyboard, the desktop decides (L5a): it is told "keys_esc_long" and
//     closes what it has open (the switcher, the File Manager, the file
//     dialog) back to the menu, and on the menu -- when the machine says
//     exit_key = "esc_long" -- asks for the end with "keys_quit". Only the
//     desktop knows which of its screens is up, so the host does not guess.
//     Decided on press and release and the clock, never on key repeat.
//
// Native only: the devices, the simulation and the browser keep their keys.

#define KEYS_SC_ESC 0x29

static bool s_keys_esc_held;
static bool s_keys_esc_fired;
static bool s_keys_replaying;
static fmrb_time_t s_keys_esc_down_us;
static int s_keys_esc_key_code;

static void host_send_kernel_control(const char *payload, size_t size)
{
    fmrb_msg_t sys_msg = {
        .type = FMRB_MSG_TYPE_APP_CONTROL,
        .src_pid = PROC_ID_HOST,
        .size = size
    };
    memcpy(sys_msg.data, payload, size);
    fmrb_msg_send(0, &sys_msg, 1000);  // PID 0 = kernel
}

static bool keys_desktop_on(void)
{
    const fmrb_native_machine_conf_t *nm = fmrb_kernel_native_machine();
    return nm->keys_desktop;
}

// Modifiers folded to one side, so "ctrl" matches either Ctrl key.
static uint8_t keys_fold_mod(uint8_t mod)
{
    uint8_t out = 0;
    if (mod & (FMRB_KEYMAP_MOD_LCTRL | FMRB_KEYMAP_MOD_RCTRL)) out |= FMRB_KEYMAP_MOD_LCTRL;
    if (mod & (FMRB_KEYMAP_MOD_LSHIFT | FMRB_KEYMAP_MOD_RSHIFT)) out |= FMRB_KEYMAP_MOD_LSHIFT;
    if (mod & (FMRB_KEYMAP_MOD_LALT | FMRB_KEYMAP_MOD_RALT)) out |= FMRB_KEYMAP_MOD_LALT;
    return out;
}

static bool keys_is_desktop(int pid)
{
    fmrb_app_task_context_t *ctx = fmrb_app_get_context_by_id(pid);
    return ctx != NULL && strcmp(ctx->app_name, "system_desktop") == 0;
}

// Where the keyboard is: the app's pid, KEYS_TARGET_NONE when nobody has it
// (or the slot is gone), KEYS_TARGET_DESKTOP plus the desktop's pid in *pid.
#define KEYS_TARGET_NONE 0
#define KEYS_TARGET_DESKTOP 1
#define KEYS_TARGET_APP 2
static int keys_target(int *pid)
{
    fmrb_hid_routing_t routing;
    if (fmrb_kernel_get_hid_routing(&routing) != FMRB_OK) return KEYS_TARGET_APP;
    if (!routing.routing_enabled || routing.target_pid == 0xFF) return KEYS_TARGET_NONE;
    if (fmrb_app_get_context_by_id(routing.target_pid) == NULL) return KEYS_TARGET_NONE;
    *pid = routing.target_pid;
    return keys_is_desktop(routing.target_pid) ? KEYS_TARGET_DESKTOP : KEYS_TARGET_APP;
}

static void keys_esc_long(void)
{
    const fmrb_native_machine_conf_t *nm = fmrb_kernel_native_machine();
    int pid = -1;
    switch (keys_target(&pid)) {
    case KEYS_TARGET_DESKTOP: {
        // {"cmd":"keys_esc_long","quit":<bool>}: the desktop closes what it
        // has open, or on its menu asks for the end when quit is true.
        FMRB_LOGI(TAG, "Esc held on the desktop: the desktop decides (quit %s)",
                  nm->esc_long_quits ? "allowed" : "not allowed");
        fmrb_msg_t m = {
            .type = FMRB_MSG_TYPE_APP_CONTROL,
            .src_pid = PROC_ID_HOST,
            .size = 25
        };
        memcpy(m.data, "\x82\xa3""cmd\xad""keys_esc_long\xa4""quit", 24);
        m.data[24] = nm->esc_long_quits ? 0xc3 : 0xc2;
        fmrb_msg_send(pid, &m, 1000);
        return;
    }
    case KEYS_TARGET_NONE:
        // Nobody to ask (no desktop yet, or it is gone): the old rule.
        if (nm->esc_long_quits) {
            FMRB_LOGI(TAG, "Esc held with no keyboard target: ending the program");
            fmrb_native_request_quit();
        }
        return;
    default:
        FMRB_LOGI(TAG, "Esc held: closing the app in front");
        host_send_kernel_control("\x81\xa3""cmd\xb0""system_interrupt", 22);
        return;
    }
}

// An APP_CONTROL message to the host: only the keys desktop sends one,
// {"cmd":"keys_quit"} (Esc held on its menu). True when it was handled.
static bool keys_host_control(const fmrb_msg_t *m)
{
    static const char quit[] = "\x81\xa3""cmd\xa9""keys_quit";
    if (!keys_desktop_on()) return false;
    if (m->size != sizeof(quit) - 1 || memcmp(m->data, quit, sizeof(quit) - 1) != 0) return false;
    if (!keys_is_desktop(m->src_pid)) {
        FMRB_LOGW(TAG, "keys_quit from PID %d (not the desktop): ignored", m->src_pid);
        return true;
    }
    FMRB_LOGI(TAG, "Esc held on the menu: ending the program");
    fmrb_native_request_quit();
    return true;
}

// The Esc that was held back, to the app after all (a short press).
static void keys_esc_replay(void)
{
    host_message_t m;
    memset(&m, 0, sizeof(m));
    m.data.key.key_code = s_keys_esc_key_code;
    m.data.key.scancode = KEYS_SC_ESC;
    s_keys_replaying = true;
    m.type = HOST_MSG_HID_KEY_DOWN;
    host_task_process_host_message(&m);
    m.type = HOST_MSG_HID_KEY_UP;
    host_task_process_host_message(&m);
    s_keys_replaying = false;
}

// True when the key was the machine's and must not reach the app.
static bool keys_intercept(const host_message_t *msg)
{
    if (s_keys_replaying || !keys_desktop_on()) return false;
    uint8_t mod = keys_fold_mod((uint8_t)(msg->data.key.modifier & 0xFF));
    uint8_t sc = (uint8_t)(msg->data.key.scancode & 0xFF);
    bool down = (msg->type == HOST_MSG_HID_KEY_DOWN);
    if (sc == KEYS_SC_ESC && (mod == 0 || s_keys_esc_held)) {
        if (down) {
            if (!s_keys_esc_held) {
                s_keys_esc_held = true;
                s_keys_esc_fired = false;
                s_keys_esc_down_us = fmrb_hal_time_get_us();
                s_keys_esc_key_code = msg->data.key.key_code;
            }
            return true;   // a repeat while held changes nothing
        }
        bool was_held = s_keys_esc_held;
        bool fired = s_keys_esc_fired;
        s_keys_esc_held = false;
        s_keys_esc_fired = false;
        if (was_held && !fired) keys_esc_replay();
        return true;
    }
    const fmrb_native_machine_conf_t *nm = fmrb_kernel_native_machine();
    if (down && sc == nm->switcher_scancode && mod == nm->switcher_mod) {
        FMRB_LOGI(TAG, "switcher key (sc=0x%02x)", sc);
        host_send_kernel_control("\x81\xa3""cmd\xab""cycle_focus", 17);
        return true;
    }
    return false;
}

// From the host loop: Esc held long enough fires while still held.
static void keys_tick(void)
{
    if (!s_keys_esc_held || s_keys_esc_fired) return;
    const fmrb_native_machine_conf_t *nm = fmrb_kernel_native_machine();
    fmrb_time_t now = fmrb_hal_time_get_us();
    if (now - s_keys_esc_down_us < (fmrb_time_t)nm->esc_long_ms * 1000) return;
    s_keys_esc_fired = true;
    keys_esc_long();
}
#endif

/**
 * Process a host-specific message
 */
static void host_task_process_host_message(const host_message_t *msg)
{
    switch (msg->type) {
        case HOST_MSG_HID_KEY_DOWN:
        case HOST_MSG_HID_KEY_UP: {
            // Held while a kanji lookup is out, and while committed text is
            // still going out (a key typed after it must not overtake it).
            if (host_kanji_waiting() || host_text_pending()) {
                host_defer_key(msg);
                break;
            }
#if defined(FMRB_PLATFORM_NATIVE)
            if (keys_intercept(msg)) break;
#endif
            // Global hotkey: Ctrl+Q (intercept before routing)
            if (msg->type == HOST_MSG_HID_KEY_DOWN) {
                uint8_t mod = (uint8_t)(msg->data.key.modifier & 0xFF);
                uint8_t sc = (uint8_t)(msg->data.key.scancode & 0xFF);
                // Modifier is normalized to FMRB_KEYMAP_MOD_* by the input source
                // (usb_task on ESP32, usb_task_linux on Linux), so a single mask
                // works for all paths.
                bool has_ctrl = (mod & (FMRB_KEYMAP_MOD_LCTRL | FMRB_KEYMAP_MOD_RCTRL)) != 0;
                if (has_ctrl && sc == 0x14) {  // Q scancode
                    FMRB_LOGI(TAG, "Ctrl+Q detected - sending system interrupt");
                    // Send system interrupt to kernel (PID 0)
                    fmrb_msg_t sys_msg = {
                        .type = FMRB_MSG_TYPE_APP_CONTROL,
                        .src_pid = PROC_ID_HOST,
                        .size = 0
                    };
                    // Pack minimal msgpack: {"cmd": "system_interrupt"}
                    const char *payload = "\x81\xa3""cmd\xb0""system_interrupt";
                    sys_msg.size = 22;
                    memcpy(sys_msg.data, payload, sys_msg.size);
                    fmrb_msg_send(0, &sys_msg, 1000);  // PID 0 = kernel
                    break;  // Don't forward to app
                }
                // Global hotkey: cycle the focused front app, and park or
                // unpark a switchable fullscreen app. Ctrl (not Alt) because
                // SDL's Alt modifier bit does not survive the Linux sim's
                // 8-bit modifier field.
                //
                // Two keys for one thing, because Ctrl+Tab cannot be had in a
                // browser: it belongs to the browser's own tab switching and
                // is never delivered to a page, not even to be refused --
                // unlike Ctrl+L and the rest, which a page may take. So the
                // browser build needed a second way in, and it is the same
                // key everywhere so one habit works on every machine.
                //
                // Comma, of all things, for what it is not: Ctrl+` would read
                // better, but on a JP keyboard that scancode is the kana
                // toggle, which by design ignores modifiers so there is always
                // a way back out of kana. Function keys belong to the app
                // underneath -- this intercept runs before routing, so taking
                // one would take it from the editor. Comma is on both layouts,
                // means nothing to a text editor, and no browser wants it.
                bool fixed_switch_keys = true;
#if defined(FMRB_PLATFORM_NATIVE)
                // The keys desktop has its own (keys_intercept).
                fixed_switch_keys = !keys_desktop_on();
#endif
                if (fixed_switch_keys && has_ctrl && (sc == 0x2B || sc == 0x36)) {  // Tab, comma
                    FMRB_LOGI(TAG, "cycle_focus hotkey (sc=0x%02x)", sc);
                    fmrb_msg_t sys_msg = {
                        .type = FMRB_MSG_TYPE_APP_CONTROL,
                        .src_pid = PROC_ID_HOST,
                        .size = 0
                    };
                    // Pack minimal msgpack: {"cmd": "cycle_focus"}
                    const char *payload = "\x81\xa3""cmd\xab""cycle_focus";
                    sys_msg.size = 17;
                    memcpy(sys_msg.data, payload, sys_msg.size);
                    fmrb_msg_send(0, &sys_msg, 1000);  // PID 0 = kernel
                    break;  // Don't forward to app
                }
            }

            // Get routing table
            fmrb_hid_routing_t routing;
            if (fmrb_kernel_get_hid_routing(&routing) != FMRB_OK) {
                FMRB_LOGE(TAG, "Failed to get HID routing");
                break;
            }

            if (!routing.routing_enabled || routing.target_pid == 0xFF) {
                // No target, discard event
                FMRB_LOGD(TAG, "No HID target, discarding key event");
                break;
            }

            // Check if target app is still running (not suspended/stopped)
            {
                fmrb_app_task_context_t* target_ctx = fmrb_app_get_context_by_id(routing.target_pid);
                if (!target_ctx || target_ctx->state != PROC_STATE_RUNNING) {
                    FMRB_LOGW(TAG, "Key event target PID %d not running (state=%d), discarding",
                             routing.target_pid, target_ctx ? target_ctx->state : -1);
                    break;
                }
            }

            FMRB_LOGD(TAG, "Key %s: %d -> PID %d",
                     msg->type == HOST_MSG_HID_KEY_DOWN ? "down" : "up",
                     msg->data.key.key_code, routing.target_pid);

            // Create HID message
            fmrb_msg_t hid_msg = {
                .type = FMRB_MSG_TYPE_HID_EVENT,
                .src_pid = PROC_ID_HOST,
                .size = sizeof(fmrb_hid_key_event_t)
            };
            fmrb_hid_key_event_t *key_event = (fmrb_hid_key_event_t*)hid_msg.data;
            key_event->subtype = (msg->type == HOST_MSG_HID_KEY_DOWN)
                ? HID_MSG_KEY_DOWN : HID_MSG_KEY_UP;
            key_event->keycode = (uint8_t)(msg->data.key.key_code & 0xFF);
            key_event->scancode = (uint8_t)(msg->data.key.scancode & 0xFF);
            key_event->modifier = (uint8_t)(msg->data.key.modifier & 0xFF);

            // Convert scancode to character. The Tab5 built-in keyboard sets
            // force_us because its HID codes are already US-resolved; every
            // other source follows the keyboard_layout setting.
            fmrb_keymap_layout_t decode_layout = msg->data.key.force_us
                ? FMRB_KEYMAP_LAYOUT_US
                : fmrb_keymap_get_layout();
            key_event->character = fmrb_keymap_scancode_to_char(
                key_event->scancode,
                key_event->modifier,
                decode_layout
            );

            // Romaji to kana composition. This call site is the one place
            // every input source meets, so the layer sits here rather than in
            // each driver. It runs on both layouts: which keys reach it is a
            // keyboard question (half/full-width is JIS-only, Ctrl+Space
            // works anywhere), while the layout setting picks the symbol
            // table. With kana input off every key passes straight through,
            // and on a PC whose IME types for the apps it is not fed at all.
#if defined(FMRB_PLATFORM_NATIVE)
            if (!s_ime_on)
#endif
            {
                fmrb_kana_result_t kana;
                fmrb_kana_action_t action = fmrb_kana_feed(
                    msg->type == HOST_MSG_HID_KEY_DOWN,
                    key_event->scancode, key_event->modifier,
                    key_event->character, &kana);

                // With a kanji dictionary the kana become the reading being
                // typed (host_kanji.c) instead of going out at once.
                const bool kanji = host_kanji_engaged();
                // Committed kana go out first: when a key both completes a
                // pending "n" and means something itself (a space after
                // "kanji"), the kana belongs before it.
                if (!kanji) {
                    host_text_put((const char *)kana.out, kana.out_len);
                }
                // Every event on the two mode keys, whether or not it
                // changed anything. A key that "half works" is either not
                // arriving on every press or arriving as the wrong event
                // type (X11 delivers some locking keys as one alternating
                // event per press), and only the raw stream tells them
                // apart. Two keys nobody presses in bulk, so it stays.
                if (key_event->scancode == 0x35 || key_event->scancode == 0x88) {
                    FMRB_LOGI(TAG, "kana key sc=0x%02x %s mod=0x%02x -> mode=%d",
                              key_event->scancode,
                              msg->type == HOST_MSG_HID_KEY_DOWN ? "down" : "up",
                              key_event->modifier, (int)fmrb_kana_get_mode());
                }
                if (kana.mode_changed) {
                    // Rare (a keypress), and the one line that answers "the
                    // toggle key did nothing": it shows what the composer
                    // actually saw, modifiers included.
                    FMRB_LOGI(TAG, "kana mode=%d (sc=0x%02x mod=0x%02x)",
                              (int)fmrb_kana_get_mode(),
                              key_event->scancode, key_event->modifier);
#if defined(FMRB_PLATFORM_WASM)
                    // The kana keys (Ctrl+Space ...) reached the machine:
                    // Family mruby's kana input wins over what the page
                    // guessed about the browser's IME (doc/kanji_input K4b).
                    s_ime_on = false;
#endif
                    host_broadcast_kana_mode();
                    host_kanji_mode_changed(routing.target_pid);
                }
                if (kanji) {
                    host_kanji_action_t ka = host_kanji_key(
                        routing.target_pid, msg->type == HOST_MSG_HID_KEY_DOWN,
                        key_event->scancode, key_event->modifier,
                        key_event->character, action, &kana);
                    if (ka == HOST_KANJI_CONSUME) {
                        break;
                    }
                    action = (ka == HOST_KANJI_CLEAR_CHAR) ? FMRB_KANA_COMPOSE
                                                           : FMRB_KANA_PASS;
                }
                if (action == FMRB_KANA_CONSUME) {
                    break;
                }
                if (action == FMRB_KANA_COMPOSE) {
                    // Scancode and keycode still go through - games read
                    // those - but the romaji letter itself must not appear
                    // as text.
                    key_event->character = 0;
                }
            }

            // Behind text this key made that the app has not taken yet (a
            // vowel's kana, a kanji commit): it goes out after the text.
            if (host_text_pending()) {
                host_text_hold_key(key_event);
                break;
            }
            // Send directly to focused window (current HID target).
            // Bounded wait only: this task is the single pump for input,
            // gfx and audio, and the target queue is 64 deep -- if it is
            // full the app has already been wedged for seconds, and
            // waiting here freezes every other stream with it.
            fmrb_err_t ret = fmrb_msg_send(routing.target_pid, &hid_msg, 200);
            if (ret != FMRB_OK) {
                FMRB_LOGW(TAG, "Keyboard event dropped: PID %d queue full", routing.target_pid);
            }
            break;
        }

#if defined(HOST_TEXT_IN)
        case HOST_MSG_HID_TEXT: {
            // Text the PC's (the browser's) IME committed: kept, and sent on to
            // the focused app as one-byte key events, like a composed kana, as
            // fast as its queue takes them (host_text_pump).
            int len = msg->data.text.len;
            if (len > HOST_TEXT_CHUNK) len = HOST_TEXT_CHUNK;
            host_text_append(msg->data.text.bytes, len);
            host_text_pump();
            break;
        }
#endif

        case HOST_MSG_KANJI_RESULT:
            host_kanji_result(msg->data.kanji.seq);
            host_replay_deferred_keys();
            break;

        case HOST_MSG_HID_MOUSE_MOVE: {
            int x = msg->data.mouse_move.x;
            int y = msg->data.mouse_move.y;

            // Show cursor on first mouse event (only after Ruby has
            // enabled it via fmrb_host_enable_cursor; keeps the boot
            // animation free of a stray cursor).
            if (!g_cursor_shown && g_cursor_enabled) {
                g_cursor_shown = true;
                host_apply_cursor();
                FMRB_LOGI(TAG, "First mouse event: cursor %s", g_cursor_hidden ? "hidden by the app" : "shown");
            }
            host_send_cursor_position(x, y);


            // Forward mouse move to Kernel for drag and drop handling
            // Kernel will forward to target app if not dragging
            fmrb_msg_t hid_msg = {
                .type = FMRB_MSG_TYPE_HID_EVENT,
                .src_pid = PROC_ID_HOST,
                .size = 6  // subtype(1) + button(1) + x(2) + y(2)
            };
            hid_msg.data[0] = HID_MSG_MOUSE_MOVE;  // subtype
            hid_msg.data[1] = 0;  // button (not used for move)
            hid_msg.data[2] = (uint8_t)(x & 0xFF);
            hid_msg.data[3] = (uint8_t)((x >> 8) & 0xFF);
            hid_msg.data[4] = (uint8_t)(y & 0xFF);
            hid_msg.data[5] = (uint8_t)((y >> 8) & 0xFF);

            // Mouse move events can be dropped if queue is full (already
            // rate-limited to 33ms). 50ms bound keeps the pump responsive
            // while the >30ms warn below stays useful as a backlog tripwire.
            uint32_t send_start_ms = (uint32_t)fmrb_hal_time_get_ms();
            fmrb_err_t ret = fmrb_msg_send(PROC_ID_KERNEL, &hid_msg, 50);
            uint32_t send_ms = (uint32_t)fmrb_hal_time_get_ms() - send_start_ms;
            if (send_ms > 30) {
                // Kernel queue backlog indicator: send should be instant
                FMRB_LOGW(TAG, "Mouse move send to Kernel blocked %lums",
                          (unsigned long)send_ms);
            }
            if (ret != FMRB_OK) {
                // Silently drop - mouse moves are high-frequency and already rate-limited
                FMRB_LOGD(TAG, "Mouse move dropped (Kernel queue full)");
            }
            break;
        }

        case HOST_MSG_HID_MOUSE_CLICK: {
            int x = msg->data.mouse_click.x;
            int y = msg->data.mouse_click.y;
        int button = msg->data.mouse_click.button;
            int state = msg->data.mouse_click.state;

            FMRB_LOGD(TAG, "Mouse click: button=%d, pos=(%d,%d), state=%s - forwarding to Kernel for hit test",
                     button, x, y, state ? "pressed" : "released");

            // Forward mouse click to Kernel for window hit testing
            fmrb_msg_t kernel_msg = {
                .type = FMRB_MSG_TYPE_HID_EVENT,
                .src_pid = PROC_ID_HOST,
                .size = sizeof(fmrb_hid_mouse_button_event_t)
            };
            fmrb_hid_mouse_button_event_t *mouse_btn = (fmrb_hid_mouse_button_event_t*)kernel_msg.data;
            mouse_btn->subtype = state ? HID_MSG_MOUSE_BUTTON_DOWN : HID_MSG_MOUSE_BUTTON_UP;
            mouse_btn->button = button;
            mouse_btn->x = x;
            mouse_btn->y = y;

            // Send to Kernel for hit testing and routing. Bounded wait
            // only (see the keyboard case above): a full kernel queue
            // means the pipeline is already jammed, and blocking the pump
            // turns a stall into a system-wide freeze.
            fmrb_err_t ret = fmrb_msg_send(PROC_ID_KERNEL, &kernel_msg, 200);
            if (ret != FMRB_OK) {
                FMRB_LOGW(TAG, "Mouse click dropped: Kernel queue full");
            }
            break;
        }

        case HOST_MSG_HID_MOUSE_WHEEL: {
            int x = msg->data.mouse_wheel.x;
            int y = msg->data.mouse_wheel.y;
            int delta = msg->data.mouse_wheel.delta;

            FMRB_LOGD(TAG, "Mouse wheel: delta=%d pos=(%d,%d)", delta, x, y);

            // Straight to the Kernel, which hands it to the focused window --
            // no hit test, unlike a click (doc/mouse_wheel/plan.md).
            fmrb_msg_t kernel_msg = {
                .type = FMRB_MSG_TYPE_HID_EVENT,
                .src_pid = PROC_ID_HOST,
                .size = sizeof(fmrb_hid_mouse_wheel_event_t)
            };
            fmrb_hid_mouse_wheel_event_t *wheel = (fmrb_hid_mouse_wheel_event_t*)kernel_msg.data;
            wheel->subtype = HID_MSG_MOUSE_WHEEL;
            wheel->delta = (int8_t)delta;
            wheel->x = x;
            wheel->y = y;

            // Bounded wait like the click above. A dropped notch is a turn of
            // the wheel that did nothing, so it is worth a warning.
            fmrb_err_t ret = fmrb_msg_send(PROC_ID_KERNEL, &kernel_msg, 200);
            if (ret != FMRB_OK) {
                FMRB_LOGW(TAG, "Mouse wheel dropped: Kernel queue full");
            }
            break;
        }

        case HOST_MSG_HID_GAMEPAD_BUTTON: {
            FMRB_LOGD(TAG, "Gamepad button: id=%d, button=%d, state=%s",
                     msg->data.gamepad_button.gamepad_id,
                     msg->data.gamepad_button.button_num,
                     msg->data.gamepad_button.state ? "pressed" : "released");

            fmrb_hid_routing_t routing;
            if (fmrb_kernel_get_hid_routing(&routing) != FMRB_OK) {
                break;
            }
            if (!routing.routing_enabled || routing.target_pid == 0xFF) {
                break;
            }

            fmrb_msg_t hid_msg = {
                .type = FMRB_MSG_TYPE_HID_EVENT,
                .src_pid = PROC_ID_HOST,
                .size = sizeof(fmrb_hid_gamepad_button_event_t)
            };
            fmrb_hid_gamepad_button_event_t *btn_event =
                (fmrb_hid_gamepad_button_event_t*)hid_msg.data;
            btn_event->subtype = msg->data.gamepad_button.state
                ? HID_MSG_GAMEPAD_BUTTON_DOWN : HID_MSG_GAMEPAD_BUTTON_UP;
            btn_event->gamepad_id = (uint8_t)msg->data.gamepad_button.gamepad_id;
            btn_event->button_num = (uint8_t)msg->data.gamepad_button.button_num;

            // Bounded wait only (see the keyboard case above).
            fmrb_err_t ret = fmrb_msg_send(routing.target_pid, &hid_msg, 200);
            if (ret != FMRB_OK) {
                FMRB_LOGW(TAG, "Gamepad button event dropped: PID %d queue full",
                         routing.target_pid);
            }
            break;
        }

        case HOST_MSG_HID_GAMEPAD_AXIS: {
            FMRB_LOGD(TAG, "Gamepad axis: id=%d, axis=%d, value=%d",
                     msg->data.gamepad_axis.gamepad_id,
                     msg->data.gamepad_axis.axis_num,
                     msg->data.gamepad_axis.value);

            fmrb_hid_routing_t routing;
            if (fmrb_kernel_get_hid_routing(&routing) != FMRB_OK) {
                break;
            }
            if (!routing.routing_enabled || routing.target_pid == 0xFF) {
                break;
            }

            fmrb_msg_t hid_msg = {
                .type = FMRB_MSG_TYPE_HID_EVENT,
                .src_pid = PROC_ID_HOST,
                .size = sizeof(fmrb_hid_gamepad_axis_event_t)
            };
            fmrb_hid_gamepad_axis_event_t *axis_event =
                (fmrb_hid_gamepad_axis_event_t*)hid_msg.data;
            axis_event->subtype = HID_MSG_GAMEPAD_AXIS;
            axis_event->gamepad_id = (uint8_t)msg->data.gamepad_axis.gamepad_id;
            axis_event->axis_num = (uint8_t)msg->data.gamepad_axis.axis_num;
            axis_event->value = (int16_t)msg->data.gamepad_axis.value;

            // Axis events can be dropped if queue is full (high-frequency)
            fmrb_msg_send(routing.target_pid, &hid_msg, 0);
            break;
        }

        default:
            FMRB_LOGW(TAG, "Unknown message type: %d", msg->type);
            break;
    }
}

// ---- Slow loop passes (doc/kanji_input/report/k3c_input_stall.md) ---------
//
// This task is the single pump for input, drawing and audio: a pass that
// takes long holds the mouse cursor and the keys with it. Passes over
// HOST_SLOW_PASS_MS are counted and reported at most every 5 s, with the
// longest one, so a freeze shows in the log with its time.
#define HOST_SLOW_PASS_MS 100
#define HOST_SLOW_REPORT_MS 5000

// PSRAM: the internal RAM budget has no room for new statics.
FMRB_EXT_RAM_BSS_ATTR static uint32_t s_slow_n, s_slow_max_ms, s_slow_max_msgs;
FMRB_EXT_RAM_BSS_ATTR static uint32_t s_slow_report_ms;

static void host_note_pass(uint32_t start_ms, uint32_t msgs)
{
    uint32_t now = (uint32_t)fmrb_hal_time_get_ms();
    uint32_t took = now - start_ms;
    if (took >= HOST_SLOW_PASS_MS) {
        s_slow_n++;
        if (took > s_slow_max_ms) {
            s_slow_max_ms = took;
            s_slow_max_msgs = msgs;
        }
    }
    if (s_slow_n && now - s_slow_report_ms >= HOST_SLOW_REPORT_MS) {
        FMRB_LOGI(TAG, "slow loop passes: n=%u max=%ums (msgs=%u)",
                  (unsigned)s_slow_n, (unsigned)s_slow_max_ms,
                  (unsigned)s_slow_max_msgs);
        s_slow_n = 0;
        s_slow_max_ms = 0;
        s_slow_report_ms = now;
    }
}

/**
 * Host task main loop
 */
static void fmrb_host_task(void *pvParameters)
{
    FMRB_LOGI(TAG, "Host task started");
    fmrb_mem_log_boot_snapshot("host_task_entry");

    // Initialize Gfx Audio subsystems
    int result = init_gfx_audio();
    if (result < 0) {
        FMRB_LOGE(TAG, "Host task initialization failed, suspending task");
        vTaskSuspend(NULL);
        return;
    }
    // Signal that host task initialization is complete
    host_audio_save_init();
    FMRB_LOGI(TAG, "Host task initialized");
    fmrb_mem_log_boot_snapshot("gfx_audio_init");
    fmrb_host_set_ready();

    fmrb_msg_t msg;
    fmrb_tick_t xLastUpdate = fmrb_task_get_tick_count();
    const fmrb_tick_t xUpdatePeriod = FMRB_MS_TO_TICKS(16);  // 16ms周期で定期更新

    while (1) {
        // Drain message queue (first wait up to 10ms, then non-blocking)
        bool first = true;
        uint32_t pass_msgs = 0;
        uint32_t pass_start_ms = 0;
        while (fmrb_msg_receive(PROC_ID_HOST, &msg, first ? 10 : 0) == FMRB_OK) {
            // The pass is timed from its first message: the idle wait above
            // is not work.
            if (first) pass_start_ms = (uint32_t)fmrb_hal_time_get_ms();
            host_task_process_message(&msg);
            first = false;
            pass_msgs++;
        }
        if (first) pass_start_ms = (uint32_t)fmrb_hal_time_get_ms();

        // Coalesced save of the mute and volume (doc/reference/audio_output.md).
        host_audio_save_tick();

        // The kanji conversion line, and keys held for a lookup that ended
        // without an answer (doc/kanji_input).
        host_kanji_tick();
        host_text_pump();
        host_replay_deferred_keys();

#if defined(FMRB_PLATFORM_NATIVE)
        keys_tick();
#endif
#if defined(HOST_TEXT_IN)
        ime_tick();
#endif

        // File transfer interleaving: send one chunk per loop iteration
        // This ensures GFX commands are processed between chunks
        file_transfer_process_step();

        // Process incoming IPC messages (ACK/NACK responses)
        // This MUST be called regularly to receive responses for sync requests
        fmrb_transport_process();

        // Trailing flush of throttled mouse move so the cursor settles at the
        // exact stopped position (otherwise the last event in a burst is dropped
        // and never reaches WROVER).
        fmrb_host_flush_pending_mouse_move();
        host_note_pass(pass_start_ms, pass_msgs);

        // Periodic update processing
        fmrb_tick_t now = fmrb_task_get_tick_count();
        if ((now - xLastUpdate) >= xUpdatePeriod) {
            //uint32_t delta_ms = pdTICKS_TO_MS(now - xLastUpdate);

            // Dispatch update to application
            //fmrb_app_dispatch_update(delta_ms);

            xLastUpdate = now;
        }
    }

    FMRB_LOGI(TAG, "Host task terminated");
}

/**
 * Initialize the host task
 */
int fmrb_host_task_init(void)
{
    // Create GFX queue flow control semaphore
    // Initial count: FMRB_HOST_GFX_AVAILABLE_SLOTS (96)
    // This reserves FMRB_HOST_HID_RESERVED_SLOTS (32) for HID events
    g_host_gfx_queue_semaphore = fmrb_semaphore_create_counting(
        FMRB_HOST_GFX_AVAILABLE_SLOTS,  // Max count
        FMRB_HOST_GFX_AVAILABLE_SLOTS   // Initial count
    );
    if (!g_host_gfx_queue_semaphore) {
        FMRB_LOGE(TAG, "Failed to create GFX queue semaphore");
        return -1;
    }
    FMRB_LOGI(TAG, "Created GFX queue semaphore: %d available slots (reserving %d for HID)",
              FMRB_HOST_GFX_AVAILABLE_SLOTS, FMRB_HOST_HID_RESERVED_SLOTS);

    g_mouse_throttle_mutex = fmrb_semaphore_create_mutex();
    if (!g_mouse_throttle_mutex) {
        FMRB_LOGE(TAG, "Failed to create mouse throttle mutex");
        fmrb_semaphore_delete(g_host_gfx_queue_semaphore);
        g_host_gfx_queue_semaphore = NULL;
        return -1;
    }

    // Register host task's message queue
    fmrb_msg_queue_config_t queue_config = {
        .queue_length = FMRB_HOST_MSG_QUEUE_LEN,
        .message_size = sizeof(fmrb_msg_t)
    };

    fmrb_err_t hal_ret = fmrb_msg_create_queue(PROC_ID_HOST, &queue_config);
    if (hal_ret != FMRB_OK) {
        FMRB_LOGE(TAG, "Failed to create host message queue: %d", hal_ret);
        fmrb_semaphore_delete(g_host_gfx_queue_semaphore);
        g_host_gfx_queue_semaphore = NULL;
        fmrb_semaphore_delete(g_mouse_throttle_mutex);
        g_mouse_throttle_mutex = NULL;
        return -1;
    }

    // Create host task
    fmrb_base_type_t result = fmrb_task_create_ex(
        fmrb_host_task,
        "fmrb_host",
        FMRB_HOST_TASK_STACK_SIZE,
        NULL,
        FMRB_HOST_TASK_PRIORITY,
        &g_host_task_handle,
        FMRB_HOST_TASK_FLAGS
    );

    if (result != FMRB_PASS) {
        FMRB_LOGE(TAG, "Failed to create host task");
        fmrb_msg_delete_queue(PROC_ID_HOST);
        fmrb_semaphore_delete(g_host_gfx_queue_semaphore);
        g_host_gfx_queue_semaphore = NULL;
        return -1;
    }

    // Everything the queue needs is up, so hand the semaphore to the shared
    // submit path: from here on every language binding meters its drawing
    // through this one semaphore. The error paths above bail out before this,
    // leaving fmrb_gfx with no semaphore rather than a deleted one.
    fmrb_gfx_set_flow_semaphore(g_host_gfx_queue_semaphore);

    return 0;
}

/**
 * Deinitialize the host task
 */
void fmrb_host_task_deinit(void)
{
    FMRB_LOGI(TAG, "Deinitializing host task...");

    if (g_host_task_handle) {
        fmrb_task_delete(g_host_task_handle);
        g_host_task_handle = 0;
    }

    // Delete host task's message queue
    fmrb_msg_delete_queue(PROC_ID_HOST);

    // Delete GFX queue semaphore
    if (g_host_gfx_queue_semaphore) {
        fmrb_gfx_set_flow_semaphore(NULL);
        fmrb_semaphore_delete(g_host_gfx_queue_semaphore);
        g_host_gfx_queue_semaphore = NULL;
    }

    if (g_mouse_throttle_mutex) {
        fmrb_semaphore_delete(g_mouse_throttle_mutex);
        g_mouse_throttle_mutex = NULL;
    }

    FMRB_LOGI(TAG, "Host task deinitialized");
}

/**
 * Send a host message
 */
static int fmrb_host_send_message(const host_message_t *msg)
{
    // Wrap host message in fmrb_msg_t format
    // Use a dummy type (not FMRB_MSG_TYPE_HID_EVENT which is for app->app messages)
    // host_task_process_message will extract host_message_t from hal_msg->data
    fmrb_msg_t hal_msg = {
        .type = FMRB_MSG_TYPE_MAX,  // Internal host message marker
        .src_pid = PROC_ID_HOST,
        .size = sizeof(host_message_t)
    };
    memcpy(hal_msg.data, msg, sizeof(host_message_t));

    fmrb_err_t result = fmrb_msg_send(PROC_ID_HOST, &hal_msg, 10);
    if (result != FMRB_OK) {
        // Silently drop mouse move events on queue full
        if (msg->type == HOST_MSG_HID_MOUSE_MOVE) {
            return -1;
        }
        FMRB_LOGW(TAG, "Failed to send host message: type=%d, err=%d", msg->type, result);
        return -1;
    }

    return 0;
}

/**
 * Convenience functions for sending specific message types
 */

static int host_send_key(host_msg_type_t type, int key_code, int scancode,
                         int modifier, int force_us)
{
    FMRB_LOGD(TAG, "%s: code=%d scan=%d mod=0x%x us=%d",
              type == HOST_MSG_HID_KEY_DOWN ? "KEY_DOWN" : "KEY_UP",
              key_code, scancode, modifier, force_us);
#if defined(FMRB_MODERN_RESOLUTIONS)
    s_shift_down = (modifier & (FMRB_KEYMAP_MOD_LSHIFT | FMRB_KEYMAP_MOD_RSHIFT)) != 0;
#endif
    host_message_t msg = {
        .type = type,
        .data.key.key_code = key_code,
        .data.key.scancode = scancode,
        .data.key.modifier = modifier,
        .data.key.force_us = force_us
    };
    return fmrb_host_send_message(&msg);
}

int fmrb_host_send_key_down(int key_code, int scancode, int modifier)
{
    return host_send_key(HOST_MSG_HID_KEY_DOWN, key_code, scancode, modifier, 0);
}

int fmrb_host_send_key_up(int key_code, int scancode, int modifier)
{
    return host_send_key(HOST_MSG_HID_KEY_UP, key_code, scancode, modifier, 0);
}

// Same, but force US-layout decoding (see host_message_t .key.force_us). For
// the Tab5 built-in keyboard, whose HID codes are US-resolved by the device.
int fmrb_host_send_key_down_us(int key_code, int scancode, int modifier)
{
    return host_send_key(HOST_MSG_HID_KEY_DOWN, key_code, scancode, modifier, 1);
}

int fmrb_host_send_key_up_us(int key_code, int scancode, int modifier)
{
    return host_send_key(HOST_MSG_HID_KEY_UP, key_code, scancode, modifier, 1);
}

#if defined(HOST_TEXT_IN)
int fmrb_host_send_text(const char *utf8, int len)
{
    // Back-pressure, not loss: the input task waits while the host task's
    // text buffer could not take this chunk (doc/kanji_input K4c). The input
    // events behind the text wait with it, which keeps their order.
    int sent = 0;
    while (len > 0) {
        host_message_t msg = { .type = HOST_MSG_HID_TEXT };
        int n = len > HOST_TEXT_CHUNK ? HOST_TEXT_CHUNK : len;
        msg.data.text.len = n;
        memcpy(msg.data.text.bytes, utf8, (size_t)n);
        while (__atomic_load_n(&s_text_inflight, __ATOMIC_ACQUIRE) + (uint32_t)n > HOST_TEXT_FIFO) {
            fmrb_task_delay_ms(5);
        }
        host_text_reserve((uint32_t)n);
        int tries = 0;
        while (fmrb_host_send_message(&msg) != 0) {
            if (++tries >= 100) {
                host_text_settle((uint32_t)n);
                return -1;
            }
            fmrb_task_delay_ms(5);
        }
        utf8 += n;
        len -= n;
        sent += n;
    }
    return sent;
}
#endif

void fmrb_host_kanji_result(uint32_t seq)
{
    host_message_t msg = { .type = HOST_MSG_KANJI_RESULT };
    msg.data.kanji.seq = seq;
    // Not dropped quietly: a lost answer leaves the reading waiting until the
    // host task gives up on it (host_kanji_tick), so retry a while first.
    for (int i = 0; i < 20; i++) {
        if (fmrb_host_send_message(&msg) == 0) return;
        fmrb_task_delay_ms(10);
    }
}

int fmrb_host_send_mouse_move(int x, int y)
{
    // Leading + trailing throttle. Inside the active window we buffer the
    // latest (x,y) so the trailing flush in host_task main loop can deliver
    // the final stopped position even if no further events arrive.
    bool should_send = false;
    if (g_mouse_throttle_mutex) {
        fmrb_semaphore_take(g_mouse_throttle_mutex, FMRB_MAX_DELAY);
    }
    uint32_t now_ms = (uint32_t)fmrb_hal_time_get_ms();
    if (now_ms - g_mouse_last_send_ms >= MOUSE_MOVE_THROTTLE_MS) {
        g_mouse_last_send_ms = now_ms;
        g_mouse_pending_valid = false;
        should_send = true;
    } else {
        g_mouse_pending_x = x;
        g_mouse_pending_y = y;
        g_mouse_pending_valid = true;
    }
    if (g_mouse_throttle_mutex) {
        fmrb_semaphore_give(g_mouse_throttle_mutex);
    }
    if (!should_send) {
        return 0;
    }

    FMRB_LOGD(TAG, "MOUSE_MOVE: x=%d y=%d", x, y);
    host_message_t msg = {
        .type = HOST_MSG_HID_MOUSE_MOVE,
        .data.mouse_move.x = x,
        .data.mouse_move.y = y
    };
    return fmrb_host_send_message(&msg);
}

// Must be called from host_task context only. Bypasses the host message queue
// and invokes the processing path directly: a self-send via fmrb_msg_send would
// risk a 10ms stall if the queue ever filled (host_task is the sole consumer)
// and would also consume a HID slot that USB/BLE producers depend on.
static void fmrb_host_flush_pending_mouse_move(void)
{
    if (!g_mouse_throttle_mutex) {
        return;
    }
    int x = 0, y = 0;
    bool should_send = false;
    fmrb_semaphore_take(g_mouse_throttle_mutex, FMRB_MAX_DELAY);
    uint32_t now_ms = (uint32_t)fmrb_hal_time_get_ms();
    if (g_mouse_pending_valid && (now_ms - g_mouse_last_send_ms) >= MOUSE_MOVE_THROTTLE_MS) {
        x = g_mouse_pending_x;
        y = g_mouse_pending_y;
        g_mouse_pending_valid = false;
        g_mouse_last_send_ms = now_ms;
        should_send = true;
    }
    fmrb_semaphore_give(g_mouse_throttle_mutex);

    if (should_send) {
        FMRB_LOGD(TAG, "MOUSE_MOVE flush: x=%d y=%d", x, y);
        host_message_t msg = {
            .type = HOST_MSG_HID_MOUSE_MOVE,
            .data.mouse_move.x = x,
            .data.mouse_move.y = y
        };
        host_task_process_host_message(&msg);
    }
}

int fmrb_host_send_mouse_wheel(int x, int y, int delta)
{
    if (delta == 0) {
        return 0;
    }
    FMRB_LOGD(TAG, "MOUSE_WHEEL: x=%d y=%d delta=%d", x, y, delta);
    host_message_t msg = {
        .type = HOST_MSG_HID_MOUSE_WHEEL,
        .data.mouse_wheel.x = x,
        .data.mouse_wheel.y = y,
        .data.mouse_wheel.delta = delta
    };
    return fmrb_host_send_message(&msg);
}

int fmrb_host_send_mouse_click(int x, int y, int button, int state)
{
    FMRB_LOGD(TAG, "MOUSE_CLICK: x=%d y=%d btn=%d state=%d", x, y, button, state);
    host_message_t msg = {
        .type = HOST_MSG_HID_MOUSE_CLICK,
        .data.mouse_click.x = x,
        .data.mouse_click.y = y,
        .data.mouse_click.button = button,
        .data.mouse_click.state = state
    };
    return fmrb_host_send_message(&msg);
}

int fmrb_host_send_gamepad_button(int gamepad_id, int button_num, int state)
{
    host_message_t msg = {
        .type = HOST_MSG_HID_GAMEPAD_BUTTON,
        .data.gamepad_button.gamepad_id = gamepad_id,
        .data.gamepad_button.button_num = button_num,
        .data.gamepad_button.state = state
    };
    return fmrb_host_send_message(&msg);
}

int fmrb_host_send_gamepad_axis(int gamepad_id, int axis_num, int value)
{
    host_message_t msg = {
        .type = HOST_MSG_HID_GAMEPAD_AXIS,
        .data.gamepad_axis.gamepad_id = gamepad_id,
        .data.gamepad_axis.axis_num = axis_num,
        .data.gamepad_axis.value = value
    };
    return fmrb_host_send_message(&msg);
}

void fmrb_host_get_gfx_counters(uint32_t *out_cmds, uint32_t *out_presents)
{
    // Single volatile read each; on supported platforms aligned 32-bit access
    // is atomic, so no lock is required for snapshot consistency at the byte
    // level. The pair may differ by at most one Host Task batch between reads,
    // which is acceptable for monitoring purposes.
    if (out_cmds)     *out_cmds     = g_gfx_cum_cmds;
    if (out_presents) *out_presents = g_gfx_cum_presents;
}
