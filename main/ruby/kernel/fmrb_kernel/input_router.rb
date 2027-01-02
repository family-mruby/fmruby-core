# Input Router module for FmrbKernelImpl
# HID event routing and coordinate transformation

module InputRouterMixin
  # Must match the floor enforced by fmrb_app_update_window_size() in
  # main/app/fmrb_app.c; bare const inside a mixin method only resolves
  # against the mixin's own scope, so the constants must live here.
  MIN_WINDOW_WIDTH = 64
  MIN_WINDOW_HEIGHT = 64

  # Minimum interval between resize_preview_update messages sent to
  # SystemDesktop. The desktop's draw_foreground takes ~30-50 ms per call
  # (clear + menu_bar + clock + taskbar + outline + present), so anything
  # tighter than this just piles up in the queue and makes the outline
  # lag behind the cursor. 100 ms (10 Hz) is enough for a drag-resize
  # outline and leaves plenty of headroom for the desktop.
  RESIZE_PREVIEW_MIN_INTERVAL_MS = 100

  # window_drag = "anywhere" (doc/frameless_window/): a left press is held
  # back from the app until the pointer has moved more than this many pixels
  # from where it went down (then the kernel drags the window) or the button
  # comes up first (then the press and the release reach the app: a click).
  # Compared as a squared distance.
  DRAG_HOLD_PX = 4

  # A held press on a frameless window that neither moved past DRAG_HOLD_PX
  # nor came up for this long is a long press (doc/frameless_window/ W3b):
  # the app is told ("long_press", the same hook as a right click, its
  # touch-only way to close) and the release that follows does nothing.
  LONG_PRESS_MS = 1000

  # window_drag values in the window list (FMRB_WINDOW_DRAG_* in fmrb_app.h).
  WINDOW_DRAG_TITLE = 0
  WINDOW_DRAG_ANYWHERE = 1

  # The maximize button of a resizable window's title bar
  # (doc/window_maximize/): its middle from the right edge and the top, and
  # how far from there a press still hits it. Same as FMRB_MAX_BTN_* in
  # components/fmrb_common/include/fmrb_layout_geom.h, which draws it.
  MAX_BUTTON_CX = 17
  MAX_BUTTON_CY = 5
  MAX_BUTTON_REACH = 5

  # Two presses on a title this near and this soon are a double-click, which
  # does what the button does.
  TITLE_DOUBLE_MS = 400
  TITLE_DOUBLE_PX = 4

  def handle_hid_event(msg)
    data_binary = msg[:data]
    src_pid = msg[:src_pid]

    # Kana input mode changed (2-byte payload, so it has to be handled before
    # the mouse-shaped size check below). The host already told the focused
    # app; the desktop gets it too so the mode is visible from anywhere, since
    # kana input belongs to the machine rather than to one app.
    if data_binary.size >= 2 && data_binary.getbyte(0) == 9
      if @desktop_pid && @desktop_pid != @hid_target_pid
        _send_raw_message(@desktop_pid, FmrbConst::MSG_TYPE_HID_EVENT, data_binary)
      end
      return
    end

    # Parse HID event data (binary format)
    # Format: subtype(1 byte) + button(1 byte) + x(2 bytes) + y(2 bytes)
    return if data_binary.size < 6

    subtype = data_binary.getbyte(0)
    button = data_binary.getbyte(1)
    # Little endian: low byte first, high byte second
    x = data_binary.getbyte(2) | (data_binary.getbyte(3) << 8)
    y = data_binary.getbyte(4) | (data_binary.getbyte(5) << 8)

    t0 = Machine.board_millis
    begin
      case subtype
      when 4  # Mouse button down
        # Force refresh: spawn marks the list dirty BEFORE the new app's task
        # has reached PROC_STATE_RUNNING, so update_window_list() inside
        # enter_fullscreen captures a list that excludes the new fullscreen
        # app. Subsequent INIT->RUNNING transitions in C don't propagate up
        # as a dirty mark, so the cached list stays stale until something
        # else (drag, resize, focus_app, ...) marks it again. Refreshing on
        # every click costs one fmrb_app_get_window_list call (semaphore +
        # FMRB_MAX_APPS=7 loop) and removes the routing race.
        mark_window_list_dirty
        update_window_list(false)

        # In fullscreen mode, route directly to the fullscreen app -- the whole
        # screen including the top rows, where the desktop menu bar would be.
        # The desktop is suspended and its menu bar is not on screen there, and
        # the fullscreen editor puts its own menu bar in exactly those rows.
        if @fullscreen_pid
          target_window = find_window_by_pid(@fullscreen_pid)
        else
          target_window = find_window_at(x, y)
        end

        if target_window.nil?
          # Fallback to desktop (only if not suspended)
          if @desktop_pid && !app_suspended?(@desktop_pid)
            target_window = find_window_by_pid(@desktop_pid)
          end
          if target_window.nil?
            Log.info("No window at (#{x},#{y})")
            return
          end
        end

        target_pid = target_window[:pid]
        target_name = target_window[:app_name]
        target_z = target_window[:z_order]
        win_x = target_window[:x]
        win_y = target_window[:y]
        win_width = target_window[:width]
        win_height = target_window[:height]

        #Log.debug("Click at (#{x},#{y}) -> '#{target_name}' (PID #{target_pid}, Z=#{target_z})")

        # Bring clicked window to front. The window is on screen, so the
        # answer is normally yes; it goes through the predicate so that every
        # focus path in the kernel decides this in one place (focusable?).
        # Except a click inside a desktop overlay that takes no keys (the error
        # dialog): it only closes the dialog, so the keyboard stays where it
        # was. find_window_at has already cleared the overlay state when the
        # click fell outside it, so this is true only for a click inside.
        # Nor while the keys desktop's error dialog has the keyboard.
        can_focus = focusable?(target_pid) && !@keys_dialog_up &&
                    !keyless_overlay_hit?(target_pid, x, y)
        if can_focus
          _bring_to_front(target_pid)
          _set_hid_target(target_pid)
          @hid_target_pid = target_pid  # Track HID target
          mark_window_list_dirty  # Z-order changed
        end

        # Calculate relative position within window
        relative_x = x - win_x
        relative_y = y - win_y

        #Log.debug("Relative pos in window: (#{relative_x},#{relative_y}), size=#{win_width}x#{win_height}")

        # Record mouse_down window for button_up event routing
        @mouse_down_pid = target_pid

        # A fullscreen app is not a window the user can move or resize: its
        # canvas is the whole screen, and the rows where a title bar would be
        # are the app's own (the editor's menu bar). Without this, a press in
        # the top 11 rows started a drag and the fullscreen canvas slid off the
        # screen. Both the resize handle and the title-bar test are skipped.
        in_fullscreen = (@fullscreen_pid == target_pid)

        # How the window may be dragged (window_drag) and whether its top rows
        # are a title bar at all (window_frame = "none" says they are not).
        drag_mode = target_window[:drag] || WINDOW_DRAG_TITLE
        frameless = target_window[:frameless] == true
        # The press goes to the app now, unless an anywhere-drag holds it.
        hold_press = false

        # A resizable window's title bar: the maximize button, and the title
        # for a double-click. The second press of one is the kernel's: the app
        # is not given it nor its release, and no drag starts.
        sizable = !in_fullscreen && !frameless && button == 1 && target_window[:resizable] == true
        if title_double_click?(sizable, target_window, relative_x, relative_y, x, y)
          @capture_mode = :taken
          @capture_pid = target_pid
          toggle_window_max(target_pid)
          return
        end

        # Check for resize handle (bottom-right 10x10 area) first
        # Only for resizable windows
        if !in_fullscreen && target_window[:resizable] &&
           relative_x >= win_width - 10 && relative_y >= win_height - 10
          # Start resize and capture mouse
          @capture_mode = :resize
          @capture_pid = target_pid
          @resize_start_width = win_width
          @resize_start_height = win_height
          @resize_start_x = x
          @resize_start_y = y
          # Per-app minimum (falls back to the global floor when unset / 0).
          tw_min_w = target_window[:min_width]
          tw_min_h = target_window[:min_height]
          @resize_min_w = (tw_min_w && tw_min_w > 0) ? tw_min_w : MIN_WINDOW_WIDTH
          @resize_min_h = (tw_min_h && tw_min_h > 0) ? tw_min_h : MIN_WINDOW_HEIGHT
          # Outline-only preview: do not call _update_window_size until mouse_up.
          # Track the live (uncommitted) rectangle and ask SystemDesktop to draw
          # the outline on its z=254 foreground layer.
          @resize_preview_win_x = win_x
          @resize_preview_win_y = win_y
          @resize_preview_w = win_width
          @resize_preview_h = win_height
          @resize_preview_last_send_ms = 0
          send_resize_preview("resize_preview_start",
                              win_x, win_y, win_width, win_height)
          Log.info("Start resize: PID #{target_pid}, size=(#{win_width}x#{win_height})")
        elsif sizable && max_button_hit?(relative_x, relative_y, win_width)
          # The app is given the press (it draws the button pressed); the
          # release decides.
          @capture_mode = :max
          @capture_pid = target_pid
        # Check if click is in menu bar region (not resizing and not close button)
        elsif !in_fullscreen && !frameless && drag_mode == WINDOW_DRAG_TITLE &&
              target_name != "system_desktop" && target_name != "system_overlay" && relative_y < 11 &&
              relative_x < win_width - (target_window[:resizable] ? MAX_BUTTON_CX + MAX_BUTTON_REACH : 10)
          # Start drag and capture mouse (excluding the buttons' area on the right)
          @capture_mode = :drag
          @capture_pid = target_pid
          @drag_offset_x = x - win_x
          @drag_offset_y = y - win_y
          @drag_min_y = drag_min_y(frameless)
          @drag_moved = false
          Log.info("Start drag: PID #{target_pid}, offset=(#{@drag_offset_x},#{@drag_offset_y})")
        elsif !in_fullscreen && drag_mode == WINDOW_DRAG_ANYWHERE && button == 1 &&
              target_name != "system_desktop" && target_name != "system_overlay"
          # Anywhere-drag: hold the press. The window is captured from here,
          # so the moves and the release come back to this window whatever is
          # under the pointer; mouse_move turns the hold into a drag, mouse_up
          # into a click.
          @capture_mode = :press
          @capture_pid = target_pid
          @drag_offset_x = x - win_x
          @drag_offset_y = y - win_y
          @drag_min_y = drag_min_y(frameless)
          @drag_moved = false
          @press_x = x
          @press_y = y
          @press_ms = Machine.board_millis
          # Only a frameless window running a Ruby base gets a long press
          # (the base turns it into on_frameless_right_click); elsewhere the
          # hold stays a click or a drag however long it lasts.
          @press_long_ok = frameless && long_press_runtime?(target_pid)
          hold_press = true
        end

        # Create new binary message with relative coordinates
        # Format: subtype(1 byte) + button(1 byte) + x(2 bytes) + y(2 bytes)
        # .b: string literals are frozen under Spinel, so a buffer that setbyte
        # fills has to be a fresh copy; binary, because a NUL-led literal copied as
        # text is cut at the first NUL once Spinel holds it in a String handle.
        relative_data = "\x00\x00\x00\x00\x00\x00".b
        relative_data.setbyte(0, subtype)
        relative_data.setbyte(1, button)
        relative_data.setbyte(2, relative_x & 0xFF)        # x low byte
        relative_data.setbyte(3, (relative_x >> 8) & 0xFF) # x high byte
        relative_data.setbyte(4, relative_y & 0xFF)        # y low byte
        relative_data.setbyte(5, (relative_y >> 8) & 0xFF) # y high byte

        if hold_press
          # Kept for mouse_up, which sends it ahead of the release if the
          # press turns out to be a click.
          @press_data = relative_data
        else
          # Forward event with relative coordinates to the clicked window
          order_pending_move_before(target_pid)
          _send_raw_message(target_pid, FmrbConst::MSG_TYPE_HID_EVENT, relative_data)
        end

      when 3  # Mouse move
        # A held press becomes a drag once the pointer has gone far enough.
        # (:long, a long press already told, takes no drag.)
        if @capture_mode == :press && @capture_pid
          dx = x - @press_x
          dy = y - @press_y
          if dx * dx + dy * dy > DRAG_HOLD_PX * DRAG_HOLD_PX
            @capture_mode = :grab
            Log.info("Start drag (anywhere): PID #{@capture_pid}, offset=(#{@drag_offset_x},#{@drag_offset_y})")
          end
        end

        # Handle drag/resize operations based on @capture_mode
        if @capture_mode == :resize && @capture_pid
          # Calculate new window size with constraints
          new_width = @resize_start_width + (x - @resize_start_x)
          new_height = @resize_start_height + (y - @resize_start_y)

          # Apply per-app minimum size (captured at mouse_down).
          min_w = @resize_min_w || MIN_WINDOW_WIDTH
          min_h = @resize_min_h || MIN_WINDOW_HEIGHT
          new_width = min_w if new_width < min_w
          new_height = min_h if new_height < min_h

          # Outline-only preview: track the rectangle and refresh the overlay,
          # but defer the actual _update_window_size (and the on_resize it
          # triggers) until mouse_up to avoid per-pixel redraw storms.
          @resize_preview_w = new_width
          @resize_preview_h = new_height
          send_resize_preview("resize_preview_update",
                              @resize_preview_win_x, @resize_preview_win_y,
                              new_width, new_height)

        elsif (@capture_mode == :drag || @capture_mode == :grab) && @capture_pid
          # Calculate new window position
          new_x = x - @drag_offset_x
          new_y = y - @drag_offset_y

          # Clamp to the range accepted by the C API (0..65535). The C function
          # raises ArgumentError on out-of-range values, and accumulating those
          # exceptions from mouse_move events has been observed to corrupt the
          # mruby-task context on ESP32. Clamp here to avoid the raise.
          new_x = 0 if new_x < 0
          new_x = 65535 if new_x > 65535
          new_y = @drag_min_y if new_y < @drag_min_y
          new_y = 65535 if new_y > 65535

          # Update window position
          if _update_window_position(@capture_pid, new_x, new_y)
            mark_window_list_dirty  # Position changed
            @drag_moved = true
          else
            Log.info("Failed to update window position")
            # Release capture on error
            @capture_pid = nil
            @capture_mode = nil
          end
        end

        # Forward mouse_move event:
        # - Resize: do NOT forward to the app. The app is not interactive
        #   while being resized (we only draw an outline overlay), and the
        #   high-rate mouse_move stream was overflowing the app's message
        #   queue, blocking the router for 100 ms per send and making the
        #   outline visibly lag behind the cursor.
        # - Drag: forward to @capture_pid so the app sees the cursor leaving.
        # - Anywhere-drag, held or dragging: not forwarded. The app has not
        #   been told of the press, so moves would read as hovering.
        # - A double-click on a title: not forwarded, as its press was not.
        # - Otherwise: forward to @hid_target_pid (focused window).
        target_pid = if @capture_mode == :resize || @capture_mode == :press ||
                        @capture_mode == :grab || @capture_mode == :long || @capture_mode == :taken
                       nil
                     else
                       @capture_pid || @hid_target_pid
                     end
        if target_pid
          # The relative position is taken from the kernel's copy of the
          # window list, which an app that moves itself (set_window_position)
          # leaves out of date: refresh it when any window has moved. Not
          # during a title drag, which moves the window itself on every move
          # and has always used the copy as it stands.
          update_window_list(false) unless @capture_mode == :drag
          # Convert to window-relative coordinates
          target_window = find_window_by_pid(target_pid)
          if target_window
            relative_x = x - target_window[:x]
            relative_y = y - target_window[:y]

            # Create new binary message with relative coordinates
            relative_data = "\x00\x00\x00\x00\x00\x00".b
            relative_data.setbyte(0, subtype)
            relative_data.setbyte(1, button)
            relative_data.setbyte(2, relative_x & 0xFF)        # x low byte
            relative_data.setbyte(3, (relative_x >> 8) & 0xFF) # x high byte
            relative_data.setbyte(4, relative_y & 0xFF)        # y low byte
            relative_data.setbyte(5, (relative_y >> 8) & 0xFF) # y high byte

            # Never block on a full queue for a move: positions are absolute,
            # so only the newest one matters. Latch it and let the flush in
            # tick_process deliver the final position once the app drains.
            # Blocking here is what froze the whole input path for seconds
            # when an app stalled (doc/midi/report/p7_6.md 6.2).
            if _try_send_raw_message(target_pid, FmrbConst::MSG_TYPE_HID_EVENT, relative_data)
              @pending_move_pid = nil
            else
              @pending_move_pid = target_pid
              @pending_move_data = relative_data
            end
          end
        end

      when 10  # Mouse wheel
        # The wheel goes to the focused window, not to the one under the
        # pointer (doc/mouse_wheel/plan.md): simpler to reason about, at the
        # price of having to click a window before turning the wheel at it.
        # A drag owns the pointer while it lasts, so it wins as it does for
        # moves. The byte in the button slot is the notch count, signed; it is
        # copied through untouched and read as signed on the app side.
        target_pid = @capture_pid || @hid_target_pid
        if target_pid
          target_window = find_window_by_pid(target_pid)
          if target_window
            relative_x = x - target_window[:x]
            relative_y = y - target_window[:y]
            relative_data = "\x00\x00\x00\x00\x00\x00".b
            relative_data.setbyte(0, subtype)
            relative_data.setbyte(1, button)                   # notches (signed)
            relative_data.setbyte(2, relative_x & 0xFF)
            relative_data.setbyte(3, (relative_x >> 8) & 0xFF)
            relative_data.setbyte(4, relative_y & 0xFF)
            relative_data.setbyte(5, (relative_y >> 8) & 0xFF)
            # Sent the way a click is, not the way a move is: a dropped notch
            # is a turn of the wheel that did nothing, and there is no later
            # event to correct it.
            order_pending_move_before(target_pid)
            _send_raw_message(target_pid, FmrbConst::MSG_TYPE_HID_EVENT, relative_data)
          end
        end

      when 5  # Mouse button up
        # Another button let go while an anywhere-drag, the maximize button or
        # a title's double-click holds the left one: pass it on and keep the
        # hold (the left release settles it).
        held = @capture_mode == :press || @capture_mode == :grab || @capture_mode == :long ||
               @capture_mode == :max || @capture_mode == :taken
        other_button = held && button != 1
        # Forward to captured window or mouse_down window
        target_pid = @capture_pid || @mouse_down_pid
        # An anywhere-drag or a title's double-click took the press from the
        # app, or a long press has been told already: nothing to tell it.
        if (@capture_mode == :grab || @capture_mode == :long || @capture_mode == :taken) && !other_button
          target_pid = nil
        end
        update_window_list(false) if target_pid
        if target_pid
          # Convert to window-relative coordinates
          target_window = find_window_by_pid(target_pid)
          if target_window
            relative_x = x - target_window[:x]
            relative_y = y - target_window[:y]
            win_width = target_window[:width]
            target_name = target_window[:app_name]

            # Create new binary message with relative coordinates
            relative_data = "\x00\x00\x00\x00\x00\x00".b
            relative_data.setbyte(0, subtype)
            relative_data.setbyte(1, button)
            relative_data.setbyte(2, relative_x & 0xFF)        # x low byte
            relative_data.setbyte(3, (relative_x >> 8) & 0xFF) # x high byte
            relative_data.setbyte(4, relative_y & 0xFF)        # y low byte
            relative_data.setbyte(5, (relative_y >> 8) & 0xFF) # y high byte

            # A held press that never became a drag is a click: the app gets
            # the press it was not given at mouse_down, then the release.
            if @capture_mode == :press && !other_button
              order_pending_move_before(target_pid)
              _send_raw_message(target_pid, FmrbConst::MSG_TYPE_HID_EVENT, @press_data)
            end
            order_pending_move_before(target_pid)
            _send_raw_message(target_pid, FmrbConst::MSG_TYPE_HID_EVENT, relative_data)

            # Let go on the maximize button: after the release, so that the
            # app has drawn the button as it was before it is resized.
            if @capture_mode == :max && !other_button && max_button_hit?(relative_x, relative_y, win_width)
              toggle_window_max(target_pid)
            end

            # Close-button click: ask non-mruby apps to stop via APP_CONTROL so
            # their runtime can unwind in its own context (Lua hook / BASIC
            # loop poll) and let the task wrapper run its cleanup. Ruby apps
            # still self-close via their own on_event handler.
            if button == 1 && relative_y < 11 && relative_x >= win_width - 10 &&
               target_window[:frameless] != true &&
               target_name != "system_desktop" && target_name != "system_overlay"
              info = _get_app_info(target_pid)
              if info && info[:vm_type] != :mruby
                Log.info("Close button on #{info[:vm_type]} app: request stop PID #{target_pid}")
                stop_data = MessagePack.pack({"cmd" => "stop"})
                _send_raw_message(target_pid, FmrbConst::MSG_TYPE_APP_CONTROL, stop_data)
              end
            end
          end
        end

        # A release of another button during an anywhere-drag leaves it held.
        return if other_button

        # Release capture and reset state based on @capture_mode
        if @capture_mode == :resize
          # Commit the final size once on mouse_up. This is the only call to
          # _update_window_size during a resize gesture, so the app's on_resize
          # callback fires exactly once.
          final_w = @resize_preview_w || @resize_start_width
          final_h = @resize_preview_h || @resize_start_height
          if @capture_pid && final_w > 0 && final_h > 0
            if _update_window_size(@capture_pid, final_w, final_h)
              mark_window_list_dirty
            else
              Log.info("Failed to commit window size on mouse_up")
            end
          end
          send_resize_preview("resize_preview_end", 0, 0, 0, 0)
          Log.info("End resize: PID #{@capture_pid}, final=(#{final_w}x#{final_h})")
          @resize_start_width = 0
          @resize_start_height = 0
          @resize_start_x = 0
          @resize_start_y = 0
          @resize_preview_win_x = 0
          @resize_preview_win_y = 0
          @resize_preview_w = 0
          @resize_preview_h = 0
        elsif @capture_mode == :drag || @capture_mode == :grab
          Log.info("End drag: PID #{@capture_pid}")
          notify_moved(@capture_pid) if @drag_moved && @capture_pid
          @drag_offset_x = 0
          @drag_offset_y = 0
        end
        @press_data = ""
        @drag_moved = false

        # Clear all mouse button state
        @capture_pid = nil
        @capture_mode = nil
        @mouse_down_pid = nil
      end

      # Slow-event indicator: mouse moves arrive at 30 Hz, so anything
      # over one 33 ms interval accumulates backlog in the kernel queue
      elapsed = Machine.board_millis - t0
      if elapsed > 25
        Log.warn("hid_event slow: subtype=#{subtype} capture=#{@capture_mode} #{elapsed}ms")
      end

      @hid_lat_n += 1
      @hid_lat_sum += elapsed
      @hid_lat_max = elapsed if elapsed > @hid_lat_max
      @hid_lat_ge1 += 1 if elapsed >= 1
      @hid_lat_ge5 += 1 if elapsed >= 5
      @hid_lat_ge10 += 1 if elapsed >= 10
      @hid_lat_gt25 += 1 if elapsed > 25
      if @hid_lat_n >= 1000
        Log.info("hid_lat: n=#{@hid_lat_n} sum_ms=#{@hid_lat_sum} max_ms=#{@hid_lat_max} ge1=#{@hid_lat_ge1} ge5=#{@hid_lat_ge5} ge10=#{@hid_lat_ge10} gt25=#{@hid_lat_gt25}")
        @hid_lat_n = 0
        @hid_lat_sum = 0
        @hid_lat_max = 0
        @hid_lat_ge1 = 0
        @hid_lat_ge5 = 0
        @hid_lat_ge10 = 0
        @hid_lat_gt25 = 0
      end

    rescue => e
      Log.error("Error in handle_hid_event: #{e.class}: #{e.message}")
    end
  end

  # The error dialog asked for the keyboard (overlay_state "take_keys"), so
  # that Return closes it: the desktop gets the keys while it is up, without
  # coming to the front (its canvas is the bottom one), and whoever had them is
  # remembered. Not under the keys desktop, which routes keys itself
  # (keys_dialog_opened), nor over
  # a fullscreen app (the desktop is not drawn then).
  def overlay_take_keys
    return if @keys_mode || @fullscreen_pid || @desktop_pid.nil?
    unless @overlay_keys_held
      @overlay_keys_held = true
      @overlay_keys_prev = @hid_target_pid
    end
    return if @hid_target_pid == @desktop_pid
    _set_hid_target(@desktop_pid)
    @hid_target_pid = @desktop_pid
  end

  # The dialog closed (or another overlay replaced it): the keyboard goes back
  # to whoever had it, unless something else took it meanwhile or that app is
  # gone.
  def overlay_give_keys_back
    return unless @overlay_keys_held
    @overlay_keys_held = false
    prev = @overlay_keys_prev
    @overlay_keys_prev = nil
    return if prev.nil? || prev == @desktop_pid
    return unless @hid_target_pid == @desktop_pid
    return unless focusable?(prev)
    _set_hid_target(prev)
    @hid_target_pid = prev
  end

  # True when a click at (x, y) routed to the desktop lands inside its current
  # overlay and the desktop said that overlay takes no keys.
  def keyless_overlay_hit?(pid, x, y)
    return false unless @desktop_overlay_active && @desktop_overlay_keyless
    return false if @fullscreen_pid
    return false unless pid == @desktop_pid
    return false if y < $menu_bar_height
    r = @desktop_overlay_rect
    x >= r[:x] && x < r[:x] + r[:w] && y >= r[:y] && y < r[:y] + r[:h]
  end

  # Notify SystemDesktop to draw / update / clear the resize-preview outline
  # on its foreground layer (z=254). The desktop renders only a rectangle
  # frame so the app underneath is not forced to repaint per mouse_move.
  #
  # USB mice generate ~100 Hz of mouse_move events; SystemDesktop's
  # draw_foreground takes ~30-50 ms. Forwarding every event would fill the
  # desktop's message queue and force the router to chew through stale
  # coordinates while the cursor keeps moving — the outline visibly trails
  # the cursor. Two defenses:
  #   1. Rate-limit "resize_preview_update" to RESIZE_PREVIEW_MIN_INTERVAL_MS
  #      so we never push the queue faster than the desktop can drain it.
  #   2. Use _try_send_raw_message (timeout=0) for updates so that even if
  #      the queue is momentarily full (e.g. desktop busy with a dropdown),
  #      the router does not block — the update is simply dropped.
  # "resize_preview_start" / "resize_preview_end" bracket the gesture and
  # MUST be delivered, so they bypass both the rate limit and the drop.
  # Deliver the latched mouse move once the target's queue has room again.
  # Called from tick_process, so the final position of a gesture arrives at
  # most one kernel loop period after the app starts draining.
  def flush_pending_move
    return unless @pending_move_pid
    if _try_send_raw_message(@pending_move_pid, FmrbConst::MSG_TYPE_HID_EVENT, @pending_move_data)
      @pending_move_pid = nil
    end
  end

  # A button must not be overtaken by an older move. Deliver the latched move
  # first if it fits; drop it otherwise -- the button carries its own
  # coordinates, so a lost intermediate position is harmless.
  def order_pending_move_before(pid)
    return unless @pending_move_pid == pid
    _try_send_raw_message(@pending_move_pid, FmrbConst::MSG_TYPE_HID_EVENT, @pending_move_data)
    @pending_move_pid = nil
  end

  # How far up a drag may take a window. The menu bar covers the top rows and
  # takes their clicks, so a title bar moved under it could not be grabbed
  # again. A frameless window has no title bar to lose; without a desktop
  # there is no menu bar.
  def drag_min_y(frameless)
    return 0 if frameless || !@desktop_pid
    $menu_bar_height
  end

  # From tick_process: a held press that stayed still for LONG_PRESS_MS on a
  # frameless window becomes a long press. The app gets "long_press" with the
  # window-relative point; the press it never got is dropped, and the
  # release is not sent either (mouse_up, :long).
  def tick_long_press
    return unless @capture_mode == :press && @press_long_ok && @capture_pid
    return if Machine.board_millis - @press_ms < LONG_PRESS_MS
    @capture_mode = :long
    pid = @capture_pid
    Log.info("Long press: PID #{pid}")
    data = MessagePack.pack({ "cmd" => "long_press",
                              "x" => @drag_offset_x, "y" => @drag_offset_y })
    _send_raw_message(pid, FmrbConst::MSG_TYPE_APP_CONTROL, data)
  rescue => e
    Log.error("tick_long_press failed: #{e.class}: #{e.message}")
  end

  # Whether (rx, ry), relative to a window of width w, hits its maximize
  # button.
  def max_button_hit?(rx, ry, w)
    dx = rx - (w - MAX_BUTTON_CX)
    dy = ry - MAX_BUTTON_CY
    dx >= -MAX_BUTTON_REACH && dx <= MAX_BUTTON_REACH &&
      dy >= -MAX_BUTTON_REACH && dy <= MAX_BUTTON_REACH
  end

  # Maximize a window, or put a maximized one back (fmrb_app_layout.c, which
  # also tells the app its new size and place).
  def toggle_window_max(pid)
    mark_window_list_dirty if _toggle_window_max(pid)
  end

  # From mouse down: whether this press and the one before make a double-click
  # on the title of win (sizable: a resizable window with a title bar, pressed
  # with the left button), and remember this one for the next. The title is
  # the bar's rows right of the menu button and left of the maximize button.
  # The first press drags the window while it is held, so a hand that shook
  # has moved it a little: the window goes back to where it was first (else a
  # maximized window would no longer be one). Moved farther, it was a drag.
  def title_double_click?(sizable, win, rx, ry, x, y)
    pid = win[:pid]
    on_title = sizable && ry >= 0 && ry < 11 && rx >= 14 &&
               rx < win[:width] - (MAX_BUTTON_CX + MAX_BUTTON_REACH)
    now = Machine.board_millis
    again = on_title && @title_pid == pid && now - @title_ms <= TITLE_DOUBLE_MS &&
            (x - @title_x).abs <= TITLE_DOUBLE_PX && (y - @title_y).abs <= TITLE_DOUBLE_PX &&
            (win[:x] - @title_win_x).abs <= TITLE_DOUBLE_PX && (win[:y] - @title_win_y).abs <= TITLE_DOUBLE_PX
    if again
      @title_pid = -1
      if win[:x] != @title_win_x || win[:y] != @title_win_y
        _update_window_position(pid, @title_win_x, @title_win_y)
      end
      return true
    end
    @title_pid = on_title ? pid : -1
    @title_ms = now
    @title_x = x
    @title_y = y
    @title_win_x = win[:x]
    @title_win_y = win[:y]
    false
  end

  # Whether the app runs a Ruby base, the only one that knows "long_press";
  # the other runtimes are not sent it.
  def long_press_runtime?(pid)
    info = _get_app_info(pid)
    return false unless info
    vm = info[:vm_type]
    vm == :mruby || vm == :native
  end

  # Tell an app the kernel has moved its window (end of a drag), so its
  # pos_x / pos_y say where it is, and a maximized window's button changes
  # back. Every base handles it without a hook; the BASIC runtime has none.
  # Lua, Python and wasm apps need it only for the button.
  def notify_moved(pid)
    info = _get_app_info(pid)
    return unless info
    vm = info[:vm_type]
    update_window_list(false)
    win = find_window_by_pid(pid)
    return unless win
    return unless vm == :mruby || vm == :native ||
                  (win[:resizable] && (vm == :lua || vm == :micropython || vm == :wasm))
    data = MessagePack.pack({ "cmd" => "moved", "x" => win[:x], "y" => win[:y] })
    _send_raw_message(pid, FmrbConst::MSG_TYPE_APP_CONTROL, data)
  rescue => e
    Log.error("notify_moved failed: #{e.class}: #{e.message}")
  end

  def send_resize_preview(cmd, x, y, w, h)
    return unless @desktop_pid
    if cmd == "resize_preview_update"
      now = Machine.board_millis
      @resize_preview_last_send_ms ||= 0
      return if (now - @resize_preview_last_send_ms) < RESIZE_PREVIEW_MIN_INTERVAL_MS
      @resize_preview_last_send_ms = now
    end
    data = MessagePack.pack({
      "cmd" => cmd,
      "x" => x, "y" => y, "w" => w, "h" => h
    })
    if cmd == "resize_preview_update"
      _try_send_raw_message(@desktop_pid, FmrbConst::MSG_TYPE_APP_CONTROL, data)
    else
      _send_raw_message(@desktop_pid, FmrbConst::MSG_TYPE_APP_CONTROL, data)
    end
  rescue => e
    Log.error("send_resize_preview failed: #{e.class}: #{e.message}")
  end
end
