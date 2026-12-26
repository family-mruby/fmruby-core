# File Selector module for SystemDesktopApp
# Provides file open/save dialog with directory navigation
#
# The dialog answers to the mouse and to the keyboard, and neither is a
# second-class way in: arrows move the selection, Enter takes it (into a
# directory, or out of the dialog with a file), Esc cancels. The kernel already
# points the keyboard at the desktop while this is up (fmrb_kernel.rb,
# "file_select"), which it did so a filename could be typed in save mode; the
# same redirection is what makes the rest of the keys reachable.

module FileSelectorMixin
  # File selector layout. Its place and size (@fsel_x, @fsel_y, @fsel_w,
  # @fsel_h) are the desktop's: fsel_place, asked every time it opens.
  FSEL_TITLE_H = 14
  FSEL_ITEM_H = 12
  FSEL_SB_W = 10
  # The buttons: the kinds of files (in the path row), a new folder
  FSEL_TYPES_W = 84
  FSEL_MKDIR_W = 72
  # The size column: "1023KB" in the 6-pixel font
  FSEL_SIZE_W = 36
  FSEL_BG = FmrbConst::THEME_WINDOW_BG
  FSEL_TITLE_BG = FmrbConst::THEME_MENU_BG
  FSEL_TEXT = FmrbConst::THEME_TEXT
  FSEL_DIR_COLOR = FmrbConst::THEME_DIR_COLOR
  FSEL_SEL_BG = FmrbConst::THEME_HIGHLIGHT
  FSEL_SIZE_COLOR = 0x49

  # start_dir: the folder the requester asked to open in ("" for none). One
  # that cannot be listed gives way to its nearest parent that can -- the
  # dialog never makes a folder; that is the asking app's to do, if it wants
  # one. app: the name of the app that asks, under which the folder it last
  # chose in is remembered. types: the extensions it wants listed, "png,bmp"
  # ("" for every file). name: what the name field starts with (save).
  def open_file_selector(requester_pid, mode = "open", start_dir = "", app = "", types = "", name = "")
    # A question left from the request this one replaces was about its file.
    fsel_drop_question unless @fsel_ask_path.empty?
    @file_selector_open = true
    @file_selector_mode = mode
    @file_selector_requester = requester_pid
    @fsel_app = app
    @fsel_note = ""
    @file_selector_dir = fsel_start_dir(start_dir, app)
    @file_selector_scroll = 0
    @file_selector_selected = -1
    @fsel_types = types.downcase
    @fsel_all_types = false
    @fsel_naming = false
    @fsel_kept_name = ""
    @fsel_btn = -1
    # The card is looked for once, when the dialog opens.
    @fsel_has_sd = dir_listable?("/mnt/sd")
    @file_selector_filename = mode == "save" ? name : ""
    @ui.set_field_text(:fsel_name, @file_selector_filename)
    # Double-click state, same shape as the launcher's: one click selects, two
    # activate. Measured in on_update ticks, not wall clock.
    @fsel_click_idx = -1
    @fsel_click_time = 0
    close_launcher
    close_dropdown
    fsel_place
    scan_file_selector_dir
    notify_overlay_state(true, @fsel_x, @fsel_y, @fsel_w, @fsel_h)
    update_composite_regions
    draw_foreground
  end

  # The screen changed its size under an open dialog.
  def fsel_resized
    fsel_drop_question unless @fsel_ask_path.empty?
    fsel_place
    notify_overlay_state(true, @fsel_x, @fsel_y, @fsel_w, @fsel_h)
    update_composite_regions
    draw_foreground
    nil
  end

  # Where the dialog opens: the folder the app named, else the one it last
  # chose in, else /home.
  def fsel_start_dir(dir, app)
    return fsel_existing_dir(dir) unless dir.empty?
    unless app.empty?
      last = app_state("file_selector")[fsel_state_key(app)]
      if last.is_a?(String)
        path = last.to_s
        return path if dir_listable?(path)
      end
    end
    fsel_existing_dir("/home")
  end

  # The app's name as a key of the state file (app_state,
  # /tmp/file_selector.state.toml: forgotten when the machine restarts, as
  # the File Manager's folder is). The Spinel desktop writes a key bare, so
  # the one sign that ends a key there goes.
  def fsel_state_key(app)
    "dir_" + app.split("=").join("_")
  end

  # dir if it can be listed, else the nearest parent that can, else "/".
  # Only absolute paths count; a trailing "/" is dropped.
  def fsel_existing_dir(dir)
    return "/" unless dir.start_with?("/")
    parts = dir.split("/").reject { |seg| seg.empty? }
    while parts.size > 0
      path = "/" + parts.join("/")
      return path if dir_listable?(path)
      parts.pop
    end
    "/"
  end

  def close_file_selector(selected_path = nil)
    return unless @file_selector_open
    mode = @file_selector_mode
    if selected_path && !@fsel_app.empty?
      save_app_state({ fsel_state_key(@fsel_app) => @file_selector_dir }, "file_selector")
    end
    @file_selector_open = false
    hide_file_selector_widgets
    @ui.flush

    # Send result back to kernel
    data = {
      "cmd" => "file_select_result",
      "target_pid" => @file_selector_requester,
      "path" => selected_path,
      "mode" => mode
    }
    send_message(FmrbConst::PROC_ID_KERNEL, FmrbConst::MSG_TYPE_APP_CONTROL, data)

    @file_selector_requester = nil
    notify_overlay_after_dialog
    update_composite_regions
    draw_foreground
  end

  def scan_file_selector_dir
    @file_selector_entries = []
    # Folders first, then files, each by name. No row for the parent: Up in
    # the column of places is that, and Left (nothing happens in "/").
    files = []
    begin
      dir = Dir.open(@file_selector_dir)
      names = []
      # "ent", not "e": this method also has "rescue => e", and Spinel types a
      # local by name across the whole method -- the loop variable became an
      # Exception, the names array a poly array of exceptions, and sort
      # crashed on the first open (ruby_writing_constraints B).
      while (ent = dir.read)
        names << ent unless ent == "." || ent == ".."
      end
      dir.close

      names.sort.each do |name|
        vpath = @file_selector_dir == "/" ? "/#{name}" : "#{@file_selector_dir}/#{name}"
        is_dir = false
        begin
          d = Dir.open(vpath)
          d.close
          is_dir = true
        rescue
        end
        # size: -1 until the row is first drawn (fsel_size_text)
        row = { name: name, is_dir: is_dir, size: -1 }
        if is_dir
          @file_selector_entries << row
        elsif fsel_type_listed?(name)
          files << row
        end
      end
    rescue => e
      Log.warn("File selector: cannot scan #{@file_selector_dir}: #{e.message}")
    end
    files.each { |f| @file_selector_entries << f }

    @file_selector_scroll = 0
    @file_selector_selected = -1
  end

  # Whether a file is of the kinds the app asked for.
  def fsel_type_listed?(name)
    return true if @fsel_all_types || @fsel_types.empty?
    fsel_type?(FmrbAssoc.extension_of(name).to_s)
  end

  # Whether ext is one of the kinds. The list is in a local on purpose: two
  # strings made in one expression are not both safe from the Spinel desktop's
  # GC, which let a file of another kind through now and then.
  def fsel_type?(ext)
    kinds = ",#{@fsel_types},"
    kinds.include?(",#{ext},")
  end

  # ---- Layout ----

  # Where the list sits and how many rows fit. Drawing, clicking and the
  # keyboard all need the same three numbers, and a keyboard selection that
  # scrolls needs max_visible in particular. bottom_y: where the name field
  # (save) and the buttons under it begin; an open dialog has the buttons only.
  def fsel_list_metrics
    bottom_y = @fsel_y + @fsel_h - (@file_selector_mode == "save" ? 32 : 18)
    list_y = fsel_places_y
    list_h = bottom_y - list_y - 2
    { bottom_y: bottom_y, list_y: list_y, list_h: list_h,
      max_visible: list_h / FSEL_ITEM_H }
  end

  # The list is right of the places, under the path row, and so are they.
  def fsel_places_y
    @fsel_y + FSEL_TITLE_H + DesktopCommonMixin::PATH_ROW_H
  end

  def fsel_list_x
    @fsel_x + DesktopCommonMixin::PLACES_W
  end

  def draw_file_selector
    return unless @file_selector_open

    x = @fsel_x
    y = @fsel_y
    w = @fsel_w

    # Window and title bar, rounded like an app's window
    draw_panel_frame(x, y, w, @fsel_h, FSEL_TITLE_H, FSEL_BG, FSEL_TITLE_BG)
    title = FmrbI18n.t(@file_selector_mode == "save" ? :save : :fsel_open)
    @gfx.draw_text_mixed(x + 4, y + 3, title, FmrbConst::THEME_TEXT_LIGHT, FSEL_TITLE_BG)
    draw_path_row(x, y + FSEL_TITLE_H, w, @file_selector_dir, @fsel_types.empty? ? 0 : FSEL_TYPES_W + 4)

    metrics = fsel_list_metrics
    if fsel_question_inside? && !@fsel_ask_path.empty?
      # The desktop's question stands where the field and the buttons were.
      fsel_hide_bottom
    else
      fsel_draw_bottom(metrics[:bottom_y])
    end
    fsel_place_types
    fsel_draw_mark

    # File list
    list_y = metrics[:list_y]
    list_h = metrics[:list_h]
    max_visible = metrics[:max_visible]
    has_scrollbar = @file_selector_entries.size > max_visible
    # The line goes on beside the field and the buttons, down to the border;
    # the keys desktop's question takes the whole width there.
    places_h = @fsel_ask_path.empty? || !fsel_question_inside? ? y + @fsel_h - 1 - list_y : list_h
    draw_places(x, list_y, places_h, @file_selector_dir, @fsel_has_sd,
                @fsel_btn < place_count(@fsel_has_sd) ? @fsel_btn : -1)
    lx = fsel_list_x
    lw = x + w - lx
    # Right edges: of the size column, and of the name before it
    size_r = x + w - FSEL_SB_W - 5
    name_w = size_r - FSEL_SIZE_W - 6 - (lx + 6)

    i = 0
    while i < max_visible
      idx = @file_selector_scroll + i
      break if idx >= @file_selector_entries.size

      entry = @file_selector_entries[idx]
      item_y = list_y + i * FSEL_ITEM_H

      if idx == @file_selector_selected
        item_w = has_scrollbar ? lw - FSEL_SB_W - 4 : lw - 4
        @gfx.fill_rect(lx + 2, item_y, item_w, FSEL_ITEM_H, FSEL_SEL_BG)
        text_color = FmrbConst::THEME_TEXT_LIGHT
        size_color = FmrbConst::THEME_TEXT_LIGHT
        text_bg = FSEL_SEL_BG
      else
        text_color = entry[:is_dir] ? FSEL_DIR_COLOR : FSEL_TEXT
        size_color = FSEL_SIZE_COLOR
        text_bg = FSEL_BG
      end

      prefix = entry[:is_dir] ? "[" : " "
      suffix = entry[:is_dir] ? "]" : ""
      label = "#{prefix}#{fit_name(entry[:name], name_w - 12)}#{suffix}"
      @gfx.draw_text_mixed(lx + 6, item_y + 2, label, text_color, text_bg)
      unless entry[:is_dir]
        size = fsel_size_text(entry)
        @gfx.draw_text_mixed(size_r - size.length * 6, item_y + 2, size, size_color, text_bg)
      end
      i += 1
    end

    unless @fsel_note.empty?
      # Over the last row, until the next key or click
      note_y = list_y + (max_visible - 1) * FSEL_ITEM_H
      @gfx.fill_rect(lx + 2, note_y, lw - FSEL_SB_W - 4, FSEL_ITEM_H, FmrbGfx::RED)
      note = FmrbI18n.truncate_to(@fsel_note, lw - FSEL_SB_W - 16)
      @gfx.draw_text_mixed(lx + 6, note_y + 2, note, FmrbGfx::WHITE, FmrbGfx::RED)
    end

    # The bar hides itself when everything fits, so has_scrollbar only
    # decides how wide a selected row is, not whether to draw one.
    # One pixel inside: the panel's border is the last column, and the bar
    # paints its whole rect -- with the background when it is not needed --
    # so sitting on the border erases it.
    @ui.move(:fsel_sb, x + w - 1 - FSEL_SB_W, list_y, FSEL_SB_W, list_h)
    @ui.set_range(:fsel_sb, @file_selector_entries.size, max_visible)
    @ui.set_value(:fsel_sb, @file_selector_scroll)
    @ui.set_visible(:fsel_sb, true)
    @ui.invalidate_all
  end

  # The size of a file, asked for when its row is first drawn: a folder of
  # many files costs nothing more to open. "-" for what has none (a device, a
  # link to nothing).
  def fsel_size_text(entry)
    size = entry[:size].to_i
    if size == -1
      begin
        size = File.size(fsel_path_of(entry[:name]))
      rescue
        size = -2
      end
      entry[:size] = size
    end
    size < 0 ? "-" : format_size(size)
  end

  # The kinds of files, at the right end of the path row.
  def fsel_place_types
    @ui.move(:fsel_types, @fsel_x + @fsel_w - 3 - FSEL_TYPES_W, @fsel_y + FSEL_TITLE_H, FSEL_TYPES_W, 12)
    @ui.set_text(:fsel_types, @fsel_all_types ? FmrbI18n.t(:fsel_all) : @fsel_types)
    @ui.set_visible(:fsel_types, !@fsel_types.empty?)
    nil
  end

  # Tab goes through the places and then these buttons: @fsel_btn counts them
  # in that order, -1 for none.
  def fsel_tab_buttons
    ids = []
    ids << :fsel_types unless @fsel_types.empty?
    ids << :fsel_mkdir if @file_selector_mode == "save" && !@fsel_naming
    ids
  end

  # The button the keyboard is on, or nil: it is on a place or the list.
  def fsel_marked_button
    i = @fsel_btn - place_count(@fsel_has_sd)
    return nil if i < 0
    fsel_tab_buttons[i]
  end

  # The frame round the button the keyboard is on (a place's: draw_places).
  def fsel_draw_mark
    id = fsel_marked_button
    if id == :fsel_types
      @gfx.draw_rect(@fsel_x + @fsel_w - 4 - FSEL_TYPES_W, @fsel_y + FSEL_TITLE_H - 1, FSEL_TYPES_W + 2, 14,
                     FmrbGfx::RED)
    elsif id == :fsel_mkdir
      @gfx.draw_rect(fsel_list_x + 5, @fsel_y + @fsel_h - 19, FSEL_MKDIR_W + 2, 14, FmrbGfx::RED)
    end
    nil
  end

  # Under the list: the name field of a save dialog, and the buttons. While a
  # new folder is being named the field is the folder's name.
  def fsel_draw_bottom(bottom_y)
    x = fsel_list_x
    r = @fsel_x + @fsel_w
    save_mode = (@file_selector_mode == "save")
    if save_mode
      label = FmrbI18n.t(@fsel_naming ? :fsel_folder : :fsel_name)
      @gfx.draw_text_mixed(x + 4, bottom_y, label, FSEL_TEXT, FSEL_BG)
      @ui.move(:fsel_name, x + 40, bottom_y - 1, r - x - 46, 10)
      # It has the keyboard as long as the dialog is up; a click on anything
      # else in here took it away.
      @ui.focus(:fsel_name)
    end
    @ui.set_visible(:fsel_name, save_mode)
    btn_y = @fsel_y + @fsel_h - 18
    @ui.move(:fsel_mkdir, x + 6, btn_y, FSEL_MKDIR_W, 12)
    @ui.set_visible(:fsel_mkdir, save_mode && !@fsel_naming)
    ok = save_mode ? FmrbI18n.t(:save) : FmrbI18n.t(:fsel_open)
    ok = FmrbI18n.t(:fsel_create) if @fsel_naming
    @ui.set_text(:fsel_ok, ok)
    @ui.move(:fsel_ok, r - 98, btn_y, 44, 12)
    @ui.set_visible(:fsel_ok, true)
    @ui.move(:fsel_cancel, r - 50, btn_y, 44, 12)
    @ui.set_visible(:fsel_cancel, true)
    nil
  end

  def build_file_selector_widgets
    @ui.scrollbar(:fsel_sb, 0, 0, FSEL_SB_W, 40, 0, 1)
    # The typed name in save mode. Its Enter is the same as pressing Save.
    @ui.text_field(:fsel_name, 0, 0, 40, 10, "", max: 48)
    @ui.button(:fsel_types, 0, 0, FSEL_TYPES_W, 12, "")
    @ui.button(:fsel_mkdir, 0, 0, FSEL_MKDIR_W, 12, FmrbI18n.t(:fsel_mkdir))
    # Open, Save or Create: fsel_draw_bottom
    @ui.button(:fsel_ok, 0, 0, 44, 12, FmrbI18n.t(:fsel_open), accent: FSEL_TITLE_BG)
    @ui.button(:fsel_cancel, 0, 0, 44, 12, FmrbI18n.t(:cancel))
    hide_file_selector_widgets
    nil
  end

  def hide_file_selector_widgets
    @ui.set_visible(:fsel_sb, false)
    @ui.set_visible(:fsel_types, false)
    fsel_hide_bottom
    @ui.focus(nil)
    nil
  end

  def fsel_hide_bottom
    @ui.set_visible(:fsel_name, false)
    @ui.set_visible(:fsel_mkdir, false)
    @ui.set_visible(:fsel_ok, false)
    @ui.set_visible(:fsel_cancel, false)
    nil
  end

  def handle_file_selector_widget(id)
    # Behind the question about overwriting nothing in here acts.
    return nil unless @fsel_ask_path.empty?
    fsel_clear_note
    @fsel_btn = -1 unless id == :fsel_sb
    fsel_press(id)
    # A button with nothing to do (Open with no row) is let go of.
    @ui.flush
    nil
  end

  # What a button does, clicked or taken with Enter.
  def fsel_press(id)
    case id
    when :fsel_sb
      @file_selector_scroll = @ui.value(:fsel_sb)
      draw_foreground
    when :fsel_types
      @fsel_all_types = !@fsel_all_types
      fsel_go_to(@file_selector_dir)
    when :fsel_mkdir
      fsel_start_naming
    when :fsel_name
      fsel_save_typed_name
    when :fsel_ok
      if @file_selector_mode == "save"
        fsel_save_typed_name
      else
        fsel_activate
      end
    when :fsel_cancel
      fsel_cancel
    end
    nil
  end

  # A place, clicked or taken with Enter.
  def fsel_go_place(i)
    if i == DesktopCommonMixin::PLACE_UP
      fsel_go_up
    else
      fsel_go_to(place_path(i))
    end
    nil
  end

  # Cancel and Esc: out of naming a folder first, then out of the dialog.
  def fsel_cancel
    if @fsel_naming
      fsel_end_naming
      draw_foreground
    else
      close_file_selector(nil)
    end
    nil
  end

  # ---- A new folder (save) ----
  #
  # The name field is lent to it: the file's name comes back when the folder
  # is made or given up.

  def fsel_start_naming
    @fsel_kept_name = @ui.field_text(:fsel_name).to_s
    @fsel_naming = true
    @ui.set_field_text(:fsel_name, "")
    draw_foreground
    nil
  end

  def fsel_end_naming
    @fsel_naming = false
    @ui.set_field_text(:fsel_name, @fsel_kept_name)
    nil
  end

  # Makes the folder and goes into it.
  def fsel_make_folder
    name = @ui.field_text(:fsel_name).to_s
    return if name.empty?
    path = fsel_path_of(name)
    if File.directory?(path)
      fsel_notice(FmrbI18n.t(:fsel_is_folder))
      return
    end
    made = false
    begin
      Dir.mkdir(path)
      made = true
    rescue
      Log.warn("File selector: cannot make #{path}")
    end
    if made
      fsel_end_naming
      fsel_go_to(path)
    else
      fsel_notice(FmrbI18n.t(:fsel_no_folder))
    end
    nil
  end

  # ---- What a selection is, and what taking it means ----
  #
  # The mouse and the keyboard reach the same four actions below, so a double
  # click and Enter cannot drift apart.

  def fsel_selected_entry
    return nil if @file_selector_selected < 0 ||
                  @file_selector_selected >= @file_selector_entries.size
    @file_selector_entries[@file_selector_selected]
  end

  def fsel_path_of(name)
    @file_selector_dir == "/" ? "/#{name}" : "#{@file_selector_dir}/#{name}"
  end

  def fsel_select(idx)
    return if idx == @file_selector_selected
    @file_selector_selected = idx
    entry = fsel_selected_entry
    # In save mode the name field follows the selection, so a file can be
    # overwritten without retyping its name.
    if entry && !entry[:is_dir] && !@fsel_naming
      @file_selector_filename = entry[:name]
      @ui.set_field_text(:fsel_name, @file_selector_filename)
    end
    draw_foreground
  end

  def fsel_go_to(dir)
    @file_selector_dir = dir
    scan_file_selector_dir
    # A fresh listing means the remembered row is meaningless.
    @fsel_click_idx = -1
    draw_foreground
    nil
  end

  # Enter, or a double click: a directory opens, a file answers the dialog. In
  # save mode a file is not the answer -- the name field is -- so Enter saves
  # unless the row under it is a directory to descend into.
  def fsel_activate
    entry = fsel_selected_entry
    if entry && entry[:is_dir]
      fsel_go_to(fsel_path_of(entry[:name]))
    elsif @file_selector_mode == "save"
      fsel_save_typed_name
    elsif entry
      close_file_selector(fsel_path_of(entry[:name]))
    end
    nil
  end

  # A name that is there already is asked about first; a folder's is refused.
  def fsel_save_typed_name
    if @fsel_naming
      fsel_make_folder
      return nil
    end
    @file_selector_filename = @ui.field_text(:fsel_name).to_s
    return if @file_selector_filename.length == 0
    @file_selector_filename = fsel_with_type(@file_selector_filename)
    path = fsel_path_of(@file_selector_filename)
    if File.directory?(path)
      fsel_notice(FmrbI18n.t(:fsel_is_folder))
    elsif File.exist?(path)
      @fsel_ask_path = path
      @fsel_ask_message = fsel_overwrite_question(@file_selector_filename)
      fsel_ask_overwrite(@fsel_ask_message)
    else
      close_file_selector(path)
    end
    nil
  end

  # The name with the first of the app's kinds as its extension, when it has
  # none of them: the file that is asked about is the one the app writes.
  def fsel_with_type(name)
    return name if @fsel_types.empty?
    ext = FmrbAssoc.extension_of(name).to_s
    return name if !ext.empty? && fsel_type?(ext)
    "#{name}.#{@fsel_types.split(",")[0]}"
  end

  def fsel_overwrite_question(name)
    question_with_name(:fsel_overwrite, name)
  end

  # The desktop's answers to fsel_ask_overwrite.
  def fsel_overwrite_confirmed
    path = @fsel_ask_path
    @fsel_ask_path = ""
    close_file_selector(path) unless path.empty?
    nil
  end

  def fsel_overwrite_cancelled
    @fsel_ask_path = ""
    nil
  end

  # What the dialog cannot do, said over its last row.
  def fsel_notice(text)
    @fsel_note = text
    draw_foreground
    nil
  end

  def fsel_clear_note
    return if @fsel_note.empty?
    @fsel_note = ""
    draw_foreground
    nil
  end

  def handle_file_selector_click(x, y)
    fsel_clear_note
    fsel_mark(-1 - @fsel_btn) if @fsel_btn >= 0
    place = place_at(x, y, @fsel_x, fsel_places_y, @fsel_has_sd)
    if place >= 0
      fsel_go_place(place)
      return
    end
    # File list
    metrics = fsel_list_metrics
    list_y = metrics[:list_y]
    max_visible = metrics[:max_visible]

    # The bar is a widget and was handled before this; a click that reaches
    # here is on the list itself.
    if x >= fsel_list_x && y >= list_y && y < list_y + max_visible * FSEL_ITEM_H
      idx = @file_selector_scroll + (y - list_y) / FSEL_ITEM_H
      if idx >= 0 && idx < @file_selector_entries.size
        # One click selects, two activate -- the launcher's rule. Navigating on
        # a single click meant a double-click (the reflex, and what the launcher
        # trains) entered a directory and then immediately acted on whatever row
        # sat under the pointer in the new listing.
        now = click_ms
        double = (idx == @fsel_click_idx) && ((now - @fsel_click_time) < DesktopCommonMixin::DOUBLE_CLICK_MS)
        @fsel_click_idx = idx
        @fsel_click_time = now

        fsel_select(idx)
        return unless double

        # In save mode a double click on a file is not the answer -- the click
        # above already put its name in the field -- so activation only
        # descends into directories there. fsel_activate reads the mode.
        entry = @file_selector_entries[idx]
        fsel_activate if entry[:is_dir] || @file_selector_mode != "save"
      end
    end
  end

  # ---- Keyboard ----
  #
  # Scancodes, not keycodes: a scancode is the HID usage ID on the device and
  # the SDL scancode in the simulator, and those are the same numbers. The
  # keycode is a character on one and an SDL keysym on the other, so `R` and
  # KEY_UP (0x52) would be the same key there.
  #
  # Tab goes to the places and the buttons and through them; Left and Right
  # move along them, Enter takes one, any other key is the list's again.
  #
  # Returns true when the key was the dialog's, so the caller knows whether to
  # pass it on to the filename field.
  def handle_file_selector_key(scancode, character)
    fsel_clear_note
    if scancode == FmrbConst::KEY_TAB
      fsel_mark(1)
      return true
    end
    if @fsel_btn >= 0
      return true if fsel_button_key(scancode)
      @fsel_btn = -1
    end
    case scancode
    when FmrbConst::KEY_UP    then fsel_move_selection(-1)
    when FmrbConst::KEY_DOWN  then fsel_move_selection(1)
    when FmrbConst::KEY_PGUP  then fsel_move_selection(-fsel_list_metrics[:max_visible])
    when FmrbConst::KEY_PGDN  then fsel_move_selection(fsel_list_metrics[:max_visible])
    when FmrbConst::KEY_HOME  then fsel_move_to(0)
    when FmrbConst::KEY_END   then fsel_move_to(@file_selector_entries.size - 1)
    when FmrbConst::KEY_ENTER then fsel_activate
    when FmrbConst::KEY_ESC   then fsel_cancel
    when FmrbConst::KEY_RIGHT
      entry = fsel_selected_entry
      fsel_go_to(fsel_path_of(entry[:name])) if entry && entry[:is_dir]
    when FmrbConst::KEY_LEFT then fsel_go_up
    when FmrbConst::KEY_BACKSPACE
      # In save mode backspace belongs to the name being typed.
      return false if @file_selector_mode == "save"
      fsel_go_up
    else
      return false if @file_selector_mode == "save"
      return fsel_jump(character)
    end
    true
  end

  # On to the next place or button, or back to the one before; past the last the
  # keyboard is the list's again.
  def fsel_mark(step)
    n = @fsel_btn + step
    n = -1 if n >= place_count(@fsel_has_sd) + fsel_tab_buttons.size || n < 0
    @fsel_btn = n
    draw_foreground
    nil
  end

  # A key while a place or a button is marked. False: it is the list's.
  def fsel_button_key(scancode)
    if scancode == FmrbConst::KEY_RIGHT
      fsel_mark(1)
    elsif scancode == FmrbConst::KEY_LEFT
      fsel_mark(-1)
    elsif scancode == FmrbConst::KEY_ESC
      @fsel_btn = -1
      draw_foreground
    elsif scancode == FmrbConst::KEY_ENTER
      id = fsel_marked_button
      place = @fsel_btn
      # The kinds of files stay marked: the next Enter is the way back.
      @fsel_btn = -1 unless id == :fsel_types
      if id
        fsel_press(id)
      else
        fsel_go_place(place)
      end
    else
      return false
    end
    true
  end

  # A letter or a digit in an open dialog: on to the next name that begins
  # with it, round from the last to the first.
  def fsel_jump(character)
    c = fsel_lower(character)
    return false unless (c >= 97 && c <= 122) || (c >= 48 && c <= 57)
    size = @file_selector_entries.size
    from = @file_selector_selected
    i = 1
    while i <= size
      idx = (from + i) % size
      name = @file_selector_entries[idx][:name].to_s
      if name.bytesize > 0 && fsel_lower(name.getbyte(0)) == c
        fsel_move_to(idx)
        return true
      end
      i += 1
    end
    true
  end

  def fsel_lower(c)
    c >= 65 && c <= 90 ? c + 32 : c
  end

  def fsel_go_up
    fsel_go_to(parent_dir(@file_selector_dir)) unless @file_selector_dir == "/"
    nil
  end

  def fsel_move_selection(delta)
    return if @file_selector_entries.size == 0
    # Nothing selected yet (the dialog opens that way for the mouse): the first
    # key press lands on the top row rather than moving from nowhere.
    from = @file_selector_selected
    if from < 0
      from = delta > 0 ? -1 : 0
    end
    fsel_move_to(from + delta)
  end

  def fsel_move_to(idx)
    size = @file_selector_entries.size
    return if size == 0
    idx = 0 if idx < 0
    idx = size - 1 if idx >= size
    fsel_reveal(idx)
    fsel_select(idx)
  end

  # One row up (-1) or down (+1), the shape the file manager's own scroll has.
  # Used by the wheel; the bar has its own path through the widget value.
  def fsel_scroll(direction)
    return unless @file_selector_open && @fsel_ask_path.empty?
    max_visible = fsel_list_metrics[:max_visible]
    total = @file_selector_entries.size
    if direction > 0 && @file_selector_scroll + max_visible < total
      @file_selector_scroll += 1
      draw_foreground
    elsif direction < 0 && @file_selector_scroll > 0
      @file_selector_scroll -= 1
      draw_foreground
    end
    nil
  end

  # Scroll just enough to bring a row into view. Called before the selection
  # changes so one redraw shows both.
  def fsel_reveal(idx)
    max_visible = fsel_list_metrics[:max_visible]
    scroll = @file_selector_scroll
    if idx < scroll
      scroll = idx
    elsif idx >= scroll + max_visible
      scroll = idx - max_visible + 1
    end
    scroll = 0 if scroll < 0
    return if scroll == @file_selector_scroll
    @file_selector_scroll = scroll
    draw_foreground
  end

  def hit_file_selector?(x, y)
    x >= @fsel_x && x < @fsel_x + @fsel_w &&
      y >= @fsel_y && y < @fsel_y + @fsel_h
  end
end
