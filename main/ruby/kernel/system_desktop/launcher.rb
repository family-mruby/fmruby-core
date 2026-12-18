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

  # ---- Icon sprite lifecycle ----

  # Icon artwork is shipped as a PNG next to its .icon source (see
  # tools/gen_icon_png.rb, "rake icons"). The launcher used to parse the .icon
  # text here and push the bitmap to the graphics side one GFX command per
  # pixel, which cost about 2 s of boot for five icons. The display side
  # decodes a picture itself, so the file is transferred there once and loaded with
  # SpriteImage#load_bmp instead - the same route flappy.rb and rpg_demo use
  # for their sprites.
  #
  # The generator bakes in the 2x scale the old code applied, so a 12x12 source
  # still lands as a 24x24 sprite and the launcher layout is unchanged.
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
      # Yield so status_led gets to toggle while sprites are being built.
      Machine.delay_ms(1)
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

  # ---- App scanning ----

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
  S_DOT     = "."
  S_DOTDOT  = ".."
  S_SLASH   = "/"
  S_NEWLINE = "\n"
  S_TOML    = ".toml"
  S_APP_RB  = ".app.rb"
  S_FALSE   = "false"
  S_ZERO    = "0"
  S_TAB     = "\t"
  S_EMPTY   = ""
  SCRIPT_EXTS = ["rb", "lua", "bas", "py", "wasm"]

  # ---- App index cache ----
  #
  # Scanning /app costs seconds: every app's metadata to open, read and parse plus
  # the directory walk. The result almost never changes between boots, so it is
  # written to a flat file and replayed instead. Boot trusts the cache without
  # revalidating it - checking would mean walking the directories again, which
  # is most of what the cache exists to avoid. The launcher already has an
  # explicit rescan (its Reload button, F5), and that is what picks up added or
  # removed apps; it rewrites the cache afterwards.
  #
  # Format: a version+language header line, then one app per line, tab
  # separated: label, app path, the launcher tab of the app's kind (a digit,
  # lnc_tab_of), icon file. The letter drawn when there is no icon picture
  # is not kept: it comes from the script's extension (lnc_icon_char). No quoting - the scan
  # drops any entry whose fields contain a tab (see save_launcher_cache), which
  # in practice never happens. The language is part of the header because app
  # labels are resolved per language at scan time, so a language change must
  # invalidate the cache.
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

  # Load the cached app list, or nil when there is nothing usable. Built-ins
  # are not cached: their labels are translated at scan time, so they are
  # rebuilt every boot and only the scanned entries come from here.
  def load_launcher_cache
    file = File.open(CACHE_PATH, "r")
    apps = []
    header = nil
    rest = S_EMPTY
    total = 0
    while total < CACHE_MAX_BYTES
      chunk = file.read(CACHE_CHUNK)
      break if chunk.nil? || chunk.empty?
      total += chunk.bytesize
      rest = rest.empty? ? chunk : rest + chunk
      while (nl = rest.index(S_NEWLINE))
        line = rest[0, nl]
        rest = rest[nl + 1, rest.length - nl - 1]
        if header
          add_cache_line(apps, line)
        else
          header = line.split(S_TAB)
          unless header[1] && header[0] == CACHE_VERSION && header[1] == FmrbI18n.lang
            file.close
            return nil
          end
        end
      end
    end
    file.close
    # A last line without its newline (a file cut short) still counts.
    add_cache_line(apps, rest) if header && !rest.empty?
    apps.empty? ? nil : apps
  rescue
    nil
  end

  def add_cache_line(apps, line)
    f = line.split(S_TAB)
    # split drops trailing empty fields, so an app with no icon file (the
    # record ends in a tab) arrives with only three. Require the two fields
    # that must be there; a missing icon is the same as an empty one.
    return unless f[0] && f[1]
    icon = f[3]
    icon = if icon.nil? || icon == S_EMPTY then nil else icon + S_EMPTY end
    # The fields split out of a line share the buffer they were read into;
    # `+ S_EMPTY` gives each its own exact-size copy, so the entry does not
    # keep a whole read buffer alive for the sake of a few bytes of it.
    apps << { label: f[0] + S_EMPTY, app: f[1] + S_EMPTY, tab: f[2], icon_file: icon }
  end

  # One write per app. A write fails as a whole (false) and the scan then
  # keeps the list it walked instead of reading it back (settle_scanned_apps).
  def save_launcher_cache(apps)
    file = File.open(CACHE_PATH, "w")
    file.write("#{CACHE_VERSION}#{S_TAB}#{FmrbI18n.lang}\n")
    apps.each do |a|
      label = a[:label]
      path  = a[:app]
      icon  = a[:icon_file] || S_EMPTY
      # A tab in any field would corrupt the record on read-back. Skip the
      # entry rather than write something that cannot be parsed; the app is
      # still reachable, it just misses the cache until the fields change.
      next if label.include?(S_TAB) || path.include?(S_TAB) || icon.include?(S_TAB)
      file.write("#{label}#{S_TAB}#{path}#{S_TAB}#{a[:tab]}#{S_TAB}#{icon}\n")
    end
    file.close
    true
  rescue => e
    Log.warn("Launcher cache write failed: #{e.message}")
    false
  end

  # Boot path: replay the index cache when there is one, walk /app when there
  # is not. The Reload rescan does not come through here -- it walks /app
  # in slices (rescan_start / rescan_step) so the machine keeps running.
  def scan_apps
    @launcher_apps = builtin_apps
    builtin_count = @launcher_apps.size
    cached = cached_launcher_entries
    if cached
      @launcher_apps = @launcher_apps + cached
      Log.info("Launcher: #{@launcher_apps.size} apps from cache")
      return
    end

    # Single virtual path - the HAL resolver maps "/app" to LittleFS on ESP32
    # and to the local "flash/app" directory on Linux.
    walk_gc_start
    scan_app_dir("/app")
    @walk_gc_mark = nil
    settle_scanned_apps(builtin_count)
    Log.info("Launcher: #{@launcher_apps.size} apps found, pool #{::FmrbApp.pool_used / 1024} KB")
  end

  # The cached entries, without any under a category hidden from the
  # launcher: a cache written before the exclude list changed (or by an older
  # firmware) may still carry them, and a stale cache must not resurface them.
  def cached_launcher_entries
    cached = load_launcher_cache
    return nil unless cached
    prefixes = launcher_exclude_dirs.map { |d| "/app/#{d}/" }
    return cached if prefixes.empty?
    kept = []
    cached.each do |a|
      path = a[:app]
      hidden = false
      prefixes.each { |p| hidden = true if path && path.start_with?(p) }
      kept << a unless hidden
    end
    kept
  end

  # End of a walk (boot or Reload): sort the scanned entries, write the
  # index, and rebuild the list from the index rather than keep what the
  # walk made.
  #
  # The walk allocates in bursts -- each app's metadata Hash, the directory
  # listings, the path strings -- and the entries it keeps are made in among
  # that garbage, spread thinly over many object pages. A page with one live
  # object in it cannot be given back, so after the walk the list held far
  # more of the pool than its own size: on the simulator 173 KB for 48 apps,
  # against 11 KB for the same list read from the index. Dropping the walk's entries,
  # collecting, and reading the index back puts the list in a few packed
  # pages. Only the walk pays for it (one full GC and one small file read);
  # a boot from the index is as it was.
  def settle_scanned_apps(builtin_count)
    kept = sort_and_save_scanned(builtin_count)
    if kept
      # The index could not be written: keep the walked list as it is.
      @launcher_apps = @launcher_apps + kept
      return
    end
    GC.start
    cached = cached_launcher_entries
    @launcher_apps = cached ? @launcher_apps + cached : @launcher_apps
  end

  # Leaves @launcher_apps with the built-ins only. Returns nil when the index
  # was written (the walked entries are then garbage), or the sorted entries
  # when it was not. A method of its own so that nothing of the walk is left
  # in the caller's registers when it collects.
  def sort_and_save_scanned(builtin_count)
    scanned = @launcher_apps[builtin_count..-1] || []
    # Keep BUILTIN_APPS fixed at the front; sort the scanned apps by label
    # so launcher order is stable regardless of filesystem enumeration order.
    scanned.sort! { |a, b| a[:label] <=> b[:label] }
    @launcher_apps = @launcher_apps[0, builtin_count]
    save_launcher_cache(scanned) ? nil : scanned
  end

  # Read a directory into an array of entry names, or nil when the path is not
  # a directory / cannot be opened.
  def read_dir_entries(path)
    dir = Dir.open(path)
    entries = []
    while (e = dir.read)
      entries << e unless e == S_DOT || e == S_DOTDOT
    end
    dir.close
    entries
  rescue
    nil
  end

  # Whether a name can be a directory in the app layout. Every app file
  # carries an extension and bundle directories (e.g. /app/game/rpg_demo/) do
  # not, so this stands in for opening each entry as a directory and rescuing
  # the failure. That probe ran on every non-.toml entry: 42 failed opendir
  # calls, and 42 mruby exceptions, per boot scan.
  def dir_candidate?(name)
    !name.include?(S_DOT)
  end

  # Pick the script extension for "base" out of a directory listing already in
  # memory. Previously this opened "<base>.rb", then ".lua", then ".bas" until
  # one succeeded - up to three filesystem opens per app, for information the
  # enumeration had already produced.
  def find_script_ext(entry_names, base)
    SCRIPT_EXTS.each do |ext|
      return ext if entry_names.include?("#{base}.#{ext}")
    end
    nil
  end

  # Category directories under /app hidden from the launcher, from
  # [[launcher_exclude]] tables (dir = "...") in system_conf. The files stay
  # on flash and remain runnable (editor Run, debugd spawn); only the
  # launcher scan and its cache skip them. Directory-level exclusion instead
  # of per-app flags: no extra file I/O, and the first-boot scan gets
  # cheaper, not costlier.
  def launcher_exclude_dirs
    return @launcher_exclude_dirs if @launcher_exclude_dirs
    list = []
    entries = FmrbApp.config("launcher_exclude")
    if entries
      entries.each do |e|
        d = e["dir"]
        list << d if d && !d.empty?
      end
    end
    @launcher_exclude_dirs = list
  rescue => e
    Log.error("launcher_exclude load failed: #{e.message}")
    @launcher_exclude_dirs = []
  end

  # The category directories under base_path that are worth walking, in the
  # order the filesystem gives them. Split out so the rescan can take one per
  # on_update instead of all of them in one breath.
  def scan_categories(base_path)
    entries = read_dir_entries(base_path)
    unless entries
      Log.warn("Cannot scan #{base_path}")
      return []
    end
    excluded = launcher_exclude_dirs
    out = []
    entries.each do |entry|
      next unless dir_candidate?(entry)
      next if excluded.include?(entry)
      out << entry
    end
    out
  end

  def scan_app_dir(base_path)
    scan_categories(base_path).each { |entry| scan_category(base_path, entry) }
  end

  # One category directory, appending what it finds to @launcher_apps.
  # An app is a script with an .app.toml beside it, or an .app.rb that
  # carries its attributes in a "#---fmrb" comment instead.
  def scan_category(base_path, entry)
    path = "#{base_path}/#{entry}"
    sub_entries = read_dir_entries(path)
    return unless sub_entries
    sub_entries.each do |f|
      if f.end_with?(S_TOML) || comment_app_candidate?(f, sub_entries)
        add_scanned_app(path, f, sub_entries)
      elsif dir_candidate?(f)
        # 3rd-level scan: a subdirectory under a category may itself
        # contain an app, so a self-contained app bundle (assets co-located
        # with .rb / .toml, e.g. /app/game/rpg_demo/) also shows up in the
        # launcher.
        full = "#{path}/#{f}"
        dd_entries = read_dir_entries(full)
        next unless dd_entries
        dd_entries.each do |df|
          next unless df.end_with?(S_TOML) || comment_app_candidate?(df, dd_entries)
          add_scanned_app(full, df, dd_entries)
        end
      end
    end

    # Yield to FreeRTOS so lower-priority tasks on Core 1 (status_led
    # prio 2) get scheduled during the filesystem scan. Each top-level
    # entry may issue many hw_proxy round-trips that keep this task in
    # ready state continuously otherwise.
    Machine.delay_ms(1)
  end

  def add_scanned_app(dir_path, name, entry_names)
    app_entry = parse_app_entry(name, dir_path, entry_names)
    if app_entry
      @launcher_apps << app_entry
      Log.info("Found app: #{app_entry[:label]} (#{app_entry[:app]})")
    end
    walk_gc_check
  end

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

  def walk_gc_start
    used = ::FmrbApp.pool_used
    GC.start
    @walk_gc_mark = ::FmrbApp.pool_used
    Log.info("Launcher: walking /app, pool #{used / 1024} -> #{@walk_gc_mark / 1024} KB")
  end

  def walk_gc_check
    mark = @walk_gc_mark
    return unless mark
    used = ::FmrbApp.pool_used
    return if used - mark < WALK_GC_BYTES
    GC.start
    @walk_gc_mark = ::FmrbApp.pool_used
    Log.info("Launcher: walk GC, pool #{used / 1024} -> #{@walk_gc_mark / 1024} KB")
  end

  # An .app.rb without an .app.toml may still be an app through its comment
  # (FmrbApp.app_meta reads the head of the file to tell). Only .app.rb
  # files are tried, so helper .rb files next to apps cost no extra read.
  def comment_app_candidate?(name, entry_names)
    return false unless name.end_with?(S_APP_RB)
    base = name[0, name.length - 3]
    !entry_names.include?("#{base}#{S_TOML}")
  end

  # name is an app's .app.toml or its script; entry_names is the
  # listing of dir_path, used to resolve the script file without touching the
  # filesystem again. The attributes come from the spawner's own reader
  # (FmrbApp.app_meta: the .app.toml and the "#---fmrb" comment merged, the
  # .app.toml winning a key both set), so the launcher shows what a launch
  # will use.
  def parse_app_entry(name, dir_path, entry_names)
    if name.end_with?(S_TOML)
      base = name[0, name.length - S_TOML.length]
      ext = find_script_ext(entry_names, base)
      return nil unless ext
    else
      dot = name.rindex(S_DOT)
      return nil unless dot
      base = name[0, dot]
      ext = name[dot + 1, name.length - dot - 1]
    end
    app_path = "#{dir_path}/#{base}.#{ext}"
    meta = FmrbApp.app_meta(app_path)
    return nil unless meta

    visible = meta[KEY_LAUNCHER_VISIBLE]
    if visible
      v = visible.downcase
      return nil if v == S_FALSE || v == S_ZERO
    end

    # The tab of its kind (doc/archive/launcher_tabs): app_category, or where it is
    # when it has none or one the launcher has no tab for. A stamp pack is
    # not an app to open: the launcher leaves it out.
    tab = -1
    cat = meta[KEY_APP_CATEGORY]
    if cat
      return nil if cat == "stamp"
      tab = lnc_tab_of_category(cat)
    end
    tab = lnc_tab_of_path(app_path) if tab < 0

    icon_file = meta[KEY_ICON] || VM_ICON_FILES[ext]
    label = meta["app_screen_name_#{FmrbI18n.lang}"] || meta[KEY_APP_SCREEN_NAME] || base

    { label: label, app: app_path, tab: tab.to_s, icon_file: icon_file }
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
  LNC_CELL_W = LAUNCHER_ICON_W + LAUNCHER_ICON_PAD_X
  # Left padding, then the scrollbar (LNC_SB_W, 10) and the frame (6): 4
  # columns make 300 px.
  LNC_SIDE_W = LAUNCHER_ICON_PAD_X + 16
  LNC_MIN_COLS = 4
  LNC_MIN_ROWS = 3
  LNC_TOP_GAP = 8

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

  LNC_SB_W = 10

  # The scrollbar runs from under the tabs to just above the rows of the
  # bottom-right arc (the arc is inside the border, and the bar's ground
  # would paint over it).
  def launcher_bar_h
    @lnc_h - LAUNCHER_TOP_H - FmrbApp::CORNER_R + 1
  end
  # The close button's hit square ends 2 px from the frame and starts 12 px
  # in. The Reload icon sits left of it with the same 5 px hit square around
  # its centre, 2 px clear of the close button's.
  LNC_CLOSE_INSET = 7
  LNC_CLOSE_HIT = 5
  LNC_RELOAD_INSET = 20
  LNC_RELOAD_R = 4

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

  # ---- Tabs (doc/archive/launcher_curation L2, doc/archive/launcher_tabs) ----
  #
  # A row under the title bar: All, then the kinds of app, then what came
  # from the App Store. An app's kind is the app_category of its .app.toml
  # (the names the App Store's list uses), worked out when /app is walked
  # and kept in the entry and the index as the tab's number (:tab). An app
  # without one (one a user wrote, an old one) goes by the directory it is
  # in (lnc_tab_of_path), and the built-ins by their name: Shell and Editor
  # under Develop, Linux under Tools. An app the store installed (/app/usr)
  # is under its kind and under Store as well. A tab with no app in it is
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
  # /app/usr, are under All only. Not under /app: the built-ins.
  def lnc_tab_of_path(path)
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
      mask |= 1 << LNC_TAB_STORE if a[:app].to_s.start_with?(LNC_USR_ROOT)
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
        view << a if a[:app].to_s.start_with?(LNC_USR_ROOT)
      elsif lnc_tab_of(a) == tab
        view << a
      end
    end
    @lnc_view = view
    nil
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
    @gfx.fill_rect(lx + 1, y + LAUNCHER_TAB_H - 1, @lnc_w - 2, 1, FmrbConst::THEME_BORDER)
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
        if i == @lnc_tab && !@lnc_linux
          @gfx.fill_rect(tx, y + 1, tw, LAUNCHER_TAB_H - 1, LAUNCHER_ICON_SEL)
        end
        @gfx.draw_rect(tx, y + 1, tw, LAUNCHER_TAB_H - 1, FmrbConst::THEME_BORDER)
        @gfx.draw_text_mixed(tx + LNC_TAB_PAD / 2 - 1, y + 3, lnc_tab_label(i), LAUNCHER_TEXT)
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
  LNC_HIT_PREV = -2
  LNC_HIT_NEXT = -3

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

  # ---- Icon menu (right click / Tab) ----
  #
  # One item for an app: put it on the desktop or take it off. Opened on
  # empty space (target -1) it acts on the launcher's own desktop icon and
  # also offers Reload. Drawn on the launcher's canvas, inside the launcher's
  # rectangle (that is the overlay region the kernel composites), so the icon
  # sprites under it -- composited above the canvas -- are hidden while it is
  # up and shown again by the repaint that takes it down.
  LNC_CTX_W = 150       # "Remove Launcher icon" (120 px) plus the key column
  LNC_CTX_ITEM_H = 14
  LNC_CTX_KEY_COLOR = 0x49
  LNC_KEY_DESK = "D"
  LNC_KEY_RELOAD = "F5"
  LNC_KEY_DELETE = "Del"
  LNC_ITEM_DESK = 0
  LNC_ITEM_RELOAD = 1
  LNC_ITEM_DELETE = 2
  LNC_USR_ROOT = "/app/usr/"

  def lnc_ctx_items
    # The Linux list has no desktop icons to add: Reload only.
    return [LNC_ITEM_RELOAD] if @lnc_linux
    return [LNC_ITEM_DESK, LNC_ITEM_RELOAD] if @lnc_ctx_target < 0
    # An app the App Store put in /app/usr/<id>/ can be deleted from here;
    # the apps that came with the firmware cannot.
    return [LNC_ITEM_DESK, LNC_ITEM_DELETE] if lnc_store_app_dir(lnc_target_path(@lnc_ctx_target).to_s)
    [LNC_ITEM_DESK]
  end

  # The directory of an app the App Store installed (/app/usr/<id>), or nil
  # for any other entry.
  def lnc_store_app_dir(path)
    return nil unless path.start_with?(LNC_USR_ROOT)
    from = LNC_USR_ROOT.length
    slash = path.index(S_SLASH, from)
    return nil unless slash && slash > from
    path[0, slash].to_s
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
    else
      launcher_toggle_desktop(target)
    end
    nil
  end

  # ---- Deleting an app from the App Store ----
  #
  # The menu's Delete (and the Delete key) on an app in /app/usr/<id>/ asks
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
    root = LNC_USR_ROOT[0, LNC_USR_ROOT.length - 1].to_s
    id = dir[LNC_USR_ROOT.length, dir.length - LNC_USR_ROOT.length].to_s
    users = FmrbAppDeps.users(root, id)
    if users.empty?
      open_local_confirm_dialog(fmgr_delete_question(a[:label].to_s), :lnc_delete)
    else
      lines = FmrbAppDeps.question_lines(a[:label].to_s, lnc_store_labels(users), FmrbI18n.lang == "ja")
      open_local_confirm_dialog(lines.join("\n"), :lnc_delete)
    end
    nil
  end

  # The launcher's names of the store apps ids, an id itself when the list
  # does not have it.
  def lnc_store_labels(ids)
    out = []
    apps = @launcher_apps
    i = 0
    while i < ids.size
      dir = "#{LNC_USR_ROOT}#{ids[i]}"
      label = ids[i]
      j = 0
      while j < apps.size
        if lnc_store_app_dir(apps[j][:app].to_s) == dir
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
