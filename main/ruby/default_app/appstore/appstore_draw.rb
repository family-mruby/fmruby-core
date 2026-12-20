# The App Store's window: where its parts go, its widgets, and drawing the
# list and what is written about the selected row.
#
# A part of AppStoreApp (appstore.app.rb), read before it.
class AppStoreApp < FmrbApp
  def row_h
    ROW_H
  end

  # ---- layout -------------------------------------------------------------

  def area_w
    @user_area_width
  end

  def area_h
    @user_area_height
  end

  # Tabs, then the buttons, then the list, then two lines about the selection.
  # The controls sit near the top on purpose: the bottom edge of a window this
  # small is where things get clipped, and a button that is half there is worse
  # than one that is lower down the reading order.
  # FmrbUI adds the user area's own origin to every widget it places, so its
  # coordinates are relative to the user area while everything drawn through
  # @gfx here is canvas-absolute. Passing absolute coordinates to FmrbUI puts
  # each widget one user area lower than intended -- which is what made the
  # buttons sit on the first row of the list, and what the "flush paints past
  # its widgets" note used to be about. (fmrb-ui.rb says the confirm dialog
  # once had the same eleven-pixel bug.)
  # The rows' tops (TABS_TOP, BAR_TOP in appstore_const.rb) are all
  # user-area relative, for FmrbUI. TABS_TOP is two, not one: a widget draws
  # its own frame on its first row, so at 1 that frame lands against the
  # title bar and nothing shows between them. At 2 there is one row of
  # background, which is the pixel that was wanted. (Measured off a
  # screenshot; guessing at spacing here has been wrong twice.)

  def bar_y
    BAR_TOP
  end

  # A rule under the buttons as well as above the detail, so the window reads
  # as three bands: what to look at, what to do, and what is selected.
  def top_rule_y
    bar_y + BAR_H + 4
  end

  # Below the rule, with air on both sides of it. FmrbUI's flush paints a
  # little past its widgets, which is why the rule cannot sit any closer to
  # the buttons than this.
  def list_y
    top_rule_y + 5
  end


  def detail_y
    @user_area_height - DETAIL_H
  end

  # Where the note's two lines start, on the list and on the sources face.
  def note_y
    detail_y + 30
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

  # Relative to the user area -- see the note on TABS_TOP.
  def build_ui
    w = area_w
    # Which list to look at, on one row: the two faces and the button that
    # fetches the list again all answer the same question.
    col2 = BTN_W + BTN_GAP
    @ui.toggle(:f_find, 0, TABS_TOP, BTN_W, TAB_ROW_H, "Find", group: :face, on: true)
    @ui.toggle(:f_inst, col2, TABS_TOP, BTN_W, TAB_ROW_H, "Installed", group: :face)
    # The third tab gives way to Reload on a narrow window.
    tw = w - BTN_W - BTN_GAP - 2 * col2
    tw = BTN_W if tw > BTN_W
    @ui.toggle(:f_src, 2 * col2, TABS_TOP, tw, TAB_ROW_H, "Lists", group: :face)
    @ui.button(:b_refresh, w - BTN_W, TABS_TOP, BTN_W, TAB_ROW_H, "Reload")
    # What to do with the selected app, on the next row, under the two above
    # them. They used to sit at opposite ends of one row with Reload, which
    # read as three unrelated buttons.
    @ui.button(:b_go, 0, BAR_TOP, BTN_W, BAR_H, "Install")
    @ui.button(:b_del, col2, BAR_TOP, BTN_W, BAR_H, "Remove")
    # The selected app's pictures, as Space does. Not on Retro.
    @ui.button(:b_pic, 2 * col2, BAR_TOP, BTN_W, BAR_H, "Pictures")
    # Where a gem goes, in the place of Pictures (a gem has none): shown for
    # a gem row when a card is in, and pressing it changes the place.
    @ui.button(:b_to, 2 * col2, BAR_TOP, BTN_W, BAR_H, gem_to_label)
    # Where an app goes, after Pictures: shown for an app that is not
    # installed yet and may go to the card, when a card is in.
    @ui.button(:b_app_to, 3 * col2, BAR_TOP, BTN_W, BAR_H, app_to_label)
    # In the same place, for an app that is on the card as well as in this
    # machine's storage: removes the card's copy (sd_twin?).
    @ui.button(:b_sd_del, 3 * col2, BAR_TOP, BTN_W, BAR_H, "Remove SD")
    # The "lists" face: a URL to add on the bar, and what to do with the
    # selected list where the details of an app would be.
    @ui.text_field(:s_url, 0, BAR_TOP, w - BTN_W - BTN_GAP, BAR_H, "", max: 120)
    @ui.button(:s_add, w - BTN_W, BAR_TOP, BTN_W, BAR_H, "Add")
    @ui.button(:s_del, 0, detail_y, BTN_W, BAR_H, "Remove")
    @ui.button(:s_def, col2, detail_y, BTN_W, BAR_H, "Default")
    # The main list's URL: an empty bar takes it to be changed, a URL on the
    # bar becomes it (BASE_FILE).
    @ui.button(:s_main, 2 * col2, detail_y, BTN_W, BAR_H, "Main")
    show_face_widgets
    # The confirm's answers, placed when it opens (confirm_box). Yes keeps the
    # desktop's confirm green: it is the answer that acts.
    @ui.button(:c_yes, 0, 0, CONFIRM_BTN_W, BAR_H, "Yes", accent: CONFIRM_YES)
    @ui.button(:c_no, 0, 0, CONFIRM_BTN_W, BAR_H, "No")
    @ui.set_visible(:c_yes, false)
    @ui.set_visible(:c_no, false)
  end

  def show_face_widgets
    lists = (@face == :sources)
    @ui.set_visible(:b_go, !lists)
    @ui.set_visible(:b_del, !lists)
    gem = !lists && gem_row?(current)
    @ui.set_visible(:b_pic, !lists && pictures? && !gem)
    @ui.set_visible(:b_to, gem && @sd)
    app_to = !lists && !gem && app_to_choice?(current)
    @ui.set_visible(:b_app_to, app_to)
    sd_del = !lists && !gem && sd_del_choice?(current)
    @ui.set_visible(:b_sd_del, sd_del)
    @gem_btn = [gem && @sd, !lists && pictures? && !gem, app_to, sd_del]
    @ui.set_visible(:s_url, lists)
    @ui.set_visible(:s_add, lists)
    @ui.set_visible(:s_del, lists)
    @ui.set_visible(:s_def, lists)
    @ui.set_visible(:s_main, lists)
  end

  # ---- drawing ------------------------------------------------------------

  def draw_screen
    clear_user_area
    if @pic
      # Over the whole window, so the widgets are not flushed under it.
      draw_pictures
      draw_window_frame
      @gfx.present
      return
    end
    if @face == :sources
      draw_sources
      draw_rules
      @ui.flush
      draw_window_frame
      @gfx.present
      return
    end
    # The buttons that follow the selected row (Remove SD after a removal,
    # To SD after an install) are settled before the flush, so one that
    # goes is not drawn first and painted over after.
    sync_gem_button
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

  # Find: the apps of every list, those in development only when asked for.
  # Installed: one row per installed app, the one of the list it came from
  # (or, when that list is no longer read, its first row) -- in development
  # or not.
  def shown
    list = []
    i = 0
    while i < @apps.size
      a = @apps[i]
      i += 1
      if @face == :find
        list << a if @show_dev || a["stage"] != "dev"
      elsif installed_row?(a)
        list << a
      end
    end
    add_gem_rows(list) if @gems_ok
    list
  end

  def installed_row?(a)
    id = a["id"].to_s
    info = installed_info(id)
    return false unless info
    return true if a["src"] == info[1]
    first = nil
    i = 0
    while i < @apps.size
      b = @apps[i]
      i += 1
      next unless b["id"] == id
      return false if b["src"] == info[1]
      first = b if first.nil?
    end
    first.equal?(a)
  end

  def draw_list
    items = shown
    x = 0
    y = list_y
    w = area_w
    if items.empty?
      @gfx.fill_rect(x, y, w, list_h, theme_bg)
      @gfx.draw_text(x + 2, y + 2, @face == :find ? "(nothing yet)" : "(none installed)", theme_fg)
      return
    end
    @scroll = 0 if @scroll > items.size - 1
    i = 0
    n = rows_visible
    while i < n
      idx = @scroll + i
      break if idx >= items.size
      a = items[idx]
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
    fg = (gem_row?(a) || fits?(a)) ? theme_fg : theme_border
    @gfx.fill_rect(x, ry, area_w, ROW_H, theme_bg)
    @gfx.draw_text(x + 2, ry + 1, sel ? ">" : " ", fg, theme_bg)
    @gfx.draw_text(x + 10, ry + 1, install_mark(a), fg, theme_bg)
    @gfx.draw_text(x + 20, ry + 1, row_label(a), fg, theme_bg)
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
    mark = " [dev]" + mark if a["stage"] == "dev"
    mark = mark + " +SD" if sd_twin?(a["id"].to_s)
    from = source_name(a["src"])
    mark = mark + " @" + from unless from.empty?
    head = "#{a['name']} v#{a['version']}"
    room = row_cols - mark.length
    room = 4 if room < 4
    (head[0, room].to_s + mark)[0, row_cols].to_s
  end

  def draw_rules
    x0 = 0
    x1 = @user_area_width - 1
    @gfx.draw_line(x0, top_rule_y, x1, top_rule_y, theme_border)
    @gfx.draw_line(x0, rule_y + 2, x1, rule_y + 2, theme_border)
  end

  def draw_detail
    x = 0
    y = detail_y
    w = area_w
    cols = w / 6
    # The last rows reach the bottom-right corner of the window, which belongs
    # to the resize mark and the kernel's resize grab (resize_corner): those
    # rows stop short of it, and so does the note's second line, which runs
    # there.
    corner = resize_corner
    top = DETAIL_H - 1 - corner
    @gfx.fill_rect(x, y, w, top, theme_bg)
    @gfx.fill_rect(x, y + top, w - corner, corner, theme_bg) if corner > 0
    a = current
    sync_gem_button
    if gem_row?(a)
      draw_gem_detail(a, x, y, w, cols)
    elsif a
      ver = a["version"].to_s
      have = installed_version(a["id"].to_s)
      # What installing it also puts in takes the category's place: it is
      # what the user has to know before pressing Install, and the line
      # is too short on Retro for both.
      with = dependency_note(a)
      kind = with ? with : a["category"].to_s
      from = source_name(a["src"])
      kind = "from #{from}, #{kind}" unless from.empty?
      on_sd = have && installed_root(a["id"].to_s) == SD_INSTALL_ROOT ? ", SD" : ""
      on_sd = ", also on SD" if have && sd_twin?(a["id"].to_s)
      head = have ? "v#{ver} (have #{have}#{on_sd}) #{kind}" : "v#{ver} #{kind}"
      @gfx.draw_text(x + 2, y, head[0, cols].to_s, theme_fg, theme_bg)
      why = blocked_reason(a)
      # Not checked here is a note, not a stop: it says nobody has run it on
      # this kind of machine yet, not that it fails. Shown before the
      # description in the same dim colour; Install still works.
      desc = description(a)
      line = why || (unchecked_here?(a) ? "not checked on #{@env}: #{desc}" : desc)
      colour = (why || unchecked_here?(a)) ? theme_border : theme_fg
      first, second = wrap_text(line.to_s, w - 4)
      @gfx.draw_text(x + 2, y + 10, first, colour, theme_bg, mixed: true)
      @gfx.draw_text(x + 2, y + 20, second, colour, theme_bg, mixed: true)
    end
    # Two lines for the note: the useful ones are failures, and a failure
    # explains itself in more characters than a 280 px window holds.
    note = @note.to_s
    @gfx.draw_text(x + 2, note_y, note[0, cols].to_s, theme_fg, theme_bg)
    last_cols = (w - corner - 2) / 6
    rest = note.length > cols ? note[cols, last_cols].to_s : ""
    @gfx.draw_text(x + 2, note_y + 10, rest, theme_fg, theme_bg)
  end

  # The app's one line in the language shown: description_ja when the
  # language is Japanese and the list has one, else description.
  def description(a)
    if FmrbApp.language.to_s == "ja"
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
