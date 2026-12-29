# System Config dialog module for SystemDesktopApp.
#
# Edits /etc/system_conf.toml and offers reboot. All changes are line-level
# rewrites of the existing file so comments, [[shortcuts]] / [[sync_files]]
# entries, and other unrelated keys are preserved.
#
# The rows are split into pages, picked by the tabs under the title:
#   Display      resolution (Modern only), theme preset, wallpaper,
#                display_margin_x/y
#   Input        keyboard_layout, mouse_scale_x/y
#   Sound & Time audio_volume, timezone
#   System       language, uart_stats, ble/wifi_auto_start, wifi_power_save, the store's
#                "show apps in development" (kept in /home, not in the file)
# and, on System in a release build with WiFi up, one that is not in the
# file: the remote control (doc/remote_guard G2). Its arrows step OFF -> ON
# -> "Pair a PC" (on, and taking new PCs: the number they pair with is
# shown) -> "forget N PCs" -> OFF. OFF and ON take effect at once and are
# kept across restarts; pairing lasts while the row shows it and the dialog
# is open; forgetting the paired PCs waits for Save.
#
# One page is shown at a time, but the dialog edits them all: Save writes
# every page's rows, and Cancel (or a click outside) forgets every page's
# changes, the volume preview included. It is as tall as CFG_PAGE_ROWS rows
# whatever the page, so it never moves while the tabs are switched, and it
# always sits below the menu bar (all 240 lines of the screens: it was one
# column of 14 rows that had to cover the menu bar to fit).
#
# Keys: Tab / Shift+Tab switch pages; Up / Down move between the tab line
# and the rows; Left / Right switch pages on the tab line and step the value
# on a row; Enter saves; Esc cancels.
#
# Save & Reboot is shown only on ESP32; on Linux the user must restart the
# host process manually after a plain Save.

module ConfigDialogMixin
  CFG_PATH    = "/etc/system_conf.toml"
  # Shipped with the firmware, never written at runtime. The kernel boots from
  # it when CFG_PATH is unreadable.
  CFG_FACTORY_PATH = "/etc/system_conf.factory.toml"
  CFG_W       = 280
  CFG_TITLE_H = 14
  CFG_TAB_H   = 14
  CFG_ROW_H   = 14
  CFG_FOOTER_H= 22
  CFG_ARROW_W = 10
  # Keypad Enter (HID usage 0x58; FmrbConst has KEY_ENTER only).
  CFG_KEY_KP_ENTER = 0x58

  CFG_BG     = FmrbConst::THEME_WINDOW_BG
  CFG_TEXT   = FmrbConst::THEME_TEXT
  CFG_HEADER = FmrbConst::THEME_MENU_BG
  CFG_SEL    = FmrbConst::THEME_HIGHLIGHT
  CFG_BTN    = FmrbConst::THEME_BUTTON
  CFG_BORDER = FmrbConst::THEME_BORDER

  # Named theme presets. On save, the chosen preset expands to nine color
  # entries written into the [theme] section.
  CFG_THEME_PRESETS = {
    # The machine's own look: the same nine values every config/system_conf_*
    # ships (wasm excepted) and the same ones page_settings_wasm.c puts back
    # when the browser is asked for the device palette. All three say "light";
    # keep them in step.
    "light" => {
      desktop_bg: 0xF6, menu_bg: 0xC5, window_bg: 0xFF, text: 0x00,
      text_light: 0xFF, highlight: 0xEE, border: 0x60, button: 0x60, dir_color: 0x03
    },
    "dark" => {
      desktop_bg: 0x00, menu_bg: 0x49, window_bg: 0x24, text: 0xFF,
      text_light: 0xFF, highlight: 0x6D, border: 0xB6, button: 0x49, dir_color: 0x1D
    },
    # What the browser build ships with. It is here so the machine can name
    # the colours it is actually wearing: without it the browser's own default
    # matched no preset and this row read "light", and saving made that true.
    # Keep in step with the [theme] block of config/boards/wasm/system_conf.toml.
    "cyberpunk" => {
      desktop_bg: 0x00, menu_bg: 0x22, window_bg: 0x00, text: 0x1C,
      text_light: 0xFF, highlight: 0xE3, border: 0x0E, button: 0x46, dir_color: 0xFC
    },
  }
  CFG_THEME_KEYS = [:desktop_bg, :menu_bg, :window_bg, :text, :text_light,
                    :highlight, :border, :button, :dir_color]

  # Setting rows. :enum -> options[], :float / :int -> min/max/step,
  # :bool -> on/off. field is the TOML key, or :theme_preset (synthetic) which
  # expands to the nine [theme] entries on save. page is the tab the row is
  # on (CFG_PAGES); a page shows its rows in this order.
  # Rows a browser has no answer for. The mouse scale is applied to a
  # relative device in usb_task; a page sends absolute canvas coordinates, so
  # nothing the slider does can reach them. The radios do not exist -- the web
  # config file says so in a comment, while Save was writing both keys back.
  CFG_WEB_HIDDEN = ["mouse_scale_x", "mouse_scale_y",
                    "ble_auto_start", "wifi_auto_start", "wifi_power_save"]

  # Retro has one radio. The S3 runs WiFi or BLE, never both: software
  # coexistence is off in sdkconfig because it makes NimBLE lose sync about
  # ten seconds after boot, and the two also share the internal RAM
  # (main/drivers/wifi/wifi_task.c says the same at more length).
  #
  # Boot settles a both-on config by starting BLE and logging a warning, so
  # turning WiFi on and leaving BLE on looks like "I switched WiFi on and
  # nothing happened" -- the warning is in the serial log, which is not where
  # the person who used the dialog is looking. Turning one on here turns the
  # other off, so the dialog shows what the machine will actually do.
  #
  # Modern keeps both: its radios are on the C6, where they coexist. Every
  # other family is an S3 with one radio (Retro, and the AtomS3R's "mini").
  CFG_ONE_RADIO = (FmrbConst::HW_FAMILY != "modern")
  CFG_RADIO_OTHER = { "ble_auto_start"  => "wifi_auto_start",
                      "wifi_auto_start" => "ble_auto_start" }

  # keyboard_layout: "auto" follows the layout Linux is set to, and only the
  # native program (Linux) offers it (doc/linux_native L9d) -- it alone has
  # FmrbSystem.linux_keyboard. Devices, the simulation and the browser keep
  # jp / us.
  CFG_KBD_AUTO = FmrbSystem.respond_to?(:linux_keyboard)
  CFG_KBD_OPTIONS = CFG_KBD_AUTO ? ["auto", "jp", "us"] : ["jp", "us"]

  # Resolution (doc/modern_resolution): Modern's screen is 426x240 or 640x360,
  # stored as display_width / display_height and read at boot, so a change
  # takes a restart like the other boot-time rows (Save & Reboot). The Modern
  # boards and the Modern simulation only: the browser's page picks its own
  # size, the native program's machine definition has it (CFG_KBD_AUTO is
  # what tells the native program apart here), and Retro has one screen. The
  # kernel boots any other value as 426x240, so the row shows that for one.
  # Not the CoreP4X either: its square panel has the one screen, 480x480
  # (doc/corep4x), and the kernel boots it at that whatever the file says.
  CFG_RES_ROW = (FmrbConst::HW_FAMILY == "modern" && FmrbConst::BOARD != "wasm" &&
                 FmrbConst::BOARD != "corep4x" && !CFG_KBD_AUTO)
  CFG_RES_OPTIONS = ["426x240", "640x360"]

  # The tabs, in order: the label's string key. A page with no row left (the
  # browser hides some) gets no tab.
  CFG_PAGES = [:cfg_page_display, :cfg_page_input, :cfg_page_sound, :cfg_page_system]
  CFG_PAGE_DISPLAY = 0
  CFG_PAGE_INPUT   = 1
  CFG_PAGE_SOUND   = 2
  CFG_PAGE_SYSTEM  = 3

  CFG_SETTINGS = [
    # "resolution" is not a key of the file: it stands for display_width and
    # display_height, which Save writes from it (like theme_preset).
    { key: :resolution,       field: "resolution",       type: :enum,  page: CFG_PAGE_DISPLAY,
      options: CFG_RES_OPTIONS },
    { key: :theme,            field: "theme_preset",     type: :enum,  page: CFG_PAGE_DISPLAY,
      options: ["light", "dark", "cyberpunk"] },
    # The choices are found when the dialog opens (cfg_scan_wallpapers), so
    # this list is only the two that always exist. "" means "whatever the
    # theme says"; a path names a file and beats the theme.
    { key: :wallpaper,        field: "wallpaper",        type: :enum,  page: CFG_PAGE_DISPLAY,
      options: ["", "none"] },
    { key: :display_margin_x, field: "display_margin_x", type: :int,   page: CFG_PAGE_DISPLAY,
      min: 0, max: 16, step: 1 },
    { key: :display_margin_y, field: "display_margin_y", type: :int,   page: CFG_PAGE_DISPLAY,
      min: 0, max: 16, step: 1 },
    { key: :keyboard_layout,  field: "keyboard_layout",  type: :enum,  page: CFG_PAGE_INPUT,
      options: CFG_KBD_OPTIONS },
    { key: :mouse_scale_x,    field: "mouse_scale_x",    type: :float, page: CFG_PAGE_INPUT,
      min: 0.1, max: 2.0, step: 0.1 },
    { key: :mouse_scale_y,    field: "mouse_scale_y",    type: :float, page: CFG_PAGE_INPUT,
      min: 0.1, max: 2.0, step: 0.1 },
    # 0 = silence, 10 = the loudest the output goes (doc/reference/audio_output.md). Heard as
    # it is stepped, like a knob; saved by Save like every other row.
    { key: :audio_volume,     field: "audio_volume",     type: :int,   page: CFG_PAGE_SOUND,
      min: 0, max: 10, step: 1 },
    { key: :timezone,         field: "timezone",         type: :enum,  page: CFG_PAGE_SOUND,
      options: ["JST-9", "UTC", "EST5", "PST8", "CET-1", "CST-8"] },
    { key: :language,         field: "language",         type: :enum,  page: CFG_PAGE_SYSTEM,
      options: ["en", "ja"] },
    { key: :uart_stats,       field: "uart_stats",       type: :bool,  page: CFG_PAGE_SYSTEM },
    # Applied by Save without a restart where the board can (cfg_do_save).
    { key: :ble_auto_start,   field: "ble_auto_start",   type: :bool,  page: CFG_PAGE_SYSTEM },
    { key: :wifi_auto_start,  field: "wifi_auto_start",  type: :bool,  page: CFG_PAGE_SYSTEM },
    # Applied by Save without a restart (cfg_write; doc/wifi_latency).
    { key: :wifi_power_save,  field: "wifi_power_save",  type: :bool,  page: CFG_PAGE_SYSTEM },
    # The store's, not the kernel's: kept in cfg_store_dev_path (cfg_load,
    # cfg_write), which the store reads when it opens.
    { key: :appstore_show_dev, field: "appstore_show_dev", type: :bool, page: CFG_PAGE_SYSTEM },
  ].reject { |s| (FmrbConst::BOARD == "wasm" && CFG_WEB_HIDDEN.include?(s[:field])) ||
                 (s[:field] == "resolution" && !CFG_RES_ROW) }

  # The release build's WiFi remote control (doc/remote_guard G2). Not in the
  # file: the switch and the paired PCs live on the board (NVS), the switch
  # kept until it is turned off. Shown only where FmrbSystem.remote_access
  # says the build has the guard -- a development build's remote control
  # needs no allowing.
  # On the System page, after the file's rows.
  CFG_REMOTE_ROWS = [
    { key: :remote_access, field: "remote_access", type: :remote, page: CFG_PAGE_SYSTEM },
  ]

  # Whether the app store lists the apps marked stage = "dev"
  # (doc/archive/launcher_curation L5s). In /home rather than in system_conf: it is
  # the user's like the store's other settings there (appstore_base.txt,
  # appstore_sources.txt), and in the browser /home is what outlives a
  # reload, where /etc is rebuilt from the bundle. "1" for on. A method,
  # not a constant: a Spinel constant is a static in internal RAM.
  def cfg_store_dev_path
    "/home/appstore_show_dev.txt"
  end

  # Rows a page has room for. The fullest page has seven (System with the
  # remote control and the store's row); a page that would outgrow this
  # wants a new tab rather than a taller dialog.
  CFG_PAGE_ROWS = 7

  # The same height on every page, so the dialog does not jump when the tabs
  # are switched. The 2 is the gap under the tabs, the 4 the gap between the
  # last row and the footer's separator line. 154 lines: on a 240-line screen
  # it sits below the 13-line menu bar with room to spare.
  CFG_H = CFG_TITLE_H + CFG_TAB_H + 2 + CFG_PAGE_ROWS * CFG_ROW_H + 4 + CFG_FOOTER_H

  # Gap between the menu bar and the dialog when the screen is too short to
  # centre it there.
  CFG_TOP_GAP = 4

  CFG_BTN_H = CFG_FOOTER_H - 8

  # ---- Widgets ----
  #
  # Only the footer buttons. The setting rows and the tabs stay hand-drawn: a row
  # is a label, a derived value and two arrows, where the value is typed
  # (enum / bool / int / float), its text is computed and sometimes
  # localized, and the row carries a selection highlight. Nothing in the
  # widget set means that, and making Enum mean it would need an app-side
  # table mapping shown text back to stored value -- the same "belongs to
  # the app" argument that kept List out.

  def build_config_widgets
    lc = FmrbI18n.t(:cancel)
    ls = FmrbI18n.t(:save)
    lr = FmrbI18n.t(:save_and_reboot)
    @ui.button(:cfg_cancel, 0, 0, FmrbI18n.text_width(lc) + 12, CFG_BTN_H, lc)
    @ui.button(:cfg_save, 0, 0, FmrbI18n.text_width(ls) + 12, CFG_BTN_H, ls)
    @ui.button(:cfg_reboot, 0, 0, FmrbI18n.text_width(lr) + 12, CFG_BTN_H, lr)
    show_config_widgets(false)
    nil
  end

  def show_config_widgets(on)
    @ui.set_visible(:cfg_cancel, on)
    @ui.set_visible(:cfg_save, on)
    # Rebooting is an ESP32 thing; on Linux the button is never shown.
    @ui.set_visible(:cfg_reboot, on && FmrbConst::PLATFORM == "esp32")
    nil
  end

  # Widths were fixed when the buttons were made; only where they sit
  # depends on the dialog, which moves.
  def place_config_widgets(btn_y)
    cancel = @ui.find(:cfg_cancel)
    save = @ui.find(:cfg_save)
    reboot = @ui.find(:cfg_reboot)
    esp32 = (FmrbConst::PLATFORM == "esp32")
    total = cancel.w + save.w + (esp32 ? reboot.w + 12 : 6)
    bx = @cfg_x + (CFG_W - total) / 2
    @ui.move(:cfg_cancel, bx, btn_y, cancel.w, CFG_BTN_H)
    bx += cancel.w + 6
    @ui.move(:cfg_save, bx, btn_y, save.w, CFG_BTN_H)
    bx += save.w + 6
    @ui.move(:cfg_reboot, bx, btn_y, reboot.w, CFG_BTN_H) if esp32
    nil
  end

  def handle_config_dialog_widget(id)
    case id
    when :cfg_cancel then close_config_dialog
    when :cfg_save   then cfg_do_save(false)
    when :cfg_reboot then cfg_do_save(true)
    end
    nil
  end

  # ---- Lifecycle ----

  def open_config_dialog
    @cfg_open = true
    show_config_widgets(true)
    @cfg_values = {}
    @cfg_file_lines = []
    @cfg_selected = -1
    @cfg_status = nil
    @cfg_status_until = 0
    cfg_build_pages
    @cfg_h = CFG_H
    @cfg_forget = false
    # Pairing is open only while this dialog shows it: start from closed (a
    # dialog that went away without closing, say with a crashed desktop,
    # leaves it open until the next one).
    @cfg_pairing = false
    FmrbSystem.set_remote_pairing(false) if FmrbSystem.remote_access >= 0
    @cfg_code_shown = FmrbSystem.remote_access_code
    @cfg_x = (@window_width - CFG_W) / 2
    # Centred in the screen below the menu bar, never over it. picoruby
    # resolves bare constants in the mixin's lexical scope only, so reach
    # into the including class explicitly.
    menu_h = self.class::MENU_BAR_HEIGHT
    @cfg_y = menu_h + (@window_height - menu_h - @cfg_h) / 2
    @cfg_y = menu_h + CFG_TOP_GAP if @cfg_y < menu_h + CFG_TOP_GAP
    cfg_layout_tabs
    cfg_scan_wallpapers
    cfg_load
    # The volume row plays as it is stepped but is saved only by Save, like
    # every other row; this is what closing without Save puts back.
    @cfg_volume_saved = FmrbApp.audio_volume
    close_launcher
    close_dropdown
    # take_keys: the tabs and rows answer the keyboard (Tab, the arrows,
    # Enter, Esc) whoever had it, and it goes back to them when this closes.
    notify_overlay_state(true, @cfg_x, @cfg_y, CFG_W, @cfg_h, false, true)
    update_composite_regions
    draw_foreground
  end

  # The pages there are on this machine: each page's rows, in CFG_SETTINGS
  # order, with the remote control rows on System where the build has them.
  # A page left with no rows (the browser hides some) is dropped, tab and
  # all.
  def cfg_build_pages
    remote = FmrbSystem.remote_access >= 0
    pages = []
    keys = []
    CFG_PAGES.each_with_index do |label, pi|
      rows = []
      CFG_SETTINGS.each { |s| rows << s if s[:page] == pi }
      if remote
        CFG_REMOTE_ROWS.each { |s| rows << s if s[:page] == pi }
      end
      next if rows.empty?
      pages << rows
      keys << label
    end
    @cfg_pages = pages
    @cfg_page_keys = keys
    @cfg_page = 0
    @cfg_rows = pages[0]
    nil
  end

  # Where each tab sits: its label's width plus padding, left to right from
  # the dialog's left edge. Measured once per opening (the language changes
  # only with a restart).
  def cfg_layout_tabs
    xs = []
    ws = []
    x = @cfg_x + 4
    @cfg_page_keys.each do |k|
      w = FmrbI18n.text_width(FmrbI18n.t(k)) + 12
      xs << x
      ws << w
      x += w + 2
    end
    @cfg_tab_x = xs
    @cfg_tab_w = ws
    nil
  end

  def cfg_tab_y
    @cfg_y + CFG_TITLE_H + 1
  end

  def cfg_show_page(i)
    n = @cfg_pages.size
    i = (i + n) % n
    return if i == @cfg_page
    @cfg_page = i
    @cfg_rows = @cfg_pages[i]
    @cfg_selected = -1
    draw_foreground
    nil
  end

  def close_config_dialog
    return unless @cfg_open
    @cfg_open = false
    # New PCs pair only while the dialog shows the number.
    cfg_stop_pairing
    # Every other row is simply forgotten when the dialog closes unsaved; the
    # volume was already playing, so it goes back to what is saved.
    if FmrbApp.audio_volume != @cfg_volume_saved
      FmrbSystem.preview_audio_volume(@cfg_volume_saved)
    end
    # Hidden and flushed before the repaint, or their holes land on whatever
    # was behind the dialog.
    show_config_widgets(false)
    @ui.flush
    notify_overlay_after_dialog
    update_composite_regions
    draw_foreground
  end

  def hit_config_dialog?(x, y)
    @cfg_open &&
      x >= @cfg_x && x < @cfg_x + CFG_W &&
      y >= @cfg_y && y < @cfg_y + @cfg_h
  end

  # ---- Loading ----

  def cfg_load
    path = CFG_PATH
    @cfg_file_lines = []
    begin
      f = File.open(path, "r")
      content = f.read
      f.close
      @cfg_file_lines = content.split("\n", -1)
    rescue => e
      Log.warn("Config: cannot read #{CFG_PATH}: #{e.message}")
    end

    # The kernel boots from the factory copy when the live file is damaged, so
    # show the same thing here instead of an empty dialog that would save a
    # near-empty file over what is left.
    if @cfg_file_lines.empty? || (@cfg_file_lines.size == 1 && @cfg_file_lines[0].to_s.strip.empty?)
      begin
        f = File.open(CFG_FACTORY_PATH, "r")
        content = f.read
        f.close
        @cfg_file_lines = content.split("\n", -1)
        Log.warn("Config: #{CFG_PATH} unusable, showing factory settings")
      rescue => e
        Log.warn("Config: cannot read #{CFG_FACTORY_PATH}: #{e.message}")
      end
    end

    theme = {}
    in_theme = false
    other_section = false
    @cfg_file_lines.each do |raw|
      line = raw.strip
      next if line.empty? || line.start_with?("#")
      if line.start_with?("[")
        in_theme = (line == "[theme]")
        other_section = !in_theme
        next
      end
      idx = line.index("=")
      next unless idx
      key = line[0, idx].strip
      val_str = line[idx + 1, line.length - idx - 1].to_s
      hash_idx = val_str.index("#")
      val_str = val_str[0, hash_idx] if hash_idx
      val_str = val_str.strip
      val = cfg_parse_value(val_str)
      if in_theme
        theme[key.to_sym] = val
      elsif !other_section
        @cfg_values[key] = val
      end
    end

    @cfg_values["theme_preset"] = cfg_detect_preset(theme) || "light"
    @cfg_values["appstore_show_dev"] = cfg_store_dev?
    res = "#{@cfg_values['display_width']}x#{@cfg_values['display_height']}"
    @cfg_values["resolution"] = CFG_RES_OPTIONS.include?(res) ? res : CFG_RES_OPTIONS[0]
    CFG_SETTINGS.each { |s| cfg_ensure_default(s) }
    # What the rows showed when the dialog opened: Save writes only the rows
    # changed since (cfg_write).
    @cfg_loaded = @cfg_values.dup
  end

  def cfg_store_dev?
    return false unless File.exist?(cfg_store_dev_path)
    f = File.open(cfg_store_dev_path, "r")
    v = f.read.to_s.strip
    f.close
    v == "1"
  rescue => e
    Log.warn("Config: cannot read #{cfg_store_dev_path}: #{e.message}")
    false
  end

  # true when written. Only when the row changed, like the file's rows.
  def cfg_write_store_dev
    on = @cfg_values["appstore_show_dev"] ? true : false
    was = @cfg_loaded["appstore_show_dev"] ? true : false
    return true if on == was
    f = File.open(cfg_store_dev_path, "w")
    f.write(on ? "1\n" : "0\n")
    f.close
    true
  rescue => e
    Log.error("Config: cannot write #{cfg_store_dev_path}: #{e.message}")
    false
  end

  def cfg_parse_value(s)
    return true  if s == "true"
    return false if s == "false"
    if s.length >= 2 && s.start_with?('"') && s.end_with?('"')
      return s[1, s.length - 2]
    end
    # 0x.. -- how every [theme] colour is written. Without this they came back
    # as the strings "0xC5" and so on, matched no preset (which holds numbers),
    # and the Theme row read "light" whatever the file actually said. Saving
    # then made that true.
    if cfg_hex?(s)
      return s[2, s.length - 2].to_s.to_i(16)
    end
    numeric, has_dot = cfg_classify_numeric(s)
    if numeric
      return has_dot ? s.to_f : s.to_i
    end
    s
  end

  # "0x" followed by at least one hex digit, in either case. No regex.
  def cfg_hex?(s)
    return false if s.length < 3
    return false unless s.getbyte(0) == 48                       # '0'
    b1 = s.getbyte(1)
    return false unless b1 == 120 || b1 == 88                    # 'x' 'X'
    i = 2
    while i < s.length
      b = s.getbyte(i)
      ok = (b >= 48 && b <= 57) || (b >= 65 && b <= 70) || (b >= 97 && b <= 102)
      return false unless ok
      i += 1
    end
    true
  end

  # Returns [numeric?, has_dot?]. Accepts optional leading '-' and decimal
  # digits with at most one '.'. Used in place of a regex.
  def cfg_classify_numeric(s)
    return [false, false] if s.length == 0
    i = 0
    i = 1 if s.getbyte(0) == 45  # '-'
    return [false, false] if i >= s.length
    has_dot = false
    saw_digit = false
    while i < s.length
      b = s.getbyte(i)
      if b == 46
        return [false, false] if has_dot
        has_dot = true
      elsif b >= 48 && b <= 57
        saw_digit = true
      else
        return [false, false]
      end
      i += 1
    end
    [saw_digit, has_dot]
  end

  # The preset the machine is wearing right now, from the constants every VM
  # gets at startup -- not from the file, which the desktop would otherwise
  # have to read before it can pick a wallpaper.
  # One radio (Retro): switching one on switches the other off. Only in that
  # direction -- switching a radio off says nothing about the other one.
  def cfg_enforce_one_radio(field)
    return nil unless CFG_ONE_RADIO
    return nil unless @cfg_values[field]
    other = CFG_RADIO_OTHER[field]
    return nil unless other
    @cfg_values[other] = false
    nil
  end

  # The wallpaper row's choices are whatever the machine has, so they are
  # found rather than listed: "" (follow the theme), "none" (no picture), the
  # shipped pictures, and any .png the user has put in /home. Scanned once
  # when the dialog opens -- a directory read per key press would be felt.
  def cfg_options_for(s)
    return s[:options] unless s[:key] == :wallpaper
    @cfg_wallpapers || s[:options]
  end

  def cfg_scan_wallpapers
    list = ["", "none"]
    # /usr/share/backgrounds is what the machine ships; /home/backgrounds is
    # where the owner puts theirs. /home itself is not scanned: it is the
    # owner's own space, and reading every name in it to offer some of them
    # as wallpapers is not this dialog's business.
    ["/usr/share/backgrounds", "/home/backgrounds"].each do |dir|
      begin
        d = Dir.open(dir)
        names = []
        while (ent = d.read)
          names << ent if ent.end_with?(".png")
        end
        d.close
        names.sort.each { |n| list << "#{dir}/#{n}" }
      rescue
        # A machine without that directory simply offers fewer choices.
      end
    end
    @cfg_wallpapers = list
  end

  def cfg_current_preset
    cfg_detect_preset({
      desktop_bg: FmrbConst::THEME_DESKTOP_BG,
      menu_bg: FmrbConst::THEME_MENU_BG,
      window_bg: FmrbConst::THEME_WINDOW_BG,
      text: FmrbConst::THEME_TEXT,
      text_light: FmrbConst::THEME_TEXT_LIGHT,
      highlight: FmrbConst::THEME_HIGHLIGHT,
      border: FmrbConst::THEME_BORDER,
      button: FmrbConst::THEME_BUTTON,
      dir_color: FmrbConst::THEME_DIR_COLOR,
    })
  end

  def cfg_detect_preset(theme)
    CFG_THEME_PRESETS.each do |name, preset|
      match = true
      CFG_THEME_KEYS.each do |k|
        if preset[k] != theme[k]
          match = false
          break
        end
      end
      return name if match
    end
    nil
  end

  def cfg_ensure_default(s)
    # The volume is shown as it is now, not as the file says: the machine
    # writes it itself, and a file from before there was a volume has no
    # line for it -- where the generic default below would mean silence.
    if s[:field] == "audio_volume"
      @cfg_values["audio_volume"] = FmrbApp.audio_volume
      return
    end
    return if @cfg_values.key?(s[:field])
    # A file without the line follows the board's own default.
    if s[:field] == "wifi_power_save"
      @cfg_values["wifi_power_save"] = FmrbSystem.wifi_power_save?
      return
    end
    if s[:field] == "ble_auto_start"
      @cfg_values["ble_auto_start"] = FmrbSystem.ble_auto_start?
      return
    end
    case s[:type]
    when :enum  then @cfg_values[s[:field]] = cfg_options_for(s)[0]
    when :bool  then @cfg_values[s[:field]] = false
    when :int, :float then @cfg_values[s[:field]] = s[:min]
    end
  end

  # ---- Drawing ----

  def draw_config_dialog
    return unless @cfg_open
    x = @cfg_x
    y = @cfg_y
    draw_panel_frame(x, y, CFG_W, @cfg_h, CFG_TITLE_H, CFG_BG, CFG_HEADER)
    @gfx.draw_text(x + 4, y + 3, FmrbI18n.t(:config), FmrbConst::THEME_TEXT_LIGHT, CFG_HEADER, mixed: true)
    cfg_draw_tabs
    @cfg_rows.each_with_index { |s, i| cfg_draw_row(i, s) }
    cfg_draw_footer
  end

  # The tab line, drawn as FmrbUI#tabs draws its row (FmrbUI.draw_tab_shape):
  # outlined, not filled; the page shown is taller, has the highlight along
  # its top, stands open to the page below and has the dark ink; the others
  # are 2 px lower and faint. With the keyboard on the tab line (no row
  # selected) the shown tab has the widget's focus mark: a line in the
  # highlight colour right under its label. The tabs' places and widths
  # (cfg_layout_tabs) are as before, so is what a click hits.
  def cfg_draw_tabs
    ty = cfg_tab_y
    base = ty + CFG_TAB_H - 1
    # The ground under the tabs is the panel's: draw_config_dialog has just
    # filled it (draw_panel_frame), and this is drawn only from there.
    @gfx.draw_line(@cfg_x + 1, base, @cfg_x + CFG_W - 2, base, CFG_BORDER)
    @cfg_page_keys.each_with_index do |k, i|
      tx = @cfg_tab_x[i]
      tw = @cfg_tab_w[i]
      cur = (i == @cfg_page)
      top = cur ? ty : ty + 2
      FmrbUI.draw_tab_shape(@gfx, tx, top, tw, base, cur, CFG_BG)
      label = FmrbI18n.t(k)
      @gfx.draw_text_mixed(tx + 6, top + 3, label, cur ? CFG_TEXT : CFG_BORDER)
      if cur && @cfg_selected < 0
        @gfx.draw_line(tx + 6, ty + 11, tx + 5 + FmrbI18n.text_width(label), ty + 11, CFG_SEL)
      end
    end
    nil
  end

  def cfg_row_y(i)
    @cfg_y + CFG_TITLE_H + CFG_TAB_H + 2 + i * CFG_ROW_H
  end

  def cfg_arrow_l_x
    @cfg_x + CFG_W / 2 - 4
  end

  def cfg_arrow_r_x
    @cfg_x + CFG_W - 14
  end

  def cfg_value_x
    @cfg_x + CFG_W / 2 + 8
  end

  def cfg_value_text(s)
    v = @cfg_values[s[:field]]
    case s[:type]
    when :remote then cfg_remote_text
    when :bool  then v ? FmrbI18n.t(:on) : FmrbI18n.t(:off)
    when :float then sprintf("%.1f", v.to_f)
    when :int   then v.to_i.to_s
    when :enum
      if s[:key] == :theme
        FmrbI18n.t("theme_#{v}".to_sym)
      elsif s[:key] == :resolution
        "#{FmrbI18n.t(v.to_s == CFG_RES_OPTIONS[0] ? :res_standard : :res_high)} (#{v})"
      elsif s[:key] == :wallpaper
        cfg_wallpaper_text(v.to_s)
      elsif s[:key] == :keyboard_layout && v.to_s == "auto" && CFG_KBD_AUTO
        "auto (#{cfg_linux_keyboard})"
      else
        v.to_s
      end
    else v.to_s
    end
  end

  # A path is too long for the value column, so only the file's own name is
  # shown; the two special values get words instead.
  # The layout Linux is set to, for "auto" (CFG_KBD_AUTO: the native program,
  # whose desktop is the mruby one). The Spinel desktop has no
  # FmrbSystem.linux_keyboard, and its compiler refuses the call even behind the
  # respond_to? guard, so the call is stripped from that build.
  def cfg_linux_keyboard
    #:spinel-strip-begin
    return FmrbSystem.linux_keyboard
    #:spinel-strip-end
    ""
  end

  # "OFF", "ON", "Pair 123456" (the number a new PC pairs with) or "Pair
  # (locked)" after too many wrong numbers, until it is stepped away from and
  # back. "Forget N PCs" while that waits for Save.
  def cfg_remote_text
    if @cfg_forget
      return "#{FmrbI18n.t(:remote_forget)} #{FmrbSystem.remote_access_paired} PC"
    end
    return FmrbI18n.t(:off) if FmrbSystem.remote_access != 1
    return FmrbI18n.t(:on) unless @cfg_pairing
    code = FmrbSystem.remote_access_code
    return "#{FmrbI18n.t(:remote_pair)} (#{FmrbI18n.t(:remote_locked)})" if code == -2
    return FmrbI18n.t(:remote_pair) if code < 0
    "#{FmrbI18n.t(:remote_pair)} #{sprintf('%06d', code)}"
  end

  # Stop taking new PCs, if this dialog had started to.
  def cfg_stop_pairing
    return unless @cfg_pairing
    @cfg_pairing = false
    FmrbSystem.set_remote_pairing(false)
  end

  def cfg_wallpaper_text(v)
    return FmrbI18n.t(:wallpaper_theme) if v.length == 0
    return FmrbI18n.t(:wallpaper_none) if v == "none"
    idx = v.rindex("/")
    idx ? v[idx + 1, v.length - idx - 1].to_s : v
  end

  def cfg_draw_row(i, s)
    y = cfg_row_y(i)
    sel = (i == @cfg_selected)
    bg = sel ? CFG_SEL : CFG_BG
    fg = sel ? cfg_sel_text : CFG_TEXT
    @gfx.fill_rect(@cfg_x + 1, y - 1, CFG_W - 2, CFG_ROW_H, bg)
    @gfx.draw_text(@cfg_x + 4, y + 2, FmrbI18n.t(s[:key]), fg, bg, mixed: true)
    @gfx.draw_text(cfg_arrow_l_x, y + 2, "<", fg, bg)
    @gfx.draw_text(cfg_arrow_r_x, y + 2, ">", fg, bg)
    @gfx.draw_text(cfg_value_x, y + 2, cfg_value_text(s), fg, bg, mixed: true)
  end

  # The ink on the highlight (the row selected). The theme's
  # text colour wherever it reads there, which leaves light (black on pink)
  # and dark (white on grey) as they were. Where it does not -- cyberpunk's
  # green 0x1C on magenta 0xE3, about 2.3:1 -- the theme colour that stands
  # out most from the highlight: there the window background, black (about
  # 6.7:1). Never 0x01, the colour key. The bar is 3:1 (300 here), WCAG's
  # floor for large text and controls. Worked out when drawn, a few integer
  # operations: no constant or ivar for it, since a Spinel constant is a
  # static in internal RAM.
  def cfg_sel_text
    hl = cfg_lum(CFG_SEL)
    return CFG_TEXT if cfg_contrast(CFG_TEXT, hl) >= 300
    best = CFG_TEXT
    best = cfg_inkier(FmrbConst::THEME_TEXT_LIGHT, best, hl)
    best = cfg_inkier(CFG_BG, best, hl)
    best = cfg_inkier(CFG_HEADER, best, hl)
    best = cfg_inkier(CFG_BORDER, best, hl)
    cfg_inkier(CFG_BTN, best, hl)
  end

  def cfg_inkier(c, best, hl)
    return best if c == 0x01
    cfg_contrast(c, hl) > cfg_contrast(best, hl) ? c : best
  end

  # Relative luminance of an RGB332 colour, scaled by 4,410,000 (= 1.0).
  # Gamma 2 rather than sRGB's 2.2: near enough to rank colours, and whole
  # numbers only.
  def cfg_lum(c)
    r = (c >> 5) & 7
    g = (c >> 2) & 7
    b = c & 3
    19134 * r * r + 64368 * g * g + 35378 * b * b
  end

  # The contrast ratio between c and a luminance from cfg_lum, x100:
  # (L1 + 0.05) / (L2 + 0.05), the lighter over the darker.
  def cfg_contrast(c, lum)
    a = cfg_lum(c) + 220500
    b = lum + 220500
    a > b ? a * 100 / b : b * 100 / a
  end

  def cfg_draw_footer
    x = @cfg_x
    y = @cfg_y + @cfg_h - CFG_FOOTER_H
    w = CFG_W
    # Inside the frame, not over it. Filling the full width from @cfg_x
    # painted out the dialog's left and right border columns and its bottom
    # row, which left the buttons looking as though they sat outside the
    # window: the last frame line anyone could see was the separator above
    # them.
    # Not the last two rows either: the bottom arcs of the rounded frame
    # pass through them, and nothing in the footer reaches there.
    @gfx.fill_rect(x + 1, y + 1, w - 2, CFG_FOOTER_H - 4, CFG_BG)
    @gfx.draw_line(x + 1, y, x + w - 2, y, CFG_BORDER)

    btn_y = y + 4
    btn_h = CFG_FOOTER_H - 8
    place_config_widgets(btn_y)
    @ui.invalidate_all

    if @cfg_status
      @gfx.draw_text(x + 4, btn_y + 3, @cfg_status, CFG_TEXT, CFG_BG, mixed: true)
    end
  end

  # ---- Interaction ----

  def handle_config_dialog_click(x, y)
    ty = cfg_tab_y
    if y >= ty && y < ty + CFG_TAB_H
      @cfg_tab_x.each_with_index do |tx, i|
        next unless x >= tx && x < tx + @cfg_tab_w[i]
        cfg_show_page(i)
        return
      end
      return
    end
    @cfg_rows.each_with_index do |s, i|
      ry = cfg_row_y(i)
      next unless y >= ry - 1 && y < ry + CFG_ROW_H - 1
      @cfg_selected = i
      if x >= cfg_arrow_l_x && x < cfg_arrow_l_x + CFG_ARROW_W
        cfg_cycle(s, -1)
      elsif x >= cfg_arrow_r_x && x < cfg_arrow_r_x + CFG_ARROW_W
        cfg_cycle(s, +1)
      end
      draw_foreground
      return
    end
  end

  # Tab / Shift+Tab: the next or previous page, wherever the keyboard is.
  # Up / Down: between the tab line (-1) and the page's rows. Left / Right:
  # the page on the tab line, the value on a row. Enter saves, Esc cancels
  # (as the buttons do). Every other key is swallowed: the dialog is modal.
  def handle_config_dialog_key(scancode, shift)
    case scancode
    when FmrbConst::KEY_TAB
      cfg_show_page(@cfg_page + (shift ? -1 : 1))
    when FmrbConst::KEY_UP
      if @cfg_selected >= 0
        @cfg_selected -= 1
        draw_foreground
      end
    when FmrbConst::KEY_DOWN
      if @cfg_selected < @cfg_rows.size - 1
        @cfg_selected += 1
        draw_foreground
      end
    when FmrbConst::KEY_LEFT, FmrbConst::KEY_RIGHT
      dir = (scancode == FmrbConst::KEY_LEFT) ? -1 : 1
      if @cfg_selected < 0
        cfg_show_page(@cfg_page + dir)
      else
        cfg_cycle(@cfg_rows[@cfg_selected], dir)
        draw_foreground
      end
    when FmrbConst::KEY_ENTER, CFG_KEY_KP_ENTER
      cfg_do_save(false)
    when FmrbConst::KEY_ESC
      close_config_dialog
    end
    nil
  end

  def cfg_hit_rect?(x, y, r)
    return false unless r
    x >= r[0] && x < r[0] + r[2] && y >= r[1] && y < r[1] + r[3]
  end

  def cfg_cycle(s, dir)
    field = s[:field]
    case s[:type]
    when :remote
      # OFF (0) -> ON (1) -> pair a PC (2) -> forget the PCs (3) -> OFF. ON
      # and OFF at once, like the volume (nothing here goes into the file;
      # the board keeps the switch). Pairing is on, and taking new PCs while
      # the row stays there. Forgetting waits for Save, so stepping past it
      # by mistake costs nothing, and leaves the switch as it is.
      on = (FmrbSystem.remote_access == 1)
      pos = 0
      pos = 1 if on
      pos = 2 if @cfg_pairing
      pos = 3 if @cfg_forget
      pos = (pos + dir + 4) % 4
      @cfg_forget = (pos == 3)
      if pos == 0
        cfg_stop_pairing
        FmrbSystem.set_remote_access(false) if on
      elsif pos == 1
        cfg_stop_pairing
        FmrbSystem.set_remote_access(true) unless on
      elsif pos == 2
        FmrbSystem.set_remote_access(true) unless on
        @cfg_pairing = true
        FmrbSystem.set_remote_pairing(true)
      else
        cfg_stop_pairing
      end
      @cfg_code_shown = FmrbSystem.remote_access_code
    when :enum
      opts = cfg_options_for(s)
      idx = opts.index(@cfg_values[field]) || 0
      idx = (idx + dir + opts.size) % opts.size
      @cfg_values[field] = opts[idx]
    when :bool
      @cfg_values[field] = !@cfg_values[field]
      cfg_enforce_one_radio(field)
    when :int
      v = @cfg_values[field].to_i + dir * s[:step]
      v = s[:min] if v < s[:min]
      v = s[:max] if v > s[:max]
      @cfg_values[field] = v
      # Heard at once, saved only by Save: a write to flash per step showed on
      # the NARYAv4's HDMI output (doc/archive/audio_mute/report/m1.md 8).
      FmrbSystem.preview_audio_volume(v) if field == "audio_volume"
    when :float
      # Step by 0.1 in integer space to avoid float drift.
      cur = (@cfg_values[field].to_f * 10).round
      step = (s[:step] * 10).round
      cur += dir * step
      lo = (s[:min] * 10).round
      hi = (s[:max] * 10).round
      cur = lo if cur < lo
      cur = hi if cur > hi
      @cfg_values[field] = cur / 10.0
    end
  end

  # ---- Save ----

  def cfg_do_save(reboot)
    forgot = false
    if @cfg_forget
      @cfg_forget = false
      forgot = FmrbSystem.revoke_remote_access
    end
    if cfg_write
      # The file now holds the live mute and volume: no other save is due,
      # and this volume is the one closing the dialog keeps.
      FmrbSystem.audio_conf_saved
      ps = @cfg_values["wifi_power_save"] ? true : false
      FmrbSystem.set_wifi_power_save(ps) if ps != FmrbSystem.wifi_power_save?
      ble = @cfg_values["ble_auto_start"] ? true : false
      FmrbSystem.set_ble_auto_start(ble) if ble != FmrbSystem.ble_auto_start? && !reboot
      @cfg_volume_saved = FmrbApp.audio_volume
      @cfg_status = FmrbI18n.t(forgot ? :remote_revoked : :save_done)
      @cfg_status += c6_config_note if ble
      @cfg_status_until = 4
      draw_foreground
      if reboot
        FmrbSystem.reboot
      end
    else
      @cfg_status = FmrbI18n.t(:save_failed)
      @cfg_status_until = 4
      draw_foreground
    end
    nil  # FmrbSystem.reboot branch is noreturn -> pin a concrete return (Spinel)
  end

  # Rewrite /etc/system_conf.toml by walking the existing lines and replacing
  # only the keys we manage. User-added [[shortcuts]] / [[sync_files]] and
  # other content survive unchanged. Missing top-level keys get appended
  # before the first [section] header; a missing [theme] section gets
  # appended at the end.
  def cfg_write
    path = CFG_PATH
    # The lines as they are now, not as they were when the dialog opened:
    # others write the file meanwhile (the PC's settings window keeps the
    # CRT look in [crt], doc/web_crt C5), and only the rows here are ours.
    begin
      f = File.open(path, "r")
      content = f.read
      f.close
      now = content.split("\n", -1)
      @cfg_file_lines = now unless now.empty? || (now.size == 1 && now[0].to_s.strip.empty?)
    rescue => e
      Log.warn("Config: cannot read #{CFG_PATH} again: #{e.message}")
    end

    # Only the rows changed since the dialog opened, so that Save leaves every
    # other line as it is: its value, its comment, and a key the file does
    # not have (the dialog shows a default for that, which is not always the
    # kernel's). The volume is the exception: written whatever it is, it
    # being the live one (see below).
    top_updates = {}
    store_ok = cfg_write_store_dev
    CFG_SETTINGS.each do |s|
      next if s[:key] == :theme || s[:key] == :appstore_show_dev
      next if s[:field] != "audio_volume" && @cfg_values[s[:field]] == @cfg_loaded[s[:field]]
      if s[:key] == :resolution
        # The two lines the row stands for, and nothing under its own name.
        wh = @cfg_values["resolution"].to_s.split("x")
        top_updates["display_width"] = wh[0].to_s
        top_updates["display_height"] = wh[1].to_s
        next
      end
      top_updates[s[:field]] = cfg_format_value(@cfg_values[s[:field]])
    end
    # Not a row of this dialog, but the file was read when the dialog opened,
    # and the mute can change while it is open (the menu bar, or remotely).
    # Write the live value so saving here never brings back an old one.
    top_updates["audio_mute"] = FmrbApp.audio_muted? ? "true" : "false"

    preset_name = @cfg_values["theme_preset"]
    theme_updates = {}
    if preset_name != @cfg_loaded["theme_preset"] && preset_name && CFG_THEME_PRESETS[preset_name]
      CFG_THEME_PRESETS[preset_name].each do |k, v|
        theme_updates[k.to_s] = sprintf("0x%02X", v)
      end
    end

    out_lines = []
    pending_top = top_updates.dup
    pending_theme = theme_updates.dup
    in_theme = false
    other_section = false

    @cfg_file_lines.each do |raw|
      stripped = raw.strip
      if stripped.start_with?("[")
        if in_theme && !pending_theme.empty?
          pending_theme.each { |k, v| out_lines << "#{k} = #{v}" }
          pending_theme.clear
        end
        if !pending_top.empty? && !in_theme && !other_section
          pending_top.each { |k, v| out_lines << "#{k} = #{v}" }
          pending_top.clear
        end
        in_theme = (stripped == "[theme]")
        other_section = !in_theme
        out_lines << raw
        next
      end

      if stripped.empty? || stripped.start_with?("#")
        out_lines << raw
        next
      end

      idx = stripped.index("=")
      unless idx
        out_lines << raw
        next
      end
      key = stripped[0, idx].strip

      if in_theme && theme_updates.key?(key)
        out_lines << cfg_line(key, theme_updates[key], stripped, idx)
        pending_theme.delete(key)
      elsif !in_theme && !other_section && top_updates.key?(key)
        out_lines << cfg_line(key, top_updates[key], stripped, idx)
        pending_top.delete(key)
      else
        out_lines << raw
      end
    end

    pending_top.each { |k, v| out_lines << "#{k} = #{v}" }

    unless theme_updates.empty? && pending_theme.empty?
      has_theme_header = false
      out_lines.each do |l|
        if l.strip == "[theme]"
          has_theme_header = true
          break
        end
      end
      if pending_theme.size == theme_updates.size && !has_theme_header
        out_lines << ""
        out_lines << "[theme]"
        pending_theme.each { |k, v| out_lines << "#{k} = #{v}" }
      end
    end

    # Write beside the file and swap it in, rather than opening the real path
    # with "w". That truncates first, so a reset landing in the window between
    # truncate and write loses the whole config -- and a machine that cannot
    # read its config only comes back over USB.
    tmp = path + ".tmp"
    begin
      f = File.open(tmp, "w")
      f.write(out_lines.join("\n"))
      f.close
      File.rename(tmp, path)
      Log.info("Config: saved #{CFG_PATH}")
      # A second Save in the same dialog compares with what is in the file now.
      @cfg_loaded = @cfg_values.dup
      store_ok
    rescue => e
      Log.error("Config: write failed: #{e.message}")
      begin
        File.unlink(tmp)
      rescue => e2
        Log.warn("Config: leftover #{tmp}: #{e2.message}")
      end
      false
    end
  end

  # `key = value`, keeping the comment the line had after its value.
  def cfg_line(key, value, stripped, eq_idx)
    rest = stripped[eq_idx + 1, stripped.length - eq_idx - 1].to_s
    hash_idx = rest.index("#")
    return "#{key} = #{value}" unless hash_idx
    "#{key} = #{value} #{rest[hash_idx, rest.length - hash_idx]}"
  end

  def cfg_format_value(v)
    case v
    when true  then "true"
    when false then "false"
    when Float then sprintf("%.1f", v)
    when Integer then v.to_s
    else "\"#{v.to_s.gsub('"', '\"')}\""
    end
  end

  # Periodic tick from on_update: lets the "Saved" status fade after a few
  # update cycles so the user sees the feedback then it disappears.
  def tick_config_dialog
    return unless @cfg_open
    # A PC paired (the number is used once) or too many wrong numbers came
    # in while pairing: show the new number, or that pairing has stopped.
    code = FmrbSystem.remote_access_code
    if code != @cfg_code_shown
      @cfg_code_shown = code
      draw_foreground
    end
    return unless @cfg_status && @cfg_status_until > 0
    @cfg_status_until -= 1
    if @cfg_status_until <= 0
      @cfg_status = nil
      draw_foreground
    end
  end
end
