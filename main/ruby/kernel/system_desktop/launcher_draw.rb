# Launcher: the window's size, frame, title bar and scrollbar, the icon
# sprites and the icon cells with their names.
# A part of LauncherMixin (launcher.rb has the constants and the list of
# parts); it reopens the module, which is read after launcher.rb.

module LauncherMixin
  # ---- Icon sprite lifecycle ----
  #
  # Icon artwork is shipped as a PNG next to its .icon source (see
  # tools/gen_icon_png.rb, "rake icons"). The launcher used to parse the .icon
  # text here and push the bitmap to the graphics side one GFX command per
  # pixel, which cost about 2 s of boot for five icons. The display side
  # decodes a picture itself, so the file is transferred there once and loaded with
  # SpriteImage#load_bmp instead - the same route flappy.rb and rpg_demo use
  # for their sprites.

  # App entries still carry the .icon path (that is what the .toml files and
  # VM_ICON_FILES name); the picture beside it is what actually gets loaded:
  # the PNG, or a BMP where there is no PNG (an app made before the icons
  # became PNGs; the sprite loader reads both).
  def icon_picture_source(icon_file)
    # to_s, and not because the caller might hand over a nil: it arrives from
    # a Hash, so Spinel only knows it as a boxed value, and returning it
    # unchanged from one branch makes the whole method boxed. Anything native
    # taking the result then refuses it -- File.exist? below wants a real
    # string, and said so as "incompatible type for argument 1 of
    # sp_file_exist". Both branches String, and the method is a String.
    name = icon_file.to_s
    return name unless name.end_with?(S_ICON_EXT)
    stem = name[0, name.length - S_ICON_EXT.length]
    png = "#{stem}#{S_PNG_EXT}"
    return png if File.exist?(png)
    "#{stem}#{S_BMP_EXT}"
  end

  # Push the picture to the display side once and build the sprite image from
  # it. Returns nil when the artwork is missing so the caller just skips the
  # icon.
  def build_icon_sprite_image(icon_file)
    src = icon_picture_source(icon_file)
    # Look before pointing. A missing picture does not fail on this side: sync_file
    # only warns ("source ... not found or empty"), load_bmp is a command the
    # graphics side answers asynchronously, and its complaint
    # ("LOAD_SPRITE_BMP: cannot open ...") never comes back here. So the
    # launcher used to cache a SpriteInstance with no bitmap, and because
    # ensure_icon_sprites skips any index that already has an instance, that
    # blank icon then survived every rescan -- putting the file on the machine
    # afterwards did not help, only a restart did. Seen on a Tab5 whose
    # storage predated the App Store's icon (2026-09-03).
    unless File.exist?(src)
      Log.warn("Icon missing: #{src}")
      return nil
    end
    dest = "#{ICON_CACHE_DIR}/#{src.split(S_SLASH).last}"
    # sync_file, not an exists check on the DESTINATION: an edited icon has to
    # replace the copy already cached on the graphics side.
    @gfx.sync_file(src, dest: dest)
    img = SpriteImage.new(@gfx, width: ICON_SPRITE_W, height: ICON_SPRITE_H,
                          transparent_color: 0, use_transparent: true)
    img.load_bmp(dest)
    img
  rescue => e
    Log.warn("Icon load failed for #{icon_file}: #{e.message}")
    nil
  end

  # Build SpriteImage + SpriteInstance for every app with an icon file.
  # Idempotent: instances already created are skipped. SpriteImages are shared
  # across apps that reference the same icon file.
  # Also where the list on screen is made again from the list the scan keeps
  # (lnc_rebuild_view): every caller has just changed one or the other.
  def ensure_icon_sprites
    lnc_rebuild_view
    # The entries of the list only: "+ Store" gets its sprite when it comes
    # into view (draw_launcher_cells), so a desktop that never opens the
    # launcher does not keep one for it.
    ensure_icon_sprites_range(0, @lnc_view.size)
  end

  # Only the entries from first up to (not including) last: the Linux list
  # makes the sprites of the icons in view as they come into view.
  def ensure_icon_sprites_range(first, last)
    @icon_sprite_images    ||= {}
    @icon_sprite_instances ||= []
    @icon_sprite_metrics   ||= []

    last = lnc_count if last > lnc_count
    idx = first
    while idx < last
      app = lnc_at(idx)
      idx += 1
      next if @icon_sprite_instances[idx - 1]
      icon_file = app[:icon_file]
      next unless icon_file

      img = @icon_sprite_images[icon_file]
      unless img
        img = build_icon_sprite_image(icon_file)
        next unless img
        @icon_sprite_images[icon_file] = img
      end

      inst = SpriteInstance.new(@gfx, img, x: 0, y: 0, z: 1)
      inst.visible = false
      @icon_sprite_instances[idx - 1] = inst
      @icon_sprite_metrics[idx - 1] = { bmp_w: ICON_SPRITE_W, bmp_h: ICON_SPRITE_H }
      # No delay_ms(1) to let other tasks run: SpriteInstance.new already
      # blocks on the graphics side's answer. The delay cost a tick (10 ms
      # on the native program) per icon cell coming into view, half of the
      # time to show a full Linux list.
    end
  end

  # Hide every icon sprite. Called from close_launcher to keep the cache alive
  # but invisible.
  def hide_all_icon_sprites
    return unless @icon_sprite_instances
    @icon_sprite_instances.each { |inst| inst.visible = false if inst }
  end

  # Release every sprite/image the launcher created. Called from on_destroy.
  def destroy_icon_sprites
    if @icon_sprite_instances
      @icon_sprite_instances.each { |inst| inst.destroy if inst }
    end
    if @icon_sprite_images
      @icon_sprite_images.each_value { |img| img.destroy }
    end
    @icon_sprite_instances = []
    @icon_sprite_images = {}
    @icon_sprite_metrics = []
  end

  # Destroy only sprite instances; keep the SpriteImage cache (keyed by
  # icon_file) intact. Used by rescan: re-uploading icon bitmaps to WROVER
  # is expensive (~300ms each), but instances are cheap (just position +
  # image reference).
  def destroy_icon_instances_only
    if @icon_sprite_instances
      @icon_sprite_instances.each { |inst| inst.destroy if inst }
    end
    @icon_sprite_instances = []
    @icon_sprite_metrics = []
    # @icon_sprite_images is kept (cached by icon_file path).
  end

  # ---- Launcher size (doc/archive/launcher_tabs T4) ----
  #
  # About four fifths of the room under the menu bar, in whole icon cells:
  # the columns and rows are rounded to the nearest cell, never fewer than
  # 4 x 3 (what the launcher always had) and never more than the screen
  # holds. A Retro 320x240 screen comes out as before: 4 x 3,
  # 300 x 202 at y 21. Modern 426x240 gets 5 x 3, 640x360 7 x 4, 480x480
  # 5 x 6. The window hangs 8 px under the menu bar, centred across.
  # Worked out at start-up and again when the desktop's size changes
  # (on_resize); four integers, nothing kept in the pool.
  def launcher_layout
    row_h = LAUNCHER_ICON_H + LAUNCHER_ICON_PAD_Y
    fixed_h = LAUNCHER_TOP_H + LAUNCHER_ICON_PAD_Y
    sw = @window_width
    area_h = @window_height - self.class::MENU_BAR_HEIGHT
    cols = (sw * 4 / 5 - LNC_SIDE_W + LNC_CELL_W / 2) / LNC_CELL_W
    cols = LNC_MIN_COLS if cols < LNC_MIN_COLS
    most = (sw - 2 * LNC_TOP_GAP - LNC_SIDE_W) / LNC_CELL_W
    cols = most if cols > most
    cols = 1 if cols < 1
    rows = (area_h * 4 / 5 - fixed_h + row_h / 2) / row_h
    rows = LNC_MIN_ROWS if rows < LNC_MIN_ROWS
    # Only the gap above counts here: a NARYA v3's 318x224 Retro screen has
    # its three rows end on the last line.
    most = (area_h - LNC_TOP_GAP - fixed_h) / row_h
    rows = most if rows > most
    rows = 1 if rows < 1
    @lnc_cols = cols
    @lnc_w = LNC_SIDE_W + cols * LNC_CELL_W
    @lnc_h = fixed_h + rows * row_h
    @lnc_tabs_w = @lnc_w - 2 * LNC_TABS_X
    lx = (sw - @lnc_w) / 2
    @launcher_x = lx > 0 ? lx : 0
    @launcher_y = self.class::MENU_BAR_HEIGHT + LNC_TOP_GAP
    # The tab row's room changed: where it is scrolled to is worked out again.
    @lnc_tab_off = 0
    nil
  end

  # ---- Launcher metrics ----

  def launcher_content_h
    @lnc_h - LAUNCHER_TOP_H - LAUNCHER_ICON_PAD_Y
  end

  def launcher_row_h
    LAUNCHER_ICON_H + LAUNCHER_ICON_PAD_Y
  end

  def launcher_visible_rows
    launcher_content_h / launcher_row_h
  end

  def launcher_total_rows
    (lnc_count + @lnc_cols - 1) / @lnc_cols
  end

  # ---- Launcher drawing ----

  def draw_launcher
    draw_launcher_frame
    draw_launcher_cells
    draw_launcher_menu if @lnc_ctx_open
    # The question before a delete (and a failure after it) is drawn on the
    # canvas over the launcher, and the icon pictures are sprites above the
    # canvas: hide the ones it covers. The repaint that takes it down shows
    # them again.
    lnc_hide_sprites_under(@cdlg_x, @cdlg_y, ConfirmDialogMixin::CDLG_W,
                           ConfirmDialogMixin::CDLG_H) if @cdlg_open
    lnc_hide_sprites_under(@error_dlg_x, @error_dlg_y, ErrorDialogMixin::EDLG_W,
                           @error_dlg_h) if @error_dlg_open
    nil
  end

  # Scroll-path repaint: everything a scroll does NOT change (window frame,
  # title bar, scrollbar buttons/separator) is left as drawn on the
  # persistent canvas. Only the icon content area and the scrollbar thumb
  # are repainted, with direct positional gfx calls. The previous full
  # draw_launcher_frame replayed the scrollbar GfxBlock, which re-records
  # its command list on every draw -- one Array per command, 32 objects per
  # scroll measured on device -- and that allocation was what kept pushing
  # the desktop pool toward its GC watermark during launcher use.
  def redraw_launcher_only
    x = @launcher_x
    sb_w = FmrbApp::SCROLLBAR_W
    content_y = @launcher_y + LAUNCHER_TOP_H
    # Clear the content area: cell labels draw transparently, so stale
    # glyphs must be wiped before repainting over them.
    # Down to the corner rows only: below them is the bottom-left arc of the
    # rounded frame, and nothing in the cells reaches there (the last row
    # ends a pad above the bottom).
    @gfx.fill_rect(x + 1, content_y, @lnc_w - sb_w - 2,
                   @lnc_h - LAUNCHER_TOP_H - FmrbApp::CORNER_R, LAUNCHER_BG)
    draw_launcher_cells
    update_scrollbar_thumb
    @gfx.present
  end

  # Thumb-only scrollbar update for the scroll path. Mirrors the geometry
  # of FmrbUI::Scrollbar (which owns the full redraw on open); only the
  # track is cleared and the thumb drawn again with the widget's own
  # FmrbUI.draw_scroll_thumb, so both paths give the same shape.
  # Allocation-free.
  def update_scrollbar_thumb
    total = launcher_total_rows
    vis = launcher_visible_rows
    return if total <= vis
    bar_y = @launcher_y + LAUNCHER_TOP_H
    bar_h = launcher_bar_h
    w = @lnc_w - 1
    sb_w = FmrbApp::SCROLLBAR_W
    btn_h = FmrbApp::SCROLLBAR_BTN_H
    bar_x = @launcher_x + w - sb_w
    track_y = bar_y + btn_h
    track_h = bar_h - btn_h * 2
    return if track_h <= 4
    thumb_h = track_h * vis / total
    thumb_h = 6 if thumb_h < 6
    max_scroll = total - vis
    thumb_y = track_y + (max_scroll > 0 ? (track_h - thumb_h) * @launcher_scroll / max_scroll : 0)
    @gfx.fill_rect(bar_x + 1, track_y, sb_w - 1, track_h, FmrbConst::THEME_WINDOW_BG)
    FmrbUI.draw_scroll_thumb(@gfx, bar_x, sb_w, thumb_y, thumb_h)
  end

  # Window frame, title bar, scrollbar. Also paints the full launcher rect with
  # LAUNCHER_BG which overwrites the previous frame's cell content.
  def draw_launcher_frame
    x = @launcher_x
    y = @launcher_y
    # Rounded like an app's window; the corners outside the arcs are the
    # colour key, and update_composite_regions lets the wallpaper through.
    draw_panel_frame(x, y, @lnc_w, @lnc_h, LAUNCHER_TITLE_H, LAUNCHER_BG,
                     LAUNCHER_TITLE_BG)
    title = @lnc_linux ? "#{FmrbI18n.t(:launcher)} / Linux" : FmrbI18n.t(:launcher)
    @gfx.draw_text(x + 4, y + 3, title, FmrbConst::THEME_TEXT_LIGHT, LAUNCHER_TITLE_BG, mixed: true)
    draw_launcher_tabs
    bar_y = y + LAUNCHER_TOP_H
    bar_h = launcher_bar_h
    bar_x = x + @lnc_w - 1 - LNC_SB_W
    # The launcher is a grid, but it scrolls by row, so the bar sees the same
    # three integers everything else does.
    @ui.move(:lnc_sb, bar_x, bar_y, LNC_SB_W, bar_h)
    # The bar stops above the bottom-right arc; its left line goes on down
    # to the border, so the bar does not look open at the bottom.
    if launcher_total_rows > launcher_visible_rows
      @gfx.draw_line(bar_x, bar_y + bar_h, bar_x, y + @lnc_h - 2,
                     FmrbConst::THEME_BORDER)
    end
    @ui.set_range(:lnc_sb, launcher_total_rows, launcher_visible_rows)
    @ui.set_value(:lnc_sb, @launcher_scroll)
    @ui.set_visible(:lnc_sb, true)
    draw_launcher_reload_icon
    # Close button: the small filled circle every window has (file manager,
    # app windows), at the same place and with the same hit square.
    @gfx.fill_circle(x + @lnc_w - LNC_CLOSE_INSET, y + LAUNCHER_TITLE_H / 2, 3,
                     FmrbConst::THEME_TEXT_LIGHT)
    @ui.invalidate_all
  end

  # The scrollbar runs from under the tabs to just above the rows of the
  # bottom-right arc (the arc is inside the border, and the bar's ground
  # would paint over it).
  def launcher_bar_h
    @lnc_h - LAUNCHER_TOP_H - FmrbApp::CORNER_R + 1
  end

  # Reload in the title bar: a round arrow, an open ring of line with its
  # head at the top pointing clockwise, so it does not read as a second
  # close button (a filled dot). The ring is a circle with its upper right
  # eighth wiped out, the head a small triangle at the gap.
  def draw_launcher_reload_icon
    cx = @launcher_x + @lnc_w - LNC_RELOAD_INSET
    cy = @launcher_y + LAUNCHER_TITLE_H / 2
    fg = FmrbConst::THEME_TEXT_LIGHT
    r = LNC_RELOAD_R
    @gfx.draw_circle(cx, cy, r, fg)
    @gfx.fill_rect(cx + 1, cy - r, r, 3, LAUNCHER_TITLE_BG)
    @gfx.fill_triangle(cx + 3, cy - r, cx, cy - r - 2, cx, cy - r + 2, fg)
    nil
  end

  def hit_launcher_reload?(x, y)
    rcx = @launcher_x + @lnc_w - LNC_RELOAD_INSET
    rcy = @launcher_y + LAUNCHER_TITLE_H / 2
    x >= rcx - LNC_CLOSE_HIT && x <= rcx + LNC_CLOSE_HIT &&
      y >= rcy - LNC_CLOSE_HIT && y <= rcy + LNC_CLOSE_HIT
  end

  def build_launcher_widgets
    @ui.scrollbar(:lnc_sb, 0, 0, LNC_SB_W, 40, 0, 1)
    @ui.set_visible(:lnc_sb, false)
    nil
  end

  def handle_launcher_widget(id)
    return nil unless id == :lnc_sb
    @ui.value(:lnc_sb) > @launcher_scroll ? launcher_scroll_down : launcher_scroll_up
    nil
  end

  # ---- Icon cells ----

  # Icon cell backgrounds, labels, and sprite placement/visibility.
  def draw_launcher_cells
    x = @launcher_x
    y = @launcher_y
    vis_rows = launcher_visible_rows
    content_y = y + LAUNCHER_TOP_H + LAUNCHER_ICON_PAD_Y
    start_idx = @launcher_scroll * @lnc_cols
    vis_end = start_idx + vis_rows * @lnc_cols
    # The sprites of the cells in view, made as they come into view: the
    # Linux list, and a tab, which starts with none (lnc_select_tab).
    ensure_icon_sprites_range(start_idx, vis_end)

    # Hide sprites that are not in the visible range
    if @icon_sprite_instances
      idx = 0
      isn = @icon_sprite_instances.length
      while idx < isn
        inst = @icon_sprite_instances[idx]
        if inst && (idx < start_idx || idx >= vis_end)
          inst.visible = false
        end
        idx += 1
      end
    end

    vrow = 0
    while vrow < vis_rows
      col = -1
      while (col += 1) < @lnc_cols
        i = start_idx + vrow * @lnc_cols + col
        break if i >= lnc_count

        app = lnc_at(i)
        icon_x = x + LAUNCHER_ICON_PAD_X + col * (LAUNCHER_ICON_W + LAUNCHER_ICON_PAD_X)
        icon_y = content_y + vrow * (LAUNCHER_ICON_H + LAUNCHER_ICON_PAD_Y)

        if icon_y + LAUNCHER_ICON_H > y + @lnc_h
          inst = @icon_sprite_instances ? @icon_sprite_instances[i] : nil
          inst.visible = false if inst
          next
        end

        bg = (i == @launcher_selected) ? LAUNCHER_ICON_SEL : LAUNCHER_ICON_BG
        @gfx.fill_rect(icon_x, icon_y, LAUNCHER_ICON_W, LAUNCHER_ICON_H - 18, bg)

        inst = @icon_sprite_instances ? @icon_sprite_instances[i] : nil
        metrics = @icon_sprite_metrics ? @icon_sprite_metrics[i] : nil
        if inst && metrics
          bmp_x = icon_x + (LAUNCHER_ICON_W - metrics[:bmp_w]) / 2
          bmp_y = icon_y + (LAUNCHER_ICON_H - 18 - metrics[:bmp_h]) / 2
          inst.move(bmp_x, bmp_y)
          inst.visible = true
        else
          char_x = icon_x + (LAUNCHER_ICON_W - 6) / 2
          char_y = icon_y + (LAUNCHER_ICON_H - 18 - 8) / 2
          @gfx.draw_text(char_x, char_y, lnc_icon_char(app), 0x00, bg)
        end

        # Label below icon. Uses mixed:true so Japanese (UTF-8) labels render
        # with misaki_8 (8px) while ASCII stays on Font0 (6px). Width helpers
        # in FmrbI18n keep centering and ellipsis correct for either case.
        #
        # The wrap/centering layout is computed once per app and cached in
        # the entry (truncate_to builds a String per character, and this
        # loop used to run every second while the launcher sat open).
        # @launcher_apps entries are rebuilt on rescan, which naturally
        # invalidates the cache. Offsets are within-cell, so scrolling and
        # column position do not affect them.
        lay = app[:label_layout]
        unless lay
          lay = icon_label_layout(app[:label], LAUNCHER_LABEL_W)
          app[:label_layout] = lay
        end
        lx = icon_x + LAUNCHER_LABEL_OFF
        # draw_text_mixed, not draw_text(mixed: true): the keyword costs one
        # object per call in mruby, and this loop runs per visible cell on
        # every scroll repaint. (The public positional form exists on both
        # engines; the private _draw_text_hybrid it used to call does not.)
        if lay.size == 2
          @gfx.draw_text_mixed(lx + lay[1], icon_y + LAUNCHER_ICON_H - 8, lay[0], LAUNCHER_TEXT)
        else
          @gfx.draw_text_mixed(lx + lay[1], icon_y + LAUNCHER_ICON_H - 16, lay[0], LAUNCHER_TEXT)
          @gfx.draw_text_mixed(lx + lay[3], icon_y + LAUNCHER_ICON_H - 8,  lay[2], LAUNCHER_TEXT)
        end
      end
      vrow += 1
    end
  end

  # Where an icon's name goes under it, in a cell max_px wide: one line
  # centred, or the first max_px of it plus the rest (ellipsised) on a second
  # line. Returns [line1, x1] or [line1, x1, line2, x2], the x offsets being
  # within the cell. Shared with the desktop icons (desktop_icons.rb), which
  # lay their names out the same way.
  def icon_label_layout(label, max_px)
    full_w = FmrbI18n.text_width(label)
    return [label, (max_px - full_w) / 2] if full_w <= max_px
    line1 = FmrbI18n.truncate_to(label, max_px, "")
    consumed = line1.bytesize
    # Break at the last space that fits, so a word is not cut in two
    # ("File Manager" -> "File" / "Manager", not "File Manag" / "er").
    # Bytes, not characters: the names can be Japanese.
    sp = consumed - 1
    while sp > 0 && line1.getbyte(sp) != 32
      sp -= 1
    end
    if label.getbyte(consumed) == 32
      consumed += 1
    elsif sp > 0
      line1 = line1.byteslice(0, sp).to_s
      consumed = sp + 1
    end
    line2 = (consumed < label.bytesize) ? label.byteslice(consumed, label.bytesize - consumed).to_s : ""
    line2 = FmrbI18n.truncate_to(line2, max_px) if line2.length > 0
    [line1, (max_px - FmrbI18n.text_width(line1)) / 2,
     line2, (max_px - FmrbI18n.text_width(line2)) / 2]
  end

  # Redraw a single icon cell background. The sprite on top of this cell stays
  # in place and is composited by WROVER, so we only repaint the bg rect. For
  # fallback-character apps (no sprite) we redraw the character.
  def redraw_launcher_icon(idx, bg)
    return if idx < 0 || idx >= lnc_count
    start_idx = @launcher_scroll * @lnc_cols
    vis_end = start_idx + launcher_visible_rows * @lnc_cols
    return if idx < start_idx || idx >= vis_end

    vrow = (idx - start_idx) / @lnc_cols
    col  = (idx - start_idx) % @lnc_cols
    content_y = @launcher_y + LAUNCHER_TOP_H + LAUNCHER_ICON_PAD_Y
    icon_x = @launcher_x + LAUNCHER_ICON_PAD_X + col * (LAUNCHER_ICON_W + LAUNCHER_ICON_PAD_X)
    icon_y = content_y + vrow * (LAUNCHER_ICON_H + LAUNCHER_ICON_PAD_Y)

    @gfx.fill_rect(icon_x, icon_y, LAUNCHER_ICON_W, LAUNCHER_ICON_H - 18, bg)

    inst = @icon_sprite_instances ? @icon_sprite_instances[idx] : nil
    unless inst
      app = lnc_at(idx)
      char_x = icon_x + (LAUNCHER_ICON_W - 6) / 2
      char_y = icon_y + (LAUNCHER_ICON_H - 18 - 8) / 2
      @gfx.draw_text(char_x, char_y, lnc_icon_char(app), 0x00, bg)
    end
  end
end
