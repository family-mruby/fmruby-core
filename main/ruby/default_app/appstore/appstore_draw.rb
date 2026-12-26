# The App Store's window: where its parts go, its widgets, and drawing the
# list and what is written about the selected row.
#
# A part of AppStoreApp (appstore.app.rb), read before it.
class AppStoreApp < FmrbApp
  def row_h
    ROW_H
  end

  # ---- the words ----------------------------------------------------------

  def ja?
    FmrbI18n.lang == "ja"
  end

  # A sentence in the language shown. Written out in both where it is said:
  # the order of the parts differs, and a literal stays in the program while
  # an FmrbI18n table would stand in the pool, both languages of it.
  def tr(en, ja)
    ja? ? ja : en
  end

  # text in the small font, ASCII 6 px and Japanese 8 px wide
  def put_text(x, y, text, fg, bg = theme_bg)
    if text.bytesize == text.length
      @gfx.draw_text(x, y, text, fg, bg)
    else
      @gfx.draw_text(x, y, text, fg, bg, mixed: true)
    end
  end

  # ---- layout -------------------------------------------------------------

  def area_w
    @user_area_width
  end

  def area_h
    @user_area_height
  end

  # The window reads top to bottom as: which list to look at (the tabs, with
  # Reload and Pictures at the row's right end), the list, and the selected
  # row -- what it is, what can be done with it, and the note. The actions
  # sit with the selection they act on, not at the top with the tabs.
  # Everything here is relative to the user area, for @gfx and FmrbUI
  # alike. TABS_TOP is two, not one: at 1 the tabs' top line lands against
  # the title bar and nothing shows between them.

  # The line under the tabs, which the chosen tab opens.
  def tab_line_y
    TABS_TOP + TAB_ROW_H - 1
  end

  def list_y
    tab_line_y + 3
  end

  def detail_y
    @user_area_height - DETAIL_H
  end

  # The row of the selection's buttons, and where the note's two lines
  # start (on the list and on the Lists face)
  def act_y
    detail_y + ACT_DY
  end

  def note_y
    detail_y + NOTE_DY
  end

  # A rule between the list and what is written about the selection, so the
  # two read as two things.
  def rule_y
    detail_y - 5
  end

  def list_h
    h = rule_y - list_y
    h < row_h ? row_h : h
  end

  def rows_visible
    n = list_h / row_h
    n < 1 ? 1 : n
  end

  def tab_labels
    ja? ? ["探す", "インストール済み", "一覧"] : ["Find", "Installed", "Lists"]
  end

  def build_ui
    return build_link_ui if @link
    w = area_w
    # Which list to look at. The tabs draw the row's line; Reload and
    # Pictures sit right of them in the same row (draw_screen). They have the
    # focus from the start (the mark under the chosen label), so Left and
    # Right turn the faces; on_event gives it back to them (keep_tabs_focus).
    @ui.tabs(:tabs, 0, TABS_TOP, w, TAB_ROW_H, tab_labels, selected: face_index)
    # What to do with the selected app, under what is written about it.
    # Which of them show follows the selection (sync_actions).
    ay = act_y
    @ui.button(:b_go, EDGE, ay, ACT_W, ACT_H, tr("Install", "インストール"))
    @ui.button(:b_del, EDGE + ACT_W + BTN_GAP, ay, ACT_W, ACT_H, tr("Remove", "削除"))
    # For an app that is on the card as well as in this machine's storage:
    # removes the card's copy (sd_twin?).
    @ui.button(:b_sd_del, EDGE + 2 * (ACT_W + BTN_GAP), ay, ACT_SD_W, ACT_H, tr("Remove SD", "SD の方を削除"))
    # The "lists" face: what to do with the selected list where the details
    # of an app would be, and a URL to add under them.
    col2 = BTN_W + BTN_GAP
    @ui.button(:s_del, EDGE, detail_y, BTN_W, BAR_H, tr("Remove", "削除"))
    @ui.button(:s_def, EDGE + col2, detail_y, BTN_W, BAR_H, tr("Default", "既定に戻す"))
    # The main list's URL: an empty field takes it to be changed, a URL in
    # the field becomes it (BASE_FILE).
    @ui.button(:s_main, EDGE + 2 * col2, detail_y, BTN_W, BAR_H, tr("Main", "メイン"))
    uy = detail_y + BAR_H + 4
    @ui.text_field(:s_url, EDGE, uy, w - BTN_W - BTN_GAP - 2 * EDGE, BAR_H, "", max: 120)
    @ui.button(:s_add, w - BTN_W - EDGE, uy, BTN_W, BAR_H, tr("Add", "追加"))
    @act = nil
    show_face_widgets
    build_confirm_buttons
    @ui.focus(:tabs)
  end

  # The confirm's answers, placed when it opens (confirm_box). Yes keeps the
  # desktop's confirm green: it is the answer that acts.
  def build_confirm_buttons
    @ui.button(:c_yes, 0, 0, CONFIRM_BTN_W, BAR_H, tr("Yes", "はい"), accent: CONFIRM_YES)
    @ui.button(:c_no, 0, 0, CONFIRM_BTN_W, BAR_H, tr("No", "いいえ"))
    @ui.set_visible(:c_yes, false)
    @ui.set_visible(:c_no, false)
  end

  def show_face_widgets
    lists = (@face == :sources)
    @ui.set_visible(:s_url, lists)
    @ui.set_visible(:s_add, lists)
    @ui.set_visible(:s_del, lists)
    @ui.set_visible(:s_def, lists)
    @ui.set_visible(:s_main, lists)
    sync_actions
  end

  # The selection's buttons: Install (Update when a newer version is out),
  # Remove when it is installed, Remove SD when the card holds a copy too.
  # And whether the place an install goes is offered (choice_to). Settled
  # before a flush, so a button that goes is not drawn first and painted
  # over after; nothing is sent when nothing changed.
  def sync_actions
    a = @face == :sources ? nil : current
    go = nil
    del = false
    sd_del = false
    if a
      mark = install_mark(a)
      go = mark == "^" ? tr("Update", "更新") : tr("Install", "インストール")
      if gem_row?(a)
        del = mark != " "
      else
        del = !installed_version(a["id"].to_s).nil?
        sd_del = sd_del_choice?(a)
      end
    end
    to = choice_to(a)
    want = [go, del, sd_del, to]
    return if @act == want
    @act = want
    @ui.set_visible(:b_go, !go.nil?)
    @ui.set_text(:b_go, go) if go
    @ui.set_visible(:b_del, del)
    @ui.set_visible(:b_sd_del, sd_del)
    nil
  end

  # The place choice for a: "app" for an app not installed yet that may go
  # to the card, "gem" for any gem row when a card is in (Install puts the
  # gem there, an installed copy's row too), else nil
  def choice_to(a)
    return nil unless a
    if gem_row?(a)
      @sd ? "gem" : nil
    else
      app_to_choice?(a) ? "app" : nil
    end
  end

  # ---- drawing ------------------------------------------------------------

  def draw_screen
    clear_user_area
    if @link
      draw_link
      draw_window_frame
      @gfx.present
      return
    end
    if @pic
      # Over the whole window, so the widgets are not flushed under it.
      draw_pictures
      draw_window_frame
      @gfx.present
      return
    end
    @choice_shown = false
    # The tabs are FmrbUI's and come with the flush; right of them in their
    # row are Reload (here) and Pictures (with the details: it follows the
    # selection).
    draw_reload_icon
    if @face == :sources
      draw_sources
      draw_rules
      @ui.flush
      draw_window_frame
      @gfx.present
      return
    end
    sync_actions
    @ui.flush
    draw_list
    draw_rules
    draw_detail
    draw_window_frame
    if @confirm
      # The panel over everything, then its two buttons over the panel: the
      # flush that draws them is also the present.
      draw_confirm
      @ui.invalidate_all
      @ui.flush
    else
      @gfx.present
    end
  end

  # The rows, the buttons and what is written about the selection, over what
  # is there: nothing is cleared as a whole first, which draw_screen does and
  # shows (the flush of its widgets presents before the list is drawn). For a
  # change that leaves the face as it is. The buttons first: their flush
  # presents too, while the rest still stands.
  def refresh
    return if @pic
    return draw_screen if @link || @confirm
    return draw_progress if @face == :sources
    draw_actions(current)
    draw_list
    draw_detail
    @gfx.present
  end

  # How far an install is: the note alone. Not over a confirm or a picture;
  # closing either draws the whole window.
  def draw_progress
    return if @pic || @confirm
    if @link
      draw_link_progress
    else
      clear_note
      draw_note
    end
    @gfx.present
  end

  def face_index
    return 1 if @face == :installed
    return 2 if @face == :sources
    0
  end

  # Reload: a round arrow, the same mark as the launcher's (an open ring,
  # its head at the top pointing clockwise).
  def draw_reload_icon
    cx = area_w - RELOAD_W / 2 - 1
    cy = TABS_TOP + TAB_ROW_H / 2 - 1
    r = 4
    fg = theme_fg
    @gfx.draw_circle(cx, cy, r, fg)
    @gfx.fill_rect(cx + 1, cy - r, r, 3, theme_bg)
    @gfx.fill_triangle(cx + 3, cy - r, cx, cy - r - 2, cx, cy - r + 2, fg)
  end

  # Pictures: a small outlined box left of Reload, for an app row (a gem has
  # none). Opens them as Space does. Not on Retro.
  def pic_box_x
    area_w - RELOAD_W - 4 - PIC_BOX_W
  end

  def pic_box?
    return false unless pictures? && @face != :sources
    a = current
    !a.nil? && !gem_row?(a)
  end

  def draw_pic_box
    return unless pictures? && @face != :sources
    x = pic_box_x
    y = TABS_TOP + 1
    h = TAB_ROW_H - 4
    @gfx.fill_rect(x, y, PIC_BOX_W, h, theme_bg)
    return unless pic_box?
    # A button picture (FmrbGfx#draw_button) with the outline it had
    @gfx.draw_button(x, y, PIC_BOX_W, h, tr("Pictures", ""), theme_bg, theme_fg)
    put_text(x + (PIC_BOX_W - 16) / 2, y + (h - 8) / 2, "画像", theme_fg) if ja?
    @gfx.draw_round_rect(x, y, PIC_BOX_W, h, FmrbGfx::CORNER_R, theme_fg)
  end

  # A click in the tab row right of the tabs: Reload or Pictures. True when
  # it was one of them.
  def tab_row_click(x, y)
    return false if y < 0 || y > tab_line_y
    if x >= area_w - RELOAD_W - 2
      start_fetch
      return true
    end
    if pic_box? && x >= pic_box_x && x < pic_box_x + PIC_BOX_W
      open_pictures
      return true
    end
    false
  end

  # The place an install goes, at the action row's right end, as two radio
  # marks rather than a button: it is a setting that Install reads, not an
  # action. Drawn only when offered (choice_to); its room is cleared when it
  # goes, before the buttons are flushed over it. Its left edge is
  # area_w - CHOICE_W.

  # The action row for a: the place choice's room is cleared when it goes,
  # then the buttons are settled and flushed, then the choice is drawn when
  # it is offered -- in that order, since a button and the choice can take
  # the same place (one at a time) on a narrow window.
  def draw_actions(a)
    to = choice_to(a)
    if to.nil? && @choice_shown
      @gfx.fill_rect(area_w - CHOICE_W, act_y, CHOICE_W, ACT_H, theme_bg)
    end
    @choice_shown = !to.nil?
    sync_actions
    @ui.flush
    draw_choice(to) if to
  end

  def draw_choice(to)
    x = area_w - CHOICE_W
    y = act_y
    sd = (to == "gem" ? @gem_to : @app_to) == "sd"
    @gfx.fill_rect(x, y, CHOICE_W, ACT_H, theme_bg)
    ty = y + 3
    cy = y + ACT_H / 2
    fg = theme_fg
    put_text(x, ty, tr("to:", "場所"), theme_border)
    @gfx.draw_circle(x + 26, cy, 3, fg)
    @gfx.draw_text(x + 32, ty, "SD", fg, theme_bg)
    @gfx.draw_circle(x + 56, cy, 3, fg)
    put_text(x + 62, ty, tr("int.", "本体"), fg)
    @gfx.fill_circle(sd ? x + 26 : x + 56, cy, 1, fg)
  end

  # A click on the place choice: true when it was on one of the two
  def choice_click(x, y)
    return false unless @choice_shown && y >= act_y && y < act_y + ACT_H
    rx = x - area_w + CHOICE_W
    return false if rx < 20 || rx >= CHOICE_W
    to = choice_to(current)
    return false unless to
    set_place(to == "gem", rx < 52 ? "sd" : "internal")
    true
  end

  # Find: the apps of every list, those in development only when asked for.
  # Installed: one row per installed app, the one of the list it came from
  # (or, when that list is no longer read, its first row) -- in development
  # or not. The gems' rows come after the apps'.
  #
  # The rows are numbers, not records: a window shows a dozen, and the record
  # of each is read when it is drawn (AppStoreList#app).

  def row_count
    return 0 unless @list # the window is built before the lists are asked for
    app_row_count + (@gems_ok ? gem_row_count : 0)
  end

  # Row i as a record, or nil when it cannot be read
  def row_at(i)
    return @row if @row && @row_i == i
    n = app_row_count
    return gem_row_at(i - n) if i >= n
    @list.app(@view == :all ? i : AppStoreList.number(@view, i * 2, 2))
  end

  def app_row_count
    @view ||= @face == :find ? find_view : installed_view
    @view == :all ? @list.size : @view.bytesize / 2
  end

  # The rows are to be worked out again
  def view_changed
    @view = nil
    @row = nil
  end

  # The numbers of the apps to show, two digits each (AppStoreList.digits),
  # or :all
  def find_view
    return :all if @show_dev || @list.hidden == 0
    out = ""
    i = 0
    n = @list.size
    while i < n
      out << AppStoreList.digits(i, 2) unless @list.dev?(i)
      i += 1
    end
    out
  end

  def installed_view
    nums = []
    seen = []
    roots = FmrbAppDeps.roots
    r = 0
    while r < roots.size
      ids = FmrbAppDeps.installed_ids(roots[r])
      r += 1
      i = 0
      while i < ids.size
        id = ids[i]
        i += 1
        next if seen.include?(id)
        seen << id
        add_installed_rows(nums, id)
      end
    end
    nums.sort!
    out = ""
    i = 0
    while i < nums.size
      out << AppStoreList.digits(nums[i], 2)
      i += 1
    end
    out
  end

  def add_installed_rows(nums, id)
    info = installed_info(id)
    return unless info
    all = @list.find(id)
    own = false
    i = 0
    while i < all.size
      if @list.src_url(all[i]) == info[1]
        nums << all[i]
        own = true
      end
      i += 1
    end
    nums << all[0] unless own || all.empty?
  end

  def draw_list
    total = row_count
    x = 0
    y = list_y
    w = area_w
    if total == 0
      @gfx.fill_rect(x, y, w, list_h, theme_bg)
      none = @face == :find ? tr("(nothing yet)", "(まだ何もありません)") : tr("(none installed)", "(何も入っていません)")
      put_text(x + 2, y + 2, none, theme_fg, nil)
      return
    end
    @scroll = 0 if @scroll > total - 1
    i = 0
    n = rows_visible
    while i < n
      idx = @scroll + i
      break if idx >= total
      a = row_at(idx)
      ry = y + i * row_h
      # A marker rather than a highlight bar: a filled bar leaves nowhere for
      # the ink to be legible against both themes.
      draw_row(a, x, ry, idx == @sel)
      i += 1
    end
    # Each row paints its own background; only what is left under the last
    # one is cleared, so a scroll does not blank the list first.
    used = i * row_h
    @gfx.fill_rect(x, y + used, w, list_h - used, theme_bg) if used < list_h
  end

  # One row. Kept apart from draw_list so that moving the selection can
  # repaint two rows instead of the whole window: on a board a full redraw is
  # 300-440 ms, and that wait is what the flicker was.
  # Two one-character columns before the name -- the cursor and the installed
  # mark -- so the names line up whether or not either is there. They used to
  # be a prefix of whatever length the marks happened to need, which moved
  # every name as the selection passed.
  def draw_row(a, x, ry, sel)
    if a.nil?
      @gfx.fill_rect(x, ry, area_w, ROW_H, theme_bg)
      @gfx.draw_text(x + 2, ry + 1, sel ? ">" : " ", theme_fg, theme_bg)
      return
    end
    fg = (gem_row?(a) || fits?(a)) ? theme_fg : theme_border
    @gfx.fill_rect(x, ry, area_w, ROW_H, theme_bg)
    @gfx.draw_text(x + 2, ry + 1, sel ? ">" : " ", fg, theme_bg)
    @gfx.draw_text(x + 10, ry + 1, install_mark(a), fg, theme_bg)
    label = row_label(a)
    @gfx.draw_text(x + 20, ry + 1, label, fg, theme_bg, mixed: label.bytesize != label.length)
  end

  # "=" installed and current, "^" a newer version is out, "*" installed
  # from another list, blank otherwise.
  def install_mark(a)
    return gem_mark(a) if gem_row?(a)
    info = installed_info(a["id"].to_s)
    return " " unless info
    return "*" if info[1] != a["src"]
    info[0] == a["version"] ? "=" : "^"
  end

  def row_y(idx)
    list_y + (idx - @scroll) * ROW_H
  end

  def row_visible?(idx)
    idx >= @scroll && idx < @scroll + rows_visible
  end

  # Less the two marker columns and the margin.
  def row_cols
    n = (area_w - 22) / 6
    n < 4 ? 4 : n
  end

  # An app this firmware is too old for stays in the list, greyed and marked
  # with the version it needs (doc/area512_compat A5, 2026-12-06).
  # An app in development is marked [dev], one from a list other than the
  # main one with that list's name; the marks are kept whole and the name
  # gives way.
  def row_label(a)
    return gem_label(a) if gem_row?(a)
    mark = os_too_old?(a) ? " [#{a['min_os']}+]" : ""
    mark = tr(" [dev]", " [開発中]") + mark if a["stage"] == "dev"
    mark = mark + " +SD" if sd_twin?(a["id"].to_s)
    from = source_name(a["src"])
    mark = mark + " @" + from unless from.empty?
    room = row_cols * 6 - FmrbI18n.text_width(mark)
    room = 24 if room < 24
    ver = " v#{a['version']}"
    head = shown_name(a) + ver
    # Too long for the row: the Japanese name alone before anything is cut
    head = name_ja(a) + ver if name_ja(a) && FmrbI18n.text_width(head) > room
    fit_text(fit_text(head, room) + mark, row_cols * 6)
  end

  # What the launcher calls the app (name_ja when the language is Japanese),
  # with the English name after it; the English name alone otherwise.
  def shown_name(a)
    ja = name_ja(a)
    ja ? "#{ja} (#{a['name']})" : a["name"].to_s
  end

  # The name alone, for a sentence
  def plain_name(a)
    name_ja(a) || a["name"].to_s
  end

  # nil when the English name is the one to show
  def name_ja(a)
    return nil unless ja?
    ja = a["name_ja"].to_s
    ja.empty? || ja == a["name"] ? nil : ja
  end

  # The line under the tabs is drawn with them (FmrbUI#tabs).
  def draw_rules
    @gfx.draw_line(0, rule_y + 2, @user_area_width - 1, rule_y + 2, theme_border)
  end

  def draw_detail
    return draw_screen if @link
    x = 0
    y = detail_y
    w = area_w
    cols = w / 6
    # The last rows reach the bottom-right corner of the window, which belongs
    # to the resize mark and the kernel's resize grab (resize_corner): those
    # rows stop short of it, and so does the note's second line, which runs
    # there.
    # The action row (ACT_DY) is left to its buttons and the place choice.
    @gfx.fill_rect(x, y, w, ACT_DY, theme_bg)
    clear_note
    a = current
    draw_actions(a)
    draw_pic_box
    if gem_row?(a)
      draw_gem_detail(a, x, y, w, cols)
    elsif a
      ver = a["version"].to_s
      have = installed_version(a["id"].to_s)
      # What installing it also puts in takes the category's place: it is
      # what the user has to know before pressing Install, and the line
      # is too short on Retro for both.
      with = dependency_note(a)
      kind = with ? with : category_name(a["category"].to_s)
      from = source_name(a["src"])
      kind = tr("from #{from}, #{kind}", "#{from} から、#{kind}") unless from.empty?
      if have
        on_sd = ""
        if sd_twin?(a["id"].to_s)
          on_sd = tr(", also on SD", "、SD にも")
        elsif installed_root(a["id"].to_s) == SD_INSTALL_ROOT
          on_sd = tr(", SD", "、SD")
        end
        kind = tr("(have #{have}#{on_sd}) #{kind}", "(今は #{have}#{on_sd}) #{kind}")
      end
      put_text(x + 2, y, fit_text("v#{ver} #{kind}", cols * 6), theme_fg)
      why = blocked_reason(a)
      # Not checked here is a note, not a stop: it says nobody has run it on
      # this kind of machine yet, not that it fails. Shown before the
      # description in the same dim colour; Install still works.
      desc = description(a)
      line = why || (unchecked_here?(a) ? tr("not checked on #{@env}: #{desc}", "#{@env} では未確認: #{desc}") : desc)
      colour = (why || unchecked_here?(a)) ? theme_border : theme_fg
      first, second = wrap_text(line.to_s, w - 4)
      @gfx.draw_text(x + 2, y + 10, first, colour, theme_bg, mixed: true)
      @gfx.draw_text(x + 2, y + 20, second, colour, theme_bg, mixed: true)
    end
    draw_note
  end

  def clear_note
    corner = resize_corner
    w = area_w
    @gfx.fill_rect(0, note_y, w, DETAIL_H - NOTE_DY - corner, theme_bg)
    @gfx.fill_rect(0, detail_y + DETAIL_H - corner, w - corner, corner, theme_bg) if corner > 0
  end

  # The note on its two lines: the useful ones are failures, and a failure
  # explains itself in more characters than a 280 px window holds. Broken
  # where the line is full; the second one stops short of the resize corner.
  def draw_note
    note = @note.to_s
    first = fit_text(note, area_w / 6 * 6)
    n = first.length
    rest = n < note.length ? note[n, note.length - n].to_s : ""
    put_text(2, note_y, first, theme_fg)
    put_text(2, note_y + 10, fit_text(rest, (area_w - resize_corner - 2) / 6 * 6), theme_fg)
  end

  # The list's word for what kind of app it is, as the launcher's tabs say
  # it; one not known here is shown as it is.
  def category_name(c)
    return c unless ja?
    case c
    when "development" then "開発"
    when "tool" then "ツール"
    when "game" then "ゲーム"
    when "media" then "メディア"
    when "iot" then "デバイス"
    when "demo" then "デモ"
    when "stamp" then "スタンプ"
    else c
    end
  end

  # The app's one line in the language shown: description_ja when the
  # language is Japanese and the list has one, else description.
  def description(a)
    if ja?
      ja = a["description_ja"].to_s
      return ja unless ja.empty?
    end
    a["description"].to_s
  end

  # text on two lines of px pixels. ASCII text breaks after a space when one
  # is in the first line's second half (between words); text with Japanese
  # in it breaks where the line is full, as Japanese is written. The second
  # line is cut where it is full.
  def wrap_text(text, px)
    first = fit_text(text, px)
    return [first, ""] if first.length >= text.length
    cut = first.length
    sp = text.bytesize == text.length ? first.rindex(" ") : nil
    cut = sp + 1 if sp && sp >= first.length / 2
    [text[0, cut].to_s.rstrip, fit_text(text[cut, text.length - cut].to_s.lstrip, px)]
  end

  # As much of text as fits in px pixels, drawn mixed (ASCII 6 px, other
  # characters as wide as FmrbI18n says). Cut by characters, never inside one.
  def fit_text(text, px)
    return text if FmrbI18n.text_width(text) <= px
    out = ""
    used = 0
    i = 0
    n = text.length
    while i < n
      ch = text[i].to_s
      cw = FmrbI18n.text_width(ch)
      break if used + cw > px
      out << ch
      used += cw
      i += 1
    end
    out
  end

end
