/**
 * @file fmrb_basic.cpp
 * @brief Adapter between the fmruby app task and the BASIC interpreter core
 *
 * Everything fmruby specific lives here: the per task memory pool, the console
 * output callback, the app exit signal and the graphics extension. The core
 * itself (core/) stays free of IDF and fmruby headers.
 */

#include "fmrb_basic.h"

#include <cstring>

#include "basic_core.hpp"
#include "basic_charset.hpp"

// fmrb_app.h has no extern "C" guard of its own (it is a C only header).
extern "C" {
#include "fmrb_app.h"
#include "fmrb_hal_file.h"
#include "fmrb_hid_msg.h"
}

#include "fmrb_msg.h"

extern "C" {
#include "audio_commands.h"
}

#include "fmrb_log.h"
#include "fmrb_mem.h"
#include "fmrb_rtos.h"

#include <cstring>
#include <new>

static const char* TAG = "fmrb_basic";

// Output reaches the console one line at a time (basic_output_cb_t takes a
// string), so put_char() accumulates until a newline.
#define FMRB_BASIC_OUT_LINE_MAX 160

struct basic_state {
    fmrb_mem_handle_t mem_handle;
    fmrb_basic::interpreter* core;
    void* core_storage;

    basic_output_cb_t output_cb;
    void* output_user_data;
    basic_input_cb_t input_cb;
    void* input_user_data;
    basic_gfx_ops_t gfx;
    basic_screen_ops_t screen;
    basic_sprite_ops_t sprite;
    fmrb_basic::interpreter* core_for_keys;

    // Controller state assembled from HID events. The keyboard stands in for
    // a pad so a game can be driven from the headless harness (phase_b3 T3-4).
    uint8_t pad_stick[2];
    uint8_t pad_trigger[2];
    uint8_t beep_frames;

    // The app the sound commands are sent for. Kept here rather than read
    // from fmrb_current(): a forced kill closes the state from the killer's
    // task (see fmrb_basic_close).
    fmrb_proc_id_t app_id;
    // Set once fmrb_basic_run has switched the sound off at the end.
    bool sound_stopped;

    char out_line[FMRB_BASIC_OUT_LINE_MAX];
    size_t out_len;
};

namespace {

void flush_output(basic_state* state, bool with_newline) {
    if (state->out_len == 0 && !with_newline) {
        return;
    }
    if (with_newline && state->out_len < FMRB_BASIC_OUT_LINE_MAX - 1) {
        state->out_line[state->out_len++] = '\n';
    }
    state->out_line[state->out_len] = '\0';
    if (state->output_cb) {
        state->output_cb(state->output_user_data, state->out_line);
    } else if (!state->screen.cell && state->out_len > 1) {
        // Headless: no console and no screen, so the log is the only output
        // there is. A program with a screen keeps its text there -- mirroring
        // every PRINT into the log floods it (a game loop printing its score
        // with a trailing ';' never sends a newline, so this arrived as an
        // unbroken run of "SCORE 0 SCORE 0 ..." several times a second) and
        // _SCRDUMP already gives the harness the screen contents.
        state->out_line[state->out_len - 1] = '\0';
        FMRB_LOGI(TAG, "PRINT: %s", state->out_line);
    }
    state->out_len = 0;
}

void* host_alloc(void* user, size_t size) {
    basic_state* state = static_cast<basic_state*>(user);
    return fmrb_malloc(state->mem_handle, size);
}

void host_dealloc(void* user, void* ptr) {
    basic_state* state = static_cast<basic_state*>(user);
    if (ptr) {
        fmrb_free(state->mem_handle, ptr);
    }
}

void host_put_char(void* user, char c) {
    basic_state* state = static_cast<basic_state*>(user);
    if (c == '\n') {
        flush_output(state, true);
        return;
    }
    if (state->out_len >= FMRB_BASIC_OUT_LINE_MAX - 2) {
        flush_output(state, true);
    }
    state->out_line[state->out_len++] = c;
}

int host_read_line(void* user, char* buf, size_t buf_size) {
    basic_state* state = static_cast<basic_state*>(user);
    flush_output(state, false);  // show the prompt before blocking
    if (!state->input_cb) {
        return -1;
    }
    return state->input_cb(state->input_user_data, buf, buf_size);
}

uint32_t host_ticks_ms(void* user) {
    (void)user;
    return static_cast<uint32_t>(fmrb_task_get_tick_count()) * portTICK_PERIOD_MS;
}

void host_sleep_ms(void* user, uint32_t ms) {
    (void)user;
    fmrb_task_delay_ms(ms);
}

// Keyboard stand in for the controller (compat_plan sec 5.5): the arrow keys
// are the D-pad, Z / X / Enter / Space are A / B / START / SELECT. Scancodes
// are USB HID usage ids, which is what the HID event carries.
#define SCAN_RIGHT  79
#define SCAN_LEFT   80
#define SCAN_DOWN   81
#define SCAN_UP     82
#define SCAN_Z      29
#define SCAN_X      27
#define SCAN_ENTER  40
#define SCAN_SPACE  44
// Esc has no character in the key table (main/drivers/usb/fmrb_keymap.c), so
// the event arrives with character 0. Family BASIC's ESC key reads as
// CHR$(27) from INKEY$; only the BASIC app gives it that character, which
// leaves every other app's Esc as it was.
#define SCAN_ESC    41
#define FB_CODE_ESC 27

// Bit layout of STICK / STRIG (core_spec sec 11).
#define PAD_RIGHT   0x01
#define PAD_LEFT    0x02
#define PAD_DOWN    0x04
#define PAD_UP      0x08
#define PAD_START   0x01
#define PAD_SELECT  0x02
#define PAD_B       0x04
#define PAD_A       0x08

static void apply_key_to_pad(basic_state* state, uint8_t scancode, bool down) {
    uint8_t stick_bit = 0;
    uint8_t trigger_bit = 0;
    switch (scancode) {
        case SCAN_RIGHT: stick_bit = PAD_RIGHT; break;
        case SCAN_LEFT: stick_bit = PAD_LEFT; break;
        case SCAN_DOWN: stick_bit = PAD_DOWN; break;
        case SCAN_UP: stick_bit = PAD_UP; break;
        case SCAN_Z: trigger_bit = PAD_A; break;
        case SCAN_X: trigger_bit = PAD_B; break;
        case SCAN_ENTER: trigger_bit = PAD_START; break;
        case SCAN_SPACE: trigger_bit = PAD_SELECT; break;
        default: return;
    }
    if (down) {
        state->pad_stick[0] = (uint8_t)(state->pad_stick[0] | stick_bit);
        state->pad_trigger[0] = (uint8_t)(state->pad_trigger[0] | trigger_bit);
    } else {
        state->pad_stick[0] = (uint8_t)(state->pad_stick[0] & ~stick_bit);
        state->pad_trigger[0] = (uint8_t)(state->pad_trigger[0] & ~trigger_bit);
    }
}

// Gamepad buttons, using the common SDL layout (0 = A, 1 = B, 6 = SELECT,
// 7 = START); axis 0/1 are the stick with a wide dead zone.
static void apply_button_to_pad(basic_state* state, uint8_t pad, uint8_t button,
                                bool down) {
    if (pad > 1) {
        return;
    }
    uint8_t bit = 0;
    switch (button) {
        case 0: bit = PAD_A; break;
        case 1: bit = PAD_B; break;
        case 6: bit = PAD_SELECT; break;
        case 7: bit = PAD_START; break;
        default: return;
    }
    if (down) {
        state->pad_trigger[pad] = (uint8_t)(state->pad_trigger[pad] | bit);
    } else {
        state->pad_trigger[pad] = (uint8_t)(state->pad_trigger[pad] & ~bit);
    }
}

static void apply_axis_to_pad(basic_state* state, uint8_t pad, uint8_t axis,
                              int16_t value) {
    if (pad > 1 || axis > 1) {
        return;
    }
    const int16_t dead_zone = 8000;
    const uint8_t low = (axis == 0) ? PAD_LEFT : PAD_UP;
    const uint8_t high = (axis == 0) ? PAD_RIGHT : PAD_DOWN;
    uint8_t bits = (uint8_t)(state->pad_stick[pad] & ~(low | high));
    if (value < -dead_zone) {
        bits = (uint8_t)(bits | low);
    } else if (value > dead_zone) {
        bits = (uint8_t)(bits | high);
    }
    state->pad_stick[pad] = bits;
}

static void service_beep(basic_state* state);

bool host_on_tick(void* user) {
    basic_state* state = static_cast<basic_state*>(user);

    // Drain HID events so INKEY$ and STICK/STRIG see input while a program is
    // running.
    fmrb_app_task_context_t* ctx = fmrb_current();
    if (ctx && state->core_for_keys) {
        fmrb_msg_t msg;
        while (fmrb_msg_receive(static_cast<fmrb_proc_id_t>(ctx->app_id), &msg, 0) ==
               FMRB_OK) {
            if (msg.type != FMRB_MSG_TYPE_HID_EVENT) {
                // This loop owns the queue, so a kernel stop request would be
                // dropped here and only a forced kill could end the app. Hand
                // every other message to the exit latch before discarding it.
                fmrb_app_note_control_payload(ctx, static_cast<uint8_t>(msg.type),
                                              msg.data, msg.size);
                continue;
            }
            const uint8_t subtype = msg.data[0];
            if (subtype == HID_MSG_KEY_DOWN || subtype == HID_MSG_KEY_UP) {
                const fmrb_hid_key_event_t* key =
                    reinterpret_cast<const fmrb_hid_key_event_t*>(msg.data);
                apply_key_to_pad(state, key->scancode, subtype == HID_MSG_KEY_DOWN);
                if (subtype == HID_MSG_KEY_DOWN && key->character != 0) {
                    state->core_for_keys->push_key(fmrb_basic::unicode_to_fbcode(
                        static_cast<uint8_t>(key->character)));
                } else if (subtype == HID_MSG_KEY_DOWN && key->scancode == SCAN_ESC) {
                    state->core_for_keys->push_key(FB_CODE_ESC);
                }
            } else if (subtype == HID_MSG_GAMEPAD_BUTTON_DOWN ||
                       subtype == HID_MSG_GAMEPAD_BUTTON_UP) {
                const fmrb_hid_gamepad_button_event_t* pad =
                    reinterpret_cast<const fmrb_hid_gamepad_button_event_t*>(msg.data);
                apply_button_to_pad(state, pad->gamepad_id, pad->button_num,
                                    subtype == HID_MSG_GAMEPAD_BUTTON_DOWN);
            } else if (subtype == HID_MSG_GAMEPAD_AXIS) {
                const fmrb_hid_gamepad_axis_event_t* pad =
                    reinterpret_cast<const fmrb_hid_gamepad_axis_event_t*>(msg.data);
                apply_axis_to_pad(state, pad->gamepad_id, pad->axis_num, pad->value);
            }
        }
        for (uint8_t player = 0; player < 2; ++player) {
            state->core_for_keys->set_pad(player, state->pad_stick[player],
                                          state->pad_trigger[player]);
        }
    }

    service_beep(state);

    // Presenting is left to the frame clock (interpreter::frame_tick). This
    // used to present once per tick, which runs far more often than a frame
    // and so undid the frame pacing: the screen went out at whatever rate the
    // statement loop happened to tick at.

    // Cooperative exit: the kernel asks the app to stop by raising this flag.
    return !fmrb_app_poll_exit_signal(ctx);
}

void host_on_error(void* user, fmrb_basic::error_code code, int32_t line) {
    (void)user;
    FMRB_LOGE(TAG, "BASIC error %s (%s) at line %ld", fmrb_basic::error_mnemonic(code),
              fmrb_basic::error_message(code), static_cast<long>(line));
}

bool host_ext_statement(void* user, uint8_t tk, const fmrb_basic::basic_arg* args,
                        uint8_t argc) {
    basic_state* state = static_cast<basic_state*>(user);
    const fmrb_basic::token statement = static_cast<fmrb_basic::token>(tk);

    // fmruby specific graphics statements. Family BASIC screen, sprite and
    // sound statements land here too and are answered with "unsupported" until
    // the phase that implements them.
    switch (statement) {
        case fmrb_basic::token::cls:
            if (state->gfx.cls) {
                flush_output(state, false);
                state->gfx.cls(state->gfx.user_data);
                return true;
            }
            return false;
        case fmrb_basic::token::circle: {
            if (!state->gfx.circle || argc < 3) {
                return false;
            }
            const int16_t x = args[0].num;
            const int16_t y = args[1].num;
            const int16_t r = args[2].num;
            const uint8_t color = (argc > 3) ? static_cast<uint8_t>(args[3].num) : 0xFF;
            const bool filled = (argc > 4) ? (args[4].num != 0) : false;
            state->gfx.circle(state->gfx.user_data, x, y, r, color, filled);
            return true;
        }
        case fmrb_basic::token::present:
            if (state->gfx.present) {
                flush_output(state, false);
                state->gfx.present(state->gfx.user_data);
                return true;
            }
            return false;
        default:
            break;
    }
    return false;
}

void host_screen_cell(void* user, uint8_t x, uint8_t y, uint8_t code, uint8_t attr) {
    basic_state* state = static_cast<basic_state*>(user);
    if (state->screen.cell) {
        state->screen.cell(state->screen.user_data, x, y, code, attr);
    }
}

bool host_screen_fill(void* user, uint8_t code, uint8_t attr) {
    basic_state* state = static_cast<basic_state*>(user);
    if (state->screen.fill) {
        state->screen.fill(state->screen.user_data, code, attr);
        return true;
    }
    return false;
}

void host_screen_present(void* user) {
    basic_state* state = static_cast<basic_state*>(user);
    if (state->screen.present) {
        state->screen.present(state->screen.user_data);
    }
}

void host_screen_palette(void* user, uint8_t attr, uint8_t backdrop, uint8_t c1,
                         uint8_t c2, uint8_t c3) {
    basic_state* state = static_cast<basic_state*>(user);
    if (state->screen.palette) {
        state->screen.palette(state->screen.user_data, attr, backdrop, c1, c2, c3);
    }
}

// --- audio -----------------------------------------------------------------
//
// PLAY hands over a whole FMSQ sequence. The app -> host message payload is
// only 176 bytes, so the sequence is streamed with LOAD_BINARY_CHUNK (see
// phase_b3.md T3-5) and then started with PLAY_SLOT. Sending the chunks and
// the play command through the same queue keeps them in order, so no
// acknowledgement is needed.
#define FMRB_BASIC_MUSIC_SLOT 15
#define FMRB_BASIC_BEEP_FRAMES 6

static fmrb_err_t send_audio(const basic_state* state, const void* payload, size_t size) {
    if (size > FMRB_MAX_MSG_PAYLOAD_SIZE) {
        return FMRB_ERR_INVALID_PARAM;
    }
    fmrb_msg_t msg = {};
    msg.type = FMRB_MSG_TYPE_APP_AUDIO;
    msg.src_pid = state->app_id;
    msg.size = static_cast<uint32_t>(size);
    memcpy(msg.data, payload, size);
    return fmrb_msg_send(PROC_ID_HOST, &msg, 1000);
}

bool host_audio_play(void* user, const uint8_t* data, uint16_t len) {
    const basic_state* state = static_cast<const basic_state*>(user);
    if (len == 0 || len > FMRB_AUDIO_CHUNK_MAX_TOTAL) {
        return false;
    }

    uint8_t packet[FMRB_MAX_MSG_PAYLOAD_SIZE];
    fmrb_audio_load_chunk_cmd_t header = {};
    header.cmd_type = FMRB_AUDIO_CMD_LOAD_BINARY_CHUNK;
    header.music_id = FMRB_BASIC_MUSIC_SLOT;
    header.total_size = len;

    uint16_t offset = 0;
    while (offset < len) {
        uint16_t chunk = static_cast<uint16_t>(len - offset);
        if (chunk > FMRB_AUDIO_CHUNK_MAX_DATA) {
            chunk = FMRB_AUDIO_CHUNK_MAX_DATA;
        }
        header.offset = offset;
        header.chunk_len = static_cast<uint8_t>(chunk);
        memcpy(packet, &header, sizeof(header));
        memcpy(packet + sizeof(header), data + offset, chunk);
        if (send_audio(state, packet, sizeof(header) + chunk) != FMRB_OK) {
            FMRB_LOGE(TAG, "PLAY: audio chunk at %u dropped", (unsigned)offset);
            return false;
        }
        offset = static_cast<uint16_t>(offset + chunk);
    }

    fmrb_audio_play_slot_cmd_t play = {};
    play.cmd_type = FMRB_AUDIO_CMD_PLAY_SLOT;
    play.music_id = FMRB_BASIC_MUSIC_SLOT;
    play.instance = 0;  // MAIN: BGM. Sound effects use note_on (BEEP).
    return send_audio(state, &play, sizeof(play)) == FMRB_OK;
}

void host_audio_beep(void* user) {
    basic_state* state = static_cast<basic_state*>(user);
    fmrb_audio_note_on_cmd_t note = {};
    note.cmd_type = FMRB_AUDIO_CMD_NOTE_ON;
    note.channel = FMRB_APU_CH_PULSE1;
    note.freq = 1000;
    note.volume = 10;
    note.duty = 2;
    note.sweep = 0;
    if (send_audio(state, &note, sizeof(note)) == FMRB_OK) {
        // The note is switched off a few frames later from the tick.
        state->beep_frames = FMRB_BASIC_BEEP_FRAMES;
    }
}

static void beep_off(const basic_state* state) {
    fmrb_audio_note_off_cmd_t off = {};
    off.cmd_type = FMRB_AUDIO_CMD_NOTE_OFF;
    off.channel = FMRB_APU_CH_PULSE1;
    send_audio(state, &off, sizeof(off));
}

static void service_beep(basic_state* state) {
    if (state->beep_frames == 0) {
        return;
    }
    if (--state->beep_frames == 0) {
        beep_off(state);
    }
}

// A BEEP still sounding when the program ends is cut here rather than left on.
static void stop_beep(basic_state* state) {
    if (state->beep_frames != 0) {
        state->beep_frames = 0;
        beep_off(state);
    }
}

void host_sprite_update(void* user, const fmrb_basic::basic_sprite_state* sprite) {
    basic_state* state = static_cast<basic_state*>(user);
    if (!state->sprite.update) {
        return;
    }
    basic_sprite_view view = {
        .index = sprite->index,
        .defined = sprite->defined,
        .visible = sprite->visible,
        .size16 = sprite->size16,
        .behind = sprite->behind,
        .flip_x = sprite->flip_x,
        .flip_y = sprite->flip_y,
        .table_a = sprite->table_a,
        .attr = sprite->attr,
        .frame_count = sprite->frame_count,
        .frame_index = sprite->frame_index,
        .x = sprite->x,
        .y = sprite->y,
    };
    static_assert(sizeof(view.frame_tiles) == sizeof(sprite->frame_tiles),
                  "sprite view and state must agree on the frame table");
    memcpy(view.frame_tiles, sprite->frame_tiles, sizeof(view.frame_tiles));
    state->sprite.update(state->sprite.user_data, &view);
}

void host_sprite_plane(void* user, bool on) {
    basic_state* state = static_cast<basic_state*>(user);
    if (state->sprite.plane) {
        state->sprite.plane(state->sprite.user_data, on);
    }
}

void host_screen_charset(void* user, bool table_a) {
    basic_state* state = static_cast<basic_state*>(user);
    if (state->screen.charset) {
        state->screen.charset(state->screen.user_data, table_a);
    }
}

void host_sprite_palette(void* user, uint8_t attr, uint8_t c1, uint8_t c2, uint8_t c3) {
    basic_state* state = static_cast<basic_state*>(user);
    if (state->screen.sprite_palette) {
        state->screen.sprite_palette(state->screen.user_data, attr, c1, c2, c3);
    }
}

void host_screen_filter(void* user, uint8_t color) {
    basic_state* state = static_cast<basic_state*>(user);
    if (state->screen.filter) {
        state->screen.filter(state->screen.user_data, color);
    }
}

void host_debug_line(void* user, const char* text) {
    // Screen dumps go to the log with their own prefix, so the headless
    // harness can pull them out with a line filter (phase_b0_report sec 3.3).
    (void)user;
    FMRB_LOGI(TAG, "%s", text);
}

// LOAD / SAVE map to /home: that is where user files live on this system, and
// the BASIC name is a bare file name (no directories, enforced by the core).
// ".bas" is appended unless the name already carries it.
constexpr const char* program_dir = "/home/";

bool build_program_path(const char* name, char* out, size_t out_size) {
    if (!name || name[0] == '\0') {
        return false;  // LOAD / SAVE without a name has nothing to pick here
    }
    size_t n = 0;
    for (const char* p = program_dir; *p != '\0'; ++p) {
        if (n + 1 >= out_size) {
            return false;
        }
        out[n++] = *p;
    }
    size_t len = 0;
    while (name[len] != '\0') {
        ++len;
    }
    if (n + len + 5 >= out_size) {
        return false;
    }
    for (size_t i = 0; i < len; ++i) {
        out[n++] = name[i];
    }
    const bool has_ext = len >= 4 && name[len - 4] == '.' &&
                         (name[len - 3] == 'b' || name[len - 3] == 'B') &&
                         (name[len - 2] == 'a' || name[len - 2] == 'A') &&
                         (name[len - 1] == 's' || name[len - 1] == 'S');
    if (!has_ext) {
        out[n++] = '.';
        out[n++] = 'b';
        out[n++] = 'a';
        out[n++] = 's';
    }
    out[n] = '\0';
    return true;
}

bool host_program_write(void* user, const char* name, const char* text) {
    (void)user;
    char path[80];
    if (!build_program_path(name, path, sizeof(path))) {
        return false;
    }
    fmrb_file_t file = nullptr;
    if (fmrb_hal_file_open(path, FMRB_O_WRONLY | FMRB_O_CREAT | FMRB_O_TRUNC, &file) !=
        FMRB_OK) {
        FMRB_LOGW(TAG, "SAVE: cannot create %s", path);
        return false;
    }
    size_t len = 0;
    while (text[len] != '\0') {
        ++len;
    }
    size_t written = 0;
    const fmrb_err_t ret = fmrb_hal_file_write(file, text, len, &written);
    fmrb_hal_file_close(file);
    if (ret != FMRB_OK || written != len) {
        FMRB_LOGE(TAG, "SAVE: write failed for %s (%u of %u)", path,
                  static_cast<unsigned>(written), static_cast<unsigned>(len));
        return false;
    }
    FMRB_LOGI(TAG, "SAVE: %s (%u bytes)", path, static_cast<unsigned>(len));
    return true;
}

fmrb_basic::basic_host_t make_host(basic_state* state) {
    fmrb_basic::basic_host_t host = {};
    host.alloc = host_alloc;
    host.dealloc = host_dealloc;
    host.put_char = host_put_char;
    host.read_line = host_read_line;
    host.ticks_ms = host_ticks_ms;
    host.sleep_ms = host_sleep_ms;
    host.on_tick = host_on_tick;
    host.on_error = host_on_error;
    host.ext_statement = host_ext_statement;
    host.screen_cell = host_screen_cell;
    host.screen_present = host_screen_present;
    host.screen_fill = host_screen_fill;
    host.screen_palette = host_screen_palette;
    host.screen_charset = host_screen_charset;
    host.screen_filter = host_screen_filter;
    host.sprite_palette = host_sprite_palette;
    host.debug_line = host_debug_line;
    host.program_write = host_program_write;
    host.audio_play = host_audio_play;
    host.audio_beep = host_audio_beep;
    host.sprite_update = host_sprite_update;
    host.sprite_plane = host_sprite_plane;
    host.user = state;
    return host;
}

}  // namespace

extern "C" {

fmrb_err_t fmrb_basic_init(void) {
    FMRB_LOGI(TAG, "BASIC subsystem initialized");
    return FMRB_OK;
}

basic_state_t* fmrb_basic_newstate(fmrb_app_task_context_t* ctx) {
    if (!ctx) {
        FMRB_LOGE(TAG, "Context is NULL");
        return nullptr;
    }

    basic_state* state =
        static_cast<basic_state*>(fmrb_malloc(ctx->mem_handle, sizeof(basic_state)));
    if (!state) {
        FMRB_LOGE(TAG, "Failed to allocate BASIC state for task %s", ctx->app_name);
        return nullptr;
    }
    memset(state, 0, sizeof(basic_state));
    state->mem_handle = ctx->mem_handle;
    state->app_id = static_cast<fmrb_proc_id_t>(ctx->app_id);

    // The core is placement new'd into pool memory: no global operator new.
    state->core_storage = fmrb_malloc(ctx->mem_handle, sizeof(fmrb_basic::interpreter));
    if (!state->core_storage) {
        FMRB_LOGE(TAG, "Failed to allocate interpreter for task %s", ctx->app_name);
        fmrb_free(ctx->mem_handle, state);
        return nullptr;
    }

    const fmrb_basic::basic_host_t host = make_host(state);
    state->core = new (state->core_storage) fmrb_basic::interpreter(host);
    state->core_for_keys = state->core;
    if (!state->core->init()) {
        FMRB_LOGE(TAG, "Failed to size BASIC storage for task %s", ctx->app_name);
        state->core->~interpreter();
        fmrb_free(ctx->mem_handle, state->core_storage);
        fmrb_free(ctx->mem_handle, state);
        return nullptr;
    }

    FMRB_LOGI(TAG, "BASIC state created for task %s (pool=%d)", ctx->app_name,
              ctx->mempool_id);
    return reinterpret_cast<basic_state_t*>(state);
}

void fmrb_basic_close(basic_state_t* handle) {
    basic_state* state = reinterpret_cast<basic_state*>(handle);
    if (!state) {
        return;
    }
    if (state->core) {
        // fmrb_basic_run switches the sound off when the program ends. An app
        // killed by force never gets there (its task was deleted and this runs
        // in the killer's task), and PLAY goes on by itself on the audio side,
        // so do it here: the same PLAY "" sequence, sent for this app.
        if (!state->sound_stopped) {
            state->core->stop_sound();
            stop_beep(state);
        }
        state->core->~interpreter();
    }
    if (state->core_storage) {
        fmrb_free(state->mem_handle, state->core_storage);
    }
    fmrb_free(state->mem_handle, state);
    FMRB_LOGI(TAG, "BASIC state closed");
}

fmrb_err_t fmrb_basic_load(basic_state_t* handle, const char* program) {
    basic_state* state = reinterpret_cast<basic_state*>(handle);
    if (!state || !program) {
        return FMRB_ERR_INVALID_PARAM;
    }
    if (!state->core->load(program)) {
        flush_output(state, false);
        return FMRB_ERR_FAILED;
    }
    FMRB_LOGI(TAG, "Loaded %u program lines", (unsigned)state->core->line_count());
    return FMRB_OK;
}

fmrb_err_t fmrb_basic_run(basic_state_t* handle) {
    basic_state* state = reinterpret_cast<basic_state*>(handle);
    if (!state) {
        return FMRB_ERR_INVALID_PARAM;
    }
    const bool ok = state->core->run();

    // Family BASIC keeps auto moving sprites after the program ends, until
    // their movement budget is used up (core_spec sec 9, MOVE).
    while (state->core->moves_active() && !fmrb_app_poll_exit_signal(fmrb_current())) {
        state->core->frame_tick();
        fmrb_task_delay_ms(16);
    }
    flush_output(state, false);

    // The program is over and the app closes after this: what it played must
    // not outlive it. PLAY runs on the audio side by itself, so a tune (or a
    // held voice) would otherwise go on sounding into the next app.
    state->core->stop_sound();
    stop_beep(state);
    state->sound_stopped = true;

    // 00_common memory design rule 4: every phase records what the interpreter
    // actually costs, so the task stack is sized from measurements.
    fmrb_pool_stats_t stats;
    if (fmrb_mem_get_stats(state->mem_handle, &stats) == 0) {
        FMRB_LOGI(TAG,
                  "BASIC usage: pool used=%u free=%u of %u bytes, "
                  "stack headroom=%u bytes",
                  (unsigned)stats.used_size, (unsigned)stats.free_size,
                  (unsigned)stats.total_size,
                  (unsigned)(fmrb_task_get_stack_high_water_mark(NULL) *
                             sizeof(StackType_t)));
    }
    return ok ? FMRB_OK : FMRB_ERR_FAILED;
}

fmrb_err_t fmrb_basic_exec(basic_state_t* handle, const char* statement) {
    (void)handle;
    (void)statement;
    // Direct mode is decided in Phase B4 (phase_b0_report sec 9.1).
    return FMRB_ERR_NOT_SUPPORTED;
}

void fmrb_basic_clear(basic_state_t* handle) {
    basic_state* state = reinterpret_cast<basic_state*>(handle);
    if (state) {
        state->core->clear_program();
        FMRB_LOGI(TAG, "Program cleared");
    }
}

fmrb_err_t fmrb_basic_list(basic_state_t* handle) {
    basic_state* state = reinterpret_cast<basic_state*>(handle);
    if (!state) {
        return FMRB_ERR_INVALID_PARAM;
    }
    char text[FMRB_BASIC_OUT_LINE_MAX];
    for (uint16_t i = 0; i < state->core->line_count(); ++i) {
        state->core->decrunch_line(i, text, sizeof(text));
        if (state->output_cb) {
            state->output_cb(state->output_user_data, text);
        }
    }
    return FMRB_OK;
}

void fmrb_basic_set_output_cb(basic_state_t* handle, basic_output_cb_t callback,
                              void* user_data) {
    basic_state* state = reinterpret_cast<basic_state*>(handle);
    if (state) {
        state->output_cb = callback;
        state->output_user_data = user_data;
    }
}

void fmrb_basic_set_input_cb(basic_state_t* handle, basic_input_cb_t callback,
                             void* user_data) {
    basic_state* state = reinterpret_cast<basic_state*>(handle);
    if (state) {
        state->input_cb = callback;
        state->input_user_data = user_data;
    }
}

void fmrb_basic_set_gfx_ops(basic_state_t* handle, const basic_gfx_ops_t* ops) {
    basic_state* state = reinterpret_cast<basic_state*>(handle);
    if (state && ops) {
        state->gfx = *ops;
    }
}

void fmrb_basic_set_sprite_ops(basic_state_t* handle, const basic_sprite_ops_t* ops) {
    basic_state* state = reinterpret_cast<basic_state*>(handle);
    if (state && ops) {
        state->sprite = *ops;
    }
}

void fmrb_basic_set_screen_ops(basic_state_t* handle, const basic_screen_ops_t* ops) {
    basic_state* state = reinterpret_cast<basic_state*>(handle);
    if (!state || !ops) {
        return;
    }
    state->screen = *ops;
    // Push the current palette and repaint so the renderer starts in sync.
    state->core->screen_send_palette();
    state->core->screen_refresh();
}

}  // extern "C"
