#pragma once

#include "fmrb_gfx_msg.h"
#include "fmrb_rtos.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialize the host task
 * @return 0 on success, -1 on failure
 */
int fmrb_host_task_init(void);

/**
 * @brief Deinitialize the host task
 */
void fmrb_host_task_deinit(void);

/**
 * @brief Send key down event
 * @param key_code The key code
 * @param scancode The scancode
 * @param modifier The modifier keys state
 * @return 0 on success, -1 on failure
 */
int fmrb_host_send_key_down(int key_code, int scancode, int modifier);

/**
 * @brief Send key up event
 * @param key_code The key code
 * @param scancode The scancode
 * @param modifier The modifier keys state
 * @return 0 on success, -1 on failure
 */
int fmrb_host_send_key_up(int key_code, int scancode, int modifier);

/**
 * @brief Send key down/up forcing US-layout character decoding.
 *
 * Identical to fmrb_host_send_key_down/up but decodes with the US table
 * regardless of the keyboard_layout setting. For the Tab5 built-in keyboard,
 * whose HID mode already resolves its legends to US HID codes; decoding those
 * with the (default jp) table is what made its symbol keys mismatch.
 * @param key_code The key code
 * @param scancode The scancode
 * @param modifier The modifier keys state
 * @return 0 on success, -1 on failure
 */
int fmrb_host_send_key_down_us(int key_code, int scancode, int modifier);
int fmrb_host_send_key_up_us(int key_code, int scancode, int modifier);

/**
 * @brief Send mouse move event
 * @param x X coordinate
 * @param y Y coordinate
 * @return 0 on success, -1 on failure
 */
int fmrb_host_send_mouse_move(int x, int y);

/**
 * @brief Send mouse click event
 * @param x X coordinate
 * @param y Y coordinate
 * @param button Mouse button number
 * @param state Button state (1=pressed, 0=released)
 * @return 0 on success, -1 on failure
 */
int fmrb_host_send_mouse_click(int x, int y, int button, int state);

/**
 * @brief Send mouse wheel event
 *
 * delta is in notches, the unit the wheel reports: one click is 1, and
 * positive is away from the user. Unlike mouse moves this is not throttled --
 * a dropped move is corrected by the next one, a dropped notch is a turn that
 * did nothing -- so the sources should hand over what the wheel gave them.
 *
 * @param x X coordinate at the time of the wheel
 * @param y Y coordinate
 * @param delta Notches, positive = away from the user
 * @return 0 on success, -1 on failure
 */
int fmrb_host_send_mouse_wheel(int x, int y, int delta);

/**
 * @brief Send gamepad button event
 * @param gamepad_id Gamepad ID (0-1)
 * @param button_num Button number (0-15)
 * @param state Button state (1=pressed, 0=released)
 * @return 0 on success, -1 on failure
 */
int fmrb_host_send_gamepad_button(int gamepad_id, int button_num, int state);

/**
 * @brief Send gamepad axis event
 * @param gamepad_id Gamepad ID (0-1)
 * @param axis_num Axis number (0=LeftX, 1=LeftY, 2=RightX, 3=RightY, 4=L2, 5=R2)
 * @param value Axis value (-128 to 127 for sticks, 0 to 255 for triggers)
 * @return 0 on success, -1 on failure
 */
int fmrb_host_send_gamepad_axis(int gamepad_id, int axis_num, int value);

/**
 * @brief Set the kana input mode and tell the apps about it.
 *
 * Kana input normally follows the keyboard (half/full-width, Ctrl+Space), but
 * the mode indicators in the editor's status line and the desktop's menu bar
 * are clickable, and a touch machine has no keyboard at all. Callable from an
 * app task.
 *
 * @param mode 0 = off (ASCII), 1 = hiragana, 2 = katakana. Anything else is
 *             ignored.
 */
void fmrb_host_set_kana_mode(uint8_t mode);

/**
 * @brief Where the calling app's text cursor is, for the PC's IME.
 *
 * On a PC (the native program with an IME, doc/linux_native L12b) the IME's
 * candidates and the text being composed are shown at the focused app's
 * cursor; the browser build puts the browser's IME there (doc/kanji_input
 * K4). Apps that take text (the editor, the Shell) say where it is, in
 * their canvas coordinates, whenever they draw it. Callable from an app task;
 * a no-op on the devices and the simulation.
 *
 * @param x Left of the cursor cell (canvas coordinates)
 * @param y Top of the line
 * @param h The line's height; 0 says the app takes no text now
 */
void fmrb_host_set_text_cursor(int x, int y, int h);

#if defined(FMRB_PLATFORM_NATIVE) || defined(FMRB_PLATFORM_WASM)
/**
 * @brief Text the PC's IME (native) or the browser's IME (browser build,
 *        doc/kanji_input K4) committed, to the focused app.
 *
 * Delivered as one-byte key events, the way a composed kana is. Callable from
 * a task (the native input sources, the browser's input poller), not from
 * the program's main thread.
 * @return The bytes queued, -1 when the host queue was full
 */
int fmrb_host_send_text(const char *utf8, int len);
#endif

/**
 * @brief The kanji lookup task has answered request seq (doc/kanji_input).
 *
 * Called by that task (kanji_lookup.c), never by the host task; the answer
 * itself waits in the lookup task's result buffer.
 */
void fmrb_host_kanji_result(uint32_t seq);

/**
 * @brief Mute or unmute the whole machine, and remember it.
 *
 * Like a speaker's mute switch: every source keeps running as usual (apps,
 * BASIC, MicroPython, the MIDI player's internal APU, the boot jingle) and the
 * audio backend writes silence at its last output stage instead of the mix
 * (doc/reference/audio_output.md). Applied at once; written to /etc/system_conf.toml
 * (audio_mute) by the host task about 2 s after the last change, so a burst
 * of changes costs one flash write. Callable from any task but the host
 * task; behind the desktop's menu bar and menu, devctl and debugd.
 *
 * External MIDI output is not sound from this machine and is not affected.
 *
 * @param on true to mute
 */
void fmrb_host_set_audio_mute(bool on);

/**
 * @brief True while the machine is muted.
 */
bool fmrb_host_audio_muted(void);

/**
 * @brief Set the machine's volume, and remember it.
 *
 * A step from 0 (silence) to 10, each a tenth of the output's level range in
 * dB (system_conf audio_level_min / audio_level_max, default -50 / 0 dB, so
 * 5 dB a step): the codec's own volume on Modern, a software gain at the last
 * output stage elsewhere. Independent of the mute: unmuting returns to this
 * volume. Saved to system_conf (audio_volume) like the mute, about 2 s after
 * the last change. Callable from any task but the host task.
 *
 * @param step 0-10, clamped
 */
void fmrb_host_set_audio_volume(int step);

/**
 * @brief The volume step, 0-10.
 */
int fmrb_host_audio_volume(void);

/**
 * @brief Apply a volume without saving it (the Config dialog's live preview).
 *
 * The dialog writes system_conf itself on Save (then calls
 * fmrb_host_audio_conf_written) or puts the old volume back on close.
 */
void fmrb_host_preview_audio_volume(int step);

/**
 * @brief Note that system_conf now holds the current mute and volume.
 *
 * For a caller that wrote the file itself (the Config dialog's Save): drops
 * any pending save and makes the current values the saved ones.
 */
void fmrb_host_audio_conf_written(void);

/**
 * @brief Write a pending mute / volume save now (before a reboot).
 */
void fmrb_host_audio_flush_save(void);

/**
 * @brief Allow the on-screen cursor to appear on the next mouse event.
 *
 * The cursor stays hidden after boot until this is called, so the boot
 * animation is not interrupted by a stray mouse cursor sprite. After this
 * call the next mouse-move event makes the cursor visible (one-shot).
 */
void fmrb_host_enable_cursor(void);

/**
 * @brief Hide the on-screen cursor, or stop hiding it.
 *
 * For fmrb_app_sync_cursor() alone, which knows whether a running app hid
 * it; apps go through fmrb_app_set_cursor_visible(). A cursor that has not
 * appeared yet (no mouse event so far) still waits for the first one.
 */
void fmrb_host_set_cursor_hidden(bool hidden);

/**
 * @brief Hide the cursor while the platform shows one of its own, or show it.
 *
 * For the native program's compositor. Showing it does not override an app
 * that hid the cursor.
 */
void fmrb_host_set_cursor_visible(bool visible);

/**
 * @brief Record the size of the screen the input coordinates are in.
 *
 * The screen mode (doc/fullscreen_hires/, doc/modern_resolution/) changes the
 * screen between Modern's 426x240 and 640x360 while a fullscreen app owns it. The input
 * sources (touch, USB mouse, remote input) read the size back with
 * fmrb_host_get_screen_size, clamp to it and rescale their cursor when it
 * changes. Set by fmrb_app_set_screen_mode; callable from any task.
 *
 * @param width  Screen width, or 0 for the base screen (system config)
 * @param height Screen height, or 0 for the base screen
 */
void fmrb_host_set_screen_size(uint16_t width, uint16_t height);

/**
 * @brief The size of the screen the input coordinates are in right now.
 *
 * The base screen (display_width x display_height of the system config)
 * unless the high-resolution mode is on. Both outputs are 0 while the config
 * is not loaded yet.
 *
 * @param[out] width  Current screen width (may be NULL)
 * @param[out] height Current screen height (may be NULL)
 */
void fmrb_host_get_screen_size(int *width, int *height);

#ifdef CONFIG_IDF_TARGET_LINUX
/**
 * @brief Display capabilities graphics-audio announced (Linux build only).
 *
 * The FMRB_LINK_DISPLAY_CAP_* bits from the INIT_DISPLAY ACK; 0 before the
 * ACK and for a graphics-audio that predates the capability byte.
 */
uint8_t fmrb_host_display_caps(void);
#endif

/**
 * @brief Read cumulative GFX counters (for runtime monitoring).
 * @param out_cmds Cumulative GFX command count since boot (may be NULL)
 * @param out_presents Cumulative GFX present() count since boot (may be NULL)
 *
 * Counters wrap modulo 2^32. Callers should compute rate from deltas between
 * successive samples; the delta computation wraps correctly as long as the
 * sampling interval is shorter than the wrap period.
 */
void fmrb_host_get_gfx_counters(uint32_t *out_cmds, uint32_t *out_presents);

#ifdef __cplusplus
}
#endif
