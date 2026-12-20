# Launcher: opening and closing, the Reload rescan (sliced over on_update),
# mouse hit testing and keyboard navigation.
# A part of LauncherMixin (launcher.rb has the constants and the list of
# parts); it reopens the module, which is read after launcher.rb.

module LauncherMixin
  # ---- Launcher state ----

  def open_launcher
    @launcher_open = true
    # Every opening starts on All; the last tab is not remembered.
    if @lnc_tab != LNC_TAB_ALL
      @lnc_tab = LNC_TAB_ALL
      @lnc_tab_off = 0
      destroy_icon_instances_only
      lnc_rebuild_view
    end
    # Start with the first icon selected so arrow keys + Enter work
    # immediately; mouse clicks still toggle selection as before.
    @launcher_selected = lnc_count == 0 ? -1 : 0
    @launcher_scroll = 0
    @last_click_time = 0
    @last_click_idx = -1
    @lnc_ctx_open = false

    # Notify kernel: overlay covers launcher area
    notify_overlay_state(true, @launcher_x, @launcher_y, @lnc_w, @lnc_h)
    update_composite_regions
    draw_foreground
    if @launcher_stale
      @launcher_stale = false
      launcher_request_rescan
    end
  end

  # Right click: the icon menu for the icon under the pointer (selecting it),
  # or for the launcher itself on empty space. Not on the title bar or the
  # tab row.
  def handle_launcher_right_click(x, y)
    return nil if y < @launcher_y + LAUNCHER_TOP_H
    # A second right click moves the menu: take the old one down first, which
    # repaints its area and brings back the sprites it hid.
    lnc_close_menu if @lnc_ctx_open
    content_y = @launcher_y + LAUNCHER_TOP_H + LAUNCHER_ICON_PAD_Y
    idx = find_icon_at(x, y, content_y)
    prev = @launcher_selected
    if idx != prev
      redraw_launcher_icon(prev, LAUNCHER_ICON_BG) if prev >= 0
      @launcher_selected = idx
      redraw_launcher_icon(idx, LAUNCHER_ICON_SEL) if idx >= 0
    end
    # A fresh click after the menu is not the second half of a double click.
    @last_click_idx = -1
    # Below the clicked icon's picture, not across it: the picture is a
    # sprite above the canvas, so a menu opened at the pointer over its lower
    # part had to hide the whole icon that was just clicked.
    y = lnc_below_icon_sprite(idx, y) if idx >= 0
    lnc_open_menu(idx, x, y)
  end

  # The first y at or below y that clears the sprite of icon idx.
  def lnc_below_icon_sprite(idx, y)
    start_idx = @launcher_scroll * @lnc_cols
    return y if idx < start_idx
    vrow = (idx - start_idx) / @lnc_cols
    icon_y = @launcher_y + LAUNCHER_TOP_H + LAUNCHER_ICON_PAD_Y +
             vrow * (LAUNCHER_ICON_H + LAUNCHER_ICON_PAD_Y)
    bottom = icon_y + (LAUNCHER_ICON_H - 18 - ICON_SPRITE_H) / 2 + ICON_SPRITE_H
    y < bottom ? bottom : y
  end

  # Reload (the title bar button, F5, or the menu) rescans the app
  # directories so newly added/removed apps (e.g. via `create_app` or BLE
  # upload) appear without rebooting.
  # The rescan does not run here. It walks /app, opens and parses every
  # .app.toml and rebuilds the icon sprites -- 7.8 s on a board -- and doing
  # that inside the input handler means the desktop stops draining its
  # message queue for the whole of it (measured: msg_send TIMEOUT with
  # waiting=64), on top of the event-dispatch frames, with a second
  # second request able to re-enter the whole thing. Mark it and let on_update
  # pick it up, which is the shallowest point in the loop and cannot nest.
  # An app was added or removed in /app by another app (the transfer app's
  # install, name the app's), or files were sent over WiFi (devctl's
  # /app/rescan after a sync, name "remote sync"): rescanned now when the
  # launcher is open, else when it opens next (the rescan paints its title
  # bar).
  def launcher_apps_changed(name)
    if @launcher_open && !@lnc_linux
      Log.info("Launcher: /app changed (#{name}); rescanning")
      launcher_request_rescan
    else
      Log.info("Launcher: /app changed (#{name}); rescanning when the launcher opens")
      @launcher_stale = true
    end
    nil
  end

  def launcher_request_rescan
    return nil if @rescan_pending || @rescanning
    @rescan_pending = true
    draw_launcher_status("Rescanning...")
    nil
  end

  # Show immediate visual feedback in the title bar so the user knows the
  # rescan was accepted. The actual work (filesystem scan + sprite uploads)
  # may take 1-2 seconds before the new icons are visible. Only the left
  # part is painted: the Reload and close buttons stay where they are.
  def draw_launcher_status(text, color = FmrbGfx::YELLOW)
    x = @launcher_x
    y = @launcher_y
    @gfx.fill_rect(x + 1, y + 1, @lnc_w - LNC_RELOAD_INSET - LNC_CLOSE_HIT - 2,
                   LAUNCHER_TITLE_H - 1, LAUNCHER_TITLE_BG)
    @gfx.draw_text(x + 4, y + 3, text, color, LAUNCHER_TITLE_BG, mixed: true)
    @gfx.present
  end

  # Re-scan /app/ for apps and rebuild icon sprites if the app list changed.
  # This is the only path that walks the filesystem after the first boot:
  # scan_apps replays the index cache otherwise, so adding or removing an app
  # needs a rescan here. It rewrites the cache on the way out.
  #
  # The walk is SLICED: one category directory (/app/game, /app/tool, ...) per
  # tick_rescan call, with the desktop returning to its message loop in
  # between. In one piece it took 1.61 s for 39 apps on a NARYA v4 (41 ms an
  # app: every .app.toml is opened and parsed over hw_proxy), and this task
  # runs at priority 8 pinned to core 1 -- so for that whole stretch nothing
  # below it on that core ran at all. The cursor stopped, WiFi work queued up,
  # and the message queue filled (msg_send TIMEOUT, waiting=64). Sliced, each
  # piece is one category (~160 ms) and the machine keeps running through it.
  def rescan_start
    @rescanning = true
    Log.info("Launcher: rescan start, pool #{::FmrbApp.pool_usage}%")
    @rescan_mark = ::FmrbApp.pool_used
    @rescan_prev = @launcher_apps.map { |a| a[:app] }
    @launcher_apps = builtin_apps
    @rescan_builtin = @launcher_apps.size
    @rescan_cats = scan_categories("/app")
    @rescan_i = 0
  end

  # One slice. Returns true while there is more to do.
  def rescan_step
    cats = @rescan_cats
    return false unless cats
    i = @rescan_i
    if i < cats.size
      draw_launcher_status("Scanning #{i + 1}/#{cats.size}...")
      scan_category("/app", cats[i])
      @rescan_i = i + 1
      return true
    end
    if i == cats.size
      # One more slice: the store's apps on the SD card (launcher_scan.rb)
      scan_sd_apps
      @rescan_i = i + 1
      return true
    end
    rescan_finish
    false
  end

  def rescan_finish
    settle_scanned_apps(@rescan_builtin)
    Log.info("Launcher: #{@launcher_apps.size} apps found")

    new_handles = @launcher_apps.map { |a| a[:app] }
    if @rescan_prev != new_handles
      # App list changed: existing instance indexes may no longer match the
      # new @launcher_apps order, so rebuild instances. The SpriteImage cache
      # (icon bitmaps already uploaded to WROVER) is kept intact.
      destroy_icon_instances_only
      Log.info("Launcher: rescan rebuilt instances (#{@rescan_prev.size} -> #{new_handles.size})")
    else
      Log.info("Launcher: rescan no change (#{new_handles.size} apps)")
    end
    ensure_icon_sprites

    # Reset selection/scroll because indexes may have shifted.
    @launcher_selected = -1
    @launcher_scroll = 0
    @rescan_cats = nil
    @rescan_prev = nil
    # A desktop icon whose app was not there before may be now.
    refresh_desktop_icons_after_rescan
    draw_foreground
    @rescanning = false

    # Paired with the figure at rescan_start. The walk is the biggest
    # allocation burst the desktop ever makes, so these two numbers are the
    # cheapest warning that the pool is filling up again: when the desktop
    # ran on 800 KB it went from 67% to 77% here and the collector then
    # thrashed for 8.8 s (fmrb_mem_config.h, FMRB_MEM_POOL_SIZE_SYSTEM_APP).
    grew = (::FmrbApp.pool_used - (@rescan_mark || 0)) / 1024
    Log.info("Launcher: rescan done, pool #{::FmrbApp.pool_usage}% (+#{grew}KB)")
  end

  # Called from on_update. Nothing else runs the scan.
  def tick_rescan
    if @rescan_pending && @lnc_linux
      # Reload in the Linux list: the native side reads the entries again.
      @rescan_pending = false
      linux_load(LNX_MODE_RESCAN)
      return true
    end
    return true if tick_linux_wait
    if @rescan_pending
      @rescan_pending = false
      rescan_start
      return true
    end
    return false unless @rescanning
    rescan_step
    true
  end

  def close_launcher
    return unless @launcher_open
    @launcher_open = false
    @launcher_selected = -1
    @lnc_ctx_open = false
    # Hidden before the repaint, like every other overlay's widgets.
    @ui.set_visible(:lnc_sb, false)
    @ui.flush
    hide_all_icon_sprites
    linux_leave
    notify_overlay_state(false, 0, 0, 0, 0)
    update_composite_regions
    draw_foreground
  end

  # ---- Launcher hit testing ----

  def hit_launcher?(x, y)
    x >= @launcher_x && x < @launcher_x + @lnc_w &&
      y >= @launcher_y && y < @launcher_y + @lnc_h
  end

  def handle_launcher_click(x, y)
    # The menu takes the first click: on an item it acts, anywhere else it
    # only goes away.
    if @lnc_ctx_open
      if hit_launcher_menu?(x, y)
        handle_launcher_menu_click(x, y)
      else
        lnc_close_menu
      end
      return nil
    end

    # Close button hit square, around the circle draw_launcher_frame draws.
    ccx = @launcher_x + @lnc_w - LNC_CLOSE_INSET
    ccy = @launcher_y + LAUNCHER_TITLE_H / 2
    if x >= ccx - LNC_CLOSE_HIT && x <= ccx + LNC_CLOSE_HIT &&
       y >= ccy - LNC_CLOSE_HIT && y <= ccy + LNC_CLOSE_HIT
      close_launcher
      return nil
    end
    if hit_launcher_reload?(x, y)
      launcher_request_rescan
      return nil
    end

    tab = lnc_tab_at(x, y)
    if tab == LNC_HIT_PREV || tab == LNC_HIT_NEXT
      lnc_step_tab(tab == LNC_HIT_PREV ? -1 : 1)
      return nil
    end
    if tab >= 0
      lnc_select_tab(tab)
      return nil
    end

    # Icon hit test
    content_y = @launcher_y + LAUNCHER_TOP_H + LAUNCHER_ICON_PAD_Y
    icon_idx = find_icon_at(x, y, content_y)

    if icon_idx >= 0 && icon_idx < lnc_count
      # Double-click detection
      now = click_ms
      if icon_idx == @last_click_idx && (now - @last_click_time) < DesktopCommonMixin::DOUBLE_CLICK_MS
        # Double click - launch app
        launcher_activate(lnc_at(icon_idx)[:app])
      else
        # Single click - partial redraw for selection change
        prev = @launcher_selected
        redraw_launcher_icon(prev, LAUNCHER_ICON_BG) if prev >= 0
        if icon_idx == prev
          @launcher_selected = -1
        else
          @launcher_selected = icon_idx
          redraw_launcher_icon(icon_idx, LAUNCHER_ICON_SEL)
        end
        @last_click_idx = icon_idx
        @last_click_time = now
        @gfx.present
      end
    else
      if @launcher_selected >= 0
        redraw_launcher_icon(@launcher_selected, LAUNCHER_ICON_BG)
        @launcher_selected = -1
        @gfx.present
      end
    end
    nil  # spawn_app branch is void-typed (Spinel) -> pin a concrete return
  end

  def find_icon_at(x, y, content_y)
    start_idx = @launcher_scroll * @lnc_cols
    vis_rows = launcher_visible_rows

    vrow = 0
    while vrow < vis_rows
      col = 0
      while col < @lnc_cols
        i = start_idx + vrow * @lnc_cols + col
        return -1 if i >= lnc_count

        icon_x = @launcher_x + LAUNCHER_ICON_PAD_X + col * (LAUNCHER_ICON_W + LAUNCHER_ICON_PAD_X)
        icon_y = content_y + vrow * (LAUNCHER_ICON_H + LAUNCHER_ICON_PAD_Y)

        if x >= icon_x && x < icon_x + LAUNCHER_ICON_W &&
           y >= icon_y && y < icon_y + LAUNCHER_ICON_H
          return i
        end
        col += 1
      end
      vrow += 1
    end
    -1
  end

  # ---- Keyboard navigation ----
  #
  # Arrow keys move the selection through the grid (scrolling when it
  # crosses the visible range), Enter launches. Faster than positioning
  # the trackpad cursor and double-tapping, which is the reason it exists.
  # Tab, D, F5 and Esc are read from the scancode (the HID usage ID on the
  # device and the SDL scancode in the simulator, the same numbers), D from
  # the character.

  # Returns true when the key was consumed (desktop's on_event stops there).
  def handle_launcher_key(keycode, character, scancode)
    if @lnc_ctx_open
      # As in the file manager: the first key takes the menu down, and only
      # Esc and Tab are spent doing that -- the rest act as usual.
      lnc_close_menu
      return true if scancode == FmrbConst::KEY_ESC || scancode == FmrbConst::KEY_TAB
    end
    if scancode == FmrbConst::KEY_ESC
      close_launcher
      return true
    end
    if scancode == FmrbConst::KEY_F5
      launcher_request_rescan
      return true
    end
    if scancode == FmrbConst::KEY_TAB
      launcher_open_menu_for_selection
      return true
    end
    if character == 100 || character == 68          # d / D
      launcher_toggle_desktop(@launcher_selected)
      return true
    end
    if scancode == FmrbConst::KEY_DELETE
      launcher_delete_ask(@launcher_selected)
      return true
    end
    # The tabs: PageUp / PageDown step through them, 1 to 9 pick the first
    # to ninth shown.
    if scancode == FmrbConst::KEY_PGUP || scancode == FmrbConst::KEY_PGDN
      lnc_step_tab(scancode == FmrbConst::KEY_PGUP ? -1 : 1)
      return true
    end
    if character >= LNC_TAB_KEY_1 && character < LNC_TAB_KEY_1 + LNC_TAB_COUNT
      lnc_nth_tab(character - LNC_TAB_KEY_1)
      return true
    end
    case keycode
    when FmrbConst::KEY_UP    then launcher_move_selection(-@lnc_cols)
    when FmrbConst::KEY_DOWN  then launcher_move_selection(@lnc_cols)
    when FmrbConst::KEY_LEFT  then launcher_move_selection(-1)
    when FmrbConst::KEY_RIGHT then launcher_move_selection(1)
    else
      if character == 10 || character == 13
        launcher_launch_selected
      else
        return false
      end
    end
    true
  end

  def launcher_move_selection(delta)
    size = lnc_count
    return if size == 0
    idx = @launcher_selected < 0 ? 0 : @launcher_selected + delta
    idx = 0 if idx < 0
    idx = size - 1 if idx >= size
    return if idx == @launcher_selected

    prev = @launcher_selected
    @launcher_selected = idx
    row = idx / @lnc_cols
    vis = launcher_visible_rows
    if row < @launcher_scroll || row >= @launcher_scroll + vis
      # Selection left the visible range: scroll to it and repaint the grid
      @launcher_scroll = row < @launcher_scroll ? row : row - vis + 1
      redraw_launcher_only
    else
      # In-range move: repaint just the two affected cells
      redraw_launcher_icon(prev, LAUNCHER_ICON_BG) if prev >= 0
      redraw_launcher_icon(idx, LAUNCHER_ICON_SEL)
      @gfx.present
    end
  end

  # Tab: the menu a right click would open, anchored under the selected icon
  # (or at the top left of the icon area for the launcher itself) rather than
  # at the pointer, which is wherever the mouse was last left.
  def launcher_open_menu_for_selection
    sel = @launcher_selected
    sel = -1 if sel >= lnc_count
    x = @launcher_x + LAUNCHER_ICON_PAD_X
    y = @launcher_y + LAUNCHER_TOP_H + LAUNCHER_ICON_PAD_Y
    start_idx = @launcher_scroll * @lnc_cols
    if sel >= start_idx
      col = (sel - start_idx) % @lnc_cols
      vrow = (sel - start_idx) / @lnc_cols
      x += col * (LAUNCHER_ICON_W + LAUNCHER_ICON_PAD_X)
      y += vrow * (LAUNCHER_ICON_H + LAUNCHER_ICON_PAD_Y) + LAUNCHER_ICON_H
    end
    lnc_open_menu(sel, x, y)
  end

  def launcher_launch_selected
    return if @launcher_selected < 0 || @launcher_selected >= lnc_count
    launcher_activate(lnc_at(@launcher_selected)[:app])
  end

  # Scrolling takes the menu down (its target may scroll away); the repaint
  # shows every visible sprite again.
  def launcher_scroll_up
    if @launcher_scroll > 0
      @lnc_ctx_open = false
      @launcher_scroll -= 1
      redraw_launcher_only
    end
  end

  def launcher_scroll_down
    max_scroll = launcher_total_rows - launcher_visible_rows
    if max_scroll > 0 && @launcher_scroll < max_scroll
      @lnc_ctx_open = false
      @launcher_scroll += 1
      redraw_launcher_only
    end
  end
end
