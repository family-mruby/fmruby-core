# Confirm Dialog module for SystemDesktopApp
# Provides a generic Yes/No confirmation dialog

module ConfirmDialogMixin
  CDLG_W = 200
  CDLG_H = 80
  CDLG_BG = FmrbConst::THEME_WINDOW_BG
  CDLG_TITLE_BG = FmrbConst::THEME_MENU_BG
  CDLG_TEXT = FmrbConst::THEME_TEXT
  CDLG_BTN_YES = 0x34  # Green
  CDLG_BTN_NO = FmrbConst::THEME_BUTTON

  BTN_W = 40
  BTN_H = 16

  # Built once at startup and moved into place each time the dialog opens.
  def build_confirm_widgets
    # Yes keeps its green. On a confirm dialog the colour is doing real work:
    # it separates the answer that acts from the answer that does not, and
    # position and label alone make a mis-click cheaper to make.
    @ui.button(:cdlg_yes, 0, 0, BTN_W, BTN_H, "Yes", accent: CDLG_BTN_YES)
    @ui.button(:cdlg_no, 0, 0, BTN_W, BTN_H, "No")
    @ui.set_visible(:cdlg_yes, false)
    @ui.set_visible(:cdlg_no, false)
    nil
  end

  def place_confirm_widgets
    by = @cdlg_y + CDLG_H - 24
    @ui.move(:cdlg_yes, @cdlg_x + CDLG_W / 2 - 50, by, BTN_W, BTN_H)
    @ui.move(:cdlg_no, @cdlg_x + CDLG_W / 2 + 10, by, BTN_W, BTN_H)
    nil
  end

  # Yes sends +on_yes_cmd+ to the kernel (power, Reset, an app's reload).
  def open_confirm_dialog(message, on_yes_cmd, on_yes_data = nil)
    @cdlg_on_yes_local = nil
    show_confirm_dialog(message, on_yes_cmd, on_yes_data)
  end

  # Yes stays in the desktop: it calls confirm_local_yes(+action+), a Symbol
  # the desktop dispatches on (the File Manager's delete). No and a click
  # outside call confirm_local_no(+action+).
  def open_local_confirm_dialog(message, action)
    @cdlg_on_yes_local = action
    show_confirm_dialog(message, nil, nil)
  end

  def show_confirm_dialog(message, on_yes_cmd, on_yes_data)
    @cdlg_open = true
    @cdlg_message = message
    @cdlg_on_yes_cmd = on_yes_cmd
    @cdlg_on_yes_data = on_yes_data
    @cdlg_x = (@window_width - CDLG_W) / 2
    @cdlg_y = (@window_height - CDLG_H) / 2
    place_confirm_widgets
    @ui.set_visible(:cdlg_yes, true)
    @ui.set_visible(:cdlg_no, true)
    # The file dialog's question is in the user's language as the dialog is;
    # the others keep their English buttons.
    over_file_selector = @file_selector_open
    @ui.set_text(:cdlg_yes, over_file_selector ? FmrbI18n.t(:yes) : "Yes")
    @ui.set_text(:cdlg_no, over_file_selector ? FmrbI18n.t(:no) : "No")
    if over_file_selector
      # Over the file dialog the whole screen is the question's: a click
      # beside it only closes it (handle_click). With its own rectangle the
      # kernel would pass that press on to the window below, which would then
      # have the keyboard while the file dialog is still up.
      notify_overlay_state(true, 0, 0, @window_width, @window_height)
    else
      notify_overlay_state(true, @cdlg_x, @cdlg_y, CDLG_W, CDLG_H)
    end
    update_composite_regions
    draw_foreground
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
    # Back to the File Manager's rectangle while it is open (file_manager.rb).
    notify_overlay_after_dialog
    update_composite_regions
    draw_foreground
  end

  def draw_confirm_dialog
    return unless @cdlg_open
    x = @cdlg_x
    y = @cdlg_y

    # Window frame
    @gfx.fill_rect(x, y, CDLG_W, CDLG_H, CDLG_BG)
    @gfx.draw_rect(x, y, CDLG_W, CDLG_H, FmrbConst::THEME_BORDER)

    # Title bar
    @gfx.fill_rect(x + 1, y + 1, CDLG_W - 2, 13, CDLG_TITLE_BG)
    title = @file_selector_open ? FmrbI18n.t(:confirm) : "Confirm"
    @gfx.draw_text_mixed(x + 4, y + 3, title, FmrbConst::THEME_TEXT_LIGHT, CDLG_TITLE_BG)

    # Message. Uses mixed:true so localized strings (e.g. JA "再起動しますか?")
    # render via misaki_8 for multi-byte and Font0 for ASCII in the same line.
    # A message of several lines (the launcher's question about the apps that
    # need the one it deletes) starts higher, 10 px a line, above the buttons.
    msg = @cdlg_message || ""
    if msg.include?("\n")
      lines = msg.split("\n")
      i = 0
      while i < lines.size
        line = FmrbI18n.truncate_to(lines[i], CDLG_W - 16)
        @gfx.draw_text(x + 8, y + 18 + i * 10, line, CDLG_TEXT, CDLG_BG, mixed: true)
        i += 1
      end
    else
      msg = FmrbI18n.truncate_to(msg, CDLG_W - 16)
      @gfx.draw_text(x + 8, y + 24, msg, CDLG_TEXT, CDLG_BG, mixed: true)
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
  def handle_confirm_dialog_key(scancode)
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
      y >= @cdlg_y && y < @cdlg_y + CDLG_H
  end
end
