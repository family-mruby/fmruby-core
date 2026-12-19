# The two menus of SystemDesktopApp's menu bar (the system menu and the power
# menu): drawing, the mouse and the keyboard, and what an entry does.
#
# Part of the class itself, not a mixin (system_desktop.app.rb says why). It
# is loaded first, so a constant defined here may not use the class's others.

class SystemDesktopApp < FmrbApp
  DROPDOWN_BG = FmrbConst::THEME_WINDOW_BG
  DROPDOWN_TEXT = FmrbConst::THEME_TEXT
  DROPDOWN_HIGHLIGHT = FmrbConst::THEME_HIGHLIGHT
  DROPDOWN_X = 0
  DROPDOWN_W = 80
  DROPDOWN_ITEM_H = 12

  # Two menus open from the bar and share everything below: the system menu
  # under the gem at the left end (DROPDOWN_ITEMS) and the power menu under
  # the power button (POWER_ITEMS, right-aligned with the button).
  # @dropdown_menu says which one is open; it keeps its value after closing,
  # nothing reads it then.
  def dropdown_items
    @dropdown_menu == :power ? POWER_ITEMS : DROPDOWN_ITEMS
  end

  def dropdown_x
    return DROPDOWN_X unless @dropdown_menu == :power
    @window_width - POWER_CELL_RIGHT + POWER_CELL_W - DROPDOWN_W
  end

  def dropdown_h
    DROPDOWN_ITEM_H * dropdown_items.size + 2
  end

  def draw_dropdown
    x = dropdown_x
    y = DROPDOWN_Y
    h = dropdown_h

    @gfx.fill_rect(x, y, DROPDOWN_W, h, DROPDOWN_BG)
    @gfx.draw_rect(x, y, DROPDOWN_W, h, 0x00)

    dropdown_items.each_with_index do |item, i|
      item_y = y + 1 + i * DROPDOWN_ITEM_H
      label = dropdown_label(item[:key])
      if i == @dropdown_hover_idx
        @gfx.fill_rect(x + 1, item_y, DROPDOWN_W - 2, DROPDOWN_ITEM_H, DROPDOWN_HIGHLIGHT)
        @gfx.draw_text(x + 6, item_y + 2, label, DROPDOWN_TEXT, DROPDOWN_HIGHLIGHT, mixed: true)
      else
        @gfx.draw_text(x + 6, item_y + 2, label, DROPDOWN_TEXT, DROPDOWN_BG, mixed: true)
      end
    end
  end

  # A menu entry's label. Only the mute entry changes with the state: it says
  # what choosing it will do.
  def dropdown_label(key)
    if key == :audio_mute
      return FmrbI18n.t(FmrbApp.audio_muted? ? :audio_unmute : :audio_mute)
    end
    if key == :ble_setup
      left = FmrbSystem.ble_settings_left
      if left > 0
        sec = left % 60
        return "#{FmrbI18n.t(:ble_setup_stop)} #{left / 60}:#{sec < 10 ? '0' : ''}#{sec}"
      end
    end
    FmrbI18n.t(key)
  end

  def dropdown_item_at(x, y)
    return -1 unless hit_dropdown?(x, y)
    idx = (y - DROPDOWN_Y - 1) / DROPDOWN_ITEM_H
    return -1 if idx < 0 || idx >= dropdown_items.size
    idx
  end

  # ---- State management ----

  # menu: :main (the system menu) or :power (the power button's).
  def open_dropdown(menu = :main)
    return if @dropdown_open
    @dropdown_open = true
    @dropdown_menu = menu
    close_launcher

    notify_overlay_state(true, dropdown_x, DROPDOWN_Y, DROPDOWN_W, dropdown_h)
    update_composite_regions
    draw_foreground
  end

  # The menu bar from the keyboard: F10 opens it with the first entry picked,
  # arrows move, Enter runs, Esc or F10 again closes. The highlight is the same
  # @dropdown_hover_idx the mouse moves, so the two ways of driving the menu
  # cannot disagree about what is selected.
  def open_dropdown_from_key(menu = :main)
    open_dropdown(menu)
    @dropdown_hover_idx = 0
    draw_foreground
  end

  # Left and Right go from one menu of the bar to the other, the way a menu
  # bar is walked on a desktop: the system menu is the left end, the power
  # menu the right end, and with only the two of them either arrow reaches
  # the other one. Not where there is no power menu: there is nowhere to go.
  def switch_dropdown_from_key
    return if POWER_ITEMS.empty?
    other = @dropdown_menu == :power ? :main : :power
    close_dropdown
    open_dropdown_from_key(other)
  end

  # Returns true when the key was spent on the menu.
  def handle_dropdown_key(scancode)
    case scancode
    when FmrbConst::KEY_UP    then dropdown_move(-1)
    when FmrbConst::KEY_DOWN  then dropdown_move(1)
    when FmrbConst::KEY_HOME  then dropdown_move_to(0)
    when FmrbConst::KEY_END   then dropdown_move_to(dropdown_items.size - 1)
    when FmrbConst::KEY_LEFT, FmrbConst::KEY_RIGHT then switch_dropdown_from_key
    when FmrbConst::KEY_ENTER
      item = dropdown_items[@dropdown_hover_idx] if @dropdown_hover_idx >= 0
      close_dropdown
      run_dropdown_item(item)
    when FmrbConst::KEY_ESC, FmrbConst::KEY_F10
      close_dropdown
    else
      return false
    end
    true
  end

  # Wraps at both ends: the menu is short, and a list that stops dead at the
  # bottom makes the last entries the awkward ones to reach.
  def dropdown_move(delta)
    n = dropdown_items.size
    return if n == 0
    idx = @dropdown_hover_idx
    idx = (delta > 0 ? -1 : 0) if idx < 0
    dropdown_move_to((idx + delta + n) % n)
  end

  # Hover moved: repaint only the two rows that changed, not the whole
  # foreground. A full draw_foreground here (clear + menu bar + every status
  # cell + all rows) cost more than the 33ms between mouse moves, so the
  # event queue backed up and the highlight froze, then jumped. The dropdown
  # is an opaque box, so repainting single rows is safe.
  def dropdown_move_to(idx)
    old = @dropdown_hover_idx
    return if idx == old
    @dropdown_hover_idx = idx
    draw_dropdown_row(old) if old >= 0
    draw_dropdown_row(idx) if idx >= 0
    @gfx.present
  end

  # One dropdown row, highlighted or not according to @dropdown_hover_idx.
  def draw_dropdown_row(i)
    items = dropdown_items
    return if i < 0 || i >= items.size
    x = dropdown_x
    item_y = DROPDOWN_Y + 1 + i * DROPDOWN_ITEM_H
    label = dropdown_label(items[i][:key])
    if i == @dropdown_hover_idx
      @gfx.fill_rect(x + 1, item_y, DROPDOWN_W - 2, DROPDOWN_ITEM_H, DROPDOWN_HIGHLIGHT)
      @gfx.draw_text(x + 6, item_y + 2, label, DROPDOWN_TEXT, DROPDOWN_HIGHLIGHT, mixed: true)
    else
      @gfx.fill_rect(x + 1, item_y, DROPDOWN_W - 2, DROPDOWN_ITEM_H, DROPDOWN_BG)
      @gfx.draw_text(x + 6, item_y + 2, label, DROPDOWN_TEXT, DROPDOWN_BG, mixed: true)
    end
  end

  def close_dropdown
    return unless @dropdown_open
    @dropdown_open = false
    @dropdown_hover_idx = -1
    unless @launcher_open
      notify_overlay_state(false, 0, 0, 0, 0)
    end
    update_composite_regions
    draw_foreground
  end

  def hit_dropdown?(x, y)
    mx = dropdown_x
    x >= mx && x < mx + DROPDOWN_W &&
      y >= DROPDOWN_Y && y < DROPDOWN_Y + dropdown_h
  end

  def handle_dropdown_click(x, y)
    items = dropdown_items
    item_idx = (y - DROPDOWN_Y - 1) / DROPDOWN_ITEM_H
    return if item_idx < 0 || item_idx >= items.size
    item = items[item_idx]
    close_dropdown
    run_dropdown_item(item)
  end

  # What a menu entry does, whether it was clicked or chosen with the keyboard,
  # in either menu of the bar. The item is taken before the menu closes.
  def run_dropdown_item(item)
    return unless item

    case item[:key]
    when :launcher
      open_launcher
    when :editor
      # Windowed: F11 (or the menu bar's Full) takes it fullscreen from there.
      spawn_app("default/editor")
    when :file_manager
      open_file_manager
    when :log_viewer
      spawn_app("default/logviewer")
    when :monitor
      spawn_app("default/monitor")
    when :set_clock
      open_clock_setting
    when :about
      open_about_dialog
    when :shortcuts
      open_shortcuts_dialog
    when :config
      open_config_dialog
    when :storage
      open_storage_dialog
    when :network
      open_network_dialog
    when :bluetooth
      FmrbSystem.linux_settings("bluetooth")
    when :display_look
      FmrbSystem.linux_settings("display")
    when :audio_mute
      toggle_audio_mute
    when :ble_start
      Log.info("Desktop: manual BLE start requested")
      FmrbSystem.ble_start
    when :ble_setup
      toggle_ble_setup
    when :reset
      open_confirm_dialog(FmrbI18n.t(:reboot_confirm), "reboot", {})
    when :power_lock
      # Nothing to lose, so no question: the lock program takes the screen.
      Log.info("Desktop: lock the screen")
      FmrbSystem.power(:lock)
    when :power_exit, :power_logout, :power_off, :power_restart, :power_suspend
      # Confirmed, then the kernel hands it back as do_power (forward_power).
      open_confirm_dialog(FmrbI18n.t(:"#{item[:key]}_confirm"), "power",
                          { "action" => item[:power].to_s })
    else
      spawn_app(item[:app]) if item[:app]
    end
  end
end
