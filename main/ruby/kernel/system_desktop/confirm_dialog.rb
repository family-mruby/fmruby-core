# Confirm Dialog module for SystemDesktopApp
# Provides a generic Yes/No confirmation dialog. Its width is fixed; a long
# question is broken into lines and the dialog is as tall as they need.

module ConfirmDialogMixin
  CDLG_W = 200
  CDLG_H = 80  # with up to CDLG_ROWS lines; CDLG_LINE_H more for each after
  CDLG_ROWS = 3
  CDLG_LINE_H = 10
  CDLG_TEXT_W = CDLG_W - 16
  CDLG_BG = FmrbConst::THEME_WINDOW_BG
  CDLG_TITLE_BG = FmrbConst::THEME_MENU_BG
  CDLG_TEXT = FmrbConst::THEME_TEXT
  CDLG_BTN_YES = 0x34  # Green
  CDLG_BTN_NO = FmrbConst::THEME_BUTTON

  # The keys of a choice (handle_confirm_dialog_key)
  CDLG_KEY_KP_ENTER = 0x58

  BTN_W = 40
  BTN_H = 16
  CDLG_CHOICE_W = 56  # the buttons of a choice, whose words are the caller's

  # Built once at startup and moved into place each time the dialog opens.
  def build_confirm_widgets
    # Yes keeps its green. On a confirm dialog the colour is doing real work:
    # it separates the answer that acts from the answer that does not, and
    # position and label alone make a mis-click cheaper to make.
    @ui.button(:cdlg_yes, 0, 0, BTN_W, BTN_H, FmrbI18n.t(:yes), accent: CDLG_BTN_YES)
    @ui.button(:cdlg_no, 0, 0, BTN_W, BTN_H, FmrbI18n.t(:no))
    @ui.set_visible(:cdlg_yes, false)
    @ui.set_visible(:cdlg_no, false)
    nil
  end

  def place_confirm_widgets
    by = @cdlg_y + @cdlg_h - 24
    mid = @cdlg_x + CDLG_W / 2
    if @cdlg_choice
      @ui.move(:cdlg_yes, mid - 10 - CDLG_CHOICE_W, by, CDLG_CHOICE_W, BTN_H)
      @ui.move(:cdlg_no, @cdlg_one ? mid - CDLG_CHOICE_W / 2 : mid + 10, by, CDLG_CHOICE_W, BTN_H)
    else
      @ui.move(:cdlg_yes, mid - 50, by, BTN_W, BTN_H)
      @ui.move(:cdlg_no, mid + 10, by, BTN_W, BTN_H)
    end
    nil
  end

  # Yes sends +on_yes_cmd+ to the kernel (power, Reset, an app's reload).
  def open_confirm_dialog(message, on_yes_cmd, on_yes_data = nil)
    drop_choice
    @cdlg_on_yes_local = nil
    show_confirm_dialog(message, on_yes_cmd, on_yes_data)
  end

  # Yes stays in the desktop: it calls confirm_local_yes(+action+), a Symbol
  # the desktop dispatches on (the File Manager's delete). No and a click
  # outside call confirm_local_no(+action+).
  def open_local_confirm_dialog(message, action)
    drop_choice
    @cdlg_on_yes_local = action
    show_confirm_dialog(message, nil, nil)
  end

  # A question or a note with a title and buttons of its own, answered like the
  # local one. +yes+ "" leaves the other button alone. The keyboard starts on
  # that other button, the one that does nothing: Left, Right and Tab move
  # between the two, Enter presses the framed one. It takes the keyboard while
  # it is up, since it may open without a click.
  def open_choice_dialog(title, message, action, yes, no)
    @cdlg_on_yes_local = action
    @cdlg_choice = true
    @cdlg_one = yes.empty?
    @cdlg_pick_yes = false
    @cdlg_title = title
    @ui.set_text(:cdlg_yes, yes) unless yes.empty?
    @ui.set_text(:cdlg_no, no)
    show_confirm_dialog(message, nil, nil)
  end

  # Back to Yes and No.
  def drop_choice
    return nil unless @cdlg_choice
    @cdlg_choice = false
    @ui.set_text(:cdlg_yes, FmrbI18n.t(:yes))
    @ui.set_text(:cdlg_no, FmrbI18n.t(:no))
    nil
  end

  def show_confirm_dialog(message, on_yes_cmd, on_yes_data)
    @cdlg_open = true
    @cdlg_lines = confirm_lines(message.to_s)
    extra = @cdlg_lines.size - CDLG_ROWS
    @cdlg_h = CDLG_H + (extra > 0 ? extra * CDLG_LINE_H : 0)
    @cdlg_on_yes_cmd = on_yes_cmd
    @cdlg_on_yes_data = on_yes_data
    @cdlg_x = (@window_width - CDLG_W) / 2
    @cdlg_y = (@window_height - @cdlg_h) / 2
    place_confirm_widgets
    @ui.set_visible(:cdlg_yes, !(@cdlg_choice && @cdlg_one))
    @ui.set_visible(:cdlg_no, true)
    if @file_selector_open
      # Over the file dialog the whole screen is the question's: a click
      # beside it only closes it (handle_click). With its own rectangle the
      # kernel would pass that press on to the window below, which would then
      # have the keyboard while the file dialog is still up.
      notify_overlay_state(true, 0, 0, @window_width, @window_height)
    elsif @cdlg_choice
      notify_overlay_state(true, @cdlg_x, @cdlg_y, CDLG_W, @cdlg_h, true, true)
    else
      notify_overlay_state(true, @cdlg_x, @cdlg_y, CDLG_W, @cdlg_h)
    end
    update_composite_regions
    draw_foreground
  end

  # The message as the lines drawn: broken at its own "\n" and where a line is
  # full. As many as the screen takes; the last one says with ".." that there
  # was more.
  def confirm_lines(message)
    most = (@window_height - CDLG_H - 32) / CDLG_LINE_H + CDLG_ROWS
    lines = []
    parts = message.split("\n")
    i = 0
    while i < parts.size
      rest = parts[i]
      i += 1
      while FmrbI18n.text_width(rest) > CDLG_TEXT_W && lines.size < most - 1
        cut = confirm_break(rest)
        lines << rest.byteslice(0, cut).to_s
        cut += 1 if rest.getbyte(cut) == 0x20
        rest = rest.byteslice(cut, rest.bytesize - cut).to_s
      end
      if lines.size == most - 1 && i < parts.size
        rest += ".."
        i = parts.size
      end
      lines << FmrbI18n.truncate_to(rest, CDLG_TEXT_W)
    end
    lines
  end

  # How many bytes of s go on a line that s does not fit: up to a space when
  # the line has one after its first half, else as many as fit (Japanese, a
  # long file name).
  def confirm_break(s)
    full = FmrbI18n.truncate_to(s, CDLG_TEXT_W, "").bytesize
    i = full
    while i > full / 2
      return i if s.getbyte(i) == 0x20
      i -= 1
    end
    full
  end

  # +yes+ is true only from the Yes answer, which runs the action itself.
  def close_confirm_dialog(yes = false)
    return unless @cdlg_open
    @cdlg_open = false
    local = @cdlg_on_yes_local
    @cdlg_on_yes_local = nil
    # Whatever closes the dialog without Yes (No, Esc, a click outside) is a
    # No for a local question.
    confirm_local_no(local) if local && !yes
    # Hidden before the repaint, or their holes would be punched into
    # whatever is behind the dialog on the next flush.
    @ui.set_visible(:cdlg_yes, false)
    @ui.set_visible(:cdlg_no, false)
    @ui.flush
    drop_choice
    # Back to the File Manager's rectangle while it is open (file_manager.rb).
    notify_overlay_after_dialog
    update_composite_regions
    draw_foreground
  end

  def draw_confirm_dialog
    return unless @cdlg_open
    x = @cdlg_x
    y = @cdlg_y

    # Window and title bar, rounded like an app's window
    draw_panel_frame(x, y, CDLG_W, @cdlg_h, 14, CDLG_BG, CDLG_TITLE_BG)
    title = @cdlg_choice ? @cdlg_title : FmrbI18n.t(:confirm)
    @gfx.draw_text_mixed(x + 4, y + 3, title, FmrbConst::THEME_TEXT_LIGHT, CDLG_TITLE_BG)

    # Message. Uses mixed:true so localized strings (e.g. JA "再起動しますか?")
    # render via misaki_8 for multi-byte and Font0 for ASCII in the same line.
    # Several lines start higher than a single one.
    top = @cdlg_lines.size > 1 ? y + 18 : y + 24
    i = 0
    while i < @cdlg_lines.size
      @gfx.draw_text(x + 8, top + i * CDLG_LINE_H, @cdlg_lines[i], CDLG_TEXT, CDLG_BG, mixed: true)
      i += 1
    end

    if @cdlg_choice
      w = @ui.find(@cdlg_pick_yes ? :cdlg_yes : :cdlg_no)
      @gfx.draw_rect(w.x - 2, w.y - 2, w.w + 4, w.h + 4, CDLG_TEXT)
    end

    # The two buttons are FmrbUI's; they are repainted by the flush at the
    # end of draw_foreground, on top of the panel this just drew.
    @ui.invalidate_all
  end

  # id comes from FmrbUI; the coordinates are its business now.
  def handle_confirm_dialog_widget(id)
    if id == :cdlg_yes
      cmd = @cdlg_on_yes_cmd
      data = @cdlg_on_yes_data
      local = @cdlg_on_yes_local
      close_confirm_dialog(true)
      if local
        confirm_local_yes(local)
      elsif cmd
        msg = { "cmd" => cmd }
        if data.is_a?(Hash)
          data.each { |k, v| msg[k] = v }
        end
        send_message(FmrbConst::PROC_ID_KERNEL, FmrbConst::MSG_TYPE_APP_CONTROL, msg)
      end
    elsif id == :cdlg_no
      close_confirm_dialog
    end
    nil
  end

  # Enter answers Yes, Esc answers No; the same paths as the two buttons.
  # A choice has its own (open_choice_dialog).
  def handle_confirm_dialog_key(scancode)
    if @cdlg_choice
      if scancode == FmrbConst::KEY_LEFT || scancode == FmrbConst::KEY_RIGHT || scancode == FmrbConst::KEY_TAB
        unless @cdlg_one
          @cdlg_pick_yes = !@cdlg_pick_yes
          draw_foreground
        end
      elsif scancode == FmrbConst::KEY_ENTER || scancode == CDLG_KEY_KP_ENTER
        handle_confirm_dialog_widget(@cdlg_pick_yes ? :cdlg_yes : :cdlg_no)
      elsif scancode == FmrbConst::KEY_ESC
        handle_confirm_dialog_widget(:cdlg_no)
      end
      return nil
    end
    if scancode == FmrbConst::KEY_ENTER
      handle_confirm_dialog_widget(:cdlg_yes)
    elsif scancode == FmrbConst::KEY_ESC
      handle_confirm_dialog_widget(:cdlg_no)
    end
    nil
  end

  def hit_confirm_dialog?(x, y)
    @cdlg_open &&
      x >= @cdlg_x && x < @cdlg_x + CDLG_W &&
      y >= @cdlg_y && y < @cdlg_y + @cdlg_h
  end
end
