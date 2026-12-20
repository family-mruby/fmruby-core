# Launcher: the icon menu (right click / Tab) and deleting an app the App
# Store installed, plus putting an entry on the desktop or taking it off.
# A part of LauncherMixin (launcher.rb has the constants and the list of
# parts); it reopens the module, which is read after launcher.rb.

module LauncherMixin
  # ---- Icon menu (right click / Tab) ----
  #
  # One item for an app: put it on the desktop or take it off. Opened on
  # empty space (target -1) it acts on the launcher's own desktop icon and
  # also offers Reload. Drawn on the launcher's canvas, inside the launcher's
  # rectangle (that is the overlay region the kernel composites), so the icon
  # sprites under it -- composited above the canvas -- are hidden while it is
  # up and shown again by the repaint that takes it down.

  def lnc_ctx_items
    # The Linux list has no desktop icons to add: Reload only.
    return [LNC_ITEM_RELOAD] if @lnc_linux
    return [LNC_ITEM_DESK, LNC_ITEM_RELOAD] if @lnc_ctx_target < 0
    # An app the App Store put in /app/usr/<id>/ (or on the SD card) can be
    # deleted from here; the apps that came with the firmware cannot. One in
    # /app/usr whose id is on the card too also offers the card's copy, which
    # it hides.
    return [LNC_ITEM_DESK, LNC_ITEM_DELETE, LNC_ITEM_DELETE_SD] if @lnc_ctx_sd
    return [LNC_ITEM_DESK, LNC_ITEM_DELETE] if lnc_store_app_dir(lnc_target_path(@lnc_ctx_target).to_s)
    [LNC_ITEM_DESK]
  end

  # The SD card's directory of the same id as path's /app/usr/<id>, when the
  # card has one ("" otherwise): the copy the one in /app/usr hides.
  def lnc_sd_twin_dir(path)
    return S_EMPTY unless path.start_with?(LNC_USR_ROOT)
    dir = lnc_store_dir_of(path)
    return S_EMPTY if dir.empty?
    sd = LNC_SD_USR_ROOT + lnc_store_app_id(dir)
    File.directory?(sd) ? sd : S_EMPTY
  end

  # The directory of an app the App Store installed (/app/usr/<id>, or
  # /mnt/sd/app/usr/<id> on the SD card), or nil for any other entry.
  def lnc_store_app_dir(path)
    dir = lnc_store_dir_of(path)
    return nil if dir.empty?
    dir
  end

  # The same, "" for any other entry (one type, a String, for Spinel)
  def lnc_store_dir_of(path)
    from = 0
    from = LNC_USR_ROOT.length if path.start_with?(LNC_USR_ROOT)
    from = LNC_SD_USR_ROOT.length if path.start_with?(LNC_SD_USR_ROOT)
    return S_EMPTY if from == 0
    slash = path.index(S_SLASH, from)
    return S_EMPTY unless slash && slash > from
    path[0, slash].to_s
  end

  # The id of an app's directory (lnc_store_app_dir): its last part
  def lnc_store_app_id(dir)
    k = dir.rindex(S_SLASH)
    return dir unless k
    dir[k + 1, dir.length - k - 1].to_s
  end

  # The desktop entry the menu (or the D key) acts on.
  def lnc_target_path(target)
    if target >= 0 && target < lnc_count
      lnc_at(target)[:app]
    else
      DesktopIconsMixin::DICON_LAUNCHER
    end
  end

  def lnc_ctx_label(item)
    return FmrbI18n.t(:lnc_reload) if item == LNC_ITEM_RELOAD
    return FmrbI18n.t(:lnc_delete) if item == LNC_ITEM_DELETE
    return FmrbI18n.t(:lnc_delete_sd) if item == LNC_ITEM_DELETE_SD
    on = desktop_icon_listed?(lnc_target_path(@lnc_ctx_target))
    if @lnc_ctx_target < 0
      FmrbI18n.t(on ? :lnc_self_remove : :lnc_self_add)
    else
      FmrbI18n.t(on ? :desk_remove : :desk_add)
    end
  end

  # Open the menu for target (an app index, or -1 for the launcher itself)
  # with its top left at (x, y), pulled inside the icon area.
  def lnc_open_menu(target, x, y)
    @lnc_ctx_target = target
    # Looked at once here, not on every repaint of the menu
    @lnc_ctx_sd = !@lnc_linux && target >= 0 && !lnc_sd_twin_dir(lnc_target_path(target).to_s).empty?
    h = LNC_CTX_ITEM_H * lnc_ctx_items.size + 2
    min_x = @launcher_x + 1
    max_x = @launcher_x + @lnc_w - LNC_SB_W - 1 - LNC_CTX_W
    min_y = @launcher_y + LAUNCHER_TOP_H
    max_y = @launcher_y + @lnc_h - 1 - h
    x = max_x if x > max_x
    x = min_x if x < min_x
    y = max_y if y > max_y
    y = min_y if y < min_y
    @lnc_ctx_x = x
    @lnc_ctx_y = y
    @lnc_ctx_open = true
    draw_launcher_menu
    @gfx.present
    nil
  end

  # Taking the menu down repaints the icon area, which also brings back the
  # sprites the menu hid.
  def lnc_close_menu
    @lnc_ctx_open = false
    redraw_launcher_only
    nil
  end

  def draw_launcher_menu
    return nil unless @lnc_ctx_open
    items = lnc_ctx_items
    cx = @lnc_ctx_x
    cy = @lnc_ctx_y
    ch = LNC_CTX_ITEM_H * items.size + 2
    lnc_hide_sprites_under(cx, cy, LNC_CTX_W, ch)
    @gfx.fill_rect(cx, cy, LNC_CTX_W, ch, LAUNCHER_BG)
    @gfx.draw_rect(cx, cy, LNC_CTX_W, ch, FmrbConst::THEME_BORDER)
    i = 0
    while i < items.size
      item = items[i]
      iy = cy + 1 + i * LNC_CTX_ITEM_H
      @gfx.draw_text_mixed(cx + 6, iy + 3, lnc_ctx_label(item), LAUNCHER_TEXT)
      key = LNC_KEY_DESK
      key = LNC_KEY_RELOAD if item == LNC_ITEM_RELOAD
      key = LNC_KEY_DELETE if item == LNC_ITEM_DELETE
      key = S_EMPTY if item == LNC_ITEM_DELETE_SD
      # Right-aligned, at 6 pixels per character (the system font's advance).
      @gfx.draw_text(cx + LNC_CTX_W - 4 - key.length * 6, iy + 3, key,
                     LNC_CTX_KEY_COLOR, LAUNCHER_BG)
      i += 1
    end
    nil
  end

  # Hide the visible icon sprites that overlap the rectangle.
  def lnc_hide_sprites_under(rx, ry, rw, rh)
    return nil unless @icon_sprite_instances
    start_idx = @launcher_scroll * @lnc_cols
    vis_end = start_idx + launcher_visible_rows * @lnc_cols
    content_y = @launcher_y + LAUNCHER_TOP_H + LAUNCHER_ICON_PAD_Y
    i = start_idx
    while i < vis_end && i < @icon_sprite_instances.length
      inst = @icon_sprite_instances[i]
      if inst
        col = (i - start_idx) % @lnc_cols
        vrow = (i - start_idx) / @lnc_cols
        bx = @launcher_x + LAUNCHER_ICON_PAD_X + col * (LAUNCHER_ICON_W + LAUNCHER_ICON_PAD_X) +
             (LAUNCHER_ICON_W - ICON_SPRITE_W) / 2
        by = content_y + vrow * (LAUNCHER_ICON_H + LAUNCHER_ICON_PAD_Y) +
             (LAUNCHER_ICON_H - 18 - ICON_SPRITE_H) / 2
        if bx < rx + rw && bx + ICON_SPRITE_W > rx && by < ry + rh && by + ICON_SPRITE_H > ry
          inst.visible = false
        end
      end
      i += 1
    end
    nil
  end

  def hit_launcher_menu?(x, y)
    return false unless @lnc_ctx_open
    ch = LNC_CTX_ITEM_H * lnc_ctx_items.size + 2
    x >= @lnc_ctx_x && x < @lnc_ctx_x + LNC_CTX_W && y >= @lnc_ctx_y && y < @lnc_ctx_y + ch
  end

  def handle_launcher_menu_click(x, y)
    items = lnc_ctx_items
    idx = (y - @lnc_ctx_y - 1) / LNC_CTX_ITEM_H
    target = @lnc_ctx_target
    lnc_close_menu
    return nil if idx < 0 || idx >= items.size
    if items[idx] == LNC_ITEM_RELOAD
      launcher_request_rescan
    elsif items[idx] == LNC_ITEM_DELETE
      launcher_delete_ask(target)
    elsif items[idx] == LNC_ITEM_DELETE_SD
      launcher_delete_sd_ask(target)
    else
      launcher_toggle_desktop(target)
    end
    nil
  end

  # ---- Deleting an app from the App Store ----
  #
  # The menu's Delete (and the Delete key) on an app in /app/usr/<id>/ (or
  # the SD card's /mnt/sd/app/usr/<id>/) asks
  # once, on the desktop's confirm dialog, then does what the App Store's own
  # remove does (appstore.app.rb, remove_files_of): the app's directory goes,
  # every level of it, and so does the launcher's index, so a boot cannot
  # bring the app back. The rescan after it writes the index anew. When
  # installed apps need it (their .app.toml's app_requires), the question is
  # the store's own, on the same condition (FmrbAppDeps, app_deps.rb, which
  # the store shares); otherwise it is the File Manager's "Delete <name>?".
  def launcher_delete_ask(target)
    return nil if @lnc_linux || @rescanning || @rescan_pending
    return nil if target < 0 || target >= lnc_count
    a = lnc_at(target)
    dir = lnc_store_app_dir(a[:app].to_s)
    return nil unless dir
    @lnc_delete_dir = dir
    # The same id on the card: it shows once this one goes, and the apps
    # that need it still have it, so the question says that instead.
    unless lnc_sd_twin_dir(a[:app].to_s).empty?
      open_local_confirm_dialog(lnc_fill(FmrbI18n.t(:lnc_also_sd), a[:label].to_s), :lnc_delete)
      return nil
    end
    users = FmrbAppDeps.users_all(lnc_store_app_id(dir))
    if users.empty?
      open_local_confirm_dialog(fmgr_delete_question(a[:label].to_s), :lnc_delete)
    else
      lines = FmrbAppDeps.question_lines(a[:label].to_s, lnc_store_labels(users), FmrbI18n.lang == "ja")
      open_local_confirm_dialog(lines.join("\n"), :lnc_delete)
    end
    nil
  end

  # The menu's "Delete SD copy": the card's copy of an app in /app/usr,
  # which that one hides (doc/rack_server N12). Nothing loses an app it
  # needs, so the question names only the copy. The Yes is the same as
  # Delete's (launcher_delete_confirmed).
  def launcher_delete_sd_ask(target)
    return nil if @lnc_linux || @rescanning || @rescan_pending
    return nil if target < 0 || target >= lnc_count
    a = lnc_at(target)
    sd = lnc_sd_twin_dir(a[:app].to_s)
    return nil if sd.empty?
    @lnc_delete_dir = sd
    open_local_confirm_dialog(lnc_fill(FmrbI18n.t(:lnc_delete_sd_q), a[:label].to_s), :lnc_delete)
    nil
  end

  # t with its %s replaced by name
  def lnc_fill(t, name)
    at = t.index("%s")
    return t unless at
    t[0, at] + name + t[at + 2, t.length - at - 2]
  end

  # The launcher's names of the store apps ids, an id itself when the list
  # does not have it.
  def lnc_store_labels(ids)
    out = []
    apps = @launcher_apps
    i = 0
    while i < ids.size
      id = ids[i]
      label = ids[i]
      j = 0
      while j < apps.size
        dir = lnc_store_dir_of(apps[j][:app].to_s)
        if !dir.empty? && lnc_store_app_id(dir) == id
          label = apps[j][:label].to_s
          break
        end
        j += 1
      end
      out << label
      i += 1
    end
    out
  end

  def launcher_delete_cancelled
    @lnc_delete_dir = nil
    nil
  end

  def launcher_delete_confirmed
    dir = @lnc_delete_dir
    @lnc_delete_dir = nil
    return nil unless dir
    ok = lnc_remove_tree(dir)
    lnc_drop_cache
    if ok
      Log.info("Launcher: deleted #{dir}")
    else
      Log.warn("Launcher: could not delete all of #{dir}")
      open_error_dialog(FmrbI18n.t(:launcher), "Could not delete all of\n#{dir}.")
    end
    launcher_request_rescan
    nil
  end

  # A directory and everything in it, every level. false when something
  # could not be removed.
  def lnc_remove_tree(dir)
    names = read_dir_entries(dir)
    return false unless names
    ok = true
    i = 0
    n = names.size
    while i < n
      path = "#{dir}/#{names[i]}"
      i += 1
      if File.directory?(path)
        ok = false unless lnc_remove_tree(path)
      else
        File.delete(path)
      end
    end
    Dir.rmdir(dir)
    ok
  rescue => e
    Log.warn("Launcher: delete #{dir}: #{e.message}")
    false
  end

  def lnc_drop_cache
    File.delete(CACHE_PATH) if File.exist?(CACHE_PATH)
    nil
  rescue => e
    Log.warn("Launcher: could not drop the index: #{e.message}")
    nil
  end

  # Put the entry on the desktop or take it off. The desktop icons live on
  # the background canvas, so the launcher on top needs no repaint.
  def launcher_toggle_desktop(target)
    # The Linux entries are not desktop icons (L9b).
    path = lnc_target_path(target)
    toggle_desktop_icon(path) unless linux_entry?(path)
    nil
  end
end
