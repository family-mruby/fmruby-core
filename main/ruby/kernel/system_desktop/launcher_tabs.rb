# Launcher: the tab row under the title bar (All, the kinds of app, Store)
# and the list on screen that the tab picks from the scanned list.
# A part of LauncherMixin (launcher.rb has the constants and the list of
# parts); it reopens the module, which is read after launcher.rb.

module LauncherMixin
  # ---- Tabs (doc/archive/launcher_curation L2, doc/archive/launcher_tabs) ----
  #
  # A row under the title bar: All, then the kinds of app, then what came
  # from the App Store. An app's kind is the app_category of its .app.toml
  # (the names the App Store's list uses), worked out when /app is walked
  # and kept in the entry and the index as the tab's number (:tab). An app
  # without one (one a user wrote, an old one) goes by the directory it is
  # in (lnc_tab_of_path), and the built-ins by their name: Shell and Editor
  # under Develop, Linux under Tools. An app the store installed (/app/usr,
  # or the SD card's /mnt/sd/app/usr) is under its kind and under Store as
  # well. A tab with no app in it is
  # not shown (@lnc_tab_mask).
  #
  # The list the scan made (@launcher_apps) is left as it is: a tab only
  # picks from it into @lnc_view, the list on screen, so a switch reads
  # nothing from the filesystem and makes no new icon pictures (they are
  # cached by file). Every view but the Linux one ends with "+ Store", which
  # opens the App Store.
  #
  # The row does not hold all nine tabs on a narrow launcher (300 px on a
  # Retro screen), so it has a < and a > button at its ends and shows the
  # tabs from @lnc_tab_off on, moved along so that the one chosen is in
  # view. The buttons go to the tab before / after (round, like PageUp /
  # PageDown) and are drawn faint when no tab is hidden on their side.
  #
  # Keys: PageUp / PageDown go to the tab before / after (round), 1 to 9
  # straight to the first to ninth tab shown. The arrows, Tab and the rest
  # keep what they did.

  def lnc_tab_label(i)
    case i
    when LNC_TAB_DEV then FmrbI18n.t(:lnc_tab_dev)
    when LNC_TAB_TOOLS then FmrbI18n.t(:lnc_tab_tools)
    when LNC_TAB_GAMES then FmrbI18n.t(:lnc_tab_games)
    when LNC_TAB_MEDIA then FmrbI18n.t(:lnc_tab_media)
    when LNC_TAB_DEVICES then FmrbI18n.t(:lnc_tab_devices)
    when LNC_TAB_LANGS then FmrbI18n.t(:lnc_tab_langs)
    when LNC_TAB_DEMOS then FmrbI18n.t(:lnc_tab_demos)
    when LNC_TAB_STORE then FmrbI18n.t(:lnc_tab_store)
    else FmrbI18n.t(:lnc_tab_all)
    end
  end

  # The tab an app_category names, or -1 for one the launcher has no tab
  # for (it then goes by its directory). education is under Demos. Literals
  # rather than a table: a constant Array or Hash is kept in the desktop's
  # pool, a literal is not; this runs only while /app is walked.
  def lnc_tab_of_category(cat)
    return LNC_TAB_DEV if cat == "development"
    return LNC_TAB_TOOLS if cat == "tool"
    return LNC_TAB_GAMES if cat == "game"
    return LNC_TAB_MEDIA if cat == "media"
    return LNC_TAB_DEVICES if cat == "iot"
    return LNC_TAB_LANGS if cat == "language"
    return LNC_TAB_DEMOS if cat == "demo" || cat == "education"
    -1
  end

  # The tab of an app without a category, by where it is: the directories
  # the tabs stood for before app_category. One the user made, and
  # /app/usr (and the SD card's), are under All only. Not under /app: the
  # built-ins.
  def lnc_tab_of_path(path)
    return LNC_TAB_ALL if path.start_with?(LNC_SD_USR_ROOT)
    unless path.start_with?(S_APP_ROOT)
      return LNC_TAB_TOOLS if path.start_with?(LNX_PREFIX)
      return LNC_TAB_DEV
    end
    return LNC_TAB_GAMES if path.start_with?("/app/game/")
    return LNC_TAB_TOOLS if path.start_with?("/app/tool/")
    return LNC_TAB_DEMOS if path.start_with?("/app/demo/") ||
                            path.start_with?("/app/modern/") ||
                            path.start_with?("/app/retro/")
    return LNC_TAB_LANGS if path.start_with?("/app/basic/") ||
                            path.start_with?("/app/lua/") ||
                            path.start_with?("/app/python/") ||
                            path.start_with?("/app/c/") ||
                            path.start_with?("/app/rust/") ||
                            path.start_with?("/app/tinygo/") ||
                            path.start_with?("/app/zig/")
    LNC_TAB_ALL
  end

  # The kind tab of an entry: the number the scan kept (:tab), or for an
  # entry without one (the built-ins) its path.
  def lnc_tab_of(a)
    s = a[:tab].to_s
    return s.to_i unless s.empty?
    lnc_tab_of_path(a[:app].to_s)
  end

  def lnc_store_entry
    @lnc_store_entry ||= { label: FmrbI18n.t(:lnc_store_entry), app: LNC_STORE_APP,
                           icon_char: "S", icon_file: LNC_STORE_ICON }
  end

  # The list on screen, from the list the scan keeps and the tab. All is
  # that list itself (no copy: a copy of 60 entries is 2 KB of the desktop's
  # pool for as long as it runs); the other tabs are the few entries they
  # pick. The Linux list is shown as it is. "+ Store" is not in the array:
  # lnc_count and lnc_at add it after the last entry.
  #
  # Also where the tabs shown are worked out (@lnc_tab_mask, a bit for each
  # tab with an app in it): every change to the list comes through here. A
  # tab that has emptied falls back to All.
  def lnc_rebuild_view
    if @lnc_linux
      @lnc_view = @launcher_apps
      return nil
    end
    apps = @launcher_apps
    mask = 1 << LNC_TAB_ALL
    i = 0
    n = apps.size
    while i < n
      a = apps[i]
      i += 1
      mask |= 1 << lnc_tab_of(a)
      mask |= 1 << LNC_TAB_STORE if lnc_usr_app?(a[:app].to_s)
    end
    if mask != @lnc_tab_mask
      @lnc_tab_mask = mask
      @lnc_tab_edges = nil
    end
    @lnc_tab = LNC_TAB_ALL if (mask & (1 << @lnc_tab)) == 0
    if @lnc_tab == LNC_TAB_ALL
      @lnc_view = apps
      return nil
    end
    tab = @lnc_tab
    view = []
    i = 0
    while i < n
      a = apps[i]
      i += 1
      if tab == LNC_TAB_STORE
        view << a if lnc_usr_app?(a[:app].to_s)
      elsif lnc_tab_of(a) == tab
        view << a
      end
    end
    @lnc_view = view
    nil
  end

  # Whether path is an app the store installed, on the board or the SD card
  def lnc_usr_app?(path)
    path.start_with?(LNC_USR_ROOT) || path.start_with?(LNC_SD_USR_ROOT)
  end

  # The number of entries on screen, "+ Store" included.
  def lnc_count
    @lnc_linux ? @lnc_view.size : @lnc_view.size + 1
  end

  # Entry i on screen; the one after the list is "+ Store".
  def lnc_at(i)
    i < @lnc_view.size ? @lnc_view[i] : lnc_store_entry
  end

  # The letter drawn for an entry with no icon picture: its own, or the one
  # of its script's language (the scanned entries do not keep one, the
  # path has it).
  def lnc_icon_char(a)
    c = a[:icon_char].to_s
    return c unless c.empty?
    path = a[:app].to_s
    dot = path.rindex(S_DOT)
    return "?" unless dot
    (VM_ICONS[path[dot + 1, path.length - dot - 1].to_s] || "?").to_s
  end

  # Whether tab t is shown.
  def lnc_tab_shown?(t)
    (@lnc_tab_mask & (1 << t)) != 0
  end

  # The left edge of each tab in the row (as if it were all shown at once,
  # from 0) and, last, the right edge of the last one. A tab not shown is
  # 0 wide. Worked out again when the tabs shown change; the labels do not
  # change while the desktop runs (the language is read at boot).
  def lnc_tab_edges
    e = @lnc_tab_edges
    return e if e
    e = []
    x = 0
    i = 0
    while i < LNC_TAB_COUNT
      e << x
      x += FmrbI18n.text_width(lnc_tab_label(i)) + LNC_TAB_PAD if lnc_tab_shown?(i)
      i += 1
    end
    e << x
    @lnc_tab_edges = e
    e
  end

  # Move the row so that tab t is in view, keeping it starting at a tab's
  # left edge so no tab is shown cut.
  def lnc_reveal_tab(t)
    e = lnc_tab_edges
    off = @lnc_tab_off
    off = e[LNC_TAB_COUNT] if off > e[LNC_TAB_COUNT]
    off = e[t] if e[t] < off
    if e[t + 1] - off > @lnc_tabs_w
      i = 0
      while i < LNC_TAB_COUNT
        if e[i + 1] > e[i] && e[i] >= e[t + 1] - @lnc_tabs_w
          off = e[i]
          break
        end
        i += 1
      end
    end
    # No room wasted at the right end while there are tabs to the left.
    if off > 0 && e[LNC_TAB_COUNT] - off < @lnc_tabs_w
      i = 0
      while i < LNC_TAB_COUNT
        if e[i + 1] > e[i] && e[LNC_TAB_COUNT] - e[i] <= @lnc_tabs_w
          off = e[i] if e[i] < off
          break
        end
        i += 1
      end
    end
    @lnc_tab_off = off
    nil
  end

  def draw_launcher_tabs
    lx = @launcher_x
    y = @launcher_y + LAUNCHER_TITLE_H
    @gfx.fill_rect(lx + 1, y, @lnc_w - 2, LAUNCHER_TAB_H, LAUNCHER_BG)
    base = y + LAUNCHER_TAB_H - 1
    @gfx.fill_rect(lx + 1, base, @lnc_w - 2, 1, FmrbConst::THEME_BORDER)
    lnc_reveal_tab(@lnc_tab)
    edges = lnc_tab_edges
    off = @lnc_tab_off
    left = lx + LNC_TABS_X
    i = 0
    while i < LNC_TAB_COUNT
      x0 = edges[i] - off
      tw = edges[i + 1] - edges[i] - 2
      if tw > 0 && x0 >= 0 && x0 + tw <= @lnc_tabs_w
        tx = left + x0
        # The look of FmrbUI#tabs (FmrbUI.draw_tab_shape): the tab chosen is
        # taller, open to the list and has the dark ink, the others are
        # lower and faint. The row is 12 px, not the widget's 15: the others
        # are 1 px lower rather than 2, and every label stays at y + 3, so
        # there is a clear row between a label and the lines above and
        # below it.
        on = i == @lnc_tab && !@lnc_linux
        FmrbUI.draw_tab_shape(@gfx, tx, on ? y : y + 1, tw, base, on, LAUNCHER_BG)
        @gfx.draw_text_mixed(tx + LNC_TAB_PAD / 2 - 1, y + 3, lnc_tab_label(i),
                             on ? LAUNCHER_TEXT : FmrbConst::THEME_BORDER)
      end
      i += 1
    end
    # The buttons: faint where no tab is hidden on that side.
    cy = y + LAUNCHER_TAB_H / 2 - 1
    ax = lx + 2
    color = off > 0 ? LAUNCHER_TEXT : LNC_ARROW_FAINT
    @gfx.fill_triangle(ax + 3, cy, ax + 8, cy - 4, ax + 8, cy + 4, color)
    ax = lx + @lnc_w - 2 - LNC_ARROW_W
    color = edges[LNC_TAB_COUNT] - off > @lnc_tabs_w ? LAUNCHER_TEXT : LNC_ARROW_FAINT
    @gfx.fill_triangle(ax + 8, cy, ax + 3, cy - 4, ax + 3, cy + 4, color)
    nil
  end

  # What is under (x, y) in the tab row: a tab's number, LNC_HIT_PREV /
  # LNC_HIT_NEXT for the buttons, or -1.
  def lnc_tab_at(x, y)
    ty = @launcher_y + LAUNCHER_TITLE_H
    return -1 if y < ty || y >= ty + LAUNCHER_TAB_H
    rx = x - @launcher_x
    return LNC_HIT_PREV if rx < LNC_TABS_X
    return LNC_HIT_NEXT if rx >= LNC_TABS_X + @lnc_tabs_w
    edges = lnc_tab_edges
    vx = rx - LNC_TABS_X + @lnc_tab_off
    i = 0
    while i < LNC_TAB_COUNT
      return i if edges[i + 1] > edges[i] && vx >= edges[i] && vx < edges[i + 1]
      i += 1
    end
    -1
  end

  # The tab shown before (step -1) or after (+1) the one chosen, round.
  def lnc_step_tab(step)
    t = @lnc_tab
    n = 0
    while n < LNC_TAB_COUNT
      t += step
      t = 0 if t >= LNC_TAB_COUNT
      t = LNC_TAB_COUNT - 1 if t < 0
      break if lnc_tab_shown?(t)
      n += 1
    end
    lnc_select_tab(t)
  end

  # The k-th tab shown (from 0), for the number keys; nil past the last.
  def lnc_nth_tab(k)
    i = 0
    while i < LNC_TAB_COUNT
      if lnc_tab_shown?(i)
        return lnc_select_tab(i) if k == 0
        k -= 1
      end
      i += 1
    end
    nil
  end

  # Show tab t. From the Linux list it goes back to the Family mruby apps
  # first. Not while a rescan is filling the list: the view made from half
  # a list would outlive it.
  def lnc_select_tab(t)
    return nil if @rescanning || @rescan_pending
    return nil if t < 0 || t >= LNC_TAB_COUNT || !lnc_tab_shown?(t)
    return nil if t == @lnc_tab && !@lnc_linux
    @lnc_tab = t
    @lnc_ctx_open = false
    if @lnc_linux
      linux_leave
    else
      destroy_icon_instances_only
      lnc_rebuild_view
    end
    @launcher_selected = lnc_count == 0 ? -1 : 0
    @launcher_scroll = 0
    @last_click_idx = -1
    draw_foreground
    nil
  end
end
