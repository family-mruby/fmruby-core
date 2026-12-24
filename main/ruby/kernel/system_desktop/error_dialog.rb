# Error Dialog module for SystemDesktopApp
# Displays script compilation errors and uncaught exceptions with backtrace

module ErrorDialogMixin
  # As wide as the screen allows, up to this (310 on a 320 px screen)
  EDLG_MAX_W = 480
  EDLG_LINE_H = 10
  # Near-black opaque color. FmrbGfx::BLACK (0x00) collides with the foreground
  # canvas color-key on some paths and renders transparent.
  EDLG_BG = 0x24
  # Deliberately NOT from the theme, unlike every other dialog here: this one
  # appears when something has already gone wrong, and a theme is one of the
  # things that can be wrong (a palette where ink and page are the same colour
  # would hide the very message explaining it). Red on near-black, always.
  EDLG_BORDER = FmrbGfx::RED
  EDLG_TITLE_BG = FmrbGfx::RED
  EDLG_TEXT = FmrbGfx::YELLOW
  # White: the explanation and backtrace lines, and the "(click to close)" hint,
  # must be easy to read on the near-black page. The yellow first line still
  # stands apart from them.
  EDLG_TRACE = FmrbGfx::WHITE
  EDLG_HINT = FmrbGfx::WHITE
  # The button that opens the place of the error in the editor (doc/error_jump)
  EDLG_BTN_H = 14
  EDLG_BTN_BG = 0x49
  # The spawn request carries the path to the kernel in one 176-byte message.
  EDLG_PATH_MAX = 100

  # The text of a "spawn_failed" from the kernel: a head line and the reason,
  # in the user's language. The kernel sends the fmrb_err.h code and its own
  # English sentence (Kernel#spawn_error_reason, also what the log says);
  # Japanese has a short sentence per code here (i18n.rb, spawn_err_*). The
  # code stays in the head line: it is what a user can read out to whoever
  # helps them.
  def spawn_failed_text(msg)
    code = (msg["code"] || 0).to_i
    reason = (msg["reason"] || "See the log for the reason.").to_s
    head = FmrbI18n.t(:launch_failed)
    head = "#{head} (#{FmrbI18n.t(:err_code)} #{code})" if code != 0
    if FmrbI18n.lang == "ja"
      ja = spawn_failed_reason_ja(code)
      reason = ja if ja
    end
    head + "\n" + reason
  end

  # nil for a code without a sentence (the kernel's English one is shown).
  def spawn_failed_reason_ja(code)
    key = case code
          when -11 then :spawn_err_no_pool
          when -10 then :spawn_err_read_only
          when -9 then :spawn_err_no_slot
          when -8 then :spawn_err_state
          when -7 then :spawn_err_not_found
          when -6 then :spawn_err_failed
          when -5 then :spawn_err_busy
          when -4 then :spawn_err_unsupported
          when -3 then :spawn_err_timeout
          when -2 then :spawn_err_no_memory
          when -1 then :spawn_err_param
          else nil
          end
    key ? FmrbI18n.t(key) : nil
  end

  # +line+ cut into pieces no wider than +max_px+ as the mixed renderer draws
  # them (FmrbI18n.text_width: 6 px for ASCII, 8 px for a full-width glyph), on
  # character boundaries. An ASCII line breaks at
  # a space when it has one, else at the last character that fits.
  def edlg_wrap(line, max_px)
    out = []
    cur = ""
    cur_w = 0
    i = 0
    n = line.bytesize
    while i < n
      b = line.getbyte(i)
      step = 1
      if b >= 0xF0
        step = 4
      elsif b >= 0xE0
        step = 3
      elsif b >= 0xC0
        step = 2
      end
      ch = line.byteslice(i, step)
      cw = FmrbI18n.text_width(ch)
      if cur_w + cw > max_px && cur_w > 0
        # At the last space when the line has one (an English sentence is not
        # cut inside a word, and no line starts with the space); else here.
        sp = ch == " " ? nil : cur.rindex(" ")
        if sp && sp > 0
          out << cur[0, sp]
          cur = cur[sp + 1, cur.length - sp - 1].to_s
          cur_w = FmrbI18n.text_width(cur)
        else
          out << cur
          cur = ""
          cur_w = 0
          if ch == " "
            i += step
            next
          end
        end
      end
      cur += ch
      cur_w += cw
      i += step
    end
    out << cur
    out
  end

  # +path+ and +line+: the place of the error, "" and 0 for none.
  def open_error_dialog(app_name, error_msg, path = "", line = 0)
    @error_dlg_open = true
    @error_dlg_name = app_name
    @error_dlg_path = edlg_place?(path, line) ? path : ""
    @error_dlg_line = line
    # The footer: the hint alone, or the button beside it
    foot = @error_dlg_path.empty? ? 16 : 20

    # Split error message into lines (backtrace separated by \n)
    # Then wrap long lines by their drawn width (a Japanese line is 8 px a
    # glyph, not 6).
    @error_dlg_w = @window_width - 10
    @error_dlg_w = EDLG_MAX_W if @error_dlg_w > EDLG_MAX_W
    max_px = @error_dlg_w - 16
    raw_lines = (error_msg || "").split("\n")
    @error_dlg_lines = []
    @error_dlg_colors = []
    raw_lines.each_with_index do |line, i|
      color = (i == 0) ? EDLG_TEXT : EDLG_TRACE
      edlg_wrap(line, max_px).each do |piece|
        @error_dlg_lines << piece
        @error_dlg_colors << color
      end
    end

    # As tall as the text, up to what fits under the menu bar. What does not
    # fit is left out, and the last line shows that there was more.
    n_lines = @error_dlg_lines.length
    max_lines = (@window_height - 12 - 4 - 18 - foot) / EDLG_LINE_H
    if n_lines > max_lines
      n_lines = max_lines
      @error_dlg_lines = @error_dlg_lines[0, n_lines - 1]
      @error_dlg_lines << "..."
    end
    @error_dlg_h = 18 + n_lines * EDLG_LINE_H + foot
    @error_dlg_x = (@window_width - @error_dlg_w) / 2
    @error_dlg_y = (@window_height - @error_dlg_h) / 2
    if @error_dlg_y < 12
      @error_dlg_y = 12
    end

    # Keyless: clicking it must not move the keyboard to the desktop for good;
    # it stays with whatever app had it (e.g. the one a refused launch fell
    # back to). take_keys: while the dialog is up the desktop holds the
    # keyboard, so that Return closes it, and the kernel gives it back then.
    notify_overlay_state(true, @error_dlg_x, @error_dlg_y, @error_dlg_w, @error_dlg_h, true, true)
    update_composite_regions
    draw_foreground
  end

  # A place the editor can be opened at: a file that is there.
  def edlg_place?(path, line)
    return false if path.empty? || line <= 0 || path.bytesize > EDLG_PATH_MAX
    File.exist?(path)
  end

  def edlg_button_width
    FmrbI18n.text_width(FmrbI18n.t(:err_show_place)) + 8
  end

  def edlg_button_y
    @error_dlg_y + @error_dlg_h - EDLG_BTN_H - 4
  end

  # Is there a button, and is the point on it?
  def edlg_button_hit?(x, y)
    return false if @error_dlg_path.empty?
    bx = @error_dlg_x + 6
    by = edlg_button_y
    x >= bx && x < bx + edlg_button_width && y >= by && y < by + EDLG_BTN_H
  end

  # The button, or E: the dialog closes (the kernel gives the keyboard back)
  # and the editor opens the file with the cursor on the line. The File
  # Manager, when it is up, would stand over the editor: it closes, as it does
  # when it opens a file itself.
  #
  # @error_dlg_opening goes out with the news that the dialog has closed
  # (notify_overlay_state): a fullscreen editor comes back then, and this
  # desktop is suspended, which has to wait for the request that follows.
  def edlg_show_place
    path = @error_dlg_path
    line = @error_dlg_line
    return if path.empty?
    Log.info("Error dialog: show #{path}:#{line}")
    @error_dlg_opening = true
    close_error_dialog
    close_file_manager
    @error_dlg_opening = false
    spawn_app("default/editor", path, line)
    nil
  end

  # True when +scancode+ was the button's key.
  def edlg_key?(scancode)
    return false if scancode != FmrbConst::KEY_E || @error_dlg_path.empty?
    edlg_show_place
    true
  end

  def close_error_dialog
    return unless @error_dlg_open
    @error_dlg_open = false
    notify_overlay_after_dialog
    update_composite_regions
    draw_foreground
  end

  def draw_error_dialog
    return unless @error_dlg_open
    x = @error_dlg_x
    y = @error_dlg_y
    h = @error_dlg_h

    # Window frame
    @gfx.fill_rect(x, y, @error_dlg_w, h, EDLG_BG)
    @gfx.draw_rect(x, y, @error_dlg_w, h, EDLG_BORDER)
    @gfx.draw_rect(x + 1, y + 1, @error_dlg_w - 2, h - 2, EDLG_BORDER)

    # Title bar
    @gfx.fill_rect(x + 2, y + 2, @error_dlg_w - 4, 13, EDLG_TITLE_BG)
    # Cut by drawn width, inside the bar (4 px each side): an app's name may
    # be Japanese (app_screen_name_ja), 8 px a glyph.
    title = "#{FmrbI18n.t(:err_title)}: #{@error_dlg_name}"
    title = FmrbI18n.truncate_to(title, @error_dlg_w - 12)
    @gfx.draw_text(x + 4, y + 4, title, FmrbGfx::WHITE, EDLG_TITLE_BG, mixed: true)

    # Error message + backtrace lines (pre-wrapped)
    ty = y + 18
    lines = @error_dlg_lines || []
    colors = @error_dlg_colors || []
    lines.each_with_index do |line, i|
      color = colors[i] || EDLG_TRACE
      @gfx.draw_text(x + 8, ty, line, color, EDLG_BG, mixed: true)
      ty += EDLG_LINE_H
    end

    # Footer
    # Right-aligned by its drawn width, with the same 8 px margin the text
    # lines keep on the left (the English one: 25 characters of 6 px, at -158).
    hint_y = y + h - 12
    unless @error_dlg_path.empty?
      by = edlg_button_y
      bw = edlg_button_width
      hint_y = by + 3
      @gfx.fill_rect(x + 6, by, bw, EDLG_BTN_H, EDLG_BTN_BG)
      @gfx.draw_rect(x + 6, by, bw, EDLG_BTN_H, EDLG_TEXT)
      @gfx.draw_text(x + 10, by + 3, FmrbI18n.t(:err_show_place), EDLG_TEXT, EDLG_BTN_BG, mixed: true)
    end
    hint = FmrbI18n.t(:err_close_hint)
    @gfx.draw_text(x + @error_dlg_w - 8 - FmrbI18n.text_width(hint), hint_y, hint, EDLG_HINT, EDLG_BG, mixed: true)
  end

  def handle_error_dialog_click(x, y)
    if edlg_button_hit?(x, y)
      edlg_show_place
      return
    end
    close_error_dialog
  end

  def hit_error_dialog?(x, y)
    @error_dlg_open &&
      x >= @error_dlg_x && x < @error_dlg_x + @error_dlg_w &&
      y >= @error_dlg_y && y < @error_dlg_y + @error_dlg_h
  end
end
