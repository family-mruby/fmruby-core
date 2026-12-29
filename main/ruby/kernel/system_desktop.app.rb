# System Desktop Application
# Manages two canvas layers:
#   @gfx    (z=254): Menu bar, dropdown, launcher window (foreground)
#   @bg_gfx (z=0):   Wallpaper, memory stats (background)
#
# The rest of the desktop is in the system_desktop/ subdirectory, one part a
# file (the head of each says which). The build puts those files in front of
# this one (compile_ruby_to_bytecode.cmake for mruby,
# tools/spinel/gen_app_combined.rb for Spinel). Two kinds:
#   - mixins (LauncherMixin, FileManagerMixin, the dialogs ...), included
#     below. The keys desktop (system_desktop_keys.app.rb) shares some.
#   - parts of this class itself (boot_screen.rb, wallpaper.rb, menu_bar.rb,
#     dropdown_menu.rb, start_indicator.rb, panels.rb, kernel_messages.rb,
#     c6_notice.rb, c6_update.rb),
#     which reopen it. Under Spinel a module costs a file-scope slot for every
#     instance variable its methods touch, plus its own scan and inspect code;
#     a reopened class costs nothing. Their methods see this class's
#     constants by their bare names; a constant defined in one of them may
#     not use the constants defined here (it is loaded first).

class SystemDesktopApp < FmrbApp
  include DesktopCommonMixin
  include LauncherMixin
  include DesktopIconsMixin
  include FileSelectorMixin
  include FileManagerMixin
  include FileCopyMixin
  include ConfirmDialogMixin
  include ConfigDialogMixin
  include StorageDialogMixin
  include NetworkDialogMixin
  include ErrorDialogMixin
  include ClockSettingMixin
  include TaskbarMixin
  include AboutDialogMixin
  include ShortcutsDialogMixin
  include NoticesMixin
  include WindowMenuMixin
  include RshellMarkMixin

  MENU_BAR_HEIGHT = 13
  # Max cursor travel (virtual px) between mouse_down and mouse_up for the
  # release to still count as a click; larger travel is treated as a drag.
  CLICK_MOVE_THRESHOLD = 3
  # How long after the kernel's "closed outside" signal the press that caused
  # it may arrive. The kernel sends the two back to back (find_window_at), so
  # this only has to cover the desktop's own queue, not the user.
  SWALLOW_CLICK_MS = 300
  # Keypad Enter (HID usage 0x58; FmrbConst has KEY_ENTER only).
  KEY_KP_ENTER_SC = 0x58
  MENU_BG = FmrbConst::THEME_MENU_BG
  BG_COLOR = FmrbConst::THEME_DESKTOP_BG
  # The browser build. It shares the Linux port, so PLATFORM says "linux" for
  # both and only BOARD tells them apart. Used where a cell or a menu entry
  # describes hardware a page does not have.
  ON_WEB = (FmrbConst::BOARD == "wasm")

  # Dropdown menu items. `:key` drives both the dispatch in handle_dropdown_click
  # and the localized label resolved via FmrbI18n.t(:key) at draw time, so the
  # menu picks up the system language ("ja" / "en") from system_conf.toml.
  # Network is Modern-only (ESP32-P4 has WiFi via the C6 coprocessor).
  # The power entries come from the OS services (FmrbSystem.power_actions,
  # doc/linux_native L6): Reset on the devices (esp_restart), none in the
  # simulation and the browser, and on the native program Exit, or Power off,
  # Restart and Suspend, as its machine definition says. They are not in this
  # menu: they open from the power button at the right end of the menu bar
  # (POWER_ITEMS, doc/linux_native L7b), which is not drawn where there are
  # none. Lock (the PC's lock program, L13) is there only where one is.
  #
  # Where Family mruby is the login session (L18: the machine definition's
  # power has logind, so Power off is offered -- linux_pc, linux_pc_wl), Exit
  # ends the session and goes back to the login screen: it is shown as
  # Log Out and asked as "Log out?". Elsewhere (the sdl Window, the
  # Cardputer) it stays Exit. Only the words differ; it does the same.
  def self.login_session?(actions)
    i = 0
    while i < actions.size
      return true if actions[i] == :power_off
      i += 1
    end
    false
  end
  POWER_EXIT_KEY = login_session?(FmrbSystem.power_actions) ? :power_logout : :power_exit
  POWER_KEYS = { reset: :reset, lock: :power_lock, exit: POWER_EXIT_KEY, power_off: :power_off,
                 restart: :power_restart, suspend: :power_suspend }
  # Menu order (2026-11-08 user): from the lightest to the heaviest --
  # Lock, Suspend, Exit / Log Out, Restart, Power off (Reset, a device's,
  # last). FmrbSystem.power_actions lists them in its bit order, not this one.
  POWER_MENU_ORDER = [:lock, :suspend, :exit, :restart, :power_off, :reset]
  def self.action_offered?(actions, a)
    j = 0
    while j < actions.size
      return true if actions[j] == a
      j += 1
    end
    false
  end

  def self.power_items(actions)
    items = []
    i = 0
    while i < POWER_MENU_ORDER.size
      a = POWER_MENU_ORDER[i]
      items << { key: POWER_KEYS[a], power: a } if action_offered?(actions, a)
      i += 1
    end
    items
  end
  POWER_ITEMS = power_items(FmrbSystem.power_actions)
  DROPDOWN_ITEMS = [
    { key: :launcher },
    # The editor is a built-in, so it never appears in the launcher (that list is
    # a scan of /app). Without an entry here it could only be started from the
    # shell, which is no use with a mouse or a touch screen.
    { key: :editor },
    { key: :file_manager },
    { key: :log_viewer },
    { key: :monitor },
  ] +
    # Setting the clock writes the system clock and the RTC chip, neither of
    # which a page has: off-device apply_clock_setting only logs what it was
    # given. A dialog that accepts a time and does nothing with it is worse
    # than no dialog -- and the browser is already showing the right time,
    # because it takes it from the machine it runs on.
    (ON_WEB ? [] : [{ key: :set_clock }]) + [
    { key: :config },
    # Mute / unmute the whole machine. The label follows the state (see
    # dropdown_label), the same switch as the speaker cell in the menu bar.
    { key: :audio_mute },
  ] +
    # Storage clears the device's own caches, which the browser build has no
    # equivalent of -- what a visitor there wants to manage is the page's
    # stored /home, and that lives on the page around the screen.
    (ON_WEB ? [] : [{ key: :storage }]) +
    (FmrbConst::HAS_WIFI ? [{ key: :network }] : []) +
    # The PC's Bluetooth (L14): its settings window. Only where the OS has
    # them (bt_devices is "" on every device, the simulation and the page).
    (FmrbSystem.bt_devices != "" ? [{ key: :bluetooth }] : []) +
    # The CRT look of the PC's screen (doc/web_crt, C5): the same window's
    # Display page. Only where the compositor can draw it (crt_state is ""
    # on every device, the simulation, the page, and a PC without GLES).
    (FmrbApp.crt_state != "" ? [{ key: :display_look }] : []) +
    # Retro only: manual BLE start for the ble_auto_start=false configuration
    # (on Modern the C6 radio path manages itself). Harmless when BLE is
    # already up -- the C side is idempotent.
    (FmrbConst::PLATFORM == "esp32" && FmrbConst::CHIP_MODEL != "ESP32-P4" ? [{ key: :ble_start }] : []) +
    # Opens (or closes) the few minutes in which the BLE console may write
    # the WiFi and Asterism settings (doc/ruby_asterism/report/cf2.md). The
    # label counts down while it is open. Boards only: the sim and the page
    # have no BLE.
    (FmrbConst::PLATFORM == "esp32" ? [{ key: :ble_setup }] : []) + [
    { key: :shortcuts },
    { key: :about },
  ]

  # The menus open under the bar (dropdown_menu.rb has their other sizes).
  DROPDOWN_Y = MENU_BAR_HEIGHT
  # Where the start indicator's plate goes (start_indicator.rb).
  STARTING_Y = MENU_BAR_HEIGHT + 6

  # The menu bar's cells (drawn in menu_bar.rb). These are here rather than
  # there because they are worked out from POWER_ITEMS above.
  #
  # Network status icon just left of the clock. Shown on Modern (WiFi) and
  # Linux (host network); wifi_info is nil on Retro and the icon is hidden.
  # Signal-bars pictogram; gray bars with a red slash while disconnected.
  # Clicking the icon opens the network dialog (see handle_click).
  WIFI_ICON_W = 10

  # The power button is the rightmost cell, right of the clock, and only where
  # there is something to put in its menu (POWER_ITEMS). Where it is drawn
  # every cell to its left moves over by POWER_PAD (the button and the gap
  # before it); elsewhere POWER_PAD is 0 and the bar is as it always was. The
  # clock ("MM/DD hh:mm:ss", 84 px) starts CLOCK_RIGHT from the right edge,
  # and the button sits in the 6 px margin's place after it.
  POWER_CELL_W = 10
  POWER_PAD = POWER_ITEMS.empty? ? 0 : POWER_CELL_W + 4
  CLOCK_RIGHT = 90 + POWER_PAD
  POWER_CELL_RIGHT = 6 + POWER_CELL_W

  # The speaker cell sits right beside the clock (it is the status cell people
  # reach for), so every other cell starts this far from the right edge.
  SOUND_CELL_W = 10
  STATUS_RIGHT = CLOCK_RIGHT + 4 + SOUND_CELL_W

  def initialize
    super()
    @counter = 0
    @mem_update_interval = 30

    @resize_preview_active = false
    @resize_preview_x = 0
    @resize_preview_y = 0
    @resize_preview_w = 0
    @resize_preview_h = 0

    @dropdown_open = false
    @ntc_on = false
    @ntc_items = []
    @dropdown_menu = :main
    @dropdown_hover_idx = -1
    @about_open = false
    @skey_open = false
    @about_x = 0
    @about_y = 0
    @launcher_open = false
    @launcher_selected = -1
    @launcher_scroll = 0
    @last_click_time = 0
    @last_click_idx = -1
    @launcher_apps = []
    # The list on screen: the tab's pick from @launcher_apps (launcher_tabs.rb)
    @lnc_view = []
    @lnc_tab = 0
    @lnc_tab_edges = nil
    @lnc_tab_mask = 1
    @lnc_tab_off = 0
    @lnc_store_entry = nil
    # /app/usr/<id> asked about before a delete
    @lnc_delete_dir = nil
    # an app was installed while the launcher was shut: rescan when it opens
    @launcher_stale = false
    # The Linux list in the launcher (launcher.rb, L9b)
    @lnc_linux = false
    @lnc_linux_wait = false
    @lnc_fm_apps = nil
    @lnc_ctx_open = false
    @lnc_ctx_target = -1
    # the menu's app is in /app/usr and on the SD card too (launcher_menu.rb)
    @lnc_ctx_sd = false
    @lnc_ctx_x = 0
    @lnc_ctx_y = 0

    # Desktop icons (desktop_icons.rb)
    @dicon_paths = []
    @dicon_items = []
    @dicon_missing = false
    @dicon_selected = -1
    @dicon_last_idx = -1
    @dicon_last_time = 0

    # File selector state
    @file_selector_open = false
    @file_selector_mode = "open"
    @file_selector_requester = nil
    @file_selector_dir = "/"
    @file_selector_entries = []
    @file_selector_scroll = 0
    @file_selector_selected = -1
    @file_selector_filename = ""
    @fsel_x = 0
    @fsel_y = 0
    @fsel_w = 0
    @fsel_h = 0
    @fsel_app = ""
    @fsel_note = ""
    @fsel_ask_path = ""
    @fsel_ask_message = ""
    @fsel_types = ""
    @fsel_all_types = false
    @fsel_naming = false
    @fsel_kept_name = ""
    @fsel_btn = -1
    @fsel_has_sd = false

    # Launcher window position and size (launcher_layout)
    @launcher_x = 0
    @launcher_y = 0
    @lnc_w = 300
    @lnc_h = 202
    @lnc_cols = 4
    @lnc_tabs_w = 268

    # File manager state
    @file_manager_open = false
    @file_manager_dir = "/"
    @file_manager_entries = []
    @file_manager_scroll = 0
    @file_manager_selected = -1
    @fmgr_has_sd = false
    @fmgr_x = 0
    @fmgr_y = 0
    @fmgr_last_click_idx = -1
    @fmgr_last_click_time = 0
    @fmgr_ctx_open = false
    @fmgr_ctx_x = 0
    @fmgr_ctx_y = 0
    @fmgr_ctx_idx = -1
    # The Linux apps' menu (file_manager.rb, L11).
    @fmgr_linux = false
    @fmgr_lx_open = false
    @fmgr_lx_apps = []
    @fmgr_lx_path = ""
    @fmgr_lx_name = ""
    @fmgr_lx_page = 0
    @fmgr_lx_sel = 0
    @fmgr_lx_x = 0
    @fmgr_lx_y = 0
    @fmgr_copy_path = nil
    # A paste going on (file_copy.rb).
    @fcopy_active = false
    @fcopy_src = []
    @fcopy_dst = []
    @fcopy_depth = []
    @fcopy_name = ""
    @fcopy_at = ""
    @fcopy_to = ""
    @fcopy_bytes = 0
    @fcopy_done = 0
    @fcopy_drawn = 0
    @fcopy_in = nil
    @fcopy_out = nil
    @fmgr_delete_path = nil
    # The click that closed a dialog over the File Manager (L7d): until when
    # its press may still arrive, and whether its release is to be dropped.
    @swallow_click_until = 0
    @swallow_click_up = false

    # Confirm dialog state
    @cdlg_open = false
    @cdlg_lines = [""]
    @cdlg_h = 0
    @cdlg_on_yes_cmd = nil
    @cdlg_on_yes_data = nil
    @cdlg_on_yes_local = nil
    @cdlg_choice = false
    @cdlg_one = false
    @cdlg_pick_yes = false
    @cdlg_title = ""
    @cdlg_x = 0
    @cdlg_y = 0

    # The window menu (window_menu.rb, doc/window_menu)
    setup_window_menu

    # Clock setting state
    @clk_open = false
    @clk_values = nil
    @clk_selected = 0
    @clk_x = 0
    @clk_y = 0

    # Config dialog state
    @cfg_open = false
    @cfg_selected = -1
    @cfg_status = nil
    @cfg_status_until = 0
    @cfg_volume_saved = 0
    # The pages (each a list of rows; the release build's remote control
    # rows go on System when that build has them), the tabs' labels and
    # where they sit, the page shown and its rows, and the dialog's height.
    @cfg_rows = ConfigDialogMixin::CFG_SETTINGS
    @cfg_pages = [ConfigDialogMixin::CFG_SETTINGS]
    @cfg_page_keys = ConfigDialogMixin::CFG_PAGES
    @cfg_page = 0
    @cfg_tab_x = [0]
    @cfg_tab_w = [0]
    @cfg_h = ConfigDialogMixin::CFG_H
    @cfg_code_shown = -2
    @cfg_forget = false

    # Network dialog state (Modern only)
    @net_open = false
    @net_info = nil
    @net_h = NetworkDialogMixin::NET_H
    setup_c6_update

    # Kana input mode as last reported by the host. Shown from boot, at "A",
    # rather than appearing once kana input is first used: the indicator is
    # clickable, and on a keyboard with no half/full-width key (US) or no
    # keyboard at all (Tab5) that click is the way in. An indicator that only
    # appears after you have already found another way in is no use.
    @kana_mode = 0

    # A remote shell session is open (doc/remote_shell): its mark is on the
    # menu bar, left of the kana cell, and the cells left of it move over
    # (rshell_mark.rb; a Retro desktop has no mark).
    @rshell_on = false

    # An app has the camera (doc/camera): asked every second, the mark is up
    # while it is true (menu_bar.rb).
    @camera_on = false

    # Boot animation state
    @boot_anim_state = :init  # :init -> :revealing -> :done (or :skip -> :done)
    @wifi_probe = 0    # draw_wifi_icon: 0 not asked, 1 has WiFi, 2 none
    @boot_t0 = 0       # Machine.board_millis at the first tick (0 = not yet)
    @boot_lx0 = 0      # the line's drawn span [lx0, lx1)
    @boot_lx1 = 0
    @boot_open_h = 0   # half-height of the opened band, 0 before opening
    @boot_img = nil
    @boot_audio = nil
    @boot_chime = 0    # 0 = none, 1 = loaded, 2 = playing

    # Composite regions opt-in. While false the desktop main canvas is
    # composited as the full transparent area (boot screen path). Switched
    # on after finish_boot_animation so the compositor can skip the ~95%
    # of the canvas that is empty (= color-key 0x01) and only push the
    # menu bar + currently open overlays.
    @composite_regions_enabled = false
  end

  def on_create()
    Log.info("on_create called")

    # The desktop allocates every second redrawing the clock, and its GC
    # runs at priority 8 on the apps' core -- a synchronous collection here
    # stalls every app below for 100-200ms (measured as the residual MIDI
    # playback stalls after P7 removed the apps' own GC). Collect in this
    # app's own idle time instead; the clock wait gives it wide windows.
    self.idle_gc = true

    # The desktop owns the screen: its top-right corner is the menu bar,
    # never a close button. Without this a click there stops the desktop
    # "normally" and the system loses its window manager.
    self.closable = false

    # Keep idle_gc's step_limit (512). A larger limit was tried (2000) and
    # backfired on the Tab5: big steps inflate the running max-step
    # estimate, which stops idle stepping from fitting into the ~300ms
    # gaps between clicks (spin_idle_gc only starts a step that fits), so
    # collection starved exactly when the user was active. Small steps
    # keep the between-click recovery alive.

    # One FmrbUI for the whole desktop. The dialogs are never open two at a
    # time, so their widgets can share a container and take turns being
    # visible; hit testing skips the invisible ones. The dialogs move, so
    # each one places its widgets with move() when it opens.
    #
    # Every dialog here computes canvas coordinates (@cdlg_x, @str_y ...) and
    # hands them straight to move(): the desktop's area is its whole window
    # (the base lays out the wallpaper's window that way), so the area's
    # coordinates are the canvas's.
    #
    # bg_painter: self because the ground here is not one colour -- see
    # paint_bg_rect. Without it, hiding a widget painted a window-coloured
    # rectangle over the wallpaper.
    @ui = FmrbUI.new(self, bg_painter: self)
    build_confirm_widgets
    build_config_widgets
    build_storage_widgets
    build_network_widgets
    build_clock_widgets
    build_file_selector_widgets
    build_file_manager_widgets
    build_launcher_widgets

    # Load keyboard shortcuts from config
    @shortcuts = load_shortcuts

    # The launcher's size and place follow the screen (launcher_layout).
    launcher_layout

    # Build app list and pre-create launcher icon sprites so the first
    # open_launcher is cheap (all WROVER-side sprite uploads happen here).
    scan_apps
    ensure_icon_sprites
    # The desktop icons resolve against the launcher list and share its
    # bitmaps, so they come after it. Drawn with the wallpaper.
    build_desktop_icons

    init_taskbar
    @taskbar_focused_pid = nil
    setup_notices

    start_boot_animation
  end

  # The key is folded to lower case here, once, rather than on every key press:
  # handle_shortcut runs on the input path and String#downcase allocates.
  def load_shortcuts
    entries = FmrbApp.config("shortcuts")
    return [] unless entries
    list = []
    # each, not while + [i]: an element taken out of this array by index does
    # not carry its type under Spinel, so e["key"] does not compile that way,
    # while a block parameter does. This runs once at boot, so the block call
    # costs nothing that matters (launcher_exclude_dirs reads config the same way).
    entries.each do |e|
      key = e["key"]
      list << { key: key ? key.downcase : nil, app: e["app"] }
    end
    list
  rescue => e
    Log.error("Failed to load shortcuts: #{e.message}")
    []
  end

  # Is something on top that owns the screen? The menu bar key and the letter
  # shortcuts both stay out of the way of one. (The list used to be written out
  # in handle_shortcut and stopped at the dialogs that read the keyboard, so a
  # letter typed over the About or Config dialog started an app behind it.)
  def desktop_overlay_open?
    @dropdown_open || @launcher_open || @file_selector_open || @file_manager_open ||
      @cdlg_open || @error_dlg_open || @clk_open || @cfg_open || @str_open ||
      @net_open || @about_open || @skey_open || @wm_open
  end

  def handle_shortcut(character)
    return false if desktop_overlay_open?
    # Integer#chr has no Spinel runtime backing (sp_str_chr); build the 1-byte
    # String with setbyte instead (dual-build safe).
    ch = nil
    if character && character >= 0 && character <= 255
      # Build the 1-byte String on a *concrete* local (a nil-initialised var is
      # poly on Spinel, and String#setbyte does not dispatch on a poly receiver).
      # .b: a fresh, binary copy -- Spinel freezes string literals, and a
      # NUL-led copy held as text would be cut to "" at the first NUL.
      c = "\x00".b
      c.setbyte(0, character)
      ch = c
    end
    return false unless ch
    # while rather than each: this is the key press path, and passing a block
    # costs about 0.4 ms per call here whether or not a shortcut matches.
    lower = ch.downcase
    i = 0
    while i < @shortcuts.size
      sc = @shortcuts[i]
      if sc[:key] && sc[:key] == lower
        case sc[:app]
        when "launcher" then open_launcher
        when "file_manager" then open_file_manager
        when "log_viewer" then spawn_app("default/logviewer")
        else spawn_app(sc[:app])
        end
        return true
      end
      i += 1
    end
    false
  end

  # ---- Foreground layer (@gfx) ----

  def draw_foreground
    draw_menu_bar
    draw_dropdown if @dropdown_open
    draw_launcher if @launcher_open
    draw_file_manager if @file_manager_open
    # Over the File Manager when both are open: it has the input.
    draw_file_selector if @file_selector_open
    draw_confirm_dialog if @cdlg_open
    draw_clock_setting if @clk_open
    draw_config_dialog if @cfg_open
    draw_storage_dialog if @str_open
    draw_network_dialog if @net_open
    draw_error_dialog if @error_dlg_open
    draw_about_dialog if @about_open
    draw_shortcuts_dialog if @skey_open
    draw_starting if @starting_name
    draw_window_menu if @wm_open
    draw_window_menu_note
    draw_resize_preview if @resize_preview_active
    draw_notices
    if c6_update_busy?
      # Over everything, the widgets included.
      @ui.flush
      draw_c6_update
      @gfx.present
      return
    end
    # flush presents when a widget was drawn; otherwise the present is ours.
    @gfx.present unless @ui.flush
  end

  # Outline overlay drawn while the user is dragging the resize handle of a
  # window. The kernel input router sends start/update/end messages so the
  # underlying app does not repaint until mouse_up.
  #
  # A single-color frame disappears against same-color backgrounds (e.g. a
  # white window). Use a black-outside / white-inside double frame so at
  # least one of the two strokes contrasts with whatever is underneath.
  def draw_resize_preview
    return unless @resize_preview_w && @resize_preview_h
    return if @resize_preview_w <= 0 || @resize_preview_h <= 0
    x = @resize_preview_x
    y = @resize_preview_y
    w = @resize_preview_w
    h = @resize_preview_h
    @gfx.draw_rect(x, y, w, h, FmrbGfx::BLACK)
    return if w < 4 || h < 4
    @gfx.draw_rect(x + 1, y + 1, w - 2, h - 2, FmrbGfx::WHITE)
  end

  # ---- Update loop ----

  # The wait between two slices of a launcher rescan (on_update returns it, and
  # main_loop's _spin waits that long for messages before the next slice).
  # Every message that arrives is handled within the wait whatever its length,
  # so the length only sets how long the desktop sleeps for nothing. It was
  # 50: with 13 slices (12 categories and the finish) that was 0.77 s of a
  # 3.5 s Reload on a P4-Nano spent waiting (doc/archive/launcher_curation/report/
  # r1.md). 10 still gives way to the tasks below the desktop on core 1.
  RESCAN_SLICE_GAP_MS = 10

  def on_update()
    if @boot_anim_state != :done
      tick_boot_animation
      return BOOT_FRAME_MS
    end

    # A rescan asked for by the launcher's Reload runs here rather than in the
    # input handler (see launcher_request_rescan). Returning straight after it
    # gives the queue a turn to drain before anything else is done.
    #
    # Drive the collector between rescan slices when the pool is tight. This
    # app runs with idle_gc on, which means GC.scheduler_driven -- auto_step
    # is OFF and nothing collects unless we ask, and the early return here
    # skips the step budget further down for the whole of a rescan. That is
    # the one time the desktop allocates hard, so with nothing collecting a
    # walk of 39 apps grew the pool by 240 KB. Measured on a NARYA v4:
    #
    #   no stepping   +240 KB, pool 39% -> 55%, walk 2.3 s
    #   stepping      + 50 KB, pool 39% -> 43%, walk 8.2 s
    #
    # So collecting as it goes needs a twentieth of the headroom -- 800 KB
    # would never have died if it had done this. It costs a lot of wall
    # clock though (GC.step over this heap is far dearer than the one
    # GC.start the watermark check does afterwards), so pay it only when the
    # pool is actually filling up. Same 64% gate as the ordinary budget
    # below, which means Modern (1536 KB, peaks at 55%) never pays it and
    # Retro (800 KB) gets a slow rescan instead of a dead desktop.
    if tick_rescan
      collect_some if FmrbApp.pool_usage >= 64
      return RESCAN_SLICE_GAP_MS
    end
    # A paste of the File Manager, a slice at a time like the rescan.
    if tick_file_copy
      collect_some if FmrbApp.pool_usage >= 64
      return RESCAN_SLICE_GAP_MS
    end

    #draw_memory_stats
    @counter += 1
    # The PC's notices (L14): nothing on the devices (setup_notices).
    tick_notices
    # The plate that says what came of a Send to (window_menu.rb).
    tick_window_menu
    # How far the update of the C6 is (c6_update.rb).
    tick_c6_update
    # The PC's applications as desktop icons, once its list is read (L15).
    tick_desktop_icons_linux

    # Update clock and taskbar every ~1 second (500ms * 2 = 1s). The spin
    # timeout below is also the idle window idle_gc steps in; it must clear
    # the largest observed GC step (336ms on device) or stepping stops after
    # the first big step and collections fall back to the allocation path.
    if @counter % 2 == 0
      tick_starting
      # Direct boot owns the screen until it ends. tick_starting above is the
      # one thing that must still run (it holds the deadline), and everything
      # below repaints the desktop, which is the whole point of not doing.
      return 500 if @direct_boot
      tick_c6_notice
      taskbar_changed = update_taskbar_apps
      tick_config_dialog if @cfg_open
      tick_network_dialog if @net_open
      if taskbar_changed || @net_open
        # Process set changed (taskbar layout moved), the camera's mark goes
        # up or down (it moves the taskbar's end), or the network dialog is
        # showing live info: repaint everything.
        draw_foreground
      else
        # Nothing structural changed this second. The canvas is persistent,
        # so repaint only the two menu-bar cells that follow the clock and
        # leave the rest (launcher grid, dialogs, taskbar) as drawn. This
        # keeps an open launcher from paying its full label layout and
        # redraw cost every second.
        draw_clock
        draw_wifi_icon
        draw_meminfo
        draw_battery
        draw_ble_icon
        draw_kana_icon
        draw_sound_icon
        @gfx.present
      end
    end

    # GC pacing under sustained activity. Idle stepping stops whenever a
    # message is pending, so continuous UI use (launcher clicking) can
    # outrun collection; on the Tab5 the resulting watermark full-GC was
    # felt as a 1-2s freeze (PSRAM full-mark of the ~450KB live set).
    # Above 64% usage (baseline sits near 56%, so this means real garbage
    # accumulated), spend a TIME-boxed slice per update on collector
    # steps. The budget, not a step count, is the bound: single steps on
    # PSRAM can be large, and the box keeps the worst update under ~one
    # frame of hiccup. The 70% watermark full-GC stays as the backstop.
    if @counter % 2 == 1
      collect_some if FmrbApp.pool_usage >= 64
    end

    # Watermark GC: the backstop when even busy stepping cannot keep up.
    # A full GC at ~570KB is a bounded hiccup instead of the storm that a
    # pool ceiling (observed at 801KB of 819KB) used to pay.
    if @counter % 10 == 0
      usage = FmrbApp.pool_usage
      if usage >= 70
        Log.info("desktop: watermark GC at #{usage}% pool usage")
        GC.start
      end
    end

    500
  end

  # One update's share of collecting, for the two 64% gates above.
  #
  # mruby: a 40 ms time box of incremental steps (GC.step), the bound the
  # comments above explain. Spinel: its collector has no incremental phase
  # and GC.step is a no-op there (fmrb_app_base_spinel.rb), so the same loop
  # only spun for 40 ms and freed nothing. Once the pool passed 64% during a
  # Reload, every remaining slice paid those 40 ms: the rescan took 990-1030
  # ms instead of 670 on the Modern simulator, the "pause" seen in 1 of 5-7
  # Reloads (doc/archive/launcher_curation/report/l5c.md). One collection (GC.start,
  # the cycle Spinel's schedule says is due) is what Spinel can do instead,
  # and it is cheap there: the desktop's live set is small (about 80 KB of
  # objects), and the simulator measured every collection under 0.3 ms.
  def collect_some
    #:spinel-strip-begin
    t0 = Machine.uptime_us
    while Machine.uptime_us - t0 < 40_000
      GC.step
    end
    return nil
    #:spinel-strip-end
    GC.start
    nil
  end

  # ---- Event handling ----

  # Everything FmrbUI reports lands here. One case per dialog keeps the
  # dispatch flat; the dialogs themselves decide what their ids mean.
  def handle_widget(id)
    handle_confirm_dialog_widget(id) if @cdlg_open
    handle_config_dialog_widget(id) if @cfg_open
    handle_storage_dialog_widget(id) if @str_open
    handle_network_dialog_widget(id) if @net_open
    handle_clock_setting_widget(id) if @clk_open
    handle_file_selector_widget(id) if @file_selector_open
    handle_file_manager_widget(id) if @file_manager_open
    handle_launcher_widget(id) if @launcher_open
    nil
  end

  # One notch is a row here, not a screenful: the launcher scrolls by rows of
  # icons and the two file panels by rows of names, and the machine's
  # wheel_lines already says how many of those a notch is worth.
  def handle_desktop_wheel(rows)
    n = rows > 0 ? rows : -rows
    up = rows > 0
    i = 0
    while i < n
      if @launcher_open
        up ? launcher_scroll_up : launcher_scroll_down
      elsif @file_selector_open
        fsel_scroll(up ? -1 : 1)
      elsif @file_manager_open
        handle_file_manager_scroll(up ? -1 : 1)
      end
      i += 1
    end
    nil
  end

  def on_event(ev)
    # Kana input mode. The host sends this to the focused app and, through the
    # kernel, here as well -- the mode applies to whatever has focus, so the
    # menu bar is the only place it can be seen from anywhere. Without it a
    # child has no way to tell why the letter shortcuts stopped working.
    if ev[:type] == :kana_mode
      @kana_mode = ev[:mode]
      draw_kana_icon
      @gfx.present
      return
    end

    # Nothing is answered while the C6 is updated (c6_update.rb).
    return if c6_update_busy?

    if ev[:type] == :mouse_move
      handle_mouse_move(ev[:x], ev[:y])
      return
    end

    # The wheel moves whichever list the desktop currently has open. It
    # arrives here because the desktop has the focus, so there is no hit test
    # to do -- only one of these panels is up at a time.
    #
    # Two units meet here. The file panels list names one text row high, so a
    # notch is worth wheel_lines of them. The launcher lists tiles as tall as
    # five rows and shows three at a time, so wheel_lines sent it from top to
    # bottom in one flick: there, a notch is one row of icons.
    if ev[:type] == :mouse_wheel
      if @launcher_open
        n = wheel_notches(ev)
        handle_desktop_wheel(n) if n
      else
        rows = wheel_rows(ev)
        handle_desktop_wheel(rows) if rows
      end
      return
    end

    # FmrbUI first, for the mouse only: the widgets know their own rects, so
    # an event that lands on one never reaches the coordinate dispatch below.
    #
    # Keys are deliberately NOT fed here. The file selector's name field is
    # the only widget that wants them, and it has to take its turn after the
    # arrows and Enter that drive the list; feeding keys here as well made
    # every character arrive twice.
    # The click whose press closed a question or a notice over the File
    # Manager (below, at (0,0)) is spent on that: it must not also reach the
    # File Manager, which takes a click outside itself as "close" too.
    if ev[:type] == :mouse_down && @swallow_click_until > 0
      soon = Machine.board_millis < @swallow_click_until
      @swallow_click_until = 0
      if soon
        @swallow_click_up = true
        return
      end
    end
    if ev[:type] == :mouse_up && @swallow_click_up && !(ev[:x] == 0 && ev[:y] == 0)
      @swallow_click_up = false
      return
    end

    if ev[:type] == :mouse_down || ev[:type] == :mouse_up
      wid = @ui.handle(ev)
      if wid
        handle_widget(wid)
        return
      end
      # Releasing takes the pressed look off whatever was held; nothing else
      # here would repaint it, and a scrollbar arrow that stays lit after the
      # click reads as a control that stopped working.
      @ui.flush
    end

    if ev[:type] == :mouse_down
      # Record the press position: the click decision happens at mouse_up,
      # and only when the cursor stayed near this point (drag != click).
      @mouse_down_x = ev[:x]
      @mouse_down_y = ev[:y]
      # Press feedback for the file manager: highlight the entry under the
      # cursor until release. Other overlays do not currently need this.
      if @file_manager_open && !@file_selector_open && hit_file_manager?(ev[:x], ev[:y])
        handle_file_manager_press(ev[:x], ev[:y])
      end
      return
    end

    if ev[:type] == :mouse_up
      # (0,0) is not a release the user made: it is the kernel reporting that a
      # click landed outside the overlay this desktop said it had
      # (build_hid_close_overlay). It must not go through the drag filter
      # below. That filter measures against the last press the desktop itself
      # saw, and the press behind this signal went to another window, so a
      # stale position read as a drag and the signal was dropped -- while the
      # kernel had already stopped routing clicks into the overlay rect. That
      # left an error dialog on screen that no click on it could close; only
      # the menu bar, which routes to the desktop unconditionally, got rid of
      # it.
      if ev[:x] == 0 && ev[:y] == 0
        @mouse_down_x = nil
        @mouse_down_y = nil
        # The confirm dialog and the error dialog the File Manager raises
        # close on this alone; the press that caused it follows and goes to
        # the desktop when it landed on nothing else.
        # The launcher's question before a delete likewise.
        under = @file_manager_open || @launcher_open
        over_fmgr = under && (@cdlg_open || @error_dlg_open)
        handle_click(0, 0)
        if over_fmgr && (@file_manager_open || @launcher_open)
          @swallow_click_until = Machine.board_millis + SWALLOW_CLICK_MS
        end
        return
      end

      # A press that traveled since mouse_down is a drag, not a click.
      dx = (ev[:x] - (@mouse_down_x || ev[:x])).abs
      dy = (ev[:y] - (@mouse_down_y || ev[:y])).abs
      if dx > CLICK_MOVE_THRESHOLD || dy > CLICK_MOVE_THRESHOLD
        # Drop the file manager press highlight without activating anything
        if @fmgr_pressed_idx && @fmgr_pressed_idx >= 0
          @fmgr_pressed_idx = -1
          draw_foreground
        end
        return
      end

      button = ev[:button] || 1
      if button == 3 && @file_manager_open && !@file_selector_open
        # Right click in file manager
        if hit_file_manager?(ev[:x], ev[:y])
          handle_file_manager_right_click(ev[:x], ev[:y])
          return
        end
      end
      if button == 3 && @launcher_open
        # Right click in launcher: the icon menu (add to / remove from desktop)
        if hit_launcher?(ev[:x], ev[:y])
          handle_launcher_right_click(ev[:x], ev[:y])
          return
        end
      end
      handle_click(ev[:x], ev[:y])
    end

    if ev[:type] == :key_down
      character = ev[:character] || 0
      keycode = ev[:keycode] || 0
      # The scancode is the HID usage ID on the device and the SDL scancode in
      # the simulator, and those are the same numbers -- so FmrbConst::KEY_* can
      # be compared against it on both. The keycode cannot: it is a character
      # here and an SDL keysym there.
      scancode = ev[:scancode] || 0

      # The two dialogs that are only there to be read close on any key, the
      # same as they close on any click. Reached from the menu bar, which is
      # now reachable from the keyboard, so leaving them mouse-only to dismiss
      # would be a dead end.
      if @skey_open
        close_shortcuts_dialog
        return
      end
      if @wm_open
        handle_window_menu_key(scancode)
        return
      end
      if @about_open
        close_about_dialog
        return
      end
      # E opens the place of the error, also over the File Manager (an app
      # started from it).
      return if @error_dlg_open && edlg_key?(scancode)
      # A notice over the File Manager (fmgr_notice) closes on any key, as on
      # the keys desktop; otherwise the File Manager behind it took the key.
      if @error_dlg_open && @file_manager_open
        close_error_dialog
        return
      end
      # The error dialog holds the keyboard while it is up (take_keys): Return
      # (or keypad Enter, or Esc) closes it and the kernel gives the keyboard
      # back. Nothing else may act behind it.
      if @error_dlg_open
        if scancode == FmrbConst::KEY_ENTER || scancode == KEY_KP_ENTER_SC ||
           scancode == FmrbConst::KEY_ESC
          close_error_dialog
        end
        return
      end

      # The confirm dialog answers from the keyboard wherever it is used:
      # Enter = Yes, Esc = No. It is modal, so every other key is swallowed
      # here too -- nothing behind it (the file manager, the menu bar's F10,
      # the shortcuts) may act while a question is on screen.
      if @cdlg_open
        handle_confirm_dialog_key(scancode)
        return
      end

      # Config: the tabs and rows read the keys, and nothing behind it acts
      # (config_dialog.rb, handle_config_dialog_key).
      if @cfg_open
        handle_config_dialog_key(scancode, ev_shift?(ev))
        return
      end

      # Menu bar first: while it is open it owns the arrows and Enter.
      if @dropdown_open
        return if handle_dropdown_key(scancode)
      end

      # Launcher: arrows move the selection (scrolling as needed), Enter
      # launches, Tab opens the icon menu, D adds/removes the desktop icon,
      # F5 reloads, Esc closes. See handle_launcher_key in launcher_input.rb.
      if @launcher_open
        return if handle_launcher_key(keycode, character, scancode)
      end

      # File selector: arrows and Enter first. In save mode whatever is left
      # goes into the name field, which FmrbUI owns -- the widget takes the
      # key only because the dialog gave it the focus when it opened.
      if @file_selector_open
        return if handle_file_selector_key(scancode, character)
        if @file_selector_mode == "save"
          wid = @ui.handle(ev)
          if wid
            handle_widget(wid)
          else
            draw_foreground
          end
        end
        # A modal dialog swallows the rest: nothing behind it should act on a
        # key the dialog did not want.
        return
      end

      # File manager: the same list keys, plus the context menu's actions on
      # their initials (file_manager.rb).
      if @file_manager_open
        handle_file_manager_key(scancode, character)
        return
      end

      # F10 opens the menu bar. Nothing above consumed the key, so no list or
      # dialog that reads the keyboard is up; the rest are click-only dialogs,
      # and desktop_overlay_open? keeps the menu from opening behind one.
      if scancode == FmrbConst::KEY_F10
        open_dropdown_from_key unless desktop_overlay_open?
        return
      end

      # Keyboard shortcuts (only when no dialog/overlay is active)
      if character >= 32 && character <= 126
        handle_shortcut(character)
      end
    end
  end

  def handle_mouse_move(x, y)
    # Update dropdown hover highlight; redraw only when the hovered item changes
    if @dropdown_open
      dropdown_move_to(dropdown_item_at(x, y))
    end
  end

  def handle_click(x, y)
    # The window menu is over everything: a click on it chooses, anywhere
    # else closes it.
    if @wm_open
      if hit_window_menu?(x, y)
        handle_window_menu_click(x, y)
        return
      end
      close_window_menu
      return
    end

    # About dialog has highest priority — any click closes it
    if @about_open
      close_about_dialog
      return
    end

    # Shortcuts list — any click closes it
    if @skey_open
      close_shortcuts_dialog
      return
    end

    # Error dialog has highest priority
    if @error_dlg_open
      if hit_error_dialog?(x, y)
        handle_error_dialog_click(x, y)
        return
      end
      close_error_dialog
      return
    end

    # Confirm dialog has highest priority. Its buttons are widgets and were
    # handled before this; a click anywhere else inside it is ignored, and
    # outside it closes the dialog.
    if @cdlg_open
      return if hit_confirm_dialog?(x, y)
      close_confirm_dialog
      return
    end

    # Clock setting dialog
    if @clk_open
      if hit_clock_setting?(x, y)
        handle_clock_setting_click(x, y)
        return
      end
      close_clock_setting
      return
    end

    # Config dialog
    if @cfg_open
      if hit_config_dialog?(x, y)
        handle_config_dialog_click(x, y)
        return
      end
      close_config_dialog
      return
    end

    # Storage dialog
    if @str_open
      if hit_storage_dialog?(x, y)
        # buttons are widgets; a click elsewhere inside the dialog is ignored
        return
      end
      close_storage_dialog
      return
    end

    # Network dialog
    if @net_open
      if hit_network_dialog?(x, y)
        # buttons are widgets
        return
      end
      close_network_dialog
      return
    end

    # File selector has priority
    if @file_selector_open
      if hit_file_selector?(x, y)
        handle_file_selector_click(x, y)
        return
      end
      close_file_selector(nil)
      return
    end

    # File manager has priority
    if @file_manager_open
      if hit_file_manager?(x, y)
        handle_file_manager_click(x, y)
        return
      end
      close_file_manager
      return
    end

    # Launcher window has priority when open
    if @launcher_open
      if hit_launcher?(x, y)
        handle_launcher_click(x, y)
        return
      end
      # Click outside launcher - close it
      close_launcher
      return
    end

    if @dropdown_open
      if hit_dropdown?(x, y)
        handle_dropdown_click(x, y)
        return
      end
      close_dropdown
      return
    end

    # Menu bar
    if y < MENU_BAR_HEIGHT
      if x < LOGO_HIT_W
        open_dropdown
      elsif @power_icon_x && x >= @power_icon_x && x < @power_icon_x + POWER_CELL_W
        open_dropdown(:power)
      elsif @wifi_icon_x && x >= @wifi_icon_x - 2 && x < @wifi_icon_x + WIFI_ICON_W + 2
        open_network_dialog
      elsif @kana_icon_x && x >= @kana_icon_x && x < @kana_icon_x + KANA_CELL_W
        cycle_kana_mode
      elsif @sound_icon_x && x >= @sound_icon_x && x < @sound_icon_x + SOUND_CELL_W
        toggle_audio_mute
      else
        handle_taskbar_click(x, y)
      end
    else
      # Below the menu bar with nothing open: the bare desktop, where the
      # icons are.
      handle_desktop_icon_click(x, y)
    end
  end

  # The desktop's size changed (a screen mode switch, the browser build's
  # size): the launcher is sized from the screen, so it is worked out again,
  # and an open one is shut rather than left drawn at the old size.
  # An open file dialog is laid out for the new size: closing it would answer
  # the app that asked.
  def on_resize(new_width, new_height)
    close_launcher if @launcher_open
    launcher_layout
    fmgr_resized if @file_manager_open
    fsel_resized if @file_selector_open
  end

  def on_suspend
    # Hide foreground canvas (clear to transparent)
    @gfx.clear(0x01)
    @gfx.present
    # Whatever brought us here owns the screen now, so the direct-boot wait is
    # over: coming back means being an ordinary desktop again, and on_resume
    # paints one. Belt and braces with the clear above -- between them there
    # is no state and no pixel left of the notice.
    @direct_boot = false
    @direct_boot_until = nil
    Log.info("Desktop suspended")
  end

  def on_resume
    # Anything still marked "starting" is stale: the desktop is only suspended
    # while another app owns the screen, so an indicator raised before that is
    # for an app which has long since started (or died), and its clear was
    # queued behind the suspend. Drop it rather than painting it now.
    @starting_name = nil
    @starting_at = nil
    # The desktop is on screen from here whatever happened before, so the
    # direct-boot wait is over and the regions describe a real desktop again.
    @direct_boot = false
    @composite_regions_enabled = true
    update_composite_regions
    draw_foreground
    draw_background
    Log.info("Desktop resumed")
  end

  def on_destroy
    destroy_icon_sprites
    Log.info("Destroyed")
  end
end
