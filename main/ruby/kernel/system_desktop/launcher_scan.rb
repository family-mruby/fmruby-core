# Launcher: the scan of /app for apps (boot from the index cache, a walk
# otherwise) and the index cache the walk writes.
# A part of LauncherMixin (launcher.rb has the constants and the list of
# parts); it reopens the module, which is read after launcher.rb.

module LauncherMixin
  # ---- App scanning and the index cache ----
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
  #
  # The store's apps on the SD card (/mnt/sd/app/usr/<id>/, doc/rack_server
  # N9b) are walked after /app and kept in the same index. The header's third
  # field says whether the card's app directory was there when the index was
  # written ("1"): an index written without it is not trusted while it is
  # there (the card was put back), and an index's SD entries are dropped
  # while it is not (the card was taken out). There is no notice of a card
  # going in or out; a restart or a Reload is when the list follows it.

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
          # Written while the card's apps were not there, and they are now.
          if @lnc_sd_now && (header.size < 3 || header[2] != S_ONE)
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
    sd = lnc_sd_apps_dir? ? S_ONE : S_ZERO
    file = File.open(CACHE_PATH, "w")
    file.write("#{CACHE_VERSION}#{S_TAB}#{FmrbI18n.lang}#{S_TAB}#{sd}\n")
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
    scan_sd_apps
    @walk_gc_mark = nil
    settle_scanned_apps(builtin_count)
    Log.info("Launcher: #{@launcher_apps.size} apps found, pool #{::FmrbApp.pool_used / 1024} KB")
  end

  # The cached entries, without any under a category hidden from the
  # launcher: a cache written before the exclude list changed (or by an older
  # firmware) may still carry them, and a stale cache must not resurface them.
  # Nor the SD card's apps while the card is out.
  def cached_launcher_entries
    @lnc_sd_now = lnc_sd_apps_dir?
    cached = load_launcher_cache
    return nil unless cached
    prefixes = launcher_exclude_dirs.map { |d| "/app/#{d}/" }
    no_sd = !@lnc_sd_now
    return cached if prefixes.empty? && !no_sd
    kept = []
    cached.each do |a|
      path = a[:app].to_s
      hidden = false
      prefixes.each { |p| hidden = true if path.start_with?(p) }
      hidden = true if no_sd && path.start_with?(LNC_SD_USR_ROOT)
      kept << a unless hidden
    end
    kept
  end

  # Whether the SD card's app directory is there (a card in, with apps the
  # store put on it).
  def lnc_sd_apps_dir?
    File.directory?(LNC_SD_USR_DIR)
  rescue
    false
  end

  # The store's apps on the SD card, /mnt/sd/app/usr/<id>/: each a directory
  # like the third level of /app. An id the board's own /app/usr also has is
  # left out (that one is the one shown and launched).
  def scan_sd_apps
    ids = read_dir_entries(LNC_SD_USR_DIR)
    return nil unless ids
    ids.each do |f|
      next unless dir_candidate?(f)
      next if File.directory?("#{LNC_USR_ROOT}#{f}")
      full = "#{LNC_SD_USR_ROOT}#{f}"
      entries = read_dir_entries(full)
      next unless entries
      entries.each do |df|
        next unless df.end_with?(S_TOML) || comment_app_candidate?(df, entries)
        add_scanned_app(full, df, entries)
      end
    end
    nil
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
  # filesystem again. An .app.toml with no script beside it is an app when
  # it says rack = (a Web app, doc/rack_server): the toml is what is
  # launched. The attributes come from the spawner's own reader
  # (FmrbApp.app_meta: the .app.toml and the "#---fmrb" comment merged, the
  # .app.toml winning a key both set), so the launcher shows what a launch
  # will use.
  def parse_app_entry(name, dir_path, entry_names)
    if name.end_with?(S_TOML)
      base = name[0, name.length - S_TOML.length]
      ext = find_script_ext(entry_names, base)
      app_path = ext ? "#{dir_path}/#{base}.#{ext}" : "#{dir_path}/#{name}"
    else
      dot = name.rindex(S_DOT)
      return nil unless dot
      base = name[0, dot]
      ext = name[dot + 1, name.length - dot - 1]
      app_path = "#{dir_path}/#{base}.#{ext}"
    end
    meta = FmrbApp.app_meta(app_path)
    return nil unless meta
    return nil unless ext || meta[KEY_RACK]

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

    icon_file = meta[KEY_ICON] || VM_ICON_FILES[ext || "rb"]
    icon_file = lnc_sd_icon(icon_file.to_s) if dir_path.start_with?(LNC_SD_USR_ROOT)
    label = meta["app_screen_name_#{FmrbI18n.lang}"] || meta[KEY_APP_SCREEN_NAME] || base

    { label: label, app: app_path, tab: tab.to_s, icon_file: icon_file }
  end

  # An .app.toml names its icon where the store used to put every app,
  # icon = "app/usr/<id>/<file>". For an app on the SD card that is the same
  # file under /mnt/sd.
  def lnc_sd_icon(icon)
    rel = LNC_USR_ROOT[1, LNC_USR_ROOT.length - 1].to_s
    return "/mnt/sd/#{icon}" if icon.start_with?(rel)
    return "/mnt/sd#{icon}" if icon.start_with?(LNC_USR_ROOT)
    icon
  end
end
