# The app store: the same Ruby on Retro, on Modern and in the browser.
#
# Fetching goes through FmrbNet.request, which is asked from on_update rather
# than waited on, so the browser (whose tasks are cooperative) keeps drawing
# while the page fetches. Apps land in /app/usr/<id>/, which is where the
# launcher's third-level scan looks and, in the browser, one of the two
# directories that survive a reload.
#
# An app's files may sit in directories below its own ("assets/a.png"). Each
# file is written as it arrives into a hidden directory beside the app's,
# /app/usr/.<id>.part/, and that directory takes the app's place only once
# every file is there and the whole app matches the list's digest -- so the
# store holds a few KB at a time however large the files are, and an install
# that fails leaves the app that was there as it was (doc/appstore_dirs,
# doc/store_stream_ja).
#
# Three faces, because a 320x240 window cannot hold two lists side by side:
# "find" is the published lists, "installed" is what is on this machine, and
# "lists" is where the lists are read from. They are the tabs at the top;
# what can be done with the selected row is under what is written about it
# (doc/rack_server N13, appstore_draw.rb).
#
# Lists (doc/archive/launcher_curation L5s): the main one (the official list, or the
# URL in BASE_FILE in its place) and any the user added, one URL a line in
# SOURCES_FILE. Each is read and they are shown together, the main one's
# apps first. The same app id in two lists is two rows: the main list's
# first, the other one's marked with where it comes from. An install records
# the list it came from in the installed .app.toml (store_source, left out
# for the main list), and the update mark compares with that list.
#
# An app marked stage = "dev" in its list is shown only when the user has
# turned on "Dev apps in Store" in Config (DEV_FILE), and is marked [dev];
# once installed it is under "Installed" whatever the setting.
#
# combine: ../kernel/system_desktop/app_deps.rb common/fmrb_gems.rb
#
# The line above puts FmrbAppDeps in front of this file: which installed
# apps need another, and the question before removing it. The desktop's
# launcher asks the same through the same file. And FmrbGems: Ruby gems
# (doc/rack_server N4). A list may name gems as well as apps (its G and H
# records); on the machines that can load them (FmrbGems.supported?) they
# are rows after the apps, marked [gem], installed with what they need to
# the SD card or this machine's storage (the place choice beside Install
# says which, when a card is in), through the same installer as the shell's gem
# command (appstore_gems.rb holds the store's side of it).
#
# Where apps go (doc/rack_server N9b): to the SD card, /mnt/sd/app/usr/<id>/,
# when a card is in, else to /app/usr/<id>/; the place choice beside
# Install ("to: SD / int.") picks this machine's storage instead. An app the
# list does not mark sd_ok (one that names /app/usr in its code, so it
# would not find its own files on the card) goes to this machine's storage,
# after a confirm that says so. An update goes where the app is. An app in
# both places is the one in /app/usr (the launcher shows that one too); its
# row is marked +SD and Remove SD takes the card's copy away (doc/rack_server
# N12). The gems an app uses go where the app goes.
#
# A link of the browser page may name an app (?app=<id>): the store then
# opens as one screen that gets the app from the official list, starts it
# and closes (appstore_link.rb).
#
# The words: a sentence is written in both languages where it is said (tr,
# appstore_draw.rb), and only the one shown becomes a String. What names a
# thing (an app, a gem, a URL) and an exception's own text stay as they are.
#
# The store is in parts, the files of appstore/, which the build puts in
# front of this file (main/ruby/compile_ruby_to_bytecode.cmake): the
# constants (appstore_const.rb), the lists and reading them (appstore_lists.rb),
# the file what they say is kept in (appstore_file.rb),
# the window and its drawing (appstore_draw.rb), whether an app fits here and
# what it needs (appstore_fit.rb), the pictures (appstore_pictures.rb),
# installing and removing (appstore_install.rb), an install's files on their
# way in (appstore_stage.rb), the gems (appstore_gems.rb) and an app named by a
# link (appstore_link.rb). This file holds
# the app's life: starting, the events, the confirm and on_update. The parts
# reopen this class rather than being mixins like the gems' one: a module
# each cost the VM pool 1.3 KB more than reopening (measured on the sim's
# Modern, 2026-12-21).

class AppStoreApp < FmrbApp
  include AppStoreGemsMixin

  def on_create
    @env = detect_env
    @info = ENV_INFO[@env] || ENV_INFO["modern"]
    @info = modern_info if @env == "modern"
    @face = :find              # :find or :installed
    @list = nil                # the lists' apps and gems (AppStoreList)
    @held = nil                # the list before it, while an install reads it
    @view = nil                # which apps are rows (app_row_count)
    @row = nil                 # the selected row's record, and its number
    @row_i = 0
    @sel = 0
    @scroll = 0
    @note = ""
    @job = nil                 # an install in progress
    @queue = []                # the apps to install after @job (dependencies first)
    @installed = []            # the apps of this install that are already in
    @confirm = nil             # the removal waiting for Yes or No
    @pic = nil                 # the pictures being shown (open_pictures)
    @inst = {}                 # app id -> [version, list URL] or false
    @src_sel = 0               # the selected row of the "lists" face
    @url_head = ""             # what the bar's field has scrolled off its left
    @gems_ok = FmrbGems.supported?
    FmrbGems.follow_language
    @gem_inst = nil            # FmrbGems.installed, until something changes it
    @gem_job = nil             # an FmrbGemInstall in progress
    @card = FmrbGems.sd?
    @sd = @gems_ok && @card
    @gem_to = @sd ? "sd" : "internal"
    @app_to = @card ? "sd" : "internal"
    sweep_leftovers
    @link = take_link         # the app a link names (appstore_link.rb)
    @ui = FmrbUI.new(self)
    build_ui
    start_fetch
    draw_screen
  end

  # FmrbUI's widgets stay where they were built, so a new size builds them
  # again (the face, the URL on the bar and the selection carry over), keeps
  # the selection in sight and draws everything once.
  def on_resize(w, h)
    url = url_text
    f = @ui ? @ui.focused : :tabs
    detach_ui(@ui) if @ui
    @ui = FmrbUI.new(self)
    build_ui
    @ui.focus(f)
    set_url(url)
    keep_sel_visible
    draw_screen
  end

  def keep_sel_visible
    n = rows_visible
    @scroll = @sel - n + 1 if @sel >= @scroll + n
    @scroll = @sel if @sel < @scroll
    @scroll = 0 if @scroll < 0
  end

  # The environment an app declares in app_env. HW_FAMILY stands in for a
  # family in the simulator and in the browser, so it cannot say "web" on its
  # own; BOARD is what does.
  def detect_env
    return "web" if ::FmrbConst::BOARD == "wasm"
    ::FmrbConst::HW_FAMILY
  end

  # Modern's screen is the resolution chosen in Config (426x240 or 640x360,
  # doc/modern_resolution) or the CoreP4X's 480x480 (doc/corep4x), which is
  # display_width / display_height in system_conf; the kernel boots anything
  # else as 426x240, and so does this.
  def modern_info
    info = ENV_INFO["modern"]
    w = conf_int("display_width")
    h = conf_int("display_height")
    return info unless (w == 640 && h == 360) || (w == 480 && h == 480)
    { w: w, h: h, pool: info[:pool], large: info[:large] }
  end

  # One top-level `key = number` of system_conf, or nil. No Regexp here, so
  # the lines are walked.
  def conf_int(key)
    text = begin
      File.read("/etc/system_conf.toml")
    rescue
      nil
    end
    return nil unless text
    text.split("\n").each do |raw|
      line = raw.strip
      return nil if line.start_with?("[")
      idx = line.index("=")
      next unless idx
      next unless line[0, idx].strip == key
      v = line[idx + 1, line.length - idx - 1].to_s
      hash = v.index("#")
      v = v[0, hash] if hash
      return v.strip.to_i
    end
    nil
  end

  # ---- the selection ------------------------------------------------------

  def current
    n = row_count
    return nil if n == 0
    @sel = n - 1 if @sel >= n
    unless @row && @row_i == @sel
      @row = row_at(@sel)
      @row_i = @sel
    end
    @row
  end

  # ---- the confirm --------------------------------------------------------
  #
  # The desktop's confirm, inside this window: a box titled "Confirm", the
  # question, and Yes (green) / No. Enter is Yes, Esc is No; the rest of the
  # window does not answer while it is open.


  def confirm_box
    return gems_confirm_box if @confirm && @confirm[:gems]
    w = area_w - 16
    w = 220 if w > 220
    h = 70
    [(area_w - w) / 2, list_y + 2, w, h]
  end

  # c: the confirm as a whole, when it asks more than a removal (an app with
  # gems to put in, appstore_gems.rb)
  def open_confirm(a, users, c = nil)
    @confirm = c || { app: a, users: users }
    # The confirm has the keys now: the tabs' mark goes until it closes.
    @ui.focus(nil)
    x, y, w, h = confirm_box
    by = y + h - BAR_H - 4
    @ui.move(:c_yes, x + w / 2 - CONFIRM_BTN_W - 6, by, CONFIRM_BTN_W, BAR_H)
    @ui.move(:c_no, x + w / 2 + 6, by, CONFIRM_BTN_W, BAR_H)
    @ui.set_visible(:c_yes, true)
    @ui.set_visible(:c_no, true)
  end

  def close_confirm(yes)
    c = @confirm
    @confirm = nil
    @ui.set_visible(:c_yes, false)
    @ui.set_visible(:c_no, false)
    @ui.focus(:tabs)
    return close_gems_confirm(c, yes) if c[:gems]
    if c[:not_sd]
      yes ? install_checked(c[:plan]) : (@note = tr("not installed", "インストールしませんでした"))
      return
    end
    if c[:sd_copy]
      yes ? remove_sd_copy_files(c[:app]) : (@note = tr("kept the copy on SD", "SD の方を残しました"))
      return
    end
    if yes
      gem_row?(c[:app]) ? remove_gem_files(c[:app]) : remove_files_of(c[:app])
    else
      name = plain_name(c[:app])
      @note = tr("kept #{name}", "#{name} を残しました")
    end
  end

  def draw_confirm
    x, y, w, h = confirm_box
    cols = (w - 8) / 6
    @gfx.fill_rect(x, y, w, h, theme_bg)
    @gfx.draw_rect(x, y, w, h, theme_border)
    @gfx.fill_rect(x + 1, y + 1, w - 2, 12, FmrbConst::THEME_MENU_BG)
    put_text(x + 4, y + 3, tr("Confirm", "確認"), theme_fg_light, FmrbConst::THEME_MENU_BG)
    c = @confirm
    return draw_gems_confirm(x, y, cols) if c[:gems]
    name = plain_name(c[:app])
    lines = if c[:not_sd]
              [tr("Install to this machine, not SD?", "SD でなく本体に入れますか?"),
               tr("Not marked for the SD card:", "SD に入れられる印の無いアプリ:"), c[:not_sd].join(", ")]
            elsif c[:sd_copy]
              [tr("Remove the copy on SD?", "SD の方を削除しますか?"), name,
               tr("This machine's copy stays.", "本体の方は残ります。")]
            elsif gem_row?(c[:app])
              gem_question_lines(name, c[:users])
            else
              FmrbAppDeps.question_lines(name, c[:users], ja?)
            end
    i = 0
    while i < lines.size
      put_text(x + 4, y + 17 + i * 10, fit_text(lines[i], cols * 6), theme_fg)
      i += 1
    end
  end

  # ---- events -------------------------------------------------------------

  def on_event(ev)
    return confirm_event(ev) if @confirm
    return link_event(ev) if @link
    return picture_event(ev) if @pic
    t = ev[:type]
    # Left or Right after Esc took the focus away: back to the tabs, and the
    # key turns them.
    if t == :key_down && @ui.focused.nil?
      sc = ev[:scancode]
      @ui.focus(:tabs) if sc == FmrbConst::KEY_LEFT || sc == FmrbConst::KEY_RIGHT
    end
    id = @ui.handle(ev)
    if id
      case id
      when :tabs
        i = @ui.value(:tabs)
        set_face(i == 0 ? :find : (i == 1 ? :installed : :sources))
      when :b_go       then a = current; gem_row?(a) ? start_gem_install(a) : (start_install(a) if a)
      when :b_del      then a = current; gem_row?(a) ? remove_gem(a) : (remove_app(a) if a)
      when :b_sd_del   then remove_sd_copy(current)
      when :s_url, :s_add then add_source
      when :s_del      then remove_source
      when :s_def      then default_sources
      when :s_main     then edit_main
      end
      keep_tabs_focus(id)
      # An app's own buttons leave the rest of the window as it is
      if id == :b_go || id == :b_del || id == :b_sd_del
        refresh
      else
        draw_screen
      end
      return
    end
    if @face == :sources && t == :key_down
      # A key typed into the bar: the field scrolls, the wrapped copy under
      # the list follows, and the whole face when it takes or gives back a
      # row of the list.
      scroll_url
      if url_lines.size != @url_n.to_i
        draw_screen
      else
        draw_url_lines
        @ui.flush
        @gfx.present
      end
      return
    end
    if @face != :sources
      if t == :key_down
        sc = ev[:scancode]
        move_sel(-1) if sc == FmrbConst::KEY_UP
        move_sel(1) if sc == FmrbConst::KEY_DOWN
        # The tabs' mark when the key moved the focus (Esc, or Left / Right
        # back to the tabs at an end); nothing is drawn otherwise.
        @ui.flush
        if sc == FmrbConst::KEY_SPACE && pictures? && !gem_row?(current)
          open_pictures
          draw_screen
        end
        return
      end
      if t == :mouse_wheel
        d = ev[:delta].to_i
        move_sel(d > 0 ? -1 : 1) if d != 0
        return
      end
    end
    return unless t == :mouse_up && ev[:button] == 1
    y = ev[:y]
    # Reload and Pictures beside the tabs, and the place an install goes:
    # drawn by the store rather than FmrbUI's widgets, so their clicks land
    # here
    if tab_row_click(ev[:x].to_i, y) || choice_click(ev[:x].to_i, y)
      draw_screen
      return
    end
    return if y < list_y || y >= list_y + list_h
    if @face == :sources
      i = (y - list_y) / ROW_H
      return if i >= @sources.size
      @src_sel = i
      draw_screen
      return
    end
    idx = @scroll + ((y - list_y) / row_h)
    return if idx >= row_count
    return if idx == @sel
    select(idx)
  end

  # Up / Down and the wheel: the selection, one row, and the list scrolls
  # to keep it in sight -- the lists together are longer than a window.
  def move_sel(d)
    idx = @sel + d
    return if idx < 0 || idx >= row_count
    if idx < @scroll || idx >= @scroll + rows_visible
      @sel = idx
      @scroll = idx < @scroll ? idx : idx - rows_visible + 1
      # The rows and what is written about the selection, not the window:
      # the tabs, the buttons and the frame did not move.
      draw_list
      draw_detail
      @gfx.present
    else
      select(idx)
    end
  end

  # After a widget acted: a button took the focus away, and the URL field
  # is done once Enter added its list (the field is empty again; a URL that
  # was refused stays there to be put right). The tabs take it back, except
  # while the confirm is open (it gives it back when it closes).
  def keep_tabs_focus(id)
    return if @confirm
    f = @ui.focused
    @ui.focus(:tabs) if f.nil? || (id == :s_url && url_text.empty?)
  end

  def set_face(f)
    @face = f
    view_changed
    @sel = 0
    @scroll = 0
    @ui.set_value(:tabs, face_index)
    show_face_widgets
  end

  # While the confirm is open only its answers count: Yes or Enter, No or Esc.
  # A click outside the box is not handed to FmrbUI at all, so the buttons
  # and tabs under it neither act nor change.
  def confirm_event(ev)
    yes = nil
    t = ev[:type]
    if t == :key_down
      sc = ev[:scancode]
      yes = true if sc == FmrbConst::KEY_ENTER
      yes = false if sc == FmrbConst::KEY_ESC
    elsif t == :mouse_down || t == :mouse_up
      x, y, w, h = confirm_box
      ex = ev[:x].to_i
      ey = ev[:y].to_i
      return if ex < x || ex >= x + w || ey < y || ey >= y + h
      id = @ui.handle(ev)
      yes = true if id == :c_yes
      yes = false if id == :c_no
    end
    return if yes.nil?
    close_confirm(yes)
    draw_screen
  end

  # Moving the selection repaints two rows and the detail area, not the
  # window. A full redraw was 300-440 ms on a board while the list had its
  # thumbnails, and that wait is what looked like a flicker.
  def select(idx)
    was = @sel
    draw_row(row_at(was), 0, row_y(was), false) if row_visible?(was)
    @sel = idx
    draw_row(current, 0, row_y(idx), true)
    draw_detail
    @gfx.present
  end

  def on_update
    if @req && @req.done?
      load_registry(@req, @fetch_i)
      @fetch_i += 1
      @req = nil
      if @fetch_i < @sources.size
        @req = request_list(@fetch_i)
      else
        finish_fetch
      end
      refresh
    end
    if @job
      job = @job
      before = job[:idx]
      step_install
      if !job.equal?(@job)
        # In, failed, or on to the next app: the rows' marks may differ
        refresh
      elsif job[:idx] != before
        draw_progress
      end
    end
    step_gem_install if @gem_job
    step_link if @link
    draw_screen if step_picture
    drop_held_list
    80
  end

  def on_destroy
    @list.drop if @list
    @held.drop if @held
  end

end

