# SystemDesktopApp's menu bar: its bands, the gem that opens the system menu,
# the clock and the status cells, and what clicking a cell switches.
#
# Part of the class itself, not a mixin (system_desktop.app.rb says why). It
# is loaded first, so a constant defined here may not use the class's others.

class SystemDesktopApp < FmrbApp
  def draw_menu_bar
    @gfx.clear(0x01)  # Transparent (clear foreground, 0x01 = transparent color key)
    paint_bar(0, @window_width)
    draw_logo
    draw_taskbar
    draw_clock
    draw_wifi_icon
    draw_meminfo
    draw_battery
    draw_camera_icon
    draw_ble_icon
    draw_kana_icon
    draw_rshell_icon
    draw_sound_icon
    draw_power_icon
    @gfx.draw_line(0, MENU_BAR_HEIGHT - 1, @window_width, MENU_BAR_HEIGHT - 1, FmrbConst::THEME_BORDER)
  end

  # The bar's face: three bands of 4 rows above the bottom border line -- the
  # theme's menu bar colour one step lighter, the colour itself, one step
  # darker -- as distinct bands rather than a smooth ramp. The two outer
  # colours are worked out on every call (bar_step) rather than kept in
  # constants: on Spinel a constant is a static in internal RAM, and this is
  # a few shifts. A cell that the 1Hz tick repaints without the whole bar
  # under it (clock, RAM, battery, wifi, speaker, power) calls this for its
  # own columns first and then draws with a transparent text background.
  # (Rows 0-3, 4-7 and 8-11 as literals, not a band-height constant, for the
  # same reason.)
  def paint_bar(x, w)
    @gfx.fill_rect(x, 0, w, 4, bar_step(MENU_BG, 1))
    @gfx.fill_rect(x, 4, w, 4, MENU_BG)
    @gfx.fill_rect(x, 8, w, 4, bar_step(MENU_BG, -1))
  end

  # One step lighter (dir 1) or darker (dir -1) in RGB332: R and G (3 bits,
  # about 14% a step) move by one and stop at their ends; B (2 bits, 33% a
  # step, too coarse) moves only when R and G are both already at the end
  # they are going to. 0x01 is the canvas's transparent key, so a result of
  # 0x01 becomes black (0x00) instead.
  def bar_step(color, dir)
    r = (color >> 5) & 7
    g = (color >> 2) & 7
    b = color & 3
    nr = r + dir
    nr = 0 if nr < 0
    nr = 7 if nr > 7
    ng = g + dir
    ng = 0 if ng < 0
    ng = 7 if ng > 7
    # B is too coarse a step (2 bits) to move with R and G: it moves only
    # when both are at their end. Where one of R and G is at its end the step
    # is the other one alone (cyberpunk's bottom band, 0x02: chosen on the
    # device from candidates, 2026-11-17 user).
    if nr == r && ng == g
      b += dir
      b = 0 if b < 0
      b = 3 if b > 3
    end
    out = (nr << 5) | (ng << 2) | b
    out == 0x01 ? 0x00 : out
  end

  # The system menu's button at the left end: a small red gem (a ruby), drawn
  # from code like the other cells so it costs no constant data (on Spinel a
  # constant is a static in internal RAM). It has no cell of its own: the gem
  # sits on the bar's bands, open menu or not. A 1 px divider in the theme's
  # border colour, inset from the top and bottom, keeps the button apart from
  # the running apps' indicators that follow (TaskbarMixin); clicks left of it
  # open the menu (LOGO_HIT_W).
  #
  # The gem's pixel art is all in draw_logo, from its top-left corner (x, y)
  # there: to change the picture, change only that method's body.
  LOGO_DIVIDER_X = 18
  LOGO_HIT_W = LOGO_DIVIDER_X

  def draw_logo
    @gfx.fill_rect(LOGO_DIVIDER_X, 2, 1, 9, FmrbConst::THEME_BORDER)
    # The gem, 9 x 8 (. transparent, A outline 0x40, B highlight white,
    # C red 0xC0, D light red 0xED):
    #   ..AAAAA..
    #   .ABCCCCA.
    #   ABDDCCCCA
    #   ADCCCCCCA
    #   .ADCCCCA.
    #   ..ADCCA..
    #   ...ACA...
    #   ....A....
    # The outline first, as the whole silhouette; the inside over it.
    x = 5
    y = 2
    # Dark red: on the light bar, the dark one's grey and cyberpunk's navy
    # alike it parts from what is behind it (by hue on the two dark bars,
    # where black would by brightness).
    c = 0x40
    @gfx.fill_rect(x + 2, y, 5, 1, c)
    @gfx.fill_rect(x + 1, y + 1, 7, 1, c)
    @gfx.fill_rect(x, y + 2, 9, 2, c)
    @gfx.fill_rect(x + 1, y + 4, 7, 1, c)
    @gfx.fill_rect(x + 2, y + 5, 5, 1, c)
    @gfx.fill_rect(x + 3, y + 6, 3, 1, c)
    @gfx.fill_rect(x + 4, y + 7, 1, 1, c)
    # C: the red body.
    c = 0xC0
    @gfx.fill_rect(x + 3, y + 1, 4, 1, c)
    @gfx.fill_rect(x + 4, y + 2, 4, 1, c)
    @gfx.fill_rect(x + 2, y + 3, 6, 1, c)
    @gfx.fill_rect(x + 3, y + 4, 4, 1, c)
    @gfx.fill_rect(x + 4, y + 5, 2, 1, c)
    @gfx.fill_rect(x + 4, y + 6, 1, 1, c)
    # D: the lit left edge.
    c = 0xED
    @gfx.fill_rect(x + 2, y + 2, 2, 1, c)
    @gfx.fill_rect(x + 1, y + 3, 1, 1, c)
    @gfx.fill_rect(x + 2, y + 4, 1, 1, c)
    @gfx.fill_rect(x + 3, y + 5, 1, 1, c)
    # B: the highlight.
    @gfx.fill_rect(x + 2, y + 1, 1, 1, FmrbGfx::WHITE)
    @gfx.fill_rect(x + 1, y + 2, 1, 1, FmrbGfx::WHITE)
  end

  def draw_clock
    # Entirely in C (one text command formatted on the C stack): the 1Hz
    # tick is the desktop's steady state and must create no Ruby object.
    # The Ruby route cost a wallclock Hash + a sprintf String per second.
    # The 84 px "MM/DD hh:mm:ss" cell gets its bands back first, then the
    # text goes on with no background (-1) so the bands show between strokes.
    x = @window_width - CLOCK_RIGHT
    paint_bar(x, 84)
    @gfx.draw_wallclock(x, 2, FmrbGfx::WHITE, -1)
  end

  # Free internal RAM readout, leftmost of the status cells, always shown --
  # internal RAM is the scarce resource here (one running app costs ~25KB),
  # so this answers "can I open another app" at a glance. Fetch, format and
  # draw all happen in C (allocation-free). Boards only: a PC and a browser
  # have no internal RAM to show, and the battery takes the readout's place.
  # Order left-to-right: RAM, kana, BLE, wifi, speaker, clock -- the readout
  # sits apart so the icon cells line up.
  MEMINFO_W = 30  # 5 chars x 6px, fixed width

  def draw_meminfo
    return unless FmrbConst::PLATFORM == "esp32"
    x = @window_width - STATUS_RIGHT - WIFI_ICON_W - 7 - BLE_CELL_W - 1 - 4 - KANA_CELL_W - 4 - MEMINFO_W -
        rshell_pad
    paint_bar(x, MEMINFO_W)
    @gfx.draw_free_iram(x, 2, FmrbGfx::WHITE, -1)
  end

  # Battery, left of the free-RAM readout, only where the OS gives a value
  # (FmrbApp.battery_level: the native program on a machine with a battery,
  # L6). Elsewhere it is nil and nothing is drawn, so the bar is as before.
  # A small battery outline filled to the charge, the percent beside it, and
  # a "+" while charging. Allocation free but for the number's String.
  BATTERY_W = 38

  def draw_battery
    level = FmrbApp.battery_level
    return unless level
    x = @window_width - STATUS_RIGHT - WIFI_ICON_W - 7 - BLE_CELL_W - 1 - 4 - KANA_CELL_W - 4 -
        BATTERY_W - rshell_pad
    x -= MEMINFO_W + 4 if FmrbConst::PLATFORM == "esp32"
    paint_bar(x, BATTERY_W)
    @gfx.draw_rect(x, 3, 9, 6, FmrbGfx::WHITE)
    @gfx.fill_rect(x + 9, 5, 1, 2, FmrbGfx::WHITE)
    fill = level * 7 / 100
    @gfx.fill_rect(x + 1, 4, fill, 4, FmrbGfx::WHITE) if fill > 0
    label = FmrbApp.battery_charging? ? "#{level}+" : "#{level}%"
    @gfx.draw_text(x + 12, 2, label, FmrbGfx::WHITE)
  end

  # The camera's mark, up while an app has the camera (doc/camera): a red cell
  # with a small camera, left of every other cell, where nothing has to move
  # for it. The taskbar stops camera_pad sooner meanwhile, so an icon there is
  # left out rather than drawn over. Not clickable, and no app can take it
  # down. Drawn with the whole bar alone, not every second. The cell is 11 px
  # and 4 px of gap (literals, as in rshell_mark.rb: no static for them).

  # Asks once: true when the mark has to go up or down
  # (update_taskbar_apps).
  def camera_state_changed
    on = FmrbSystem.camera_in_use?
    return false if on == @camera_on
    @camera_on = on
    true
  end

  def camera_pad
    @camera_on ? 14 : 0
  end

  def draw_camera_icon
    return unless @camera_on
    x = @window_width - STATUS_RIGHT - WIFI_ICON_W - 7 - BLE_CELL_W - 1 - 4 - KANA_CELL_W - 4 - MEMINFO_W - 4 - 11 -
        rshell_pad
    @gfx.fill_rect(x, 1, 11, 10, FmrbGfx::RED)
    @gfx.fill_rect(x + 4, 2, 3, 1, FmrbGfx::WHITE)   # the finder
    @gfx.fill_rect(x + 1, 3, 9, 7, FmrbGfx::WHITE)   # the body
    @gfx.fill_rect(x + 4, 5, 3, 3, FmrbGfx::RED)     # the lens
  end

  # The Bluetooth mark, right of the kana cell. Its colour is the state, the
  # way the wifi bars' is: gray with a red slash = off, gray = on and waiting
  # for a central, white = one is connected, yellow = the settings window is
  # open (the board takes settings over BLE). Allocation-free.
  BLE_CELL_W = 10
  BLE_SETUP_SECONDS = 300

  def draw_ble_icon
    # 7px gap to the wifi icon
    x = @window_width - STATUS_RIGHT - WIFI_ICON_W - 7 - BLE_CELL_W - 1
    paint_bar(x, BLE_CELL_W)
    state = FmrbSystem.ble_state
    color = (state == 2) ? FmrbGfx::WHITE : FmrbGfx::GRAY
    color = 0xFC if state != 0 && FmrbSystem.ble_settings_left > 0
    cx = x + 5
    @gfx.fill_rect(cx, 2, 1, 9, color)
    @gfx.draw_line(cx, 2, cx + 2, 4, color)
    @gfx.draw_line(cx + 2, 4, cx - 2, 8, color)
    @gfx.draw_line(cx - 2, 4, cx + 2, 8, color)
    @gfx.draw_line(cx + 2, 8, cx, 10, color)
    @gfx.draw_line(x + 1, 10, x + 9, 2, FmrbGfx::RED) if state == 0
  end

  # Kana input mode, between the free-RAM readout and the BLE cell so the
  # three icon cells (kana, BLE, wifi) sit together. A filled box,
  # so it reads as an indicator and not as a stray letter: gray box + white
  # "A" for ASCII, white box + inverted kana while kana input is on.
  # Mode 3 (FMRB_KANA_MODE_IME): a PC's or the browser's IME types instead and
  # its own state is not known here, so the cell says only that one is in use
  # ("漢": one glyph, so it fits the cell like the kana do).
  KANA_CELL_W = 10
  KANA_LABELS = ["A", "あ", "ア", "漢"]

  def draw_kana_icon
    if @kana_mode.nil?
      @kana_icon_x = nil
      return
    end
    x = @window_width - STATUS_RIGHT - WIFI_ICON_W - 7 - BLE_CELL_W - 1 - 4 - KANA_CELL_W
    @kana_icon_x = x
    # One fixed style for every mode: white box, menu-colored glyph. A gray
    # box would read as "off", when the indicator is a live clickable control
    # in either mode. The glyph alone carries the mode.
    @gfx.fill_rect(x, 1, KANA_CELL_W, 10, FmrbGfx::WHITE)
    @gfx.draw_text(x + 1, 2, KANA_LABELS[@kana_mode] || "A", MENU_BG, FmrbGfx::WHITE, mixed: true)
  end

  # Click the indicator to step off -> hiragana -> katakana -> off ("漢", the
  # IME's mark, steps to hiragana like off does). The host
  # owns the mode, so this only asks; the indicator redraws when the answer
  # comes back as a kana_mode event.
  def cycle_kana_mode
    FmrbApp.set_kana_mode(((@kana_mode || 0) + 1) % 3)
  end

  # Machine-wide mute, immediately left of the clock. A speaker with sound
  # waves while sound is on; while muted the cell turns white and the waves
  # become a cross, so a silenced machine is visible at a glance. Read every
  # second rather than told: a mute set remotely (devctl, debugd) shows up
  # here within one tick. Allocation-free (one bool and a few rectangles and
  # lines).
  def draw_sound_icon
    x = @window_width - CLOCK_RIGHT - 4 - SOUND_CELL_W
    @sound_icon_x = x
    muted = FmrbApp.audio_muted?
    fg = muted ? MENU_BG : FmrbGfx::WHITE
    if muted
      @gfx.fill_rect(x, 1, SOUND_CELL_W, 10, FmrbGfx::WHITE)
    else
      paint_bar(x, SOUND_CELL_W)
    end
    # Speaker: a small magnet and a solid cone opening to the right.
    @gfx.fill_rect(x + 1, 4, 3, 4, fg)
    @gfx.fill_rect(x + 4, 3, 1, 6, fg)
    @gfx.fill_rect(x + 5, 2, 1, 8, fg)
    if muted
      @gfx.draw_line(x + 7, 4, x + 9, 7, fg)
      @gfx.draw_line(x + 7, 7, x + 9, 4, fg)
    else
      @gfx.draw_line(x + 7, 4, x + 7, 7, fg)
      @gfx.draw_line(x + 9, 3, x + 9, 8, fg)
    end
  end

  # The power button: a circle open at the top with a bar through the gap, in
  # a cell the size of the speaker's and drawn the same way (white on the bar
  # color; inverted while its menu is open, as the muted speaker is). Only
  # drawn when there are power entries; @power_icon_x stays nil otherwise, so
  # nothing there takes a click.
  def draw_power_icon
    if POWER_ITEMS.empty?
      @power_icon_x = nil
      return
    end
    x = @window_width - POWER_CELL_RIGHT
    @power_icon_x = x
    lit = @dropdown_open && @dropdown_menu == :power
    fg = lit ? MENU_BG : FmrbGfx::WHITE
    if lit
      @gfx.fill_rect(x, 1, POWER_CELL_W, 10, FmrbGfx::WHITE)
    else
      paint_bar(x, POWER_CELL_W)
    end
    # The ring, centered on x + 5, broken at the top.
    @gfx.draw_line(x + 3, 3, x + 2, 4, fg)
    @gfx.draw_line(x + 7, 3, x + 8, 4, fg)
    @gfx.draw_line(x + 1, 5, x + 1, 8, fg)
    @gfx.draw_line(x + 9, 5, x + 9, 8, fg)
    @gfx.draw_line(x + 2, 9, x + 2, 9, fg)
    @gfx.draw_line(x + 8, 9, x + 8, 9, fg)
    @gfx.draw_line(x + 3, 10, x + 7, 10, fg)
    # The bar.
    @gfx.draw_line(x + 5, 1, x + 5, 6, fg)
  end

  # The menu's BLE Setup: open the settings window, or close it when it is
  # open. BLE is started first when it is off (ble_start does nothing on the
  # boards that only start it at boot, and the window then does not open).
  def toggle_ble_setup
    return if c6_refuses?
    if FmrbSystem.ble_settings_left > 0
      FmrbSystem.ble_settings_window(0)
      Log.info("Desktop: BLE settings window closed")
    else
      FmrbSystem.ble_start if FmrbSystem.ble_state == 0
      left = FmrbSystem.ble_settings_window(BLE_SETUP_SECONDS)
      if left > 0
        Log.info("Desktop: BLE settings window open (#{left} s)")
      else
        Log.warn("Desktop: BLE settings window not opened (BLE is off)")
      end
    end
    draw_ble_icon
    @gfx.present
  end

  # Click the speaker cell (or choose the menu entry) to flip the mute. The C
  # side stops what is sounding, mutes the codec and saves the setting.
  def toggle_audio_mute
    on = !FmrbApp.audio_muted?
    Log.info("Desktop: audio mute #{on ? 'on' : 'off'}")
    FmrbSystem.set_audio_mute(on)
    draw_sound_icon
    @gfx.present
  end

  def draw_wifi_icon
    # Capability probe once (wifi_info allocates a Hash + 3 Strings); the
    # 1Hz redraw then only needs the allocation-free connected? bool.
    # 0 = not asked yet, 1 = has WiFi, 2 = none. An Integer, not nil/true/
    # false: Spinel types the ivar as a bool, where .nil? is always false, so
    # the probe never ran and every Spinel desktop showed the no-WiFi box.
    if @wifi_probe == 0
      @wifi_probe = FmrbApp.wifi_info ? 1 : 2
    end
    x = @window_width - STATUS_RIGHT - WIFI_ICON_W - 4
    # No WiFi on this build: the same mark as disconnected, but there is no
    # network dialog to open, so it is not clickable.
    @wifi_icon_x = @wifi_probe == 1 ? x : nil
    # Clear the icon cell first: this draw must be self-contained now that
    # the 1Hz tick repaints it without a full menu-bar repaint underneath
    # (stale disconnect slashes would linger otherwise).
    paint_bar(x - 1, WIFI_ICON_W + 2)
    connected = @wifi_probe == 1 && FmrbApp.wifi_connected?
    if connected && FmrbSystem.rd_stream_state > 0
      # Remote desktop video (MJPEG or H.264) is going out: a small screen
      # pictogram instead of the signal bars, so "someone is watching this
      # display over the network" is visible at a glance.
      @gfx.draw_rect(x, 2, 9, 6, FmrbGfx::WHITE)   # screen outline
      @gfx.fill_rect(x + 2, 4, 5, 2, FmrbGfx::WHITE) # lit panel
      @gfx.fill_rect(x + 2, 9, 5, 1, FmrbGfx::WHITE) # stand base
      return
    end
    color = connected ? FmrbGfx::WHITE : FmrbGfx::GRAY
    @gfx.fill_rect(x,     7, 2, 3, color)   # bars grow up from y=10
    @gfx.fill_rect(x + 3, 5, 2, 5, color)
    @gfx.fill_rect(x + 6, 3, 2, 7, color)
    unless connected
      @gfx.draw_line(x, 10, x + 8, 2, FmrbGfx::RED)
    end
  end
end
