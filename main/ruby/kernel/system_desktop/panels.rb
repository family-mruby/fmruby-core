# The panels SystemDesktopApp draws itself: the overlay and composite regions
# reported for them, their rounded frame, and the ground under a widget.
#
# Part of the class itself, not a mixin (system_desktop.app.rb says why). It
# is loaded first, so a constant defined here may not use the class's others.

class SystemDesktopApp < FmrbApp
  # What every panel on this canvas is filled with (LAUNCHER_BG, CDLG_BG,
  # FSEL_BG ... all resolve to it). paint_bg_rect needs it to fill a hole
  # left inside a panel that is still open.
  PANEL_BG = FmrbConst::THEME_WINDOW_BG

  # keyless: the overlay takes no keys (the error dialog), so a click inside it
  # must not move the keyboard to the desktop; the kernel then routes the
  # click here without changing the focus.
  # take_keys: the overlay holds the keyboard while it is up and the kernel
  # gives it back to whoever had it when the overlay goes (the error dialog,
  # so that Return closes it).
  def notify_overlay_state(active, x, y, w, h, keyless = false, take_keys = false)
    if c6_update_busy?
      # Its panel has the whole screen, whatever opens or closes under it.
      active = true
      x = 0
      y = 0
      w = @window_width
      h = @window_height
      keyless = true
      take_keys = true
    end
    data = {
      "cmd" => "overlay_state",
      "active" => active,
      "rect_x" => x, "rect_y" => y,
      "rect_w" => w, "rect_h" => h,
      "keyless" => keyless,
      "take_keys" => take_keys,
      "opening" => @error_dlg_opening == true
    }
    send_message(FmrbConst::PROC_ID_KERNEL, FmrbConst::MSG_TYPE_APP_CONTROL, data)
  end

  # What the compositor takes in one list (FMRB_LINK_MAX_COMPOSITE_REGIONS).
  MAX_COMPOSITE_REGIONS = 8

  # Rebuild the desktop canvas composite region list from the current UI
  # state. Called after every open_*/close_* (paired with notify_overlay_state).
  # Sends one opaque region per visible UI element (three for a rounded
  # panel, round_panel_regions); everything else on the
  # canvas is left as color-key 0x01 and skipped by the compositor.
  #
  # The fmgr right-click context menu is positioned inside the file manager
  # window (see handle_file_manager_right_click clamp), so it is implicitly
  # covered by the file_manager region and does not need its own entry.
  #
  # Constants defined in mixin modules are referenced via the explicit
  # ModuleName::CONST form because picoruby does not resolve bare mixin
  # constants from the including class (see feedback memory).
  def update_composite_regions
    return unless @composite_regions_enabled
    return unless @gfx

    # While the user is dragging a window resize handle, the preview frame
    # is drawn at arbitrary screen coordinates on the desktop canvas. Fall
    # back to full-area transparent push so the outline is visible anywhere
    # on screen; region compositing is restored on resize_preview_end.
    if @resize_preview_active
      @gfx.set_composite_regions(nil)
      return
    end

    regions = [
      { dst_x: 0, dst_y: 0, w: @window_width, h: MENU_BAR_HEIGHT, transparent: false }
    ]
    if @starting_name
      # The plate sits below the menu bar, which is outside every other
      # region: without this it is drawn on the canvas and never composited,
      # which is exactly what "the indicator never appeared" turned out to be.
      # transparent: true so the band around the plate stays the wallpaper
      # rather than a full width bar.
      regions << { dst_x: 0, dst_y: starting_plate_y, w: @window_width,
                   h: STARTING_H, transparent: true }
    end
    if @dropdown_open
      regions << { dst_x: dropdown_x, dst_y: DROPDOWN_Y, w: DROPDOWN_W, h: dropdown_h, transparent: false }
    end
    if @launcher_open
      round_panel_regions(regions, @launcher_x, @launcher_y, @lnc_w, @lnc_h)
    end
    if @file_selector_open
      round_panel_regions(regions, @fsel_x, @fsel_y, @fsel_w, @fsel_h)
    end
    if @file_manager_open
      round_panel_regions(regions, @fmgr_x, @fmgr_y,
                          fmgr_w, fmgr_h)
    end
    if @cdlg_open && !confirm_over_panel?
      round_panel_regions(regions, @cdlg_x, @cdlg_y,
                          ConfirmDialogMixin::CDLG_W, @cdlg_h)
    end
    if @clk_open
      round_panel_regions(regions, @clk_x, @clk_y,
                          ClockSettingMixin::CLK_W, ClockSettingMixin::CLK_H)
    end
    if @cfg_open
      round_panel_regions(regions, @cfg_x, @cfg_y, ConfigDialogMixin::CFG_W, @cfg_h)
    end
    if @str_open
      round_panel_regions(regions, @str_x, @str_y,
                          StorageDialogMixin::STR_W, StorageDialogMixin::STR_H)
    end
    if @net_open
      round_panel_regions(regions, @net_x, @net_y,
                          NetworkDialogMixin::NET_W, @net_h)
    end
    if @about_open
      round_panel_regions(regions, @about_x, @about_y, AboutDialogMixin::ABOUT_W, @about_h)
    end
    if @skey_open
      round_panel_regions(regions, @skey_x, @skey_y, ShortcutsDialogMixin::SKEY_W, @skey_h)
    end
    if @error_dlg_open
      regions << { dst_x: @error_dlg_x, dst_y: @error_dlg_y,
                   w: @error_dlg_w, h: @error_dlg_h, transparent: false }
    end

    window_menu_regions(regions)
    notice_regions(regions)
    c6_update_regions(regions)
    # More than the compositor takes (FMRB_LINK_MAX_COMPOSITE_REGIONS) would
    # be cut off there, and what is cut off is not shown at all: fall back
    # to the whole canvas, colour-keyed, which shows everything.
    if regions.size > MAX_COMPOSITE_REGIONS
      @gfx.set_composite_regions(nil)
      return
    end
    @gfx.set_composite_regions(regions)
  end

  # The size of the file dialog and of the File Manager, from the screen's:
  # about eight tenths of its width but not under min_w, and all but a margin
  # of the height under the menu bar (208 on 240 lines, 322 on 360). A Retro
  # screen has 16 lines less to draw on, so there the margin gives way first.
  def file_panel_w(min_w)
    w = @window_width * 8 / 10
    w < min_w ? min_w : w
  end

  def file_panel_h
    room = @window_height - MENU_BAR_HEIGHT
    h = room - room / 20 - 8
    h < 206 && room >= 206 ? 206 : h
  end

  def file_panel_y
    MENU_BAR_HEIGHT + (@window_height - MENU_BAR_HEIGHT - file_panel_h) / 2
  end

  # Worked out every time the panel opens.
  def fsel_place
    @fsel_w = file_panel_w(260)
    @fsel_h = file_panel_h
    @fsel_x = (@window_width - @fsel_w) / 2
    @fsel_y = file_panel_y
    nil
  end

  def fmgr_w; file_panel_w(300); end
  def fmgr_h; file_panel_h; end

  def fmgr_place
    @fmgr_x = (@window_width - fmgr_w) / 2
    @fmgr_y = file_panel_y
    nil
  end

  # The confirm dialog wholly on an open panel, which it is on the file dialog,
  # the File Manager and the launcher: that panel's regions copy it already.
  # Three more of its own could pass MAX_COMPOSITE_REGIONS.
  def confirm_over_panel?
    x = @cdlg_x
    y = @cdlg_y
    w = ConfirmDialogMixin::CDLG_W
    h = @cdlg_h
    return true if @file_selector_open && rect_covers?(@fsel_x, @fsel_y, @fsel_w, @fsel_h, x, y, w, h)
    return true if @file_manager_open && rect_covers?(@fmgr_x, @fmgr_y, fmgr_w, fmgr_h, x, y, w, h)
    @launcher_open && rect_covers?(@launcher_x, @launcher_y, @lnc_w, @lnc_h, x, y, w, h)
  end

  # A panel the desktop draws with rounded corners (draw_panel_frame), as
  # three regions: the CORNER_R rows at the top and at the bottom compare
  # against the colour key, so the wallpaper shows outside the arcs, and
  # the middle is copied as it is. Per-pixel work on 2 * CORNER_R rows only.
  def round_panel_regions(regions, x, y, w, h)
    c = FmrbApp::CORNER_R
    regions << { dst_x: x, dst_y: y, w: w, h: c, transparent: true }
    regions << { dst_x: x, dst_y: y + c, w: w, h: h - 2 * c, transparent: false }
    regions << { dst_x: x, dst_y: y + h - c, w: w, h: c, transparent: true }
    nil
  end

  # A desktop panel (the launcher, the file selector, the file manager, the
  # settings dialogs, a notice) framed the way an app's window is
  # (fmrb-app.rb _build_frame_block): a title bar with rounded top corners
  # (none when title_h is 0), the rounded border over it, and the five pixels
  # outside each r=4 arc put back to the colour key (the corner clear block).
  #
  # A corner that lies on another open panel keeps what that panel drew
  # there: keyed, it would be copied as it is by that panel's opaque region
  # and show as a dark dot. Panels are drawn bottom first (draw_foreground),
  # so the pixel is already the lower panel's.
  def draw_panel_frame(x, y, w, h, title_h, bg, title_bg)
    c = FmrbApp::CORNER_R
    g = @gfx
    # Rounded, so that a corner on another panel keeps what is under it.
    g.fill_round_rect(x, y, w, h, c, bg)
    if title_h > 0
      g.fill_round_rect(x, y, w, title_h, c, title_bg)
      g.fill_rect(x, y + c, w, title_h - c, title_bg)
    end
    g.draw_round_rect(x, y, w, h, c, FmrbConst::THEME_BORDER)
    t = FmrbApp::TRANSPARENT_COLOR
    r = x + w - 1
    b = y + h - 1
    unless point_on_other_panel?(x, y, x, y)
      g.draw_line(x,     y,     x + 2, y,     t)
      g.draw_line(x,     y + 1, x,     y + 2, t)
    end
    unless point_on_other_panel?(r, y, x, y)
      g.draw_line(r - 2, y,     r,     y,     t)
      g.draw_line(r,     y + 1, r,     y + 2, t)
    end
    unless point_on_other_panel?(x, b, x, y)
      g.draw_line(x,     b - 2, x,     b,     t)
      g.draw_line(x + 1, b,     x + 2, b,     t)
    end
    unless point_on_other_panel?(r, b, x, y)
      g.draw_line(r,     b - 2, r,     b,     t)
      g.draw_line(r - 2, b,     r - 1, b,     t)
    end
    nil
  end

  # Whether draw_panel_frame rounds the corners (the keys desktop's panels
  # are square). A scrollbar that would run down to the bottom border stops
  # above the rows of the bottom-right arc then, as the launcher's does.
  def panel_round?
    true
  end

  # Is (px, py) on an open panel other than the one at (sx, sy)? Only the
  # panels that can sit under another one are asked (the menus and the
  # dialogs the desktop draws itself); the order does not matter, since a
  # panel drawn later covers the corner anyway.
  def point_on_other_panel?(px, py, sx, sy)
    if @dropdown_open
      return true if panel_has_point?(dropdown_x, DROPDOWN_Y, DROPDOWN_W, dropdown_h,
                                      px, py, sx, sy)
    end
    if @launcher_open
      return true if panel_has_point?(@launcher_x, @launcher_y, @lnc_w, @lnc_h,
                                      px, py, sx, sy)
    end
    if @file_selector_open
      return true if panel_has_point?(@fsel_x, @fsel_y, @fsel_w, @fsel_h,
                                      px, py, sx, sy)
    end
    if @file_manager_open
      return true if panel_has_point?(@fmgr_x, @fmgr_y, fmgr_w,
                                      fmgr_h, px, py, sx, sy)
    end
    if @cdlg_open
      return true if panel_has_point?(@cdlg_x, @cdlg_y, ConfirmDialogMixin::CDLG_W,
                                      @cdlg_h, px, py, sx, sy)
    end
    if @clk_open
      return true if panel_has_point?(@clk_x, @clk_y, ClockSettingMixin::CLK_W,
                                      ClockSettingMixin::CLK_H, px, py, sx, sy)
    end
    if @cfg_open
      return true if panel_has_point?(@cfg_x, @cfg_y, ConfigDialogMixin::CFG_W, @cfg_h,
                                      px, py, sx, sy)
    end
    if @str_open
      return true if panel_has_point?(@str_x, @str_y, StorageDialogMixin::STR_W,
                                      StorageDialogMixin::STR_H, px, py, sx, sy)
    end
    if @net_open
      return true if panel_has_point?(@net_x, @net_y, NetworkDialogMixin::NET_W,
                                      @net_h, px, py, sx, sy)
    end
    if @error_dlg_open
      return true if panel_has_point?(@error_dlg_x, @error_dlg_y, @error_dlg_w,
                                      @error_dlg_h, px, py, sx, sy)
    end
    if @about_open
      return true if panel_has_point?(@about_x, @about_y, AboutDialogMixin::ABOUT_W, @about_h,
                                      px, py, sx, sy)
    end
    if @skey_open
      return true if panel_has_point?(@skey_x, @skey_y, ShortcutsDialogMixin::SKEY_W, @skey_h,
                                      px, py, sx, sy)
    end
    false
  end

  # The panel at (x, y, w, h) holds (px, py) and is not the one at (sx, sy).
  def panel_has_point?(x, y, w, h, px, py, sx, sy)
    return false if x == sx && y == sy
    px >= x && py >= y && px < x + w && py < y + h
  end

  # FmrbUI's bg_painter: paint the ground where a widget used to be.
  #
  # This canvas is the foreground one. What is "behind" a widget is almost
  # always nothing at all: the pixel is left as the colour key and the
  # compositor shows the wallpaper from the canvas below. Filling such a hole
  # with the window background is what put white rectangles on the wallpaper.
  #
  # The exception is a widget that goes away while its panel stays open -- a
  # scrollbar that stopped being needed, the file selector's Save field in
  # open mode, the storage dialog swapping Yes/No for Close. There the ground
  # is the panel, and the key would punch a hole through it.
  #
  # Called from FmrbUI#flush, so: no allocation, no present, integer
  # comparisons only. The static dialogs (about, shortcuts, error) are
  # not listed because none of their widgets is ever hidden while they are
  # open; add one here if that changes.
  def paint_bg_rect(gfx, x, y, w, h)
    c = FmrbApp::TRANSPARENT_COLOR
    if launcher_title_hole?(x, y, w, h)
      # The launcher's Reload button lives in its title bar and hides when the
      # launcher closes; the ground there is the title bar, not the panel.
      c = LauncherMixin::LAUNCHER_TITLE_BG
    elsif hole_inside_open_panel?(x, y, w, h)
      c = PANEL_BG
    end
    gfx.fill_rect(x, y, w, h, c)
    nil
  end

  def launcher_title_hole?(x, y, w, h)
    return false unless @launcher_open
    rect_covers?(@launcher_x, @launcher_y, @lnc_w,
                 LauncherMixin::LAUNCHER_TITLE_H, x, y, w, h)
  end

  def hole_inside_open_panel?(x, y, w, h)
    if @launcher_open
      return true if rect_covers?(@launcher_x, @launcher_y,
                                  @lnc_w,
                                  @lnc_h, x, y, w, h)
    end
    if @file_selector_open
      return true if rect_covers?(@fsel_x, @fsel_y, @fsel_w, @fsel_h, x, y, w, h)
    end
    if @file_manager_open
      return true if rect_covers?(@fmgr_x, @fmgr_y,
                                  fmgr_w,
                                  fmgr_h, x, y, w, h)
    end
    if @cdlg_open
      return true if rect_covers?(@cdlg_x, @cdlg_y,
                                  ConfirmDialogMixin::CDLG_W,
                                  @cdlg_h, x, y, w, h)
    end
    if @clk_open
      return true if rect_covers?(@clk_x, @clk_y,
                                  ClockSettingMixin::CLK_W,
                                  ClockSettingMixin::CLK_H, x, y, w, h)
    end
    if @cfg_open
      return true if rect_covers?(@cfg_x, @cfg_y,
                                  ConfigDialogMixin::CFG_W,
                                  @cfg_h, x, y, w, h)
    end
    if @str_open
      return true if rect_covers?(@str_x, @str_y,
                                  StorageDialogMixin::STR_W,
                                  StorageDialogMixin::STR_H, x, y, w, h)
    end
    if @net_open
      return true if rect_covers?(@net_x, @net_y,
                                  NetworkDialogMixin::NET_W,
                                  @net_h, x, y, w, h)
    end
    false
  end

  # Is the second rectangle wholly inside the first?
  def rect_covers?(px, py, pw, ph, x, y, w, h)
    x >= px && y >= py && x + w <= px + pw && y + h <= py + ph
  end
end
