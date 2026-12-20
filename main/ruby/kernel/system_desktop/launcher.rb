# Launcher module for SystemDesktopApp
# Provides app launcher window with icon grid and double-click launch
#
# The title bar holds the name, a Reload icon (a round arrow drawn in lines;
# rescans /app, key F5) and the round close button the other windows have.
# The launcher also reads /app again by itself after the App Store installs
# or removes an app (launcher_apps_changed). A right click on an icon opens a
# small menu with "Add to desktop" / "Remove from desktop" for that app; a
# right click on empty space opens the same menu for the launcher's own
# desktop icon ("desktop/launcher") plus Reload. Like the file manager's menu
# it prints the key beside each item. On a Tab5 the right click is the
# two-finger tap.
#
# Under the title bar a row of tabs picks what the grid shows: All, the kinds
# of app (Develop, Tools, Games, Media, Devices, Langs, Demos: the
# app_category of each app's .app.toml), and Store (the apps the App Store
# installed in /app/usr, which are under their kind as well). < and > at the
# ends of the row go to the tab before / after. Each list ends with
# "+ Store", which opens the App Store; that is the store's one entry in the
# list (the built-in "App Store" item is not listed, doc/archive/launcher_curation
# L2b). An app from the store has Delete in its
# menu (see "Tabs" and "Deleting" below).
#
# Keys: arrows move the selection, Enter launches, Tab opens the menu on the
# selection, D adds or removes the selected app on the desktop (the launcher's
# own icon when nothing is selected), F5 reloads, Esc closes the menu or else
# the launcher. PageUp / PageDown and 1 to 9 change the tab, Delete deletes a
# store app (after asking).
#
# Linux apps (doc/linux_native L9b): where the program is the Wayland
# compositor of a Linux PC, one more entry follows the built-ins, "Linux".
# Opening it puts the PC's applications (its XDG .desktop entries, read with
# their icons by the native side, native/sys/linux_apps.c) in the grid in
# place of the Family mruby apps, with ".." first to come back; the two are
# never mixed. Only the entries in view get icon sprites, so a PC with
# hundreds of them costs what one screen of icons costs. Reload reads the
# entries again. Closing the launcher goes back to the Family mruby apps.
# Everywhere else FmrbSystem.linux_apps answers "" and there is no such entry.
#
# The files: LauncherMixin is one module in six files (doc/archive/desktop_split D2).
# This one holds the module's constants, the built-in entries and the Linux
# apps; launcher_scan.rb walks /app and keeps the index cache,
# launcher_draw.rb sizes and draws the window and its icons, launcher_tabs.rb
# is the tab row, launcher_menu.rb the icon menu and deleting a store app,
# launcher_input.rb opening / closing, the rescan, the mouse and the keys.
# The parts reopen `module LauncherMixin` rather than being modules of their
# own: Spinel gives every module a file-scope slot per ivar its methods touch
# and code of its own, which a new module would add for nothing (report/d1.md).
# The build reads the files in name order, launcher.rb before launcher_*.rb,
# so every constant is defined here, where a part's constants could use it.

module LauncherMixin
  # Launcher window layout. The window's size is not fixed: launcher_layout
  # works it out from the screen (@lnc_w, @lnc_h, @lnc_cols, @lnc_tabs_w).
  LAUNCHER_TAB_H = 12
  LAUNCHER_TITLE_H = 14
  # Where the icon area starts: the title bar and the tab row above it.
  LAUNCHER_TOP_H = LAUNCHER_TITLE_H + LAUNCHER_TAB_H
  LAUNCHER_ICON_W = 56
  LAUNCHER_ICON_H = 48
  LAUNCHER_ICON_PAD_X = 12
  LAUNCHER_ICON_PAD_Y = 8
  # A name may spill into the gap between cells, leaving 2 px between two
  # neighbouring names: 66 px is 11 Font0 characters ("FlappyDemo" and
  # "Breakout.py" stay on one line). The last column still ends well left
  # of the scrollbar.
  LAUNCHER_LABEL_W = LAUNCHER_ICON_W + LAUNCHER_ICON_PAD_X - 2
  LAUNCHER_LABEL_OFF = (LAUNCHER_ICON_W - LAUNCHER_LABEL_W) / 2
  LAUNCHER_BG = FmrbConst::THEME_WINDOW_BG
  LAUNCHER_TITLE_BG = FmrbConst::THEME_MENU_BG
  LAUNCHER_ICON_BG = FmrbConst::THEME_WINDOW_BG
  LAUNCHER_ICON_SEL = FmrbConst::THEME_HIGHLIGHT
  LAUNCHER_TEXT = FmrbConst::THEME_TEXT

  # Built-in app entries, from the catalog both desktops share
  # (desktop_common.rb). Labels are resolved through FmrbI18n at scan time so
  # they pick up the active language ("ja" / "en") from system_conf.toml.
  # The App Store is left out: "+ Store" at the end of every list opens it
  # (a desktop icon of it still finds its entry, desktop_icon_entry).
  def builtin_apps
    out = []
    builtin_app_catalog.each do |b|
      next if b[:app] == LNC_STORE_APP
      out << { label: b[:label], app: b[:app], icon_file: b[:icon_file] }
    end
    lnx = linux_group_entry
    out << lnx if lnx
    out
  end

  # ---- Linux apps (doc/linux_native L9b) ----
  #
  # The entries' app field carries LNX_PREFIX: "linux:*" is the group,
  # "linux:.." the way back, "linux:<desktop file id>" an application.
  LNX_PREFIX = "linux:"
  LNX_GROUP = "linux:*"
  LNX_BACK = "linux:.."
  LNX_READY = "ready"
  LNX_MODE_LIST = 0
  LNX_MODE_RESCAN = 1
  LNX_MODE_HEADER = 2
  # The marks (L9d): the group's a penguin, an application's without an icon
  # of its own a window.
  LNX_GROUP_ICON = "usr/share/icon/linux.icon"
  LNX_APP_ICON = "usr/share/icon/linux_app.icon"

  def linux_entry?(app)
    app.to_s.start_with?(LNX_PREFIX)
  end

  # The group's entry, or nil where there are no Linux apps (every machine
  # but the compositor: the call answers "").
  def linux_group_entry
    head = FmrbSystem.linux_apps(LNX_MODE_HEADER, FmrbI18n.lang)
    return nil if head.empty?
    Log.info("Launcher: the Linux group is offered")
    { label: "Linux", app: LNX_GROUP, icon_char: "L", icon_file: LNX_GROUP_ICON }
  end

  def linux_back_entry
    { label: "..", app: LNX_BACK, icon_char: "<", icon_file: nil }
  end

  # The list text into launcher entries; false while it is still being read.
  def linux_take_list(text)
    lines = text.split(S_NEWLINE)
    return false unless lines[0].to_s == LNX_READY
    apps = [linux_back_entry]
    i = 1
    n = lines.size
    while i < n
      f = lines[i].split(S_TAB)
      i += 1
      next unless f[0] && f[1]
      icon = f[2]
      icon = LNX_APP_ICON if icon.nil? || icon == S_EMPTY
      apps << { label: f[0], app: "#{LNX_PREFIX}#{f[1]}", icon_char: "L", icon_file: icon }
    end
    @launcher_apps = apps
    Log.info("Launcher: Linux: #{apps.size - 1} apps")
    true
  end

  # Ask for the list (mode LNX_MODE_RESCAN reads the entries again first);
  # until it is ready, on_update keeps asking (tick_rescan).
  def linux_load(mode)
    text = FmrbSystem.linux_apps(mode, FmrbI18n.lang)
    if mode == LNX_MODE_LIST && linux_take_list(text)
      @lnc_linux_wait = false
    else
      @launcher_apps = [linux_back_entry]
      @lnc_linux_wait = true
    end
    lnc_rebuild_view
    destroy_icon_instances_only
    @launcher_selected = 0
    @launcher_scroll = 0
    nil
  end

  def linux_enter
    @lnc_fm_apps = @launcher_apps unless @lnc_linux
    @lnc_linux = true
    @lnc_ctx_open = false
    linux_load(LNX_MODE_LIST)
    draw_foreground
    draw_launcher_status("Loading...") if @lnc_linux_wait
    nil
  end

  # Back to the Family mruby apps (the way back, or the launcher closing).
  def linux_leave
    return nil unless @lnc_linux
    @lnc_linux = false
    @lnc_linux_wait = false
    @launcher_apps = @lnc_fm_apps || builtin_apps
    @lnc_fm_apps = nil
    destroy_icon_instances_only
    ensure_icon_sprites
    @launcher_selected = lnc_count == 0 ? -1 : 0
    @launcher_scroll = 0
    nil
  end

  # Called from tick_rescan while the list is being read.
  def tick_linux_wait
    return false unless @lnc_linux_wait
    if linux_take_list(FmrbSystem.linux_apps(LNX_MODE_LIST, FmrbI18n.lang))
      @lnc_linux_wait = false
      lnc_rebuild_view
      destroy_icon_instances_only
      @launcher_selected = 0
      @launcher_scroll = 0
      draw_foreground if @launcher_open
    end
    true
  end

  # An entry chosen (double click, Enter): a Family mruby app starts as
  # before; the group, the way back and a Linux app are handled here.
  def launcher_activate(app_name)
    if app_name == LNX_GROUP
      linux_enter
    elsif app_name == LNX_BACK
      linux_leave
      draw_foreground
    elsif linux_entry?(app_name)
      id = app_name[LNX_PREFIX.length, app_name.length - LNX_PREFIX.length].to_s
      close_launcher
      if FmrbSystem.linux_launch(id) == 0
        Log.info("Launcher: Linux app #{id} asked to start")
      else
        Log.warn("Launcher: Linux app #{id} could not start")
      end
    else
      close_launcher
      spawn_app(app_name)
    end
    nil
  end

  # Default icon files per VM type
  VM_ICON_FILES = {
    "rb"  => "usr/share/icon/ruby.icon",
    "lua" => "usr/share/icon/lua.icon",
    "bas" => "usr/share/icon/basic.icon",
    "py"  => "usr/share/icon/python.icon",
    # A wasm app's own .app.toml usually names its language's icon (c, tinygo,
    # rust, zig); this is for one that does not.
    "wasm" => "usr/share/icon/wasm.icon",
  }

  # Fallback icon characters (when icon file is not available)
  VM_ICONS = {
    "rb" => "R",
    "lua" => "L",
    "bas" => "B",
    "py" => "P",
    "wasm" => "W",
  }

  # ---- Constants of the other parts ----
  #
  # The parts in launcher_*.rb are read after this file (the build takes the
  # files in name order), so their constants are kept here, under the part
  # that uses them.

  # -- Icon sprites (launcher_draw.rb) --
  # The icon pictures are 24x24: the generator (tools/gen_icon_png.rb) bakes
  # in the 2x scale the old code applied, so a 12x12 source still lands as a
  # 24x24 sprite and the launcher layout is unchanged.
  ICON_SPRITE_W = 24
  ICON_SPRITE_H = 24
  # Under /cache, which is where everything transferred to the graphics side
  # belongs: it is that side's scratch area for copies of Core assets (the
  # apps use /cache/app/<name>), and it is the directory its .gitignore
  # excludes. Sending these to /sprites instead left the copies sitting in a
  # tracked directory, showing up as untracked files in every checkout.
  ICON_CACHE_DIR = "/cache/launcher"
  S_ICON_EXT = ".icon"
  S_PNG_EXT  = ".png"
  S_BMP_EXT  = ".bmp"

  # -- App scanning (launcher_scan.rb) --
  #
  # String literals used by the boot-scan hot paths, hoisted out of the loops.
  #
  # Passing a literal to a method is far more expensive than passing a constant
  # on this build: `key == "literal"` measured ~40x the cost of
  # `key == CONSTANT`, reproduced across boots. Hoisting every literal out of
  # the per-line and per-entry loops took the parse phase from 5.0 s to 3.0 s
  # over the same 43 files, which is the number to trust - short micro-loops
  # are not reproducible here (a GC cycle landing inside one swings it by 100x),
  # so treat any single per-call figure with suspicion and measure aggregates.
  #
  # See doc/reference/boot_performance.md.
  KEY_APP_SCREEN_NAME  = "app_screen_name"
  KEY_LAUNCHER_VISIBLE = "launcher_visible"
  KEY_ICON             = "icon"
  # A Web app's .app.toml (doc/rack_server): the config.ru it serves
  KEY_RACK             = "rack"
  S_DOT     = "."
  S_DOTDOT  = ".."
  S_SLASH   = "/"
  S_NEWLINE = "\n"
  S_TOML    = ".toml"
  S_APP_RB  = ".app.rb"
  S_FALSE   = "false"
  S_ZERO    = "0"
  S_ONE     = "1"
  S_TAB     = "\t"
  S_EMPTY   = ""
  SCRIPT_EXTS = ["rb", "lua", "bas", "py", "wasm"]

  # The app index cache (its format is at the head of launcher_scan.rb).
  CACHE_PATH    = "/var/cache/launcher_index"
  CACHE_VERSION = "2"
  CACHE_MAX_BYTES = 16384

  # The index is read and written a piece at a time. Reading it whole asked
  # the pool for one CACHE_MAX_BYTES block, and writing it built the file in
  # one String that doubled as it grew (2816 bytes for 43 apps): on a Retro
  # desktop the first boot after a full flash walks /app with the pool nearly
  # full and in pieces, and that one doubling found no block big enough
  # (largest free 2632 of 35 KB free) -- NoMemoryError, the cache never
  # written, and the same death on every boot after it. A line is the
  # largest thing either side asks for now.
  CACHE_CHUNK = 256

  # Collect as the walk goes. The desktop runs with idle_gc (GC.scheduler_
  # driven): nothing collects unless it is asked or an allocation fails, and
  # the boot walk runs inside on_create, where there is no idle time at all.
  # Left alone a walk of 48 apps grew the simulator's pool by 257 KB of
  # garbage; on a Retro S3 (800 KB) that ran the pool out half way through
  # /app/demo, and the full GC the failed allocation then forced found 41 KB
  # free but in pieces (largest 2632) -- not one block for a new object page
  # (2576 bytes: 128 objects of 20). A full GC whenever the walk has added
  # WALK_GC_BYTES keeps the garbage from ever filling the pool (simulator:
  # the walk's high point 289 KB above its start before, 108 KB after, most
  # of that the 48 KB object pages of the 64-bit build). Only the boot walk:
  # the Reload rescan runs from on_update, which steps the collector itself
  # (system_desktop.app.rb, tick_rescan).
  WALK_GC_BYTES = 24 * 1024

  # -- Launcher size and frame (launcher_draw.rb) --
  # A cell is an icon and the gap after it (launcher_layout).
  LNC_CELL_W = LAUNCHER_ICON_W + LAUNCHER_ICON_PAD_X
  # Left padding, then the scrollbar (LNC_SB_W, 10) and the frame (6): 4
  # columns make 300 px.
  LNC_SIDE_W = LAUNCHER_ICON_PAD_X + 16
  LNC_MIN_COLS = 4
  LNC_MIN_ROWS = 3
  LNC_TOP_GAP = 8

  LNC_SB_W = 10
  # The close button's hit square ends 2 px from the frame and starts 12 px
  # in. The Reload icon sits left of it with the same 5 px hit square around
  # its centre, 2 px clear of the close button's.
  LNC_CLOSE_INSET = 7
  LNC_CLOSE_HIT = 5
  LNC_RELOAD_INSET = 20
  LNC_RELOAD_R = 4

  # -- Tabs (launcher_tabs.rb) --
  LNC_TAB_ALL = 0
  LNC_TAB_DEV = 1
  LNC_TAB_TOOLS = 2
  LNC_TAB_GAMES = 3
  LNC_TAB_MEDIA = 4
  LNC_TAB_DEVICES = 5
  LNC_TAB_LANGS = 6
  LNC_TAB_DEMOS = 7
  LNC_TAB_STORE = 8
  LNC_TAB_COUNT = 9
  LNC_TAB_PAD = 8
  LNC_TAB_KEY_1 = 49   # "1"
  # The < and > buttons at the ends of the row, and the room between them
  # the tabs are shown in (from the launcher's left).
  LNC_ARROW_W = 12
  LNC_TABS_X = LNC_ARROW_W + 4
  LNC_ARROW_FAINT = FmrbConst::THEME_BORDER
  S_APP_ROOT = "/app/"
  # The entry at the end of the list, and the list's only way to the App
  # Store, a built-in (desktop_common.rb) that builtin_apps leaves out.
  LNC_STORE_APP = "default/appstore"
  LNC_STORE_ICON = "usr/share/icon/appstore.icon"
  KEY_APP_CATEGORY = "app_category"
  # What is under (x, y) in the tab row besides a tab's number (lnc_tab_at):
  # the < and > buttons.
  LNC_HIT_PREV = -2
  LNC_HIT_NEXT = -3

  # -- Icon menu (launcher_menu.rb) --
  LNC_CTX_W = 150       # "Remove Launcher icon" (120 px) plus the key column
  LNC_CTX_ITEM_H = 14
  LNC_CTX_KEY_COLOR = 0x49
  LNC_KEY_DESK = "D"
  LNC_KEY_RELOAD = "F5"
  LNC_KEY_DELETE = "Del"
  LNC_ITEM_DESK = 0
  LNC_ITEM_RELOAD = 1
  LNC_ITEM_DELETE = 2
  # The SD card's copy of an app that is in /app/usr too (hidden by it)
  LNC_ITEM_DELETE_SD = 3
  LNC_USR_ROOT = "/app/usr/"
  # The store's apps on the SD card (doc/rack_server N9b), laid out as in
  # /app/usr. The same id in both is the board's own one; the card's copy
  # is offered for deleting in the icon menu (doc/rack_server N12).
  LNC_SD_USR_ROOT = "/mnt/sd/app/usr/"
  LNC_SD_USR_DIR = "/mnt/sd/app/usr"
end
