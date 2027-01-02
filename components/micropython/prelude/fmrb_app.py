# FmrbApp - Family mruby OS Python app framework.
#
# Transcribed from the Ruby version (picoruby-fmrb-app mrblib/fmrb-app.rb) so a
# Python app is written the same way a Ruby one is: subclass, override the
# lifecycle methods, call start(). Attribute names match the Ruby instance
# variables (self.gfx, self.window_width, self.user_area_width, ...).
#
# Deliberately absent rather than stubbed, so calling one raises AttributeError
# instead of quietly doing nothing: scrollbars and GfxBlock.

# fmrb_gfx.py is concatenated ahead of this file (see the order in the
# micropython:prelude rake task) and both run in the app's global namespace, so
# FmrbGfx is already defined here. There is no filesystem importer to import it
# from, which is also why the two files are not modules.

import _fmrb


# Milliseconds since boot. The guest has no time module (it lives in extmod/,
# which the embed package does not carry), so this is the only clock an app
# has: timers, animation and "how long ago" all measure with it.
def ticks_ms():
    return _fmrb.ticks_ms()


# UI language the user chose, "ja" or "en" (FmrbApp.language, the app
# boundary's). There is no shared string table: an app that wants both keeps
# its own dict and picks with this.
def language():
    return _fmrb.app_language()


# Whole files by path (the app boundary's, _FmrbFileBoundary: read, write,
# append, exist, size, delete, mkdir, list_raw, path_read_only, free_bytes).
# read gives bytes, or None when there is no such file. list is the wrapper
# that makes list_raw's lines a list (a directory's name ends in "/").
class FmrbFile(_FmrbFileBoundary):
    @staticmethod
    def list(dir):
        s = FmrbFile.list_raw(dir)
        if s is None:
            return None
        return s.split("\n")[:-1]


# An app's UART (the app boundary's, _FmrbUartBoundary): FmrbUart.open(unit,
# txd_pin, rxd_pin, baudrate, data_bits, stop_bits, parity, rx_buffer_size)
# answers 0 or why not (sig/uart.rbs); read and read_line give bytes and never
# wait (read_line None until a b"\n" has arrived).
class FmrbUart(_FmrbUartBoundary):
    pass


# The *_raw functions are the app boundary's (generated, _LogBoundary): one
# line tagged with the app's name. These wrappers take any value, as Ruby's.
class Log(_LogBoundary):
    @staticmethod
    def debug(msg):
        Log.debug_raw(str(msg))

    @staticmethod
    def info(msg):
        Log.info_raw(str(msg))

    @staticmethod
    def warn(msg):
        Log.warn_raw(str(msg))

    @staticmethod
    def error(msg):
        Log.error_raw(str(msg))


# The system theme, read once here so the constants below can be plain class
# attributes -- the same shape Ruby apps get through FmrbConst::THEME_*.
_theme = _fmrb.theme()


class FmrbConst:
    PROC_ID_KERNEL = 0
    MSG_TYPE_APP_CONTROL = 0
    MSG_TYPE_APP_AUDIO = 2
    MSG_TYPE_HID_EVENT = 3

    # [theme] in system_conf.toml, as RGB332 bytes. One edit to that file
    # restyles the desktop and every app together, so an app that shows text
    # and controls should take its colours from here rather than pick its own.
    THEME_DESKTOP_BG = _theme["desktop_bg"]
    THEME_MENU_BG = _theme["menu_bg"]
    THEME_WINDOW_BG = _theme["window_bg"]
    THEME_TEXT = _theme["text"]
    THEME_TEXT_LIGHT = _theme["text_light"]
    THEME_HIGHLIGHT = _theme["highlight"]
    THEME_BORDER = _theme["border"]
    THEME_BUTTON = _theme["button"]
    THEME_DIR_COLOR = _theme["dir_color"]


# Audio, transcribed from the Ruby version (picoruby-fmrb-app
# mrblib/fmrb-audio.rb). The methods are the app boundary's (generated,
# _FmrbAudioBoundary: stop, pause, resume, nsf_status, load_fmsq,
# load_fmsq_file, set_main_volume, play_wav, stop_wav, note_off and the *_raw
# forms); each builds the kernel's command in C, so none makes a dict. Here are
# the wrappers with defaults, as in Ruby.
#
# Two APU instances play at once: MAIN (0) carries a tune, SUB (1) carries the
# effects that note_on/note_off make. Keeping a long piece of music on MAIN and
# the short noises on SUB is what stops an effect from cutting the music.
class FmrbAudio(_FmrbAudioBoundary):
    MAIN = 0
    SUB = 1

    # Channels, as the APU numbers them.
    CH_PULSE1 = 0
    CH_PULSE2 = 1
    CH_TRIANGLE = 2
    CH_NOISE = 3

    # Where an NSF is (nsf_status()["state"] and ["reason"]).
    NSF_IDLE = 0
    NSF_PLAYING = 1
    NSF_FADING = 2
    NSF_ENDED = 3
    NSF_END_SILENCE = 1
    NSF_END_LOOP = 2
    NSF_END_LIMIT = 3

    # The sound is the app's; app is kept for the code that asks for it.
    def __init__(self, app):
        self.app = app

    def play(self, path, track=0):
        self.play_raw(path, track)

    # A big tune goes by file (push it with FmrbGfx#sync_file first, then
    # load_fmsq_file): load_fmsq sends the bytes in one message.
    def play_slot(self, slot_id, instance=MAIN):
        self.play_slot_raw(slot_id, instance)

    # The note sent in a stream: nothing allocated (a collection in the middle
    # of a tune stops the app long enough to hear).
    def note_on(self, channel, freq, volume=10, duty=2, sweep=0):
        self.note_on_raw(channel, freq, volume, duty, sweep)


class FmrbApp(_FmrbAppBoundary):
    TITLE_BAR_H = 11
    CORNER_R = 4
    TRANSPARENT_COLOR = 0x01
    # The resize mark: a right triangle in the bottom-right corner of a window
    # the kernel resizes from there, legs this long (same as the Ruby frame).
    RESIZE_MARK = 8

    # Close-button geometry, used by both the frame drawing and the hit test.
    CLOSE_BTN_CX_OFFSET = 6
    CLOSE_BTN_CY = 5
    CLOSE_BTN_R = 3
    CLOSE_BTN_HIT_R = 5
    # The frame's colours are the theme's, not this file's. They used to be
    # spelled out (0xC5, 0xFB, 0x60), which is the light theme written down,
    # and that is why a Python window kept that look after the theme changed.
    CLOSE_BTN_NORMAL_COLOR = FmrbConst.THEME_TEXT_LIGHT
    CLOSE_BTN_PRESSED_COLOR = 0x49   # dark grey: reads as "pressed" on any bar

    TITLE_BAR_COLOR = FmrbConst.THEME_MENU_BG
    MENU_MARK_COLOR = FmrbConst.THEME_TEXT_LIGHT
    BORDER_COLOR = FmrbConst.THEME_BORDER

    def __init__(self):
        self.running = False
        self._suspended = False
        self._close_btn_pressed = False
        # Timers stay None until the app arms one, so an app that never uses
        # them pays nothing per turn (see _run_timers).
        self._timers = None
        self._timer_seq = 0

        info = _fmrb.init()
        self.name = info["name"]
        self.canvas = info["canvas"]
        self.bg_canvas = info["bg_canvas"]
        self.window_width = info["window_width"]
        self.window_height = info["window_height"]
        self.pos_x = info["pos_x"]
        self.pos_y = info["pos_y"]
        self.fullscreen = info["fullscreen"]
        self.rounded_corners = info["rounded_corners"]
        # Whether the kernel resizes this window from its bottom-right corner
        # (.app.toml resizable); the frame then shows the resize mark.
        self.resizable = info["resizable"]
        self.headless = info["headless"]
        self.platform = info["platform"]

        if self.canvas is None:
            self.gfx = None
            self.window_gfx = None
            self.bg_gfx = None
            Log.debug("Headless app: no graphics initialized")
            return

        self.gfx = FmrbGfx(self.canvas, self.window_width, self.window_height)
        # The window-wide drawer: origin at the window's top-left, for the
        # frame and anything else outside the area (doc/codebase_tidy T4).
        self.window_gfx = FmrbGfx(self.canvas, self.window_width, self.window_height)
        self.bg_gfx = (FmrbGfx(self.bg_canvas, self.window_width, self.window_height)
                       if self.bg_canvas is not None else None)

        self._layout_user_area()

    # ---- window frame ----

    def draw_window_frame(self):
        # The Ruby version bakes this into a GfxBlock so the whole frame is one
        # command; here each primitive is its own command. Same picture, more
        # traffic -- fine at this stage, since the frame is redrawn rarely.
        if self.fullscreen or self.gfx is None:
            return
        g = self.window_gfx
        w = self.window_width
        h = self.window_height

        # The title is drawn in the built-in font whatever the app selected:
        # the bar is 11 pixels tall, and a 12-pixel Japanese font would hang
        # out of it and into the app's own area.
        # The font is the canvas's: asked and put back through self.gfx.
        saved_font = self.gfx.current_font
        if saved_font[0] != FmrbGfx.FONT_DEFAULT:
            self.gfx.set_font(FmrbGfx.FONT_DEFAULT)

        # Title bar: rounded rect on top, then square off its bottom edge.
        g.fill_round_rect(0, 0, w, self.TITLE_BAR_H, self.CORNER_R, self.TITLE_BAR_COLOR)
        g.fill_rect(0, self.CORNER_R, w, self.TITLE_BAR_H - self.CORNER_R,
                    self.TITLE_BAR_COLOR)
        # Menu mark (three bars) and title.
        g.fill_rect(3, 3, 9, 1, self.MENU_MARK_COLOR)
        g.fill_rect(3, 5, 9, 1, self.MENU_MARK_COLOR)
        g.fill_rect(3, 7, 9, 1, self.MENU_MARK_COLOR)
        g.draw_text(15, 2, self.name, self.MENU_MARK_COLOR)
        # Close button.
        g.fill_circle(w - self.CLOSE_BTN_CX_OFFSET, self.CLOSE_BTN_CY,
                      self.CLOSE_BTN_R, self.CLOSE_BTN_NORMAL_COLOR)
        # The maximize button, left of it (drawn in C, one picture for every
        # engine's frame).
        if self.resizable:
            _fmrb.max_button_draw()
        # The resize mark goes under the border, which is drawn next.
        if self.resizable:
            self.draw_resize_mark(w, h)
        # Rounded border.
        g.draw_round_rect(0, 0, w, h, self.CORNER_R, self.BORDER_COLOR)
        self._clear_corners()

        if saved_font[0] != FmrbGfx.FONT_DEFAULT:
            self.gfx.set_font(saved_font[0], saved_font[1])

    def draw_resize_mark(self, w, h):
        # The resize mark of a w x h window: a right triangle filling the
        # bottom-right corner inside the border, in the title bar's colour.
        # Same picture as the Ruby frame (fmrb-app.rb draw_resize_mark).
        x = w - 2
        y = h - 2
        m = self.RESIZE_MARK - 1
        self.window_gfx.fill_triangle(x, y - m, x, y, x - m, y, self.TITLE_BAR_COLOR)

    def resize_corner(self):
        # Pixels to keep free at the right and bottom of the user area when
        # drawing into the bottom-right corner: the mark and the rest of the
        # kernel's resize grab (the window's last 10x10). 0 for a fullscreen
        # window or one that cannot be resized. Same as the Ruby frame.
        if self.fullscreen or not self.resizable:
            return 0
        return self.RESIZE_MARK + 1

    def _clear_corners(self):
        # Repaint the five pixels outside each corner arc with the canvas
        # colour key, so they composite as transparent. A clear() or a resize
        # leaves opaque pixels there and the corners stop looking round.
        g = self.window_gfx
        t = self.TRANSPARENT_COLOR
        w = self.window_width
        h = self.window_height
        g.draw_line(0, 0, 2, 0, t)
        g.draw_line(0, 1, 0, 2, t)
        g.draw_line(w - 3, 0, w - 1, 0, t)
        g.draw_line(w - 1, 1, w - 1, 2, t)
        g.draw_line(0, h - 3, 0, h - 1, t)
        g.draw_line(1, h - 1, 2, h - 1, t)
        g.draw_line(w - 1, h - 3, w - 1, h - 1, t)
        g.draw_line(w - 3, h - 1, w - 2, h - 1, t)

    # ---- the system theme (see FmrbConst.THEME_*) ----
    #
    # The five an app actually draws with, under the names the Ruby framework
    # uses, so the two are written the same way.

    def theme_bg(self):
        return FmrbConst.THEME_WINDOW_BG      # page background

    def theme_fg(self):
        return FmrbConst.THEME_TEXT           # ink on theme_bg

    def theme_accent(self):
        return FmrbConst.THEME_HIGHLIGHT      # selection, emphasis

    def theme_border(self):
        return FmrbConst.THEME_BORDER         # rules, boxes, muted text

    def theme_fg_light(self):
        return FmrbConst.THEME_TEXT_LIGHT     # ink on accent / button

    def clear_user_area(self, color=FmrbConst.THEME_WINDOW_BG):
        # Clears inside the frame only, so the title bar and close button
        # survive. Use this rather than gfx.clear. The default is the theme's
        # page colour, so an app that says nothing still matches the desktop.
        if self.gfx is None:
            return
        self.gfx.fill_rect(0, 0, self.user_area_width, self.user_area_height, color)

    # The boundary's simple form, kept here as the frame is: a negative color
    # is the default.
    def clear_user_area_raw(self, color):
        if color < 0:
            self.clear_user_area()
        else:
            self.clear_user_area(color)

    # ---- modifier helpers, for use inside on_event ----
    #
    # The modifier byte is the project's own layout (fmrb_keymap.h), not the
    # USB HID standard one:
    #   bit0=LSHIFT bit1=RSHIFT bit2=LCTRL bit3=RCTRL bit4=LALT bit5=RALT
    # Match letter keys on ev["scancode"] (HID usage id); ev["keycode"] differs
    # between the simulation and the device.

    def ev_ctrl(self, ev):
        return (ev.get("modifier", 0) & 0x0C) != 0

    def ev_shift(self, ev):
        return (ev.get("modifier", 0) & 0x03) != 0

    def ev_alt(self, ev):
        return (ev.get("modifier", 0) & 0x30) != 0

    # ---- lifecycle, override in a subclass ----

    def on_create(self):
        pass

    def on_update(self):
        # Return how long to wait before the next call, in milliseconds.
        return 330

    def on_destroy(self):
        pass

    def on_suspend(self):
        # Another app went fullscreen. This one keeps running but must not draw.
        Log.debug("on_suspend")

    def on_resume(self):
        Log.debug("on_resume")

    def on_resize(self, width, height):
        # The window changed size, most often because fullscreen was toggled.
        # The frame and the contents both have to be drawn again; the user area
        # has already been recalculated when this is called.
        pass

    def on_quit_request(self):
        # Ctrl+Q. Override to ask before closing; the default is to close.
        Log.info("App " + self.name + " quit request")
        self.stop()

    def on_event(self, ev):
        # App hook; the base needs nothing here (the close button is
        # _frame_event's, which runs first).
        pass

    # Called from C for every event: the frame, then the app's hook. A
    # pointer's place comes in window coordinates; x and y are put in the
    # area the app draws in (the origin of self.gfx), wx and wy keep the
    # window's. Same as the Ruby base.
    def _dispatch_event(self, ev):
        x = ev.get("x")
        if x is not None:
            y = ev.get("y", 0)
            ev["wx"] = x
            ev["wy"] = y
            if self.gfx:
                ev["x"] = x - self.gfx.origin_x
                ev["y"] = y - self.gfx.origin_y
        self._frame_event(ev)
        self.on_event(ev)

    def _frame_event(self, ev):
        # Close button: press gives feedback, release on the button stops.
        if ev.get("button") != 1:
            return
        kind = ev.get("type")
        if kind != "mouse_down" and kind != "mouse_up":
            return

        # The maximize button's picture; what the press does is the kernel's.
        if self.resizable and not self.fullscreen:
            _fmrb.max_button_event(kind == "mouse_down", ev.get("wx", 0), ev.get("wy", 0))

        cx = self.window_width - self.CLOSE_BTN_CX_OFFSET
        cy = self.CLOSE_BTN_CY
        hit = (abs(ev.get("wx", 0) - cx) <= self.CLOSE_BTN_HIT_R and
               abs(ev.get("wy", 0) - cy) <= self.CLOSE_BTN_HIT_R)

        if kind == "mouse_down":
            if hit and not self.fullscreen and self.gfx:
                self._close_btn_pressed = True
                self.window_gfx.fill_circle(cx, cy, self.CLOSE_BTN_R,
                                     self.CLOSE_BTN_PRESSED_COLOR)
                self.gfx.present()
        else:
            if self._close_btn_pressed:
                self._close_btn_pressed = False
                if hit:
                    self.stop()
                elif self.gfx:
                    # Released off the button: put the circle back.
                    self.window_gfx.fill_circle(cx, cy, self.CLOSE_BTN_R,
                                         self.CLOSE_BTN_NORMAL_COLOR)
                    self.gfx.present()
            elif hit:
                # The press was missed but the release landed on the button.
                self.stop()

    # ---- internals ----

    def _handle_system_control(self, msg):
        cmd = msg.get("cmd")
        if cmd == "suspend":
            self._suspended = True
            self.on_suspend()
            Log.info("App " + self.name + " suspended")
        elif cmd == "resume":
            self._suspended = False
            self.on_resume()
            Log.info("App " + self.name + " resumed")
        elif cmd == "quit_request":
            self.on_quit_request()
        elif cmd == "stop":
            Log.info("App " + self.name + " received stop command")
            self.stop()
        elif cmd == "clear_and_stop":
            Log.info("App " + self.name + " clearing canvas and stopping")
            if self.gfx:
                self.gfx.clear(0x00)
                self.gfx.present()
            self.stop()

    # Called from C when the kernel resizes this app's window. Fullscreen is
    # inferred from the new size rather than sent: the kernel gives an app the
    # whole screen and nothing else that big.
    def _handle_resize(self, width, height, fullscreen):
        self.window_width = width
        self.window_height = height
        # A fullscreen switch says which mode it is; a plain resize (corner
        # drag) says nothing and is windowed either way.
        self.fullscreen = bool(fullscreen)
        if self.gfx:
            self.gfx.canvas_width = width
            self.gfx.canvas_height = height
            self.window_gfx.canvas_width = width
            self.window_gfx.canvas_height = height
        self._layout_user_area()
        if self.bg_gfx:
            self.bg_gfx.canvas_width = width
            self.bg_gfx.canvas_height = height
        Log.info("App " + self.name + " resized to " + str(width) + "x" + str(height))
        self.on_resize(width, height)

    def _layout_user_area(self):
        # The area the app owns and its drawing origin, worked out in this one
        # place (start, a resize). Fullscreen and the desktop's window own it
        # all; a framed window loses the border and the title bar.
        w = self.window_width
        h = self.window_height
        if self.fullscreen or self.bg_canvas is not None:
            x0 = 0
            y0 = 0
            self.user_area_width = w
            self.user_area_height = h
        else:
            x0 = 1
            y0 = self.TITLE_BAR_H
            self.user_area_width = w - 2
            self.user_area_height = h - self.TITLE_BAR_H - 1
        if self.gfx:
            self.gfx._set_origin(x0, y0, self.user_area_width, self.user_area_height)
            self.window_gfx._set_origin(0, 0, w, h)

    # ---- timers ----
    #
    # One-shot, same as the Ruby version: a callback that wants to repeat arms
    # the next one itself. They are checked once per turn of the app loop and
    # again inside each wait (C calls _run_timers from _fmrb.spin), so a timer
    # still fires while the app is parked waiting for a message.

    # Another canvas of the app's own, as Ruby's create_canvas_gfx: an FmrbGfx
    # on the drawer the firmware opened for it. Hide and show it with
    # set_visible; delete_canvas_gfx lets it go (the app's end does too).
    def create_canvas_gfx(self, width, height, z_offset=1, transparent=False, transparent_color=0):
        d = self.create_canvas_gfx_raw(width, height, z_offset, transparent, transparent_color)
        return FmrbGfx(None, width, height, drawer=d)

    def delete_canvas_gfx(self, gfx):
        self.delete_canvas_gfx_raw(gfx._drawer)
        gfx._drawer = -1

    def set_timer(self, interval_ms, callback):
        self._timer_seq += 1
        timer = (self._timer_seq, ticks_ms() + interval_ms, callback)
        if self._timers is None:
            self._timers = [timer]
        else:
            self._timers.append(timer)
        return self._timer_seq

    def clear_timer(self, timer_id):
        timers = self._timers
        if timers is None:
            return
        for i in range(len(timers)):
            if timers[i][0] == timer_id:
                del timers[i]
                return

    # Runs on every turn and inside every wait, so the case of "nothing armed"
    # and "nothing due" must both be cheap: no allocation until a timer
    # actually fires.
    def _run_timers(self):
        timers = self._timers
        if not timers:
            return

        now = ticks_ms()
        due = None
        for t in timers:
            if t[1] <= now:
                if due is None:
                    due = [t]
                else:
                    due.append(t)
        if due is None:
            return

        # Swap the surviving list in before running anything: a callback that
        # arms a new timer has to land in the list that stays.
        self._timers = [t for t in timers if t[1] > now]
        for t in due:
            t[2]()

    # ---- asking the kernel for things ----

    def subscribe(self, topic):
        return self.send_message(FmrbConst.PROC_ID_KERNEL, FmrbConst.MSG_TYPE_APP_CONTROL,
                                 {"cmd": "subscribe", "topic": topic})

    def unsubscribe(self, topic):
        return self.send_message(FmrbConst.PROC_ID_KERNEL, FmrbConst.MSG_TYPE_APP_CONTROL,
                                 {"cmd": "unsubscribe", "topic": topic})

    # Subscribers receive it through on_control as
    # {"cmd": "topic_data", "topic": ..., "data": ...}.
    def publish(self, topic, data=None):
        return self.send_message(FmrbConst.PROC_ID_KERNEL, FmrbConst.MSG_TYPE_APP_CONTROL,
                                 {"cmd": "publish", "topic": topic, "data": data})

    # An app cannot spawn another app, so this is a request: the kernel stops
    # the instance a previous request started (prev_pid, may be None), runs the
    # file and gives it the keyboard. The new pid comes back through on_control
    # as {"cmd": "run_result", "path": ..., "pid": ...}, with pid None when it
    # failed. The kernel limits paths to /app and /home.
    # request_run_raw, request_file_select_raw, request_fullscreen(on),
    # request_reload, request_close_confirm and request_window_menu(x, y) are
    # the app boundary's (_FmrbAppBoundary); these are the wrappers with
    # defaults. request_fullscreen: the VM keeps running, so app state
    # survives; the answer arrives as on_resize with the user area updated.
    def request_run(self, path, prev_pid=None):
        self.request_run_raw(path, -1 if prev_pid is None else prev_pid)

    def toggle_fullscreen(self):
        self.request_fullscreen(not self.fullscreen)

    def request_file_select(self, mode="open"):
        self.request_file_select_raw(mode)

    # The clipboard every app shares (clipboard_raw, set_clipboard,
    # clipboard_gen, uptime_us and wallclock are the app boundary's).
    @staticmethod
    def clipboard(limit=0):
        return FmrbApp.clipboard_raw(limit)

    # A notice at the top right of the PC's screen (False elsewhere).
    @staticmethod
    def notify(summary, body=""):
        return FmrbApp.notify_raw(summary, body)

    def send_message(self, dest_pid, msg_type, data):
        return _fmrb.send_message(dest_pid, msg_type, data)

    def set_window_position(self, x, y):
        _fmrb.set_window_pos(x, y)
        self.pos_x = x
        self.pos_y = y
        if self.gfx:
            self.gfx.present()
        return self

    def main_loop(self):
        Log.debug("main_loop started")
        self._suspended = False
        while self.running:
            if self._suspended:
                # Sleep longer while suspended, but keep taking messages: the
                # resume is one of them.
                _fmrb.spin(self, 500)
                continue
            self._run_timers()
            timeout_ms = self.on_update()
            _fmrb.spin(self, timeout_ms)

    def destroy(self):
        # Tell the kernel before releasing anything, so the window disappears
        # from its list while this app can still be talked to.
        try:
            self.send_message(FmrbConst.PROC_ID_KERNEL, FmrbConst.MSG_TYPE_APP_CONTROL,
                              {"cmd": "exit"})
        except Exception as e:
            Log.error("Failed to send exit notification: " + str(e))

        self.on_destroy()
        self.gfx = None
        self.bg_gfx = None
        _fmrb.cleanup()

    def start(self):
        self.running = True
        self.on_create()
        self.main_loop()
        self.destroy()

    def stop(self):
        self.running = False
