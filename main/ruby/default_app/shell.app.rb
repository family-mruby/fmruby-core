# Family mruby Shell Application
# Mixins are loaded from shell/ directory at build time:
#   shell_io.rb       - OutputCapturer, ShellStdout, ShellStdin classes
#   shell_commands.rb - ShellCommandsMixin (filesystem, run, ps, tab completion)
#   shell_irb.rb      - ShellIrbMixin (interactive Ruby)
#   shell_scroll.rb   - ShellScrollMixin (wrapping, scrollback, drawing)
#   shell_linux.rb    - ShellLinuxMixin ("!" lines run on Linux)
#   shell_term.rb     - ShellTerm (a Linux program's output into lines)
#   shell_gem.rb      - ShellGemMixin (the gem command)
#
# combine: common/fmrb_gems.rb
#
# The line above puts FmrbGems in front: the installer of Ruby gems the App
# Store uses too (doc/rack_server N4).

class ShellApp < FmrbApp
  include ShellCommandsMixin
  include ShellIrbMixin
  include ShellScrollMixin
  include ShellLinuxMixin
  include ShellGemMixin

  def initialize
    super()
    @current_line = ""
    @history = []  # Line history
    @cursor_x = 0
    @cursor_y = 0
    @char_width = 6
    # Cell metrics of efontJA_12, the font all shell text draws in (the
    # editor's terminal-cell model: half-width 6px = one cell, full-width
    # 12px = two). 12px rows, not 8: the default 6x8 font has no Japanese
    # glyphs, and kana typed at the prompt has to be visible.
    @char_height = 12
    # Built without the efontJA fonts (FMRB_FONT_JA=0) the text is misaki 8:
    # half-width 4px, full-width 8px, 8px rows.
    unless FmrbConst::FONT_JA
      @char_width = 4
      @char_height = 8
    end
    @current_dir = "/home"  # Virtual working directory (user-visible)

    # User-facing filesystem root. The HAL resolver maps "/" to LittleFS on
    # ESP32 and to the local "flash" directory on Linux.
    @fs_root = detect_fs_root
    @prompt = "> "
    @need_full_redraw = false   # Full screen redraw (includes logo)
    @need_line_redraw = false   # Only current input line redraw
    @max_line_length = 100  # Maximum input line length
    @input_buffer = []  # Character buffer for getch
    @cursor_pos = 0     # Insertion point in @current_line, in characters
    # UTF-8 assembly for composed kana: the host's composition layer delivers
    # one byte of character per key event (same contract as the editor).
    @u8_buf = ""
    @u8_need = 0
    @frame_ms = 33
    @getch_waiting = false  # shell_task is parked in getch on an empty buffer
    @irb_mode = false  # IRB mode flag
    @irb_sandbox = nil  # Sandbox for IRB

    # Page and ink follow the system theme, so the shell restyles with the
    # rest of the machine. A user who wants this one window to differ writes
    # [shell] bg / text in /home/colors.toml, which wins here and nowhere
    # else; deleting the line goes back to the theme.
    shell_colors = FmrbColors.section("shell")
    @bg_col = shell_colors["bg"] || FmrbConst::THEME_WINDOW_BG
    @ch_col = shell_colors["text"] || FmrbConst::THEME_TEXT

    @fg_sandbox = nil   # Foreground sandbox (set during run_foreground)
    @script_input_line = nil  # Current script input text (shown during fg execution)
    @ctrl_pressed = false  # Track Ctrl key state for Ctrl-C detection
    @jobs = []          # Background job list
    @gem_op = nil       # a gem search or install in progress (shell_gem.rb)
    @ckpt_restart = {}  # pid => restart, for the checkpoints asked from here

    @cmd_history = []       # Command history
    @cmd_history_index = -1 # Current position in history (-1 = not browsing)
    @cmd_saved_line = ""    # Saved current line when browsing history

    @scroll = 0           # Scroll position (first visible display row)
    @auto_scroll = true   # Auto-scroll to bottom on new output
    @scroll_hold = 0      # Scrollbar hold: -1=up, 0=none, 1=down
    @prev_input_rows = 1  # Track input row count for wrap change detection

    # `edit <file>` deferred dispatch: filled by cmd_edit, drained by
    # tick_pending_edit on later on_update ticks once the editor has spawned.
    @pending_edit_path = nil
    @pending_edit_counter = nil

    # less mode: modal pager state. While @less_mode is true, key events are
    # routed to handle_less_key instead of the normal shell input loop.
    @less_mode = false
    # The file stays open while less shows it; only the start of every
    # LESS_STEP-th row is kept (shell/shell_commands.rb cmd_less).
    @less_file = nil
    @less_index = []
    @less_total = 0
    @less_width = 1
    @less_offset = 0
    @less_filename = ""
    @less_help_visible = false

    # A Linux program running for a "!" line (shell/shell_linux.rb): its
    # handle, the terminal reading its output, and whether this machine
    # has Linux at all (asked once).
    @linux_h = nil
    @linux_term = nil
    @linux_ok = nil
    @linux_colors = nil
    # Pasted texts waiting for a running Linux program (shell_linux.rb), in
    # step with the keys queued around them, and what its input has not
    # taken yet.
    @paste_q = []
    @linux_out = ""
  end

  # Key reference shown by the less-mode help overlay (toggled with '?').
  LESS_HELP_LINES = [
    "less keys:",
    "",
    "  q / ESC      quit",
    "  Space/PgDn   next page",
    "  b / PgUp     prev page",
    "  j / Down     line down",
    "  k / Up       line up",
    "  g            top",
    "  G            bottom",
    "  ?            toggle help"
  ]

  SB_W = 10          # scrollbar width, reserved from the text area

  # Key-to-screen timing (doc/shell_input_lag/report/s1.md).
  #
  # shell_task can only run when main_loop yields (Task.pass): while the main
  # task waits in the C _spin, the whole VM waits with it. _spin returns for
  # each event and main_loop's _spin_wait calls on_event (the callbacks run
  # in main_loop's own VM since doc/archive/launcher_curation S1), then waits again.
  # So a key travels on_event -> (the frame's wait ends) -> on_update ->
  # Task.pass -> getch -> on_update redraw. on_event ends the wait at once
  # (request_early_update), getch sleeps a single scheduler tick so it is
  # ready at the next yield, and on_update comes round again
  # KEY_FOLLOWUP_MS later instead of a whole frame while a key is still
  # waiting for getch.
  GETCH_POLL_MS = 5     # one mruby scheduler tick (MRB_TICK_UNIT)
  KEY_FOLLOWUP_MS = 5

  def on_create()
    # Layout: reserve scrollbar width for consistent text wrapping
    @max_chars = (@user_area_width - 4 - SB_W) / @char_width
    @visible_rows = (@user_area_height - 2) / @char_height

    # The history scrollbar. Its height follows the visible rows, so it is
    # placed again in draw_history once those are known.
    @ui = FmrbUI.new(self, bg: @bg_col)
    @ui.scrollbar(:sb, @user_area_width - SB_W, 0, SB_W,
                  @user_area_height, 0, 1)

    clear_user_area(@bg_col)
    show_greeting
    draw_prompt
    @gfx.present
    Log.info("on_create called")
    Log.info("user_area: x0=#{0}, y0=#{0}, width=#{@user_area_width}, height=#{@user_area_height}")
    Log.info("window: width=#{@window_width}, height=#{@window_height}")
    Log.info("char: width=#{@char_width}, height=#{@char_height}")
    max_chars = (@user_area_width - 4) / @char_width  # -4 for left margin
    Log.info("max displayable chars: ~#{max_chars} (including prompt)")

    Log.info("create task")

    # Capture self to maintain instance context in the task block
    app_self = self
    @shell_task = Task.new(name: "shell_task", priority: 100) do
      Log.info("[Task] loop start")
      begin
        app_self.shell_task
      rescue Exception => e
        app_self.shell_task_died(e)
      end
    end
    Log.info("create task done")
  end

  # shell_task ended by an exception the commands did not catch (their
  # `rescue => e` takes StandardError only; NoMemoryError is not one). A Task
  # keeps such an exception as its result and says nothing, so without this
  # the window stays open and no longer answers keys. Say it in the log and
  # in the window; closing and reopening the shell starts a new one.
  def shell_task_died(e)
    Log.error("shell_task ended by #{e.class}: #{e.message}")
    append_output("Shell stopped (#{e.class}). Close and reopen the shell.")
  rescue Exception
    nil
  end

  def shell_task
    while running?
      ch = getch
      break if ch.nil?  # getch returns nil when app is terminating

      # Scroll to bottom on any keyboard input
      unless @auto_scroll
        scroll_to_bottom
        @need_full_redraw = true
      end

      # A composed kana arrives as its UTF-8 bytes, one getch per byte;
      # anything else interrupts a half-built character.
      if ch >= 0x80
        s = utf8_feed(ch)
        insert_input_char(s) if s
        next
      end
      utf8_reset if @u8_need != 0

      # Handle special keys
      case ch
      when 10, 13  # Enter (LF or CR)
        handle_enter
      when 8  # Backspace
        handle_backspace
      when 9  # Tab
        handle_tab
        @cursor_pos = @current_line.length
      when -1  # Arrow UP
        handle_history_up
      when -2  # Arrow DOWN
        handle_history_down
      when -3  # Arrow LEFT
        if @cursor_pos > 0
          @cursor_pos -= 1
          @need_line_redraw = true
        end
      when -4  # Arrow RIGHT
        if @cursor_pos < @current_line.length
          @cursor_pos += 1
          @need_line_redraw = true
        end
      when -5  # Home
        if @cursor_pos != 0
          @cursor_pos = 0
          @need_line_redraw = true
        end
      when -6  # End
        if @cursor_pos != @current_line.length
          @cursor_pos = @current_line.length
          @need_line_redraw = true
        end
      when -7  # Delete
        handle_delete
      when 32..126  # Printable characters
        insert_input_char(ch.chr)
      end
    end
  end

  # ---- Line editing at the cursor ----

  # Insert one character (String, possibly multi-byte) at the cursor.
  def insert_input_char(s)
    return if s.empty?
    if @current_line.length >= @max_line_length
      Log.warn("Warning: max line length (#{@max_line_length}) reached")
      return
    end
    if @cursor_pos >= @current_line.length
      # Typing at the end, the common case: one new String, not four.
      # Not <<: @current_line may be the very String held in @cmd_history.
      @current_line = @current_line + s
    else
      head = @cursor_pos > 0 ? @current_line[0, @cursor_pos].to_s : ""
      tail = @current_line[@cursor_pos, @current_line.length - @cursor_pos].to_s
      @current_line = head + s + tail
    end
    @cursor_pos += 1
    @cmd_history_index = -1  # Reset history browsing on new input
    @need_line_redraw = true
  end

  # Feed one byte of a possibly multi-byte character; returns the finished
  # character or nil while more bytes are needed. Same shape as the editor's.
  def utf8_feed(byte)
    if @u8_need == 0
      if byte >= 0xF0
        need = 3
      elsif byte >= 0xE0
        need = 2
      elsif byte >= 0xC0
        need = 1
      else
        return nil  # continuation byte with nothing in front of it
      end
      @u8_buf = one_byte_string(byte)
      @u8_need = need
      return nil
    end
    if byte < 0x80 || byte >= 0xC0
      utf8_reset
      return utf8_feed(byte)
    end
    @u8_buf += one_byte_string(byte)
    @u8_need -= 1
    return nil if @u8_need > 0
    s = @u8_buf
    utf8_reset
    s
  end

  def utf8_reset
    @u8_buf = ""
    @u8_need = 0
  end

  # One-character String holding +byte+ (no Array#pack in picoruby).
  def one_byte_string(byte)
    s = " ".dup
    s.setbyte(0, byte)
    s
  end

  # What the shell says when it opens.
  #
  # The logo used to be here, and it cost six of the window's rows plus a
  # blank one before anything could be typed -- on a screen this size that is
  # most of the history. Two lines say the same things: what this is, and what
  # it is built on. The name PicoRuby and its author stay in the text, because
  # the credit is the part of the logo that mattered; `logo` still draws it.
  def show_greeting
    @history << "FM-Shell -- powered by PicoRuby (@hasumikin)"
    @history << "Type 'help' for available commands"
    @history << ""
  end

  # Show MicroRuby logo as ASCII art in history
  def show_logo
    logo = [
      "011100100110011001110010010111001010",
      "010010101000100101001010010100101010",
      "011100101000100101110010010111001010",
      "010000101000100101001010010100100100",
      "010000100110011001001001100111000100",
      "000000000000000000000000000000000000"
    ]

    logo_width = logo[0].length
    author = "@hasumikin"
    space = " " * ((logo_width - author.length) / 2)
    author_line = space + author + space

    # Gradient settings (5 slices)
    grad_slice_width = logo_width / LOGO_GRAD_COLORS.length

    # Calculate margin for center alignment
    max_line_width = (@user_area_width - 4) / @char_width
    margin = " " * ((max_line_width - logo_width) / 2) if max_line_width > logo_width

    # Add shadow effect
    ly = 0
    while ly < logo.size
      break if logo[ly+1].nil?
      lx = 0
      lxn = logo[ly].length
      while lx < lxn
        if logo[ly][lx] == '1' && lx > 0 && logo[ly+1][lx-1] == '0'
          logo[ly+1][lx-1] = '2'
        end
        lx += 1
      end
      ly += 1
    end

    # Store logo lines as Hash entries for colored rendering
    y = 0
    while y < logo.size
      line = logo[y]
      @history << {
        :type => :logo_line,
        :data => line,
        :author_line => author_line,
        :margin => margin || "",
        :is_last_line => (y == logo.size - 1),
        :grad_slice_width => grad_slice_width
      }
      y += 1
    end

    @history << ""
  end

  # ---- Input buffer ----

  def getch
    while @input_buffer.empty? && running?
      @getch_waiting = true
      sleep_ms GETCH_POLL_MS
    end
    @getch_waiting = false
    return nil if !running?  # App is terminating
    char = @input_buffer.shift
    char
  end

  def kbhit?
    !@input_buffer.empty?
  end

  def input_buffer_empty?
    @input_buffer.empty?
  end

  def getch_nonblock
    @input_buffer.shift
  end

  # ---- Output ----

  def append_output(line)
    @history << line
    trim_history
    scroll_to_bottom
    @need_full_redraw = true
  end

  def redraw_script_input(partial_line)
    @script_input_line = partial_line
    begin_text_font
    content_x = 2
    input_rows = partial_line.empty? ? 1 : (partial_line.length + @max_chars - 1) / @max_chars
    avail = @visible_rows - input_rows
    input_y = 2 + avail * @char_height

    # Clear input area
    @gfx.fill_rect(1, input_y,
                    @user_area_width - 2 - FmrbApp::SCROLLBAR_W,
                    input_rows * @char_height, @bg_col)

    r = 0
    while r < input_rows
      chunk_start = r * @max_chars
      chunk = partial_line[chunk_start, @max_chars] || ""
      @gfx.draw_text(content_x, input_y + r * @char_height, chunk, @ch_col) unless chunk.empty?
      r += 1
    end

    # Cursor
    last_chars = partial_line.length % @max_chars
    last_chars = @max_chars if last_chars == 0 && !partial_line.empty?
    cursor_x = content_x + (last_chars * @char_width)
    cursor_y = input_y + (input_rows - 1) * @char_height + @char_height - 1
    @gfx.draw_line(cursor_x, cursor_y, cursor_x + @char_width - 1, cursor_y, @ch_col)
    FmrbApp.set_text_cursor(cursor_x, input_y + (input_rows - 1) * @char_height, @char_height)
    end_text_font
    @gfx.present
  end

  # ---- Update loop ----

  def on_update()
    tick_pending_edit
    tick_svc_wait
    tick_send
    tick_anodes
    tick_gem

    # Continuous scroll while holding scrollbar
    if @scroll_hold != 0
      @scroll_hold > 0 ? scroll_down : scroll_up
      return 50
    end

    if @need_full_redraw
      # Full redraw: everything including logo (for scroll, etc.)
      redraw_screen
      @need_full_redraw = false
      @need_line_redraw = false
    elsif @need_line_redraw
      # Partial redraw: only current input line (for typing)
      redraw_input_line
      @need_line_redraw = false
    end
    # A key is queued and getch is waiting for it: come back as soon as it
    # has had its turn, rather than a frame later.
    return KEY_FOLLOWUP_MS if @getch_waiting && !@input_buffer.empty?
    @frame_ms # msec
  end

  # Hand a key to getch and end the current _spin, so shell_task sees it at
  # the next yield instead of after the rest of the frame's wait.
  def queue_key(v)
    @input_buffer << v
    request_early_update
  end

  # ---- Event handling ----

  def on_event(ev)
    # Call parent class handler first (for close button, etc.)

    # The wheel scrolls the history, one row per row the machine's setting
    # says. less mode has its own viewport and pages with its own keys.
    rows = wheel_rows(ev)
    if rows && !@less_mode
      n = rows > 0 ? rows : -rows
      i = 0
      while i < n
        rows > 0 ? scroll_up : scroll_down
        i += 1
      end
      return
    end

    if ev[:type] == :mouse_down
      # Scrollbar hold start (suppressed while less mode owns the viewport)
      unless @less_mode
        # The widget says which way; how far is the shell's business
        # (a row at a time, and reaching the bottom turns auto-scroll back
        # on). Its own value is overwritten from @scroll on the next redraw.
        if @ui.handle(ev) == :sb
          d = @ui.direction(:sb)
          d < 0 ? scroll_up : scroll_down
          @scroll_hold = d
        end
      end
    elsif ev[:type] == :mouse_up
      @scroll_hold = 0
      # The release goes to the widget too, or the arrow stays lit.
      @ui.handle(ev)
      @ui.flush
    end

    if ev[:type] == :key_down
      character = ev[:character] || 0
      keycode = ev[:keycode] || 0

      # Less mode swallows all key input for paging navigation.
      if @less_mode
        handle_less_key(character, keycode)
        return
      end

      # Track Ctrl key state (224=LCtrl, 228=RCtrl)
      if keycode == 224 || keycode == 228
        @ctrl_pressed = true
        return
      end
      # Paste (doc/linux_native L12a): Ctrl+V as in the editor, and
      # Ctrl+Shift+V as in Linux terminals. A running Linux program keeps
      # Ctrl+V for itself (its ^V); Ctrl+Shift+V pastes into its input.
      if (ev[:scancode] || 0) == 0x19 && (ev_ctrl?(ev) || @ctrl_pressed) &&
         (!@linux_h || ev_shift?(ev))
        @ctrl_pressed = false
        paste_clipboard
        return
      end
      # A Linux program takes Ctrl+letters as control bytes.
      return if @linux_h && linux_key(ev)

      # Detect Ctrl-C. The Ctrl key's own key_down (@ctrl_pressed) comes from
      # a keyboard that reports its modifiers as keys; the remote desktop
      # and the sim's injected keys only set the modifier bits of the 'c'
      # event itself, so ev_ctrl? is asked too (as the paste above does).
      if (ev_ctrl?(ev) || @ctrl_pressed) && (keycode == 99 || character == 99)  # 'c'
        @ctrl_pressed = false
        if @fg_sandbox
          Log.info("Ctrl-C: stopping foreground sandbox")
          @fg_sandbox.stop
          append_output("^C")
        end
        gem_cancel
        return
      end
      @ctrl_pressed = false

      # Special keys, by scancode (HID Usage ID -- uniform across the device
      # and the Linux sim, where ev[:keycode] is the SDL keysym instead).
      # Encoded as negative values so they travel the same @input_buffer as
      # characters and stay in order with them.
      case ev[:scancode] || 0
      when 0x4B  # PageUp: scrollback, handled here, not queued
        scroll_page_up
        return
      when 0x4E  # PageDown
        scroll_page_down
        return
      when 0x52 then queue_key(-1); return  # Up
      when 0x51 then queue_key(-2); return  # Down
      when 0x50 then queue_key(-3); return  # Left
      when 0x4F then queue_key(-4); return  # Right
      when 0x4A then queue_key(-5); return  # Home
      when 0x4D then queue_key(-6); return  # End
      when 0x4C then queue_key(-7); return  # Delete
      when 0x58 then queue_key(13); return  # Enter on the keypad, which brings no character
      end
      if character > 0
        queue_key(character)
      end
    elsif ev[:type] == :key_up
      keycode = ev[:keycode] || 0
      if keycode == 224 || keycode == 228
        @ctrl_pressed = false
      end
    end
  end

  # The window can be dragged to a new size (the entry in the spawner table
  # says resizable). @window_* and @user_area_* are updated by the C side
  # before this runs; everything the shell derives from them is on_create's
  # layout half, so it is done again here -- including the scrollbar, whose
  # widget is anchored to the user area at the moment it is built. The old
  # one is detached first, or clear_user_area would keep repainting it where
  # the window used to end.
  def on_resize(new_width, new_height)
    @max_chars = (@user_area_width - 4 - SB_W) / @char_width
    @visible_rows = (@user_area_height - 2) / @char_height
    detach_ui(@ui) if @ui
    @ui = FmrbUI.new(self, bg: @bg_col)
    @ui.scrollbar(:sb, @user_area_width - SB_W, 0, SB_W,
                  @user_area_height, 0, 1)
    # A narrower window rewraps the history into more rows, so a scroll
    # position taken at the old width can point past the end.
    total = total_display_rows
    max_scroll = total > @visible_rows ? total - @visible_rows : 0
    @scroll = max_scroll if @scroll > max_scroll
    @need_full_redraw = true
    FmrbApp.linux_resize(@linux_h, @max_chars, @visible_rows) if @linux_h
    Log.info("Shell resize: #{new_width}x#{new_height} " \
             "-> #{@max_chars}x#{@visible_rows}")
    nil
  end

  # ---- Paste ----

  # The most of the clipboard one paste reads at the prompt, in bytes (the
  # line holds @max_line_length characters anyway).
  PASTE_PROMPT_MAX = 1024

  # The clipboard into the input, as if typed. At the prompt (and in irb, and
  # for a script reading the keyboard) the text goes into the one line: each
  # line break and tab becomes a space, other control characters are left
  # out, and what the line has no room for is dropped -- nothing runs until
  # Enter. A running Linux program gets the text as it is, line breaks as
  # Enter (CR), in turn with the keys queued before it.
  def paste_clipboard
    if @linux_h
      text = FmrbApp.clipboard
      return if text.empty?
      @paste_q << text
      queue_key(-8)
      return
    end
    text = FmrbApp.clipboard(PASTE_PROMPT_MAX)
    return if text.empty?
    line = ""
    i = 0
    n = text.bytesize
    while i < n
      b = text.getbyte(i)
      if b == 10 || b == 13 || b == 9
        line << " "
      elsif b >= 32 && b != 127
        line << one_byte_string(b)
      end
      i += 1
    end
    # A copied line usually ends in its line break: no space for it.
    while line.bytesize > 0 && line.getbyte(line.bytesize - 1) == 32
      line = line.byteslice(0, line.bytesize - 1).to_s
    end
    room = @max_line_length - @current_line.length
    return if room <= 0
    line = line[0, room].to_s if line.length > room
    i = 0
    n = line.bytesize
    while i < n
      @input_buffer << line.getbyte(i)
      i += 1
    end
    request_early_update
  end

  # ---- Command input handling ----

  def handle_enter
    Log.info("Command: #{@current_line}")

    # Add to command history (skip empty and duplicates)
    entered_line = @current_line
    if !entered_line.empty? && entered_line != @cmd_history.last
      @cmd_history << entered_line
    end
    @cmd_history_index = -1

    # Add current line to display history and clear input before executing
    @history << (@prompt + entered_line)
    @current_line = ""
    @cursor_pos = 0

    # Execute command or IRB eval
    begin
      if @irb_mode
        irb_eval(entered_line)
      elsif entered_line.start_with?("!")
        cmd_linux(entered_line[1, entered_line.length - 1].to_s)
      else
        cmd, args = parse_command(entered_line)
        if cmd
          execute_command(cmd, args)
        end
      end
    rescue => e
      Log.error("Command error: #{e.message}")
      @history << "Error: #{e.message}"
    end

    # If the command entered less mode, leave the viewport drawn by cmd_less
    # alone — skip shell-history trim/scroll/redraw which would clobber it.
    return if @less_mode

    trim_history

    # Auto-scroll to bottom
    scroll_to_bottom
    @need_full_redraw = true
  end

  def handle_backspace
    return if @cursor_pos <= 0
    head = @cursor_pos > 1 ? @current_line[0, @cursor_pos - 1].to_s : ""
    tail = @current_line[@cursor_pos, @current_line.length - @cursor_pos].to_s
    @current_line = head + tail
    @cursor_pos -= 1
    @need_line_redraw = true
  end

  def handle_delete
    return if @cursor_pos >= @current_line.length
    head = @cursor_pos > 0 ? @current_line[0, @cursor_pos].to_s : ""
    tail = @current_line[@cursor_pos + 1, @current_line.length - @cursor_pos - 1].to_s
    @current_line = head + tail
    @need_line_redraw = true
  end

  def handle_history_up
    return if @cmd_history.empty?
    if @cmd_history_index == -1
      # Start browsing: save current line, go to last entry
      @cmd_saved_line = @current_line
      @cmd_history_index = @cmd_history.size - 1
    elsif @cmd_history_index > 0
      @cmd_history_index -= 1
    else
      return  # Already at oldest
    end
    @current_line = @cmd_history[@cmd_history_index]
    @cursor_pos = @current_line.length
    @need_line_redraw = true
  end

  def handle_history_down
    return if @cmd_history_index == -1  # Not browsing
    if @cmd_history_index < @cmd_history.size - 1
      @cmd_history_index += 1
      @current_line = @cmd_history[@cmd_history_index]
    else
      # Back to current input
      @cmd_history_index = -1
      @current_line = @cmd_saved_line
    end
    @cursor_pos = @current_line.length
    @need_line_redraw = true
  end

  # ---- less mode (modal pager) ----

  def enter_less_mode(filename)
    @less_mode = true
    @less_filename = filename
    @less_offset = 0
    draw_less_view
  end

  def exit_less_mode
    @less_mode = false
    less_close
    @less_offset = 0
    @less_help_visible = false
    @need_full_redraw = true
  end

  def less_close
    f = @less_file
    @less_file = nil
    @less_index = []
    @less_total = 0
    f.close if f && !f.closed?
  end

  # Number of content rows in the less viewport (status bar takes 1 row).
  def less_page_rows
    rows = @visible_rows - 1
    rows < 1 ? 1 : rows
  end

  def clamp_less_offset
    max_offset = @less_total - less_page_rows
    max_offset = 0 if max_offset < 0
    @less_offset = 0 if @less_offset < 0
    @less_offset = max_offset if @less_offset > max_offset
  end

  def draw_less_view
    clamp_less_offset
    # No draw_window_frame here: clear_user_area draws it. This runs on every
    # key press, and the frame is the expensive half of the wipe.
    clear_user_area(@bg_col)

    content_x = 2
    rows = less_page_rows
    begin
      page = less_rows(@less_offset, rows)
    rescue => e
      Log.error("less: #{e.message}")
      page = []
    end
    n = page.length
    i = 0
    while i < n
      y = 2 + i * @char_height
      line = page[i]
      @gfx.draw_text(content_x, y, line, @ch_col) unless line.empty?
      i += 1
    end

    # Status bar on the last visible row. Keep concise; full key reference
    # is available via the '?' help overlay.
    total = @less_total
    if total == 0
      status = "#{@less_filename}  (empty)  ?=help q=quit"
    else
      last = [@less_offset + rows, total].min
      first = @less_offset + 1
      status = "#{@less_filename}  #{first}-#{last}/#{total}  ?=help q=quit"
    end
    max_status = (@user_area_width - 4) / @char_width
    status = status[0...max_status] if status.length > max_status
    sy = 2 + rows * @char_height
    @gfx.fill_rect(1, sy, @user_area_width - 2, @char_height, @ch_col)
    inv_col = @bg_col
    @gfx.draw_text(content_x, sy, status, inv_col)

    draw_less_help if @less_help_visible
    @gfx.present
  end

  def draw_less_help
    lines = LESS_HELP_LINES
    # Box: 1-char padding on each side
    box_chars = 26
    box_w = (box_chars + 2) * @char_width
    box_h = (lines.length + 2) * @char_height
    if box_w > @user_area_width - 4
      box_w = @user_area_width - 4
    end
    box_x = (@user_area_width - box_w) / 2
    box_y = (@user_area_height - box_h) / 2

    @gfx.fill_rect(box_x, box_y, box_w, box_h, @ch_col)
    @gfx.draw_rect(box_x, box_y, box_w, box_h, @bg_col)

    n = lines.length
    i = 0
    while i < n
      ty = box_y + @char_height + i * @char_height
      @gfx.draw_text(box_x + @char_width, ty, lines[i], @bg_col)
      i += 1
    end
  end

  def handle_less_key(character, keycode)
    rows = less_page_rows

    # '?' toggles the help overlay regardless of current state.
    if character == 63
      @less_help_visible = !@less_help_visible
      draw_less_view
      return
    end

    # While help overlay is visible, dismiss on any key. q/ESC still quits.
    if @less_help_visible
      @less_help_visible = false
      if character == 113 || character == 27
        exit_less_mode
      else
        draw_less_view
      end
      return
    end

    case
    when character == 113 || character == 27  # 'q' or ESC
      exit_less_mode
      return
    when character == 32 || keycode == 78  # Space or PageDown
      @less_offset += rows
    when character == 98 || keycode == 75  # 'b' or PageUp
      @less_offset -= rows
    when character == 106 || keycode == 81  # 'j' or Down
      @less_offset += 1
    when character == 107 || keycode == 82  # 'k' or Up
      @less_offset -= 1
    when character == 103  # 'g' top
      @less_offset = 0
    when character == 71  # 'G' bottom
      @less_offset = @less_total - rows
    else
      return
    end
    draw_less_view
  end

  # Control messages the app base does not handle itself: the kernel's answers
  # to `kill` and `checkpoint`, and the service host's answers to ps / kill <name> / svc, which
  # arrive as Pub/Sub deliveries on this shell's own reply topic (see
  # shell/shell_commands.rb).
  def on_control(msg)
    handle_kill_result(msg) if msg["cmd"] == "kill_result"
    handle_checkpoint_result(msg) if msg["cmd"] == "checkpoint_result"
    return if @xfer && @xfer.on_control(msg)
    if msg["cmd"] == "topic_data" && msg["topic"] == svc_reply_topic
      handle_svc_reply(msg["data"] || {})
    end
  end

  def on_destroy
    # Pids are slot indices and get handed out again, so leaving the reply
    # topic subscribed would send the next shell in this slot these answers.
    unsubscribe(svc_reply_topic) if @svc_subscribed
    less_close
    @an_link.close if @an_link
    Log.info("Destroyed")
  end

end
