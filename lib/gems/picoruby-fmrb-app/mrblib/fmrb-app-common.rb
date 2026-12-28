# FmrbApp's common flow, one file for both bases: the window's helpers, the
# frame's event handling, the hit shape, the timers, the default lifecycle
# hooks and the requests written in Ruby alone. The mruby gem loads it with
# the rest of mrblib; the Spinel apps take it in through
# tools/spinel/gen_app_combined.rb, after the Spinel base
# (main/ruby/spinel/fmrb_app_base_spinel.rb), as they take fmrb-gfx-common.rb
# (doc/archive/app_base_unify B4).
#
# The class is opened again rather than a module included: on mruby the gem's
# C defines boundary methods on FmrbApp itself (theme_*, toggle_fullscreen,
# set_window_position, clear_user_area_raw ...), and a method of the class
# comes before one of an included module, so the Ruby forms here would be
# hidden.
#
# No instance variable is new here, and none is first named here: Spinel
# orders FmrbApp's struct by where each instance variable first appears in
# the program, so the methods that name one first (the readers running? ..
# frameless?, _apply_rounded_corner_regions, set_timer) stay in each base
# and the struct is laid out as before
# (doc/spinel_aot/reports/editor_ivar_layout_bug.md). Written so Spinel
# compiles it as well as mruby runs it, and to the same C as the Spinel base
# had: the methods that draw through window_gfx (the frame's events, the
# resize mark) stay in each base too, as mruby makes that drawer only when it
# is asked for while Spinel reads @window_gfx. What stays in each base
# besides: initialize, the event intake (main_loop, _spin), the frame's
# drawing, checkpoint, app_state / app_settings, and the C calls.
class FmrbApp
  # The machine's notice (the boundary's notify_raw), body left out is "".
  def self.notify(summary, body = "")
    notify_raw(summary.to_s, body.to_s)
  end

  # FmrbFile's, by the names apps have used (sig/fmrb_file.rbs).
  def self.path_read_only?(path)
    FmrbFile.path_read_only?(path)
  end

  def self.free_bytes(path)
    FmrbFile.free_bytes(path)
  end

  # The machine's clipboard (doc/linux_native L12a): the text every app
  # shares, at most limit bytes when limit > 0 (cut before a character that
  # would not fit whole). clipboard_raw, set_clipboard and clipboard_gen are
  # on the app boundary (sig/fmrb_app.rbs, C).
  def self.clipboard(limit = 0)
    clipboard_raw(limit)
  end

  # Pixels an app keeps free at the right and bottom of its user area when it
  # draws into the bottom-right corner (a status line, a scrollbar): the
  # resize mark and the rest of the kernel's resize grab (the window's last
  # 10x10, 9x9 inside the border), so the mark shows and no control sits under
  # the grab. 0 for a fullscreen window or one that cannot be resized.
  def resize_corner
    return 0 unless @_resizable
    return 0 if @_fullscreen
    RESIZE_MARK + 1
  end

  # Whether a click on the close-button area may stop the app. System apps
  # that own the screen (the desktop) must set this to false: for them the
  # top-right corner is ordinary UI, not a close button.
  def closable=(v); @_closable = v; end

  # The end of a drawing pass in one line: the frame put back, then present.
  # The frame is the system's (draw_window_frame: nothing for a fullscreen
  # window, the regions only for a frameless one, and nothing for the
  # desktop's background canvas, as in clear_user_area). Not named render:
  # apps already define a render of their own (some take an argument), and
  # TileMap#render means something else.
  def present_window
    return nil unless @gfx
    draw_window_frame unless @_bg_canvas || @_fullscreen
    @gfx.present
    nil
  end

  # Rows one wheel event asks for, signed: positive scrolls towards the start
  # of a list, which is the wheel pushed away from the user. nil when the
  # event is not a wheel, so an app reads it as
  #
  #   rows = wheel_rows(ev)
  #   if rows
  #     @scroll -= rows
  #     ...
  #
  # How far a notch reaches is the machine's setting (system_conf.toml
  # wheel_lines), not each app's opinion. The scrollbar widget deliberately
  # does NOT answer the wheel: in every app here the bar is a picture of the
  # app's own scroll position, written on each draw, so a value changed inside
  # the widget would be overwritten before it was seen.
  def wheel_rows(ev)
    return nil unless ev[:type] == :mouse_wheel
    d = ev[:delta].to_i
    return nil if d == 0
    d * FmrbConst::WHEEL_LINES
  end

  # The raw notch count, for a list whose rows are not text rows: the
  # launcher's are tiles as tall as several lines, and wheel_lines (a text
  # setting) sends it flying. nil when the event is not a wheel.
  def wheel_notches(ev)
    return nil unless ev[:type] == :mouse_wheel
    d = ev[:delta].to_i
    return nil if d == 0
    d
  end

  # ---- System colours ----
  #
  # The [theme] section of system_conf.toml, as FmrbConst::THEME_*. Apps that
  # show text and controls take their background and ink from here, so one
  # edit to the file restyles the desktop and every app together, and a white
  # page on a Retro NTSC screen can be toned down in one place. A game or a
  # visual piece that owns its whole picture passes explicit colours instead.
  def theme_bg;     FmrbConst::THEME_WINDOW_BG; end   # page background
  def theme_fg;     FmrbConst::THEME_TEXT; end        # ink on theme_bg
  def theme_accent; FmrbConst::THEME_HIGHLIGHT; end   # selection, emphasis
  def theme_border; FmrbConst::THEME_BORDER; end      # rules, boxes, muted text
  def theme_fg_light; FmrbConst::THEME_TEXT_LIGHT; end # ink on accent / button

  def app_state_path(who = app_handle_name)
    "/tmp/" + who + ".state.toml"
  end

  # Clear the user area (region inside the window frame, excluding the title
  # bar; (0, 0) of @gfx) with the given color. Use this instead of @gfx.clear to keep the
  # title bar and close button intact.
  # @param color [Integer] RGB332 color. Defaults to the theme's window
  #   background, so an app that never names a colour follows the system
  #   theme; pass one only when the picture calls for it.
  # Wipe the user area. Putting the frame and the widgets back is part of the
  # job, not something the caller has to remember: the user area reaches the
  # rounded corners' outline and the transparent key pixels at the bottom two
  # corners, so a wipe without a frame redraw squares them off (both players
  # did exactly that), and any widget standing in the wiped area is now gone
  # from the screen while FmrbUI still believes it is drawn.
  #   A frameless window's default is the colour key, its ground.
  def clear_user_area(color = (@_frameless ? TRANSPARENT_COLOR : FmrbConst::THEME_WINDOW_BG))
    return unless @gfx
    @gfx.fill_rect(0, 0, @user_area_width, @user_area_height, color)
    # @_bg_canvas is the desktop, which has no frame -- letting it through here
    # builds the frame block and draws a title bar across the wallpaper.
    # @_fullscreen is refused by draw_window_frame too; it is named here so the
    # reason is visible at the call site.
    draw_window_frame unless @_bg_canvas || @_fullscreen
    _invalidate_attached_uis
    nil
  end

  # The boundary's simple form: a negative color is the default.
  def clear_user_area_raw(color)
    if color < 0
      clear_user_area
    else
      clear_user_area(color)
    end
  end

  # FmrbUI calls this on itself when it is created, so clear_user_area can put
  # the widgets back without the app wiring anything up. An app with one page
  # per screen may hold several.
  def attach_ui(ui)
    @_attached_uis << ui
    nil
  end

  # The other half of attach_ui, for an app whose window can be resized: the
  # widgets are anchored to the user area at the moment they are built, so a
  # resize means building them again -- and the old set has to go, or
  # clear_user_area keeps repainting it at yesterday's coordinates.
  def detach_ui(ui)
    out = []
    i = 0
    n = @_attached_uis.size
    while i < n
      out << @_attached_uis[i] unless @_attached_uis[i] == ui
      i += 1
    end
    @_attached_uis = out
    nil
  end

  def _invalidate_attached_uis
    n = @_attached_uis.size
    i = 0
    while i < n
      @_attached_uis[i].invalidate_all
      i += 1
    end
    nil
  end

  # Sprites are composited above everything the canvas drew, frame included,
  # so a windowed app's sprites would paint over its own title bar and border.
  # Bound them to the user area by default; apps wanting a narrower area (e.g.
  # keeping a playfield out of their own score bar) call set_sprite_clip after
  # startup. Called from _layout_user_area: the resize path drops the clip on
  # the backend.
  def _apply_user_area_sprite_clip
    return unless @gfx
    # system_desktop (the only app with a bg_canvas) draws no window frame and
    # places its own sprites - menu bar indicators, launcher icons - across the
    # whole canvas, so there is nothing to protect and a user-area rect would
    # only cut them.
    return if @_bg_canvas
    if @_fullscreen
      @gfx.clear_sprite_clip
    else
      # sprite coordinates are the area's: (0, 0) is its top-left
      @gfx.set_sprite_clip(0, 0, @user_area_width, @user_area_height)
    end
  end

  # ---- Modifier key helpers (for use inside on_event) ----
  #
  # The modifier byte uses the project-specific FMRB_KEYMAP_MOD_* layout
  # (see fmrb_keymap.h), NOT the USB HID standard byte:
  #   bit0=LSHIFT 0x01, bit1=RSHIFT 0x02, bit2=LCTRL 0x04, bit3=RCTRL 0x08,
  #   bit4=LALT   0x10, bit5=RALT   0x20.
  # Pair with `ev[:scancode]` (USB HID Usage ID) when matching letter keys --
  # `ev[:keycode]` differs across platforms (SDL2 reports ASCII for letters),
  # while scancode is uniform.
  def ev_ctrl?(ev)
    ((ev[:modifier] || 0) & 0x0C) != 0
  end

  def ev_shift?(ev)
    ((ev[:modifier] || 0) & 0x03) != 0
  end

  def ev_alt?(ev)
    ((ev[:modifier] || 0) & 0x30) != 0
  end

  def on_create
    # Called once when app is created
    # Initialize your app state here
    # Access @_name and @gfx instance variables
    Log.debug("on_create")
  end

  def on_update
    # Called by user defined cycle
    # Update your app logic here
    # Return: sleep cycle(msec)
    330
  end

  def on_destroy
    # Called once when app is destroyed
    # Cleanup resources here
    Log.debug("on_destroy")
  end

  def on_suspend
    # Called when app is suspended (fullscreen app taking over)
    Log.debug("on_suspend")
  end

  def on_resume
    # Called when app is resumed (fullscreen app exited)
    Log.debug("on_resume")
  end

  def on_focus
    # Called when the keyboard and the controllers begin to come here
  end

  def on_blur
    # Called when they go elsewhere: what was held counts as let go
  end

  # Called from C for every event: the frame first, then the app's hook.
  def _dispatch_event(ev)
    _frame_event(ev)
    on_event(ev)
  end

  def on_event(ev)
    # App hook, overridden freely; the base needs nothing here.
  end

  # A right click (its release) on a frameless window, or a left press held
  # still on it for a second (ev[:type] == :long_press, the touch-only way).
  # The default opens the window menu (request_window_menu), as a right click
  # on a framed window's title bar does: Send to, Reload, Close.
  # An app that uses the right button itself overrides this (an empty method
  # keeps the menu away; call super(ev) to have the menu as well); a right
  # click still reaches on_event either way, a long press does not (the
  # kernel held it back).
  def on_frameless_right_click(ev)
    request_window_menu(ev[:wx], ev[:wy])
  end

  # rects: [[x, y, w, h], ...]. Replaces the rectangles ([] drops them).
  def set_hit_shape(rects)
    list = []
    i = 0
    while i < rects.size
      r = rects[i]
      list << [r[0], r[1], r[2], r[3]]
      i += 1
    end
    @_hit_rects = list
    _send_hit_shape
  end

  # The mask (FmrbHitMask) with its top-left at (x, y); nil drops it.
  def set_hit_mask(mask, x = 0, y = 0)
    @_hit_mask = mask
    @_hit_mask_x = x
    @_hit_mask_y = y
    _send_hit_shape
  end

  # A mask from dot-art rows: every character not in transparent is hit.
  def hit_mask_from_art(rows, transparent: ".", scale: 1)
    FmrbHitMask.from_art(rows, transparent: transparent, scale: scale)
  end

  # Mark a sprite: its rectangle (or mask, an FmrbHitMask over the sprite's
  # top-left) is hit wherever the sprite is, while it is visible.
  def add_hit_sprite(sprite, mask = nil)
    list = (@_hit_sprites ||= [])
    list << sprite unless list.index(sprite)
    sprite._hit_mark(true, mask)
    _send_hit_shape
  end

  def remove_hit_sprite(sprite)
    list = @_hit_sprites
    return unless list
    i = list.index(sprite)
    return unless i
    list.delete_at(i)
    sprite._hit_mark(false, nil)
    _send_hit_shape
  end

  # Back to the window rectangle.
  def clear_hit_shape
    list = @_hit_sprites
    if list
      i = 0
      while i < list.size
        list[i]._hit_mark(false, nil)
        i += 1
      end
    end
    @_hit_rects = nil
    @_hit_mask = nil
    @_hit_sprites = nil
    _send_hit_shape
  end

  def on_resize(new_width, new_height)
    # Called from C
  end

  # Called from _spin_wait for system commands
  def _handle_system_control(msg)
    case msg["cmd"]
    when "suspend"
      @_suspended = true
      on_suspend
      Log.info("App #{@_name} suspended")
    when "resume"
      @_suspended = false
      on_resume
      Log.info("App #{@_name} resumed")
    when "focus"
      on_focus
    when "blur"
      on_blur
    when "before_park"
      _before_park(msg["seq"])
    when "stop"
      Log.info("App #{@_name} received stop command")
      stop
    when "clear_and_stop"
      Log.info("App #{@_name} clearing canvas and stopping")
      if @gfx
        @gfx.clear(0x00)
        @gfx.present
      end
      stop
    when "quit_request"
      # Ctrl+Q on a built-in app: the kernel asks instead of stopping it, so an
      # app holding unsaved state can put a question to the user first.
      on_quit_request
    when "long_press"
      # The kernel saw a left press held still for a second on this frameless
      # window (doc/frameless_window/ W3b): the touch-only way to the window
      # menu, the same hook as a right click.
      if @_frameless && !@_fullscreen
        lx = msg["x"]
        ly = msg["y"]
        # a frameless window's area is the whole window: x is wx
        px = lx.is_a?(Integer) ? lx : 0
        py = ly.is_a?(Integer) ? ly : 0
        on_frameless_right_click({ type: :long_press, button: 1,
                                   x: px, y: py, wx: px, wy: py })
      end
    end
  end

  # The kernel is about to suspend this app and has sent on_blur before this:
  # it waits a moment for the answer. Reading a pixel waits until the display
  # has done all that was drawn, so nothing of it is left to come out over
  # what is shown next. An app that is ending says so itself ("exit").
  def _before_park(seq)
    return nil unless @_running
    @gfx.get_pixel(0, 0) if @gfx
    ready = MessagePack.pack({ "cmd" => "park_ready", "seq" => seq })
    _send_message(0, FmrbConst::MSG_TYPE_APP_CONTROL, ready)
    nil
  end

  # Ctrl+Q. Override to confirm before closing; the default is to close.
  def on_quit_request
    Log.info("App #{@_name} quit request")
    stop
  end

  # End the current _spin now, so main_loop reaches on_update without waiting
  # out the timeout the app asked for.
  #
  # _spin keeps delivering messages for its whole wait but never returns early
  # on its own, so an app that learns from a message that it must act sooner
  # than it planned cannot act on it: the service host is told, from inside
  # on_control, to call a service back in 200 ms while it is part-way through
  # a 30 second sleep, and without this the callback waits out the sleep.
  #
  # Only meaningful from inside a callback _spin dispatched (on_control,
  # on_event) -- the flag is cleared when _spin starts, so asking from
  # on_update, where the next sleep is about to be recomputed anyway, does
  # nothing. Apps that never call it pay one ivar read per message.
  #
  # It is also what lets an idle app sleep for a long time at all: without a
  # way out, "sleep until the next deadline" has to be capped at whatever the
  # app might later be asked to do in a hurry, which is a poll by another
  # name (doc/user_extension/services/plan.md, the idle-sleep paragraph).
  def request_early_update
    @_spin_break = true
    nil
  end

  def clear_timer(timer_id)
    @_timers.reject! { |t| t[:id] == timer_id } if @_timers
    nil
  end

  # Runs on every turn of the app loop, so it is written to cost nothing when
  # nothing is due: no blocks (passing one costs ~0.4 ms here) and no arrays
  # until there is actually a timer to fire.
  def _run_timers
    timers = @_timers
    return if timers.nil?
    count = timers.size
    return if count == 0

    now = Machine.board_millis
    i = 0
    due_count = 0
    while i < count
      due_count += 1 if timers[i][:at] <= now
      i += 1
    end
    return if due_count == 0

    due = []
    keep = []
    i = 0
    while i < count
      t = timers[i]
      if t[:at] <= now
        due << t
      else
        keep << t
      end
      i += 1
    end
    # Swap the list in before running anything: a callback that arms a new
    # timer has to land in the list that survives, not in the one being
    # replaced.
    @_timers = keep
    i = 0
    while i < due.size
      blk = due[i][:blk]
      blk.call if blk
      i += 1
    end
  end

  def publish(topic, data = nil)
    send_message(FmrbConst::PROC_ID_KERNEL, FmrbConst::MSG_TYPE_APP_CONTROL,
      {"cmd" => "publish", "topic" => topic, "data" => data})
  end

  # request_reload, request_fullscreen(on) and the _raw forms of the two
  # below are the boundary's (C).
  # dir: the folder the dialog opens in ("" or left out: where it always
  # opens). types: the extensions to list (["png", "bmp"]; empty: every
  # file). name: the file name a save dialog starts with. The boundary's form
  # has no room for them, so a request with any goes as the message the
  # boundary would have sent, plus what was given.
  # A message is 176 bytes at most, and the kernel adds to this one on its way
  # to the desktop: what does not fit is left out, the name first -- a longer
  # message would not be sent at all.
  def request_file_select(mode = "open", dir: "", types: [], name: "")
    list = types.join(",")
    return request_file_select_raw(mode) if dir.empty? && list.empty? && name.empty?
    msg = { "cmd" => "file_select", "mode" => mode }
    msg["dir"] = dir unless dir.empty?
    room = 110 - dir.bytesize
    if !list.empty? && list.bytesize <= room
      msg["types"] = list
      room -= list.bytesize
    end
    msg["name"] = name if !name.empty? && name.bytesize <= room
    send_message(FmrbConst::PROC_ID_KERNEL, FmrbConst::MSG_TYPE_APP_CONTROL, msg)
    nil
  end

  # Ask the kernel to run a file (.rb / .bas) as an app.
  #
  # An app cannot spawn another app, so this is a request: the kernel stops the
  # instance a previous request started (prev_pid, may be nil), spawns the file,
  # and gives it the keyboard. The new pid comes back as an APP_CONTROL message
  # {"cmd" => "run_result", "path" => ..., "pid" => ... (nil on failure)}.
  # Paths are limited to /app and /home by the kernel.
  def request_run(path, prev_pid = nil)
    request_run_raw(path, prev_pid.nil? ? -1 : prev_pid)
  end

  # request_fullscreen(on) is the boundary's (C): the VM keeps running, and
  # the answer arrives as on_resize with @_fullscreen and the user area
  # already updated.
  def toggle_fullscreen
    request_fullscreen(!@_fullscreen)
  end

  def send_message(dest_pid, msg_type, data)
    # Auto-serialize all data to msgpack binary
    binary_data = MessagePack.pack(data)
    _send_message(dest_pid, msg_type, binary_data)
  end

  def set_window_position(x, y)
    _set_window_param(:pos_x, x)
    _set_window_param(:pos_y, y)
    @gfx.present if @gfx  # Immediately reflect position change
    self
  end

  def delete_canvas_gfx(gfx)
    _delete_canvas(gfx.canvas_id)
    # Its drawer goes too, so a later destroy cannot reach a canvas that was
    # given the same id since.
    gfx.destroy
    nil
  end
end
