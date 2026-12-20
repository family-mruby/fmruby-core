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
# store holds one file at a time however large the app is, and an install
# that fails leaves the app that was there as it was (doc/appstore_dirs).
#
# Three faces, because a 320x240 window cannot hold two lists side by side:
# "find" is the published lists, "installed" is what is on this machine, and
# "lists" is where the lists are read from.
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
# the SD card or this machine's storage (the button beside Remove says
# which, when a card is in), through the same installer as the shell's gem
# command (appstore_gems.rb holds the store's side of it).
#
# Where apps go (doc/rack_server N9b): to the SD card, /mnt/sd/app/usr/<id>/,
# when a card is in, else to /app/usr/<id>/; the button after Pictures
# ("To SD" / "To int.") picks this machine's storage instead. An app the
# list does not mark sd_ok (one that names /app/usr in its code, so it
# would not find its own files on the card) goes to this machine's storage,
# after a confirm that says so. An update goes where the app is. An app in
# both places is the one in /app/usr (the launcher shows that one too). The
# gems an app uses go where the app goes.

class AppStoreApp < FmrbApp
  include AppStoreGemsMixin
  DEFAULT_BASE = "https://raw.githubusercontent.com/family-mruby/family-mruby-apps/main/"
  # Somewhere else to shop, for anyone trying a list before it is published
  # (and for checking that the digest actually refuses a bad one). One line
  # holding a URL that ends in a slash.
  BASE_FILE = "/home/appstore_base.txt"
  # More lists, one URL a line, read beside the main one. Written by the
  # "Lists" face.
  SOURCES_FILE = "/home/appstore_sources.txt"
  # "1" when apps in development are listed. Written by Config.
  DEV_FILE = "/home/appstore_show_dev.txt"
  # The key an install adds to the app's .app.toml when it came from a list
  # other than the main one.
  SOURCE_KEY = "store_source"
  INSTALL_ROOT = "/app/usr"
  SD_INSTALL_ROOT = "/mnt/sd/app/usr"
  CACHE_PATH = "/var/cache/launcher_index"

  ROW_H = 11
  TAB_H = 16
  # Somewhere the display side can be handed a file. /cache is what the rest
  # of the system uses for exactly this.
  PIC_DIR = "/cache/app/appstore"
  # The largest picture file the store takes from a list (what the official
  # list's validate allows, doc/store_pictures). It is held in the VM pool
  # while it is written out, and no display side reads a larger one.
  PIC_MAX_BYTES = 65536

  # What each machine gives an app, from fmrb_mem_config.h and the display
  # settings. The store has to know these to answer "does this fit here".
  ENV_INFO = {
    "retro"  => { w: 320, h: 240, pool: 500,  large: 1024 },
    "modern" => { w: 426, h: 240, pool: 1024, large: 2048 },
    "web"    => { w: 426, h: 240, pool: 1536, large: 3072 },
  }

  def base
    return @base if @base
    b = begin
      line = File.read(BASE_FILE).strip
      (line && !line.empty?) ? line : DEFAULT_BASE
    rescue
      DEFAULT_BASE
    end
    b = b + "/" unless b.end_with?("/")
    @base = b
  end

  # [main list, the lists the user added...], each a URL ending in a slash.
  def load_sources
    list = [base]
    text = begin
      File.exist?(SOURCES_FILE) ? File.read(SOURCES_FILE).to_s : ""
    rescue
      ""
    end
    lines = text.split("\n")
    i = 0
    while i < lines.size
      u = source_url(lines[i])
      i += 1
      list << u if u && !list.include?(u)
    end
    list
  end

  # A line of SOURCES_FILE (or what was typed) as a list URL, or nil when it
  # is not one. The quote would break the line written into .app.toml.
  def source_url(line)
    u = line.to_s.strip
    return nil if u.empty? || u.start_with?("#") || u.include?("\"") || u.include?(" ")
    return nil unless u.start_with?("http://") || u.start_with?("https://")
    u.end_with?("/") ? u : u + "/"
  end

  def save_sources
    extra = @sources[1, @sources.size - 1] || []
    if extra.empty?
      File.delete(SOURCES_FILE) if File.exist?(SOURCES_FILE)
    else
      File.write(SOURCES_FILE, extra.join("\n") + "\n")
    end
    true
  rescue => e
    @note = "cannot write #{SOURCES_FILE}: #{e.message}"
    false
  end

  def read_show_dev
    return false unless File.exist?(DEV_FILE)
    File.read(DEV_FILE).to_s.strip == "1"
  rescue
    false
  end

  # What a row says about the list it came from: nothing for the main list,
  # otherwise the host -- or, for a GitHub raw URL, whose repository it is.
  def source_name(url)
    return "" if url.nil? || url == base
    rest = url
    k = rest.index("://")
    rest = rest[k + 3, rest.length - k - 3].to_s if k
    parts = rest.split("/")
    if parts[0] == "raw.githubusercontent.com" && parts.size > 1
      return parts[1].to_s
    end
    parts[0].to_s
  end

  def main_source?(a)
    a["src"] == base
  end

  # No pictures in the list (doc/store_pictures, 2026-12-15): the selected
  # app's pictures are shown at their size over the window, one at a time,
  # when Space or Pictures asks for them -- and fetched only then.
  #
  # Retro has none at all. Its display is on the far side of a UART and every
  # picture has to cross it before it can be drawn, which is not worth it to
  # look at a list.
  def pictures?
    @env != "retro"
  end

  def row_h
    ROW_H
  end

  def on_create
    @env = detect_env
    @info = ENV_INFO[@env] || ENV_INFO["modern"]
    @info = modern_info if @env == "modern"
    @face = :find              # :find or :installed
    @apps = []
    @sel = 0
    @scroll = 0
    @note = "fetching the list..."
    @job = nil                 # an install in progress
    @queue = []                # the apps to install after @job (dependencies first)
    @installed = []            # the apps of this install that are already in
    @confirm = nil             # the removal waiting for Yes or No
    @pic = nil                 # the pictures being shown (open_pictures)
    @inst = {}                 # app id -> [version, list URL] or false
    @src_sel = 0               # the selected row of the "lists" face
    @url_head = ""             # what the bar's field has scrolled off its left
    @gems_ok = FmrbGems.supported?
    @gems = []                 # the lists' gems (FmrbGems.take_record)
    @gem_inst = nil            # FmrbGems.installed, until something changes it
    @gem_job = nil             # an FmrbGemInstall in progress
    @card = FmrbGems.sd?
    @sd = @gems_ok && @card
    @gem_to = @sd ? "sd" : "internal"
    @app_to = @card ? "sd" : "internal"
    sweep_leftovers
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
    detach_ui(@ui) if @ui
    @ui = FmrbUI.new(self)
    build_ui
    @ui.set_on(:f_find, @face == :find)
    @ui.set_on(:f_inst, @face == :installed)
    @ui.set_on(:f_src, @face == :sources)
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

  # Read every list again, from the first. The lists and the dev setting are
  # read again too: Config may have changed the setting since.
  def start_fetch
    # The pictures kept from the lists read before may be out of date now.
    sweep_pictures
    @sources = load_sources
    @show_dev = read_show_dev
    @apps = []
    @gems = []
    @gem_inst = nil
    @inst = {}
    @fetch_i = 0
    @fetch_errors = []
    @sel = 0
    @scroll = 0
    @note = "fetching the list..."
    @req = FmrbNet.request(@sources[0] + "registry.tsv")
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
  # All user-area relative, for FmrbUI. Two, not one: a widget draws its own
  # frame on its first row, so at 1 that frame lands against the title bar and
  # nothing shows between them. At 2 there is one row of background, which is
  # the pixel that was wanted. (Measured off a screenshot -- see the note on
  # coordinates below; guessing at spacing here has been wrong twice.)
  TABS_TOP = 2
  TAB_ROW_H = TAB_H - 2
  BAR_TOP = TABS_TOP + TAB_ROW_H + 4
  BAR_H = 16
  # One width for all of them, so the four at the top left are a block rather
  # than four sizes in a row. 66 is the longest label ("Installed", nine
  # characters at 6 px) with room around it.
  BTN_W = 66
  BTN_GAP = 4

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

  # The area under the list: a head line, the description on two lines and
  # the note on two.
  DETAIL_H = 51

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
    @gem_btn = [gem && @sd, !lists && pictures? && !gem, app_to]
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

  # The "lists" face: the main list, then the ones added, each with the
  # name its apps are marked with.
  def draw_sources
    y = list_y
    w = area_w
    @gfx.fill_rect(0, y, w, list_h, theme_bg)
    @src_sel = 0 if @src_sel >= @sources.size
    i = 0
    n = rows_visible - url_lines.size
    while i < n && i < @sources.size
      u = @sources[i]
      label = i == 0 ? "main" : source_name(u)
      line = "#{label}: #{u}"[0, row_cols].to_s
      ry = y + i * ROW_H
      @gfx.draw_text(2, ry + 1, i == @src_sel ? ">" : " ", theme_fg, theme_bg)
      @gfx.draw_text(20, ry + 1, line, theme_fg, theme_bg)
      i += 1
    end
    draw_url_lines
    cols = area_w / 6
    note = @note.to_s
    dy = note_y
    @gfx.fill_rect(0, dy, w - resize_corner, 20, theme_bg)
    @gfx.draw_text(2, dy, note[0, cols].to_s, theme_fg, theme_bg)
    rest = note.length > cols ? note[cols, (w - resize_corner - 2) / 6].to_s : ""
    @gfx.draw_text(2, dy + 10, rest, theme_fg, theme_bg)
  end

  # The bar's field shows only the start of what is typed (FmrbUI's field
  # does not scroll sideways), and a list URL is longer than the field on
  # every machine. While it does not fit, the whole of it is written out at
  # the foot of the list, wrapped, so the end -- where the typing is -- shows.
  def url_lines
    text = url_text
    return [] if text.length <= url_room
    cols = (area_w - resize_corner - 4) / 6
    lines = []
    i = 0
    while i < text.length
      lines << text[i, cols].to_s
      i += cols
    end
    lines
  end

  # The bar's field does not scroll sideways, and a URL is longer than it
  # (FmrbUI draws a longer text past the box). So the store scrolls it: the
  # field holds the end of the URL, the part typed last, and what went off
  # its left edge waits in @url_head. The URL is the two together.
  URL_MAX = 120

  def url_room
    (area_w - BTN_W - BTN_GAP - 4) / 6 - 1
  end

  def url_text
    @url_head + @ui.field_text(:s_url).to_s
  end

  def set_url(text)
    @url_head = ""
    @ui.set_field_text(:s_url, text)
    scroll_url
  end

  # After a key: keep the field's text within the box, taking characters
  # off its left into @url_head, or back from there after a Backspace.
  def scroll_url
    t = @ui.field_text(:s_url).to_s
    room = url_room
    whole = @url_head + t
    whole = whole[0, URL_MAX].to_s if whole.length > URL_MAX
    keep = whole.length > room ? room : whole.length
    head = whole[0, whole.length - keep].to_s
    tail = whole[whole.length - keep, keep].to_s
    return if head == @url_head && tail == t
    @url_head = head
    @ui.set_field_text(:s_url, tail)
  end

  def draw_url_lines
    lines = url_lines
    @url_n = lines.size
    return if lines.empty?
    lines = lines[lines.size - 3, 3] if lines.size > 3
    y = list_y + list_h - lines.size * ROW_H
    @gfx.fill_rect(0, y, area_w, lines.size * ROW_H, theme_bg)
    i = 0
    while i < lines.size
      @gfx.draw_text(2, y + i * ROW_H + 1, lines[i], theme_fg, theme_bg)
      i += 1
    end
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

  # ---- the list -----------------------------------------------------------

  def current
    items = shown
    return nil if items.empty?
    @sel = items.size - 1 if @sel >= items.size
    items[@sel]
  end

  def fits?(a)
    blocked_reason(a).nil?
  end

  # Every field arrives as a string from the list, and an empty one means
  # "not said" rather than zero.
  def num(a, key)
    v = a[key]
    return nil if v.nil?
    v = v.to_s
    return nil if v.empty?
    v.to_i
  end

  # nil when it can run here, otherwise the reason in one short line.
  def blocked_reason(a)
    if os_too_old?(a)
      return "needs firmware #{a['min_os']}+ (this: #{os_version})"
    end
    mw = num(a, "min_width")
    return "needs #{mw}px wide" if mw && mw > @info[:w]
    mh = num(a, "min_height")
    return "needs #{mh}px tall" if mh && mh > @info[:h]
    kb = heap_kb(a)
    return "needs #{kb}KB heap" if kb && kb > @info[:large]
    gems_blocked(a)
  end

  # True when the list names the machines the app was run on and this kind is
  # not among them. Shown as a note only (2026-12-12): it does not block.
  def unchecked_here?(a)
    envs = a["env"]
    envs.is_a?(Array) && !envs.empty? && !envs.include?(@env)
  end

  # ---- the firmware version ----------------------------------------------

  def os_version
    ::FmrbConst::OS_VERSION.to_s
  end

  # True when the app says it needs a newer firmware than this one. An app
  # that says nothing (min_os empty) runs on any.
  def os_too_old?(a)
    want = a["min_os"].to_s
    return false if want.empty?
    version_cmp(os_version, want) < 0
  end

  # -1, 0 or 1, comparing "3.2.0" with "3.10.1" part by part as numbers.
  # A part's leading digits are its number ("0-dev" is 0); a missing part
  # is 0.
  def version_cmp(x, y)
    xs = x.split(".")
    ys = y.split(".")
    n = xs.size > ys.size ? xs.size : ys.size
    i = 0
    while i < n
      a = version_part(xs[i])
      b = version_part(ys[i])
      return -1 if a < b
      return 1 if a > b
      i += 1
    end
    0
  end

  def version_part(s)
    return 0 if s.nil?
    n = 0
    i = 0
    while i < s.bytesize
      c = s.getbyte(i)
      break if c < 48 || c > 57
      n = n * 10 + (c - 48)
      i += 1
    end
    n
  end

  # ---- dependencies -------------------------------------------------------
  #
  # An app may need others installed beside it (the AREA512 games need
  # AREA512 Launcher, which holds the layer they run on). Installing it puts
  # in the ones that are missing first, without asking; the details say so
  # beforehand. Removing it leaves them. Removing one of them asks first when
  # an installed app still uses it (doc/area512_compat A5, 2026-12-06).
  #
  # The list may also say the oldest version of a dependency the app works
  # with (its Q lines, requires_min). An installed copy older than that is
  # updated first, the same way; a list whose copy is older than that cannot
  # give the app what it needs, and installing stops with the reason
  # (doc/app_requires_version).

  # The row for id: the one of list src when that list has it, otherwise
  # the first (the main list's when it has one).
  def app_by_id(id, src = nil)
    first = nil
    i = 0
    while i < @apps.size
      a = @apps[i]
      i += 1
      next unless a["id"] == id
      return a if src.nil? || a["src"] == src
      first = a if first.nil?
    end
    first
  end

  # [the apps to install before a, dependencies of dependencies first], or a
  # String saying why it cannot be done. Only the ones not installed yet, and
  # the installed ones older than the lowest version a asks for.
  def install_plan(a)
    plan = []
    why = add_dependencies(a, plan, [a["id"].to_s])
    why || plan
  end

  def add_dependencies(a, plan, seen)
    reqs = a["requires"]
    return nil unless reqs.is_a?(Array)
    i = 0
    while i < reqs.size
      id = reqs[i].to_s
      i += 1
      next if id.empty? || seen.include?(id)
      seen << id
      want = min_version(a, id)
      have = installed_version(id)
      next if have && (want.empty? || version_cmp(have, want) >= 0)
      dep = app_by_id(id, a["src"])
      return "needs #{id}, which the list does not have" unless dep
      if !want.empty? && version_cmp(dep["version"].to_s, want) < 0
        return "needs #{dep['name']} #{want}+, the list has #{dep['version']}"
      end
      why = blocked_reason(dep)
      return "needs #{dep['name']}: #{why}" if why
      why = add_dependencies(dep, plan, seen)
      return why if why
      plan << dep
    end
    nil
  end

  # The lowest version of id that a works with, or "" when it names none.
  def min_version(a, id)
    mins = a["requires_min"]
    return "" unless mins.is_a?(Array)
    i = 0
    while i < mins.size
      m = mins[i]
      i += 1
      return m["version"].to_s if m["id"] == id
    end
    ""
  end

  # What installing a would also put in, as the details say it ("also
  # installs X, Y" and "also updates Z to 1.2.0"), or nil when nothing.
  def dependency_note(a)
    reqs = a["requires"]
    return nil unless reqs.is_a?(Array) && !reqs.empty?
    plan = install_plan(a)
    return nil unless plan.is_a?(Array) && !plan.empty?
    adds = []
    ups = []
    i = 0
    while i < plan.size
      dep = plan[i]
      i += 1
      if installed_version(dep["id"].to_s)
        ups << "#{dep['name']} to #{dep['version']}"
      else
        adds << dep["name"].to_s
      end
    end
    parts = []
    parts << "also installs #{adds.join(', ')}" unless adds.empty?
    parts << "also updates #{ups.join(', ')}" unless ups.empty?
    parts.join(", ")
  end

  # The names of the installed apps that need id: their own .app.toml says so
  # (FmrbAppDeps, the launcher's condition too), or the list this store read
  # says so for an app installed from a list that said more than its file.
  # Both places apps are in (FmrbAppDeps.roots), each id once.
  def dependents(id)
    names = []
    seen = []
    roots = FmrbAppDeps.roots
    r = 0
    while r < roots.size
      root = roots[r]
      r += 1
      ids = FmrbAppDeps.installed_ids(root)
      i = 0
      while i < ids.size
        other = ids[i]
        i += 1
        next if other == id || seen.include?(other)
        next unless FmrbAppDeps.requires?(root, other, id) || listed_requires?(other, id)
        seen << other
        entry = app_by_id(other)
        names << (entry ? entry["name"].to_s : other)
      end
    end
    names
  end

  def listed_requires?(other, id)
    entry = app_by_id(other)
    listed = entry ? entry["requires"] : nil
    listed.is_a?(Array) && listed.include?(id)
  end

  # ---- the pictures -------------------------------------------------------
  #
  # The selected app's pictures over the whole window, one at a time: left
  # and right turn them, Esc or Space closes. A click on the left or right
  # quarter turns them too (a touch screen has no arrow keys), anywhere else
  # closes. The rest of the window does not answer while they are open.
  #
  # Each picture is fetched the first time it is shown and kept in PIC_DIR
  # until the lists are read again, so turning back costs no fetch. The
  # display side holds only the one being shown (create_image; its image
  # store has 8 places for the whole machine): turning to another lets it go
  # first, and closing lets it go. Not draw_picture: that refuses a picture
  # past 65,536 pixels, which a 426x240 capture already is, and shrinks only
  # by whole steps. draw_image shrinks by any factor, so a picture larger
  # than the window is shrunk to fit it, and one that fits is shown as it is.

  PIC_MAX_COUNT = 4
  PIC_FOOT = 12

  def open_pictures
    a = current
    return if a.nil? || !pictures?
    imgs = a["images"] || []
    if imgs.empty?
      @note = "#{a['name']} has no pictures"
      return
    end
    if @job
      @note = "pictures after the install"
      return
    end
    @pic = { app: a, i: 0, n: imgs.size, ask: false, req: nil, img: nil, w: 0, h: 0, err: nil }
    show_picture
  end

  def close_pictures
    drop_picture_image
    @pic = nil
    # The widgets were not drawn while the pictures covered them.
    @ui.invalidate_all
  end

  def turn_picture(d)
    pic = @pic
    i = pic[:i] + d
    return false if i < 0 || i >= pic[:n]
    return false if pic[:req] || pic[:ask]
    pic[:i] = i
    show_picture
    true
  end

  def picture_file(pic)
    a = pic[:app]
    "#{PIC_DIR}/#{a['src_i']}_#{a['id']}_#{pic[:i]}.png"
  end

  # The picture pic[:i]: from PIC_DIR when it was fetched before, otherwise
  # asked for from on_update (step_picture), so that "loading..." is on the
  # screen first -- on a board the request holds the app until it is answered.
  def show_picture
    pic = @pic
    drop_picture_image
    pic[:err] = nil
    path = picture_file(pic)
    if File.exist?(path)
      load_picture(path)
      return
    end
    pic[:ask] = true
  end

  # true when the picture asked for has come (or failed), to be drawn.
  def step_picture
    pic = @pic
    return false if pic.nil?
    if pic[:ask]
      pic[:ask] = false
      a = pic[:app]
      f = a["images"][pic[:i]]
      pic[:req] = FmrbNet.request(a["src"].to_s + a["base"].to_s + f["path"].to_s)
    end
    req = pic[:req]
    return false if req.nil?
    return false unless req.done?
    pic[:req] = nil
    unless req.ok?
      pic[:err] = req.error || "status #{req.status}"
      return true
    end
    body = req.body.to_s
    if body.bytesize > PIC_MAX_BYTES
      pic[:err] = "#{body.bytesize} bytes, more than #{PIC_MAX_BYTES}"
      return true
    end
    path = picture_file(pic)
    begin
      Dir.mkdir("/cache/app") unless Dir.exist?("/cache/app")
      Dir.mkdir(PIC_DIR) unless Dir.exist?(PIC_DIR)
      File.open(path, "w") { |f| f.write(body) }
    rescue => e
      pic[:err] = "cannot keep it: #{e.message}"
      return true
    end
    load_picture(path)
    true
  end

  # Onto the display side: the size from the file's head (the simulator's
  # display answers a picture larger than its screen with the screen's size),
  # then the one image.
  def load_picture(path)
    pic = @pic
    info = @gfx.picture_info(path)
    if info.nil?
      pic[:err] = "not a picture"
      return
    end
    @gfx.sync_file(path)
    img = @gfx.create_image(path)
    if img.nil?
      pic[:err] = "the display could not read it"
      return
    end
    pic[:img] = img[:id]
    pic[:w] = info[:width].to_i
    pic[:h] = info[:height].to_i
    Log.info("appstore: picture #{pic[:i] + 1}/#{pic[:n]} of #{pic[:app]['id']}, #{pic[:w]}x#{pic[:h]}")
  end

  def drop_picture_image
    pic = @pic
    return if pic.nil? || pic[:img].nil?
    @gfx.delete_image(pic[:img])
    pic[:img] = nil
  end

  def draw_pictures
    pic = @pic
    w = area_w
    h = area_h - PIC_FOOT
    @gfx.fill_rect(0, 0, w, area_h, theme_bg)
    if pic[:img]
      s = 1.0
      sx = w.to_f / pic[:w]
      sy = h.to_f / pic[:h]
      s = sx if sx < s
      s = sy if sy < s
      dw = (pic[:w] * s).to_i
      dh = (pic[:h] * s).to_i
      @gfx.draw_image(pic[:img], x: (w - dw) / 2, y: (h - dh) / 2, scale_x: s)
    else
      line = pic[:err] ? "could not load it: #{pic[:err]}" : "loading..."
      @gfx.draw_text(4, h / 2 - 4, fit_text(line, w - 8), pic[:err] ? theme_border : theme_fg, theme_bg)
    end
    fy = area_h - PIC_FOOT + 2
    count = "#{pic[:i] + 1}/#{pic[:n]}"
    cx = w - resize_corner - 2 - count.length * 6
    hint = pic[:n] > 1 ? "#{pic[:app]['name']}  <- -> Esc" : "#{pic[:app]['name']}  Esc"
    @gfx.draw_text(2, fy, fit_text(hint, cx - 8), theme_fg, theme_bg)
    @gfx.draw_text(cx, fy, count, theme_fg, theme_bg)
  end

  def picture_event(ev)
    t = ev[:type]
    if t == :key_down
      sc = ev[:scancode]
      if sc == FmrbConst::KEY_ESC || sc == FmrbConst::KEY_SPACE
        close_pictures
        draw_screen
      elsif sc == FmrbConst::KEY_LEFT || sc == FmrbConst::KEY_RIGHT
        draw_screen if turn_picture(sc == FmrbConst::KEY_LEFT ? -1 : 1)
      end
      return
    end
    return unless t == :mouse_up && ev[:button] == 1
    x = ev[:x].to_i
    if x < area_w / 4
      draw_screen if turn_picture(-1)
    elsif x >= area_w - area_w / 4
      draw_screen if turn_picture(1)
    else
      close_pictures
      draw_screen
    end
  end

  # ---- the confirm --------------------------------------------------------
  #
  # The desktop's confirm, inside this window: a box titled "Confirm", the
  # question, and Yes (green) / No. Enter is Yes, Esc is No; the rest of the
  # window does not answer while it is open.

  CONFIRM_YES = 0x34
  CONFIRM_BTN_W = 40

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
    return close_gems_confirm(c, yes) if c[:gems]
    if c[:not_sd]
      yes ? install_checked(c[:plan]) : (@note = "not installed")
      return
    end
    if yes
      gem_row?(c[:app]) ? remove_gem_files(c[:app]) : remove_files_of(c[:app])
    else
      @note = "kept #{c[:app]['name']}"
    end
  end

  def draw_confirm
    x, y, w, h = confirm_box
    cols = (w - 8) / 6
    @gfx.fill_rect(x, y, w, h, theme_bg)
    @gfx.draw_rect(x, y, w, h, theme_border)
    @gfx.fill_rect(x + 1, y + 1, w - 2, 12, FmrbConst::THEME_MENU_BG)
    @gfx.draw_text(x + 4, y + 3, "Confirm", theme_fg_light, FmrbConst::THEME_MENU_BG)
    c = @confirm
    return draw_gems_confirm(x, y, cols) if c[:gems]
    lines = if c[:not_sd]
              ["Install to this machine, not SD?", "Not marked for the SD card:", c[:not_sd].join(", ")]
            elsif gem_row?(c[:app])
              gem_question_lines(c[:app]["name"].to_s, c[:users])
            else
              FmrbAppDeps.question_lines(c[:app]["name"].to_s, c[:users], false)
            end
    i = 0
    while i < lines.size
      @gfx.draw_text(x + 4, y + 17 + i * 10, lines[i][0, cols].to_s, theme_fg, theme_bg)
      i += 1
    end
  end

  # The number for this machine's object model: boards are 32-bit, the
  # simulator and the browser share the linux pool sizes.
  def heap_kb(a)
    num(a, (@env == "web") ? "heap_linux" : "heap_esp32")
  end

  # ---- what is on this machine -------------------------------------------

  # The installed app's directory, in root (where an install puts it) or
  # where it is installed (this machine's storage first, then the card)
  def app_dir(id, root = nil)
    "#{root || installed_root(id) || INSTALL_ROOT}/#{id}"
  end

  # The place id is installed in (INSTALL_ROOT or SD_INSTALL_ROOT), or nil
  def installed_root(id)
    return INSTALL_ROOT if Dir.exist?("#{INSTALL_ROOT}/#{id}")
    return SD_INSTALL_ROOT if @card && Dir.exist?("#{SD_INSTALL_ROOT}/#{id}")
    nil
  end

  # Where an install of a puts it: where it is, when it is installed (an
  # update stays there); else the card when that is chosen and the list
  # marks the app sd_ok; else this machine's storage.
  def target_root(a)
    root = installed_root(a["id"].to_s)
    return root if root
    return SD_INSTALL_ROOT if @app_to == "sd" && @card && sd_ok?(a)
    INSTALL_ROOT
  end

  # The list says the app finds its files wherever it is (no /app/usr in
  # its code: family-mruby-apps' validate)
  def sd_ok?(a)
    a["sd_ok"] == "1"
  end

  # The "To SD" button is for the selected app: one not installed yet that
  # may go to the card, when a card is in
  def app_to_choice?(a)
    return false unless @card && a && !gem_row?(a)
    sd_ok?(a) && installed_version(a["id"].to_s).nil?
  end

  def app_to_label
    @app_to == "sd" ? "To SD" : "To int."
  end

  def turn_app_to
    @app_to = @app_to == "sd" ? "internal" : "sd"
    @ui.set_text(:b_app_to, app_to_label)
    @note = "apps go to #{@app_to == 'sd' ? 'the SD card' : "this machine's storage"}"
  end

  # The installed .app.toml is the record: app_id and app_version are in it,
  # so there is no separate ledger to keep in step with the files.
  def installed_version(id)
    info = installed_info(id)
    info ? info[0] : nil
  end

  # [version, the URL of the list it came from], or nil when not installed.
  # Kept until an install or a removal changes it: every row asks.
  def installed_info(id)
    v = @inst[id]
    return (v ? v : nil) unless v.nil?
    path = "#{app_dir(id)}/#{id}.app.toml"
    info = false
    if File.exist?(path)
      text = File.read(path)
      info = if text
               [value_of(text, "app_version") || "?", value_of(text, SOURCE_KEY) || base]
             else
               ["?", base]
             end
    end
    @inst[id] = info
    info ? info : nil
  end

  # One top-level key of a .app.toml, as text (nil without it, or when the
  # file is not TOML). Read through FmrbToml, the reader the spawner uses.
  def value_of(text, key)
    conf = FmrbToml.parse(text)
    v = conf ? conf[key] : nil
    v.nil? ? nil : v.to_s
  end

  # ---- installing ---------------------------------------------------------

  def start_install(a)
    if @gem_job
      @note = "an install is running"
      return
    end
    why = blocked_reason(a)
    if why
      @note = why
      return
    end
    plan = install_plan(a)
    if plan.is_a?(String)
      @note = plan
      return
    end
    plan << a
    # Every app's files are checked before anything is fetched, so a list
    # that lacks them stops here rather than after a dependency went in.
    i = 0
    while i < plan.size
      files = plan[i]["files"]
      unless files.is_a?(Array) && !files.empty?
        @note = "the list has no files for #{plan[i]['name']}"
        return
      end
      bad = unsafe_path(files)
      if bad
        @note = "the list puts #{bad} outside #{plan[i]['name']}"
        return
      end
      i += 1
    end
    # The card chosen, and apps going in that are not marked for it: they go
    # to this machine's storage, after a confirm that says so.
    not_sd = not_for_sd(plan)
    unless not_sd.empty?
      open_confirm(a, [], { app: a, users: [], not_sd: not_sd, plan: plan })
      return
    end
    install_checked(plan)
  end

  # The names of the apps of plan not installed yet that would go to the
  # card but are not marked sd_ok (empty when the card is not chosen)
  def not_for_sd(plan)
    out = []
    return out unless @app_to == "sd" && @card
    i = 0
    while i < plan.size
      p = plan[i]
      i += 1
      next if installed_root(p["id"].to_s) || sd_ok?(p)
      out << p["name"].to_s
    end
    out
  end

  def install_checked(plan)
    # The gems the apps use, when some are missing: a confirm, and the apps
    # after them (appstore_gems.rb)
    return if gems_first(plan)
    @queue = plan
    @installed = []
    next_job
  end

  # The next app of the queue. One at a time, each fetched, checked and
  # written whole before the next starts: a dependency that went in stays
  # in even when the app after it fails, since it is a complete app of its
  # own, and installing again then only fetches what is still missing.
  def next_job
    a = @queue.shift
    return false unless a
    files = a["files"]
    @job = { app: a, files: files, idx: 0, req: nil, digest: new_digest,
             large: large_memory_needed?(a), root: target_root(a),
             label: @queue.empty? && @installed.empty? ? "" : "#{a['name']} " }
    @note = "getting #{@job[:label]}1/#{files.size}..."
    begin
      open_stage(a["id"].to_s, @job[:root])
    rescue => e
      fail_job("cannot write in #{@job[:root]}: #{e.message}")
    end
    true
  end

  # An install that went wrong: the apps after it in the queue are not
  # tried (the app itself is always the last one), and what it had written
  # so far goes.
  def fail_job(note)
    label = @job ? @job[:label].to_s : ""
    if @job
      begin
        remove_tree(stage_dir(@job[:app]["id"].to_s, @job[:root]))
      rescue => e
        Log.warn("appstore: could not clear the staging directory: #{e.message}")
      end
    end
    @note = "#{label}#{note}"
    @job = nil
    @queue = []
  end

  # ---- the staging directory ------------------------------------------------
  #
  # /app/usr/.<id>.part/ gathers the files of an install; /app/usr/.<id>.old/
  # holds the installed app for the moment the two change places. The
  # launcher walks only names without a dot, so it sees neither. An app id
  # is [a-z0-9_], so these names cannot be an app's, nor the transfer app's
  # (.<name>.new/ and .<name>.app.part).

  # Both beside the app, in the place it goes (root): a rename does not
  # cross from the card to this machine's storage.
  def stage_dir(id, root)
    "#{root}/.#{id}.part"
  end

  def retired_dir(id, root)
    "#{root}/.#{id}.old"
  end

  def open_stage(id, root)
    mkdir_p(root)
    stage = stage_dir(id, root)
    remove_tree(stage)
    Dir.mkdir(stage)
  end

  # One fetched file into the staging directory, making the directories on
  # its way.
  def write_staged(job, name, data)
    path = stage_dir(job[:app]["id"].to_s, job[:root])
    parts = name.split("/")
    i = 0
    while i < parts.size - 1
      path = "#{path}/#{parts[i]}"
      Dir.mkdir(path) unless Dir.exist?(path)
      i += 1
    end
    data = with_large_memory(data) if job[:large] && name.end_with?(".app.toml")
    data = with_source(data, job[:app]) if name == "#{job[:app]['id']}.app.toml"
    File.write("#{path}/#{parts[parts.size - 1]}", data)
  end

  # The complete staging directory takes the installed app's place. The
  # installed one steps aside first and is put back if the staging directory
  # cannot move in, so at every point one whole app is in /app/usr/<id>.
  def swap_in(id, root)
    dir = app_dir(id, root)
    stage = stage_dir(id, root)
    old = retired_dir(id, root)
    remove_tree(old)
    had = Dir.exist?(dir)
    File.rename(dir, old) if had
    begin
      File.rename(stage, dir)
    rescue => e
      File.rename(old, dir) if had
      raise e
    end
    begin
      remove_tree(old) if had
    rescue => e
      # the new app is in; what is left of the old one goes next time
      Log.warn("appstore: #{old}: #{e.message}")
    end
  end

  # What an install cut short left in /app/usr (the store closed half way,
  # the power gone). A staging directory is never a whole app that has been
  # checked, so it goes. A retired app whose place is empty is the installed
  # one, caught between the two renames of swap_in: it goes back.
  def sweep_leftovers
    sweep_leftovers_in(INSTALL_ROOT)
    sweep_leftovers_in(SD_INSTALL_ROOT) if @card
  end

  def sweep_leftovers_in(root)
    names = Dir.exist?(root) ? Dir.children(root) : []
    i = 0
    while i < names.size
      n = names[i]
      i += 1
      next unless n.start_with?(".")
      id = leftover_id(n, ".part")
      if id
        Log.info("appstore: #{n} left by an install that did not finish; removed")
        remove_tree("#{root}/#{n}")
        next
      end
      id = leftover_id(n, ".old")
      next unless id
      if Dir.exist?(app_dir(id, root))
        remove_tree("#{root}/#{n}")
      else
        Log.info("appstore: #{n} put back as #{id}")
        File.rename("#{root}/#{n}", app_dir(id, root))
      end
    end
  rescue => e
    Log.warn("appstore: cleaning #{root}: #{e.message}")
  end

  # A directory and the ones on its way
  def mkdir_p(path)
    cur = ""
    parts = path.split("/")
    i = 0
    while i < parts.size
      part = parts[i]
      i += 1
      next if part.empty?
      cur = "#{cur}/#{part}"
      Dir.mkdir(cur) unless Dir.exist?(cur)
    end
  end

  # The pictures fetched before: by a store that ran before (and the 32x24
  # thumbnails of the stores before 2026-12), or from the lists as they were
  # before they were read again. A list may have changed a picture under the
  # same name, so the folder is emptied whenever the lists are read.
  def sweep_pictures
    return unless Dir.exist?(PIC_DIR)
    names = Dir.children(PIC_DIR)
    i = 0
    while i < names.size
      File.delete("#{PIC_DIR}/#{names[i]}")
      i += 1
    end
  rescue => e
    Log.warn("appstore: cleaning #{PIC_DIR}: #{e.message}")
  end

  # ".<id><suffix>" -> id, or nil when n is not that shape.
  def leftover_id(n, suffix)
    return nil unless n.end_with?(suffix)
    len = n.bytesize - 1 - suffix.bytesize
    return nil if len < 1
    id = n.byteslice(1, len).to_s
    app_id?(id) ? id : nil
  end

  # [a-z0-9_], 1 to 31 characters (what the list's validate allows).
  def app_id?(id)
    n = id.bytesize
    return false if n < 1 || n > 31
    j = 0
    while j < n
      c = id.getbyte(j)
      return false unless (c >= 97 && c <= 122) || (c >= 48 && c <= 57) || c == 95
      j += 1
    end
    true
  end

  # The first path of files that would land outside the app's directory
  # (or a part that is empty, "." or ".."), or nil.
  def unsafe_path(files)
    i = 0
    while i < files.size
      p = files[i]["path"].to_s
      i += 1
      return "an empty name" if p.empty?
      return p if p.start_with?("/") || p.end_with?("/")
      parts = p.split("/")
      j = 0
      while j < parts.size
        pc = parts[j]
        return p if pc.empty? || pc == "." || pc == ".."
        j += 1
      end
    end
    nil
  end

  HEX = "0123456789abcdef"

  # One digest for the whole app, not one per file: the list carries a single
  # sha256 and this keeps a single running digest against it, whatever the
  # app grows to. Knowing which file differed would not help -- a mismatch
  # throws the install away whole.
  #
  # nil where there is no digest to be had. The browser build carries no
  # mbedTLS (it has no sockets, so it has none of the gems that pull it in),
  # and saying so is better than pretending the check happened.
  def new_digest
    return nil unless Object.const_defined?(:MbedTLS)
    ::MbedTLS::Digest.new(:sha256)
  rescue => e
    Log.warn("appstore: no digest available: #{e.message}")
    nil
  end

  # Each file is framed by its own name and length before its bytes, so that
  # two different splits of the same stream cannot hash alike. tools/registry.rb
  # in family-mruby-apps builds it the same way, in the same order.
  def digest_file(d, name, body)
    return unless d
    d.update(name)
    d.update("\n")
    d.update(body.bytesize.to_s)
    d.update("\n")
    d.update(body)
  end

  def to_hex(bin)
    out = ""
    i = 0
    n = bin.bytesize
    while i < n
      b = bin.getbyte(i)
      out += HEX[b >> 4]
      out += HEX[b & 15]
      i += 1
    end
    out
  end

  # Driven from on_update. Each file goes into the staging directory as it
  # arrives, and only the whole, checked app is put in place, so a failure
  # halfway through cannot leave half an app behind.
  def step_install
    job = @job
    return unless job
    if job[:req].nil?
      f = job[:files][job[:idx]]
      job[:req] = FmrbNet.request(job[:app]["src"].to_s + job[:app]["base"].to_s + f["path"].to_s)
      return
    end
    return unless job[:req].done?
    req = job[:req]
    f = job[:files][job[:idx]]
    unless req.ok?
      fail_job("#{f['path']}: #{req.error || "status #{req.status}"}")
      return
    end
    body = req.body.to_s
    size = f["size"]
    # Size first: it is free, and a truncated transfer is worth catching
    # before the digest gets a chance to blame the whole app for it.
    if size.is_a?(Integer) && body.bytesize != size
      fail_job("#{f['path']}: #{body.bytesize}B, expected #{size}B")
      return
    end
    digest_file(job[:digest], f["path"].to_s, body)
    begin
      write_staged(job, f["path"].to_s, body)
    rescue => e
      fail_job("#{f['path']}: cannot write (#{e.message})")
      return
    end
    job[:req] = nil
    job[:idx] += 1
    if job[:idx] >= job[:files].size
      return unless digest_ok?(job)
      finish_install(job)
    else
      @note = "getting #{job[:label]}#{job[:idx] + 1}/#{job[:files].size}..."
    end
  end

  # true to go on, false when the install has already been abandoned.
  def digest_ok?(job)
    want = job[:app]["sha256"]
    d = job[:digest]
    if d.nil? || !want.is_a?(String)
      # No check was made, and the note says so rather than implying one was.
      job[:unchecked] = true
      return true
    end
    got = to_hex(d.finish)
    return true if got == want
    fail_job("the files do not match the list (#{got[0, 8]} vs #{want[0, 8]})")
    false
  end

  def finish_install(job)
    a = job[:app]
    id = a["id"].to_s
    large = job[:large]
    begin
      swap_in(id, job[:root])
    rescue => e
      fail_job("cannot put #{id} in place (#{e.message})")
      return
    end
    drop_launcher_cache
    @inst = {}
    @job = nil
    @installed << a
    return if next_job
    tail = job[:unchecked] ? " (size checked only)" : ""
    with = ""
    if @installed.size > 1
      names = []
      i = 0
      while i < @installed.size - 1
        names << @installed[i]["name"].to_s
        i += 1
      end
      with = " with #{names.join(', ')}"
    end
    with = with_gems_note(with)
    @note = if large
              "installed#{with}#{tail}, large pool."
            else
              "installed#{with}#{tail}."
            end
    tell_launcher(id)
  end

  # The firmware's key is a boolean and means a different number on every
  # machine, so the size travels in the list and the boolean is written here,
  # for here.
  def large_memory_needed?(a)
    kb = heap_kb(a)
    !kb.nil? && kb > @info[:pool]
  end

  def with_large_memory(text)
    return text if value_of(text, "large_memory")
    "#{text}\n# Written when this app was installed: it wants more heap than\n" \
    "# this machine's ordinary pool holds.\nlarge_memory = 1\n"
  end

  # An app from a list other than the main one says which, so that updates
  # are looked for there. Written after the digest was taken, like
  # large_memory.
  def with_source(text, a)
    return text if main_source?(a)
    "#{text}\n# Written when this app was installed: the list it came from.\n" \
    "#{SOURCE_KEY} = \"#{a['src']}\"\n"
  end

  def remove_files(id)
    remove_tree(app_dir(id))
  end

  # A directory and everything in it, every level (nothing when it is not
  # there).
  def remove_tree(dir)
    return unless Dir.exist?(dir)
    names = Dir.children(dir)
    i = 0
    while i < names.size
      n = names[i]
      i += 1
      next if n == "." || n == ".."
      path = "#{dir}/#{n}"
      if Dir.exist?(path)
        remove_tree(path)
      else
        File.delete(path)
      end
    end
    Dir.rmdir(dir)
  end

  # Removing an app that installed apps still use asks first; nothing else
  # is removed with it either way (what it needs stays too).
  def remove_app(a)
    id = a["id"].to_s
    unless installed_version(id)
      @note = "it is not installed"
      return
    end
    users = dependents(id)
    if users.empty?
      remove_files_of(a)
    else
      open_confirm(a, users)
    end
  end

  def remove_files_of(a)
    @inst = {}
    begin
      remove_files(a["id"].to_s)
    rescue => e
      drop_launcher_cache
      tell_launcher(a["id"].to_s)
      @note = "could not remove all of it: #{e.message}"
      return
    end
    drop_launcher_cache
    tell_launcher(a["id"].to_s)
    @note = "removed."
  end

  # Boot trusts this file without revalidating it, so an app that was just
  # added is invisible until it is gone (launcher_scan.rb). The browser never has
  # one -- it is not among the directories that survive a reload -- so this
  # quietly does nothing there.
  # The launcher reads /app once more: the kernel passes "apps_installed" on
  # to the desktop, which rescans now when the launcher is open, else when
  # it opens next (the transfer app's install uses the same note). Sent once
  # at the end of an install queue, not per app.
  def tell_launcher(name)
    send_message(FmrbConst::PROC_ID_KERNEL, FmrbConst::MSG_TYPE_APP_CONTROL,
                 { "cmd" => "apps_installed", "name" => name })
  rescue => e
    Log.warn("appstore: could not tell the launcher: #{e.message}")
  end

  def drop_launcher_cache
    File.delete(CACHE_PATH) if File.exist?(CACHE_PATH)
  rescue => e
    Log.warn("appstore: could not drop the launcher cache: #{e.message}")
  end

  # ---- events -------------------------------------------------------------

  def on_event(ev)
    return confirm_event(ev) if @confirm
    return picture_event(ev) if @pic
    id = @ui.handle(ev)
    if id
      case id
      when :f_find     then set_face(:find)
      when :f_inst     then set_face(:installed)
      when :f_src      then set_face(:sources)
      when :b_go       then a = current; gem_row?(a) ? start_gem_install(a) : (start_install(a) if a)
      when :b_del      then a = current; gem_row?(a) ? remove_gem(a) : (remove_app(a) if a)
      when :b_pic      then open_pictures
      when :b_to       then turn_gem_to
      when :b_app_to   then turn_app_to
      when :b_refresh  then start_fetch
      when :s_url, :s_add then add_source
      when :s_del      then remove_source
      when :s_def      then default_sources
      when :s_main     then edit_main
      end
      draw_screen
      return
    end
    t = ev[:type]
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
    return if y < list_y || y >= list_y + list_h
    if @face == :sources
      i = (y - list_y) / ROW_H
      return if i >= @sources.size
      @src_sel = i
      draw_screen
      return
    end
    idx = @scroll + ((y - list_y) / row_h)
    items = shown
    return if idx >= items.size
    return if idx == @sel
    select(idx, items)
  end

  # Up / Down and the wheel: the selection, one row, and the list scrolls
  # to keep it in sight -- the lists together are longer than a window.
  def move_sel(d)
    items = shown
    return if items.empty?
    idx = @sel + d
    return if idx < 0 || idx >= items.size
    if idx < @scroll || idx >= @scroll + rows_visible
      @sel = idx
      @scroll = idx < @scroll ? idx : idx - rows_visible + 1
      # The rows and what is written about the selection, not the window:
      # the tabs, the buttons and the frame did not move.
      draw_list
      draw_detail
      @gfx.present
    else
      select(idx, items)
    end
  end

  def set_face(f)
    @face = f
    @sel = 0
    @scroll = 0
    show_face_widgets
  end

  # ---- the lists ----------------------------------------------------------

  def add_source
    u = source_url(url_text)
    if u.nil?
      @note = "a list is a URL: http(s)://.../ (the folder of registry.tsv)"
      return
    end
    if @sources.include?(u)
      @note = "that list is already read"
      return
    end
    @sources << u
    return unless save_sources
    set_url("")
    @src_sel = @sources.size - 1
    refetch_keeping_note("added #{source_name(u)}")
  end

  def remove_source
    if @src_sel == 0
      @note = "the main list stays; Default puts back the official one"
      return
    end
    u = @sources[@src_sel]
    @sources.delete_at(@src_sel)
    return unless save_sources
    @src_sel = 0
    refetch_keeping_note("removed #{source_name(u)}")
  end

  # Main with an empty bar puts the main list's URL on the bar; with a URL on
  # the bar, that URL becomes the main list (BASE_FILE, or none when it is the
  # official one). A list that was among the added ones is not read twice.
  def edit_main
    text = url_text.strip
    if text.empty?
      set_url(base)
      @note = "edit the URL, then Main again to read it as the main list"
      return
    end
    u = source_url(text)
    if u.nil?
      @note = "a list is a URL: http(s)://.../ (the folder of registry.tsv)"
      return
    end
    if u == base
      @note = "that is the main list already"
      return
    end
    begin
      if u == DEFAULT_BASE
        File.delete(BASE_FILE) if File.exist?(BASE_FILE)
      else
        File.write(BASE_FILE, u + "\n")
      end
    rescue => e
      @note = "cannot write #{BASE_FILE}: #{e.message}"
      return
    end
    name = u == DEFAULT_BASE ? "the official list" : source_name(u)
    list = [u]
    i = 1
    while i < @sources.size
      list << @sources[i] unless @sources[i] == u
      i += 1
    end
    @sources = list
    @base = nil
    return unless save_sources
    set_url("")
    @src_sel = 0
    refetch_keeping_note("main: #{name}")
  end

  # The official list alone: the added lists go, and so does BASE_FILE.
  def default_sources
    begin
      File.delete(SOURCES_FILE) if File.exist?(SOURCES_FILE)
      File.delete(BASE_FILE) if File.exist?(BASE_FILE)
    rescue => e
      @note = "cannot reset: #{e.message}"
      return
    end
    @base = nil
    @src_sel = 0
    refetch_keeping_note("back to the official list only")
  end

  # The list of apps follows the lists at once, so going back to Find shows
  # what they hold.
  def refetch_keeping_note(note)
    start_fetch
    @note = note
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
  def select(idx, items)
    was = @sel
    @sel = idx
    draw_row(items[was], 0, row_y(was), false) if row_visible?(was) && items[was]
    draw_row(items[idx], 0, row_y(idx), true)
    draw_detail
    @gfx.present
  end

  def on_update
    if @req && @req.done?
      load_registry(@req, @fetch_i)
      @fetch_i += 1
      @req = nil
      if @fetch_i < @sources.size
        @req = FmrbNet.request(@sources[@fetch_i] + "registry.tsv")
      else
        finish_fetch
      end
      draw_screen
    end
    if @job
      before = @job[:idx]
      step_install
      draw_screen if @job.nil? || @job[:idx] != before
    end
    step_gem_install if @gem_job
    draw_screen if step_picture
    80
  end

  # registry.tsv, not registry.json.
  #
  # picoruby's JSON parser took 7.6 SECONDS over the 2.8 KB list on an
  # ESP32-P4 (measured 2026-09-02) -- more than the fetch, the drawing and
  # every picture put together. The same list as tab-separated lines is a
  # split and nothing else. tools/registry.rb in family-mruby-apps writes
  # both from the same data, and this is the one machines read.
  #
  #   1                              the format version, on its own line
  #   A <TAB> id ... thumb_size      one app, fields in a fixed order
  #   F <TAB> path <TAB> size        a file of the app above it
  #   I <TAB> path <TAB> size        a picture of the app above it
  #
  # A line whose first field is not known is skipped, so a later version can
  # add records without breaking this.
  TSV_VERSION = "1"
  #
  # requires and min_os came later, at the end of the line, so an older store
  # reads the rest as before; a line without them leaves them off (empty).
  # stage came after those, the same way ("dev" for an app still being
  # made). A Q line (id, version) after an app's lines is the oldest version
  # of that dependency the app works with; a store before them skipped them. thumb_path and thumb_size are empty since the 32x24 thumbnail went
  # (2026-12); they keep their places so the fields after them do not move
  # for the stores that read them by position. gems (the Ruby gems the app
  # uses, comma-separated; doc/rack_server N8) came after stage.
  A_FIELDS = %w[id version name name_ja description description_ja
                category author env min_width min_height
                heap_esp32 heap_linux sha256 base thumb_path thumb_size
                requires min_os stage gems sd_ok]

  # The list of source i, added after the ones before it. A list that fails
  # is noted and the others still show.
  def load_registry(req, i)
    url = @sources[i]
    unless req.ok?
      fetch_error(i, req.error || "status #{req.status}")
      return
    end
    gems = @gems_ok ? [] : nil
    apps = parse_tsv(req.body.to_s, gems)
    if apps.nil?
      fetch_error(i, "not a list this store understands")
      return
    end
    gems = gems ? gems.compact : []
    if apps.empty? && gems.empty?
      fetch_error(i, "no apps")
      return
    end
    j = 0
    while j < gems.size
      gems[j]["src"] = url
      @gems << gems[j]
      j += 1
    end
    j = 0
    while j < apps.size
      apps[j]["src"] = url
      apps[j]["src_i"] = i
      @apps << apps[j]
      j += 1
    end
    Log.info("appstore: #{apps.size} apps#{gems.empty? ? '' : " and #{gems.size} gems"} from #{url}")
  rescue => e
    fetch_error(i, e.message)
  end

  def fetch_error(i, why)
    name = i == 0 ? "list" : source_name(@sources[i])
    @fetch_errors << "#{name}: #{why}"
    Log.warn("appstore: #{@sources[i]}: #{why}")
  end

  def finish_fetch
    hidden = 0
    unless @show_dev
      i = 0
      while i < @apps.size
        hidden += 1 if @apps[i]["stage"] == "dev"
        i += 1
      end
    end
    note = "#{@apps.size - hidden} apps - #{@env}"
    note = "#{@apps.size - hidden} apps, #{@gems.size} gems - #{@env}" unless @gems.empty?
    note = "#{note} (#{hidden} in dev hidden)" if hidden > 0
    unless @fetch_errors.empty?
      # Nothing came: the failures are the whole story, as with one list.
      note = @apps.empty? ? @fetch_errors.join("; ") : "#{@fetch_errors.join('; ')}; #{note}"
    end
    @note = note if @note.to_s.start_with?("fetching") || @note.to_s.empty?
    Log.info("appstore: #{@apps.size} apps for #{@env}")
  end

  # nil when the version line is missing or is one we do not know.
  # gems, when given, takes the list's gems (FmrbGems.take_record); without
  # it their records are skipped like any other unknown kind.
  def parse_tsv(text, gems = nil)
    lines = text.split("\n")
    return nil if lines.empty?
    return nil unless lines[0].strip == TSV_VERSION
    apps = []
    current = nil
    i = 1
    while i < lines.size
      line = lines[i]
      i += 1
      next if line.nil? || line.empty?
      f = line.split("\t")
      kind = f[0]
      if kind == "A"
        current = {}
        j = 0
        while j < A_FIELDS.size
          current[A_FIELDS[j]] = f[j + 1].to_s
          j += 1
        end
        # The id names a directory under /app/usr, so a list (anyone's, now
        # that lists can be added) cannot be allowed one that leaves it.
        unless app_id?(current["id"])
          Log.warn("appstore: skipped an app with the id #{current['id']}")
          current = nil
          next
        end
        current["env"] = current["env"].split(",")
        current["requires"] = current["requires"].empty? ? [] : current["requires"].split(",")
        current["gems"] = current["gems"].empty? ? [] : current["gems"].split(",")
        current["files"] = []
        current["images"] = []
        current["requires_min"] = []
        apps << current
      elsif kind == "F" && current
        current["files"] << { "path" => f[1].to_s, "size" => f[2].to_i }
      elsif kind == "I" && current
        current["images"] << { "path" => f[1].to_s, "size" => f[2].to_i } if current["images"].size < PIC_MAX_COUNT
      elsif kind == "Q" && current
        current["requires_min"] << { "id" => f[1].to_s, "version" => f[2].to_s }
      elsif gems && (kind == "G" || kind == "H")
        FmrbGems.take_record(f, gems, nil)
      end
    end
    old_list_pictures(apps)
    apps
  end

  # A list from before the I lines names only the thumbnail, <name>.thumb.png,
  # made from the app's picture <name>.png: that one is its picture.
  def old_list_pictures(apps)
    i = 0
    while i < apps.size
      a = apps[i]
      i += 1
      next unless a["images"].empty?
      t = a["thumb_path"].to_s
      next unless t.end_with?(".thumb.png")
      a["images"] << { "path" => t[0, t.length - 10].to_s + ".png", "size" => 0 }
    end
  end
end
