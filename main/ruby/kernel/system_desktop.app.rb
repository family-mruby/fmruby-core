# System Desktop Application
# Manages two canvas layers:
#   @gfx    (z=254): Menu bar, dropdown, launcher window (foreground)
#   @bg_gfx (z=0):   Wallpaper, memory stats (background)
#
# Modules (loaded from system_desktop/ subdirectory):
#   LauncherMixin     - App launcher with icon grid
#   DesktopIconsMixin - App icons on the wallpaper (background layer)
#   FileSelectorMixin - File open/save dialog

class SystemDesktopApp < FmrbApp
  include DesktopCommonMixin
  include LauncherMixin
  include DesktopIconsMixin
  include FileSelectorMixin
  include FileManagerMixin
  include ConfirmDialogMixin
  include ConfigDialogMixin
  include StorageDialogMixin
  include NetworkDialogMixin
  include ErrorDialogMixin
  include ClockSettingMixin
  include TaskbarMixin
  include AboutDialogMixin
  include ShortcutsDialogMixin
  include TbdDialogMixin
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
  DROPDOWN_BG = FmrbConst::THEME_WINDOW_BG
  DROPDOWN_TEXT = FmrbConst::THEME_TEXT
  DROPDOWN_HIGHLIGHT = FmrbConst::THEME_HIGHLIGHT
  BG_COLOR = FmrbConst::THEME_DESKTOP_BG
  # What every panel on this canvas is filled with (LAUNCHER_BG, CDLG_BG,
  # FSEL_BG ... all resolve to it). paint_bg_rect needs it to fill a hole
  # left inside a panel that is still open.
  PANEL_BG = FmrbConst::THEME_WINDOW_BG
  # GRAPHICS-SIDE path, not a local file: create_image sends it verbatim to
  # the graphics processor, which resolves it on its own filesystem (with a
  # /flash prefix on the device side).
  # - Modern (ESP32-P4): the graphics side shares this chip's storage, so it
  #   reads the shipped asset directly. No sync entry exists on P4 -- the
  #   old /data path silently blanked when the asset moved out of /data.
  # - Retro / Linux sim: the graphics side is a separate processor/process;
  #   the kernel file-sync (system_conf.toml, Linux) pushes the asset to its
  #   /flash/data, which that side sees as /data.
  # The browser build. It shares the Linux port, so PLATFORM says "linux" for
  # both and only BOARD tells them apart. Used where a cell or a menu entry
  # describes hardware a page does not have.
  ON_WEB = (FmrbConst::BOARD == "wasm")

  # Wallpaper. The theme decides which of the shipped pictures is used, and a
  # path in system_conf.toml's `wallpaper` beats that -- one line, so a
  # machine can wear anything the user drops in /home.
  #
  # Modern reads the file itself; on Retro and the simulation the graphics
  # side has its own filesystem and reads one fixed name out of it, so the
  # chosen picture is transferred over that name first (which is what the
  # boot-time [[sync_files]] entry used to be for on its own).
  BG_DIR = "/usr/share/backgrounds/"
  # The sizes the shipped pictures come in, smallest first (wallpaper_cover).
  BG_SIZES = [[426, 240], [640, 360], [852, 480], [1280, 720]]
  BG_LOCAL = (FmrbConst::PLATFORM == "esp32" && FmrbConst::CHIP_MODEL == "ESP32-P4")
  BG_SHARED_NAME = "bg_426x240.png"
  BG_IMAGE_PATH = BG_LOCAL ? "#{BG_DIR}#{BG_SHARED_NAME}" : "/data/#{BG_SHARED_NAME}"
  BOOT_IMAGE_PATH = "/boot/boot.png"
  # CRT power-on reveal (doc/boot_splash). The foreground canvas starts black
  # over the logo layer; a thin white line appears in the middle, stretches to
  # the full width, then opens up and down (punched to the color key 0x01) to
  # show the logo screen, which stays until the desktop takes over. (There was
  # a white "brightness peak" on the logo once it was open; it read as a
  # flicker and went, 2026-12-12.)
  #
  # Every stage is placed on the wall clock (ms since the first tick), not on
  # a count of frames: a slow frame must not stretch the show or pull it
  # apart from the sound (the chime starts on the first tick). Each frame
  # only draws the strips that changed.
  BOOT_FRAME_MS = 33
  BOOT_LINE_H = 2           # the line's height in pixels
  BOOT_STRETCH_START_MS = 90   # the short line holds until here...
  BOOT_OPEN_START_MS = 260     # ...and spans the full width here
  BOOT_OPEN_END_MS = 500       # fully open: the chord starts
  BOOT_END_MS = 1200           # the desktop takes over

  # The boot chime: two FMSQ sequences, one per APU instance, made by
  # tools/boot_chime.rb and timed to the stages above in 60 Hz frames. Loaded
  # inline (each file is under the 176-byte message) and started together on
  # the first tick. The slots are the audio side's machine-wide table, so
  # they sit well away from the small numbers the apps use (0, 4, 12-14).
  BOOT_CHIME_MAIN_PATH = "/boot/boot_chime_main.fmsq"
  BOOT_CHIME_SUB_PATH = "/boot/boot_chime_sub.fmsq"
  BOOT_CHIME_SLOT_MAIN = 200
  BOOT_CHIME_SLOT_SUB = 201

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

  DROPDOWN_X = 0
  DROPDOWN_Y = MENU_BAR_HEIGHT
  DROPDOWN_W = 80
  DROPDOWN_ITEM_H = 12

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
    @tbd_open = false
    @tbd_title = "TBD"
    @about_x = 0
    @about_y = 0
    @launcher_open = false
    @launcher_selected = -1
    @launcher_scroll = 0
    @last_click_time = 0
    @last_click_idx = -1
    @launcher_apps = []
    # The list on screen: the tab's pick from @launcher_apps (launcher.rb, Tabs)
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
    @fmgr_copy_is_dir = false
    @fmgr_delete_path = nil
    # The click that closed a dialog over the File Manager (L7d): until when
    # its press may still arrive, and whether its release is to be dropped.
    @swallow_click_until = 0
    @swallow_click_up = false

    # Confirm dialog state
    @cdlg_open = false
    @cdlg_message = nil
    @cdlg_on_yes_cmd = nil
    @cdlg_on_yes_data = nil
    @cdlg_on_yes_local = nil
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

    # Center file selector
    @fsel_x = (@window_width - FSEL_W) / 2
    @fsel_y = MENU_BAR_HEIGHT + (@window_height - MENU_BAR_HEIGHT - FSEL_H) / 2

    # Center file manager (nudge 2px down so the title bar clears the menu
    # bar boundary visually).
    @fmgr_x = (@window_width - FMGR_W) / 2
    @fmgr_y = MENU_BAR_HEIGHT + (@window_height - MENU_BAR_HEIGHT - FMGR_H) / 2 + 2

    init_taskbar
    @taskbar_focused_pid = nil
    setup_notices

    start_boot_animation
  end

  # ---- Boot animation ----

  def start_boot_animation
    return unless @gfx && @bg_gfx

    # `boot_splash = false` in system_conf skips the logo and the jingle. The
    # machine that exists to run one thing does not want the ceremony every
    # time (BOOT_END_MS). Only the show is skipped: :skip sends the next
    # on_update straight to finish_boot_animation, which is where the cursor,
    # boot_complete!, the compositing switch and the startup app all live.
    if read_conf_string("boot_splash") == "false"
      @boot_anim_state = :skip
      return
    end

    # Cover both canvases: white background, black foreground overlay.
    @bg_gfx.clear(0xFF)
    @bg_gfx.present
    @gfx.clear(0x00)
    @gfx.present

    # Load logo onto background layer, centered (hidden under black @gfx).
    @boot_img = @bg_gfx.create_image(BOOT_IMAGE_PATH)
    if @boot_img
      cx = (@window_width  - @boot_img[:width])  / 2
      cy = (@window_height - @boot_img[:height]) / 2
      @bg_gfx.draw_image(@boot_img[:id], x: cx, y: cy)
      @bg_gfx.present
    else
      Log.warn("Boot logo not found: #{BOOT_IMAGE_PATH}")
    end

    # The clock starts at the first tick, not here: what is left of
    # on_create and the first wait would otherwise eat the first stage.
    @boot_t0 = 0
    @boot_lx0 = 0
    @boot_lx1 = 0
    @boot_open_h = 0
    @boot_anim_state = :revealing

    @boot_audio = FmrbAudio.new(self)
    @boot_chime = load_boot_chime ? 1 : 0
  end

  # Send the two chime sequences to the audio side. False (and silence) when
  # either file is missing.
  def load_boot_chime
    main = read_boot_chime(BOOT_CHIME_MAIN_PATH)
    sub = read_boot_chime(BOOT_CHIME_SUB_PATH)
    return false unless main && sub
    @boot_audio.load_fmsq(BOOT_CHIME_SLOT_MAIN, main)
    @boot_audio.load_fmsq(BOOT_CHIME_SLOT_SUB, sub)
    true
  end

  def read_boot_chime(path)
    data = nil
    begin
      f = File.open(path, "r")
      data = f.read
      f.close
    rescue => e
      Log.warn("Boot chime not found: #{path}")
      return nil
    end
    data
  end

  # Ease-out on integers: how far along `span` we are after `t` of `dur`
  # (fast at first, slowing to a stop; no Float).
  def boot_ease_out(span, t, dur)
    return span if t >= dur
    return 0 if t <= 0
    r = dur - t
    span - span * r * r / (dur * dur)
  end

  def tick_boot_animation
    case @boot_anim_state
    when :revealing
      now = Machine.board_millis
      if @boot_t0 == 0
        @boot_t0 = now
        start_boot_chime
      end
      el = now - @boot_t0
      if el >= BOOT_END_MS
        finish_boot_animation
        return
      end
      @gfx.present if draw_boot_frame(el)
    when :skip
      finish_boot_animation
    end
  end

  # Draw what changed since the last frame for the moment `el` (ms). True
  # when something was drawn (and the canvas needs a present).
  def draw_boot_frame(el)
    w = @window_width
    h = @window_height
    cx = w / 2
    ly = h / 2 - BOOT_LINE_H / 2
    drew = false

    # 1-2. The line: a short dash, then stretching to the full width.
    if el < BOOT_OPEN_START_MS
      half0 = w / 16
      half = half0 + boot_ease_out(cx - half0, el - BOOT_STRETCH_START_MS,
                                   BOOT_OPEN_START_MS - BOOT_STRETCH_START_MS)
      x0 = cx - half
      x1 = cx + half
      x1 = w if x1 > w
      if @boot_lx1 == 0
        @gfx.fill_rect(x0, ly, x1 - x0, BOOT_LINE_H, 0xFF)
        drew = true
      elsif x0 < @boot_lx0
        # Only the two new ends.
        @gfx.fill_rect(x0, ly, @boot_lx0 - x0, BOOT_LINE_H, 0xFF)
        @gfx.fill_rect(@boot_lx1, ly, x1 - @boot_lx1, BOOT_LINE_H, 0xFF)
        drew = true
      end
      @boot_lx0 = x0
      @boot_lx1 = x1
      return drew
    end

    # 3. Opening up and down. 0x01 is the foreground canvas' color key, so a
    # punched strip shows the logo layer under it. Only the strips the band
    # grew by since the last frame are punched.
    full = h - h / 2   # rows below the middle (>= the rows above it)
    if @boot_open_h < full
      oh = BOOT_LINE_H / 2 + boot_ease_out(full - BOOT_LINE_H / 2,
                                           el - BOOT_OPEN_START_MS,
                                           BOOT_OPEN_END_MS - BOOT_OPEN_START_MS)
      if oh > @boot_open_h
        prev = @boot_open_h
        # Above the middle: rows [h/2 - oh, h/2 - prev), clipped at row 0.
        t0 = h / 2 - oh
        t0 = 0 if t0 < 0
        t1 = h / 2 - prev
        @gfx.fill_rect(0, t0, w, t1 - t0, 0x01) if t1 > t0
        # Below it: rows [h/2 + prev, h/2 + oh).
        @gfx.fill_rect(0, h / 2 + prev, w, oh - prev, 0x01)
        @boot_open_h = oh
        drew = true
      end
    end
    drew
  end

  # Both instances on the same frame as the line: MAIN then SUB, back to
  # back, so the two players start on the same audio frame (the doubled G2
  # bass only adds up when its two triangles are in phase).
  def start_boot_chime
    return unless @boot_chime == 1
    @boot_audio.play_slot(BOOT_CHIME_SLOT_MAIN, instance: FmrbAudio::MAIN)
    @boot_audio.play_slot(BOOT_CHIME_SLOT_SUB, instance: FmrbAudio::SUB)
    @boot_chime = 2
  end

  def finish_boot_animation
    if @boot_img
      @bg_gfx.delete_image(@boot_img[:id])
      @boot_img = nil
    end
    # The chime has ended by now (silent at 1190 ms) unless the show was cut
    # short; stop stops both players either way. It also takes the desktop
    # off the kernel's list of apps playing music, where play_slot put it:
    # left there, the desktop -- which never exits -- would count as still
    # playing and the kernel would never stop a song a crashed app left on.
    if @boot_audio && @boot_chime == 2
      @boot_audio.stop
    end
    @boot_chime = 0
    @boot_audio = nil

    # A fullscreen startup app is about to take the screen, and it needs
    # seconds to get there (about 5 on a Tab5 for the App Store, measured
    # from its spawn to its first output). Painting the desktop first means
    # the wallpaper and the taskbar sit there for those seconds and are then
    # covered -- so when we know what is coming, do not paint at all. Instead
    # say what is being waited for, in the middle of the screen.
    #
    # Only the picture is skipped. The desktop is fully alive underneath, and
    # the way back is already built: enter_fullscreen suspends it and the
    # resume path redraws both layers, so closing the app gives a correct
    # desktop with nothing extra here.
    @direct_boot = false
    startup = read_conf_string("startup_app")
    info = (startup && !startup.empty?) ? startup_app_info(startup) : nil
    if info && info[:fullscreen]
      @direct_boot = true
      @starting_name = info[:label]
      @starting_at = Machine.board_millis
      @direct_boot_until = @starting_at + STARTING_TIMEOUT_MS
      draw_direct_boot
    else
      draw_background
      draw_foreground
    end
    FmrbApp.enable_cursor
    @boot_anim_state = :done

    # Status LED switches from boot fast-blink to heartbeat once the desktop
    # is fully interactive. After this point, a missing heartbeat is the
    # primary signal of a real system hang (WDT IDLE monitoring is off).
    FmrbKernel.boot_complete!

    # From here on the desktop main canvas only ever has the menu bar +
    # whatever overlays are open. Switch to region-based compositing so
    # the graphics-audio side stops walking the ~71k transparent pixels
    # in the rest of the canvas every frame.
    #
    # Not while direct boot is waiting: the regions describe a desktop, and
    # there is no menu bar on the canvas yet. Full-area compositing for those
    # few seconds is what this machine did before the optimisation existed;
    # the switch is thrown when the desktop is finally painted (clear_starting
    # or on_resume).
    unless @direct_boot
      @composite_regions_enabled = true
      update_composite_regions
    end

    spawn_startup_app(startup)
  end

  # Name and window mode of the startup app, from its metadata as the kernel
  # reads it when it spawns it (FmrbApp.app_meta: the .app.toml and the
  # "#---fmrb" comment merged), so the two cannot disagree (a second config
  # key saying "this one is fullscreen" could). nil when the app has neither,
  # which lands on the ordinary path.
  def startup_app_info(script_path)
    meta = FmrbApp.app_meta(script_path)
    return nil unless meta
    label = meta["app_screen_name_#{FmrbI18n.lang}"] || meta["app_screen_name"] || ""
    { label: label, fullscreen: meta["default_window_mode"] == "fullscreen" }
  rescue => e
    Log.warn("startup_app_info: #{e.message}")
    nil
  end

  # The screen while a fullscreen startup app loads: no wallpaper, no menu
  # bar, just what is being waited for. Never a bare black screen -- someone
  # looking at it has to be able to tell waiting from hung.
  def draw_direct_boot
    @bg_gfx.clear(BG_COLOR)
    @bg_gfx.present
    @gfx.clear(0x01)
    draw_starting
    @gfx.present
  end

  # One app opened as soon as the desktop is up, named by `startup_app` in
  # system_conf. A machine that exists to run one thing boots into it, and the
  # browser turns ?app= in its URL into this key
  # (wasm/backend/page_settings_wasm.c).
  #
  # The file is read here rather than through FmrbApp.config, which returns
  # the tables of a section ([[launcher_exclude]] and the like) and has no way
  # to hand back one top-level string.
  def spawn_startup_app(name = nil)
    name = read_conf_string("startup_app") if name.nil?
    return if name.nil? || name.empty?
    Log.info("startup_app: #{name}")
    spawn_app(name)
  rescue => e
    Log.error("startup_app failed: #{e.message}")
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
      @net_open || @about_open || @tbd_open || @skey_open || @wm_open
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

  # ---- Background layer (@bg_gfx) ----

  def draw_background
    return unless @bg_gfx
    @bg_gfx.clear(BG_COLOR)
    path = wallpaper_path
    img = path ? @bg_gfx.create_image(path) : nil
    if img
      @bg_gfx.draw_image(img[:id], x: @wallpaper_x, y: @wallpaper_y)
      @bg_gfx.delete_image(img[:id])
    end
    draw_desktop_icons
    @bg_gfx.present
  end

  # ---- Which picture, and getting it where the graphics side can see it ----

  # The file to draw, or nil for none (a plain BG_COLOR desktop). Worked out
  # once and remembered: draw_background also runs on every resize, and the
  # transfer below must not run with it.
  def wallpaper_path
    return @wallpaper_path if @wallpaper_resolved
    @wallpaper_resolved = true
    @wallpaper_x = 0
    @wallpaper_y = 0
    @wallpaper_path = resolve_wallpaper
    # Not the assignment on its own: Spinel compiles a trailing `@x = f` as a
    # statement and returns nil, so the first call handed back nothing and the
    # desktop came up without a wallpaper. Only under Spinel, and only on the
    # first call -- the memoised second one was right, which is what made it
    # look like the file had failed to load.
    @wallpaper_path
  end

  def resolve_wallpaper
    chosen = wallpaper_setting
    return nil if chosen == "none"
    src = (chosen && chosen.length > 0) ? chosen : theme_wallpaper
    return nil unless src
    return src if BG_LOCAL
    # The graphics side reads its own /data by one fixed name. sync_file
    # compares size and CRC32, so the usual case (nothing changed) costs a
    # comparison and no transfer.
    @bg_gfx.sync_file(src, dest: "/flash/data/#{BG_SHARED_NAME}")
    BG_IMAGE_PATH
  end

  # The shipped picture that goes with the theme in force: the neon one for
  # cyberpunk, the western one otherwise. One file per size, so the name
  # carries the screen; a size we ship nothing for falls back to the smallest.
  #
  # Every step is checked, including the last one. It used to return the
  # 426x240 name unchecked, on the reasoning that it "is what every machine
  # has" -- which is not true of a machine whose storage is older than the
  # picture. A Tab5 flashed before bg_cyber_426x240.png was added (2026-09-02)
  # showed no wallpaper at all when the theme was set to cyberpunk, and the
  # only trace was one line from the graphics side:
  #   E display_local: CREATE_IMAGE_FROM_FILE: cannot open .../bg_cyber_426x240.png
  # The desktop never learns that, so it has to look before it points.
  # bg_426x240.png is the true last resort: it has shipped since the first
  # build that had a wallpaper at all.
  def theme_wallpaper
    stem = cfg_current_preset == "cyberpunk" ? "bg_cyber_" : "bg_"
    # File.exist? asks this side, which is the one holding the source.
    # gfx.file_status would ask the graphics side about a file it never has.
    sized = "#{BG_DIR}#{stem}#{@window_width}x#{@window_height}.png"
    return sized if File.exist?(sized)
    if @window_width > BG_SIZES[0][0] || @window_height > BG_SIZES[0][1]
      cover = wallpaper_cover(stem)
      return cover if cover
    end
    smallest = "#{BG_DIR}#{stem}426x240.png"
    return smallest if File.exist?(smallest)
    fallback = "#{BG_DIR}bg_426x240.png"
    Log.warn("wallpaper: #{smallest} is missing, using #{fallback}")
    fallback
  end

  # A screen larger than every device's with no picture of its own size (the
  # native compositor's, doc/linux_native L9d: 640x400 on a 1280x800 output):
  # the smallest shipped picture that covers it, centred (cropped evenly),
  # else the largest, centred on the desktop's colour. nil when there is none.
  def wallpaper_cover(stem)
    found = nil
    i = 0
    while i < BG_SIZES.size
      w = BG_SIZES[i][0]
      h = BG_SIZES[i][1]
      path = "#{BG_DIR}#{stem}#{w}x#{h}.png"
      if File.exist?(path)
        found = path
        @wallpaper_x = (@window_width - w) / 2
        @wallpaper_y = (@window_height - h) / 2
        return found if w >= @window_width && h >= @window_height
      end
      i += 1
    end
    found
  end

  # The `wallpaper` line of system_conf.toml, or nil when it is not set. Read
  # here rather than through FmrbApp.config, which answers with sections; this
  # is one top-level key and the file is small.
  def wallpaper_setting
    begin
      f = File.open("/etc/system_conf.toml", "r")
      text = f.read
      f.close
    rescue => e
      Log.warn("wallpaper: cannot read system_conf.toml: #{e.message}")
      return nil
    end
    return nil if text.nil?
    value = nil
    text.split("\n").each do |raw|
      line = raw.strip
      break if line.start_with?("[")      # top-level keys only
      next unless line.start_with?("wallpaper")
      idx = line.index("=")
      next unless idx
      v = line[idx + 1, line.length - idx - 1].to_s.strip
      hash_idx = v.index("#")
      v = v[0, hash_idx].to_s.strip if hash_idx
      if v.length >= 2 && v.start_with?("\"") && v.end_with?("\"")
        v = v[1, v.length - 2].to_s
      end
      value = v
    end
    value
  end

  def draw_memory_stats
    return unless @bg_gfx
    if @counter % @mem_update_interval == 0
      begin
        processes = FmrbApp.ps
        heap_info = FmrbApp.heap_info
        sys_pool_info = FmrbApp.sys_pool_info
        return if processes.nil?

        stats_area_width = 150
        y_offset = @window_height - 50
        x_offset = 2
        line_height = 8

        @bg_gfx.fill_rect(x_offset, @window_height/2, x_offset + stats_area_width, y_offset + line_height, BG_COLOR)

        if heap_info && heap_info[:total] > 0
          heap_used_kb = (heap_info[:total] - heap_info[:free]) / 1024
          heap_total_kb = heap_info[:total] / 1024
          text = "Heap: #{heap_used_kb}KB/#{heap_total_kb}KB"
          @bg_gfx.draw_text(x_offset, y_offset, text, FmrbGfx::BLUE)
          y_offset -= line_height
        end

        if sys_pool_info && sys_pool_info[:total] > 0
          sys_used_kb = sys_pool_info[:used] / 1024
          sys_total_kb = sys_pool_info[:total] / 1024
          text = "SysPool: #{sys_used_kb}KB/#{sys_total_kb}KB"
          @bg_gfx.draw_text(x_offset, y_offset, text, FmrbGfx::BLUE)
          y_offset -= line_height
        end

        # One pass, no intermediate array: select + each would be two blocks
        # (~0.4 ms each) and a throwaway Array every time this redraws.
        pi = 0
        while pi < processes.size
          p = processes[pi]
          pi += 1
          next unless p[:state] == FmrbConst::PROC_STATE_RUNNING ||
                      p[:state] == FmrbConst::PROC_STATE_SUSPENDED
          mem_used_kb = p[:mem_used] / 1024
          mem_total_kb = p[:mem_total] / 1024
          text = "#{p[:name]}: #{mem_used_kb}KB/#{mem_total_kb}KB"
          @bg_gfx.draw_text(x_offset, y_offset, text, FmrbGfx::BLUE)
          y_offset -= line_height
        end

        @bg_gfx.present
      rescue => e
        Log.error("Error getting memory stats: #{e.message}")
      end
    end
  end

  # ---- Foreground layer (@gfx) ----

  def draw_foreground
    draw_menu_bar
    draw_dropdown if @dropdown_open
    draw_launcher if @launcher_open
    draw_file_selector if @file_selector_open
    draw_file_manager if @file_manager_open
    draw_confirm_dialog if @cdlg_open
    draw_clock_setting if @clk_open
    draw_config_dialog if @cfg_open
    draw_storage_dialog if @str_open
    draw_network_dialog if @net_open
    draw_error_dialog if @error_dlg_open
    draw_about_dialog if @about_open
    draw_shortcuts_dialog if @skey_open
    draw_starting if @starting_name
    draw_tbd_dialog if @tbd_open
    draw_window_menu if @wm_open
    draw_window_menu_note
    draw_resize_preview if @resize_preview_active
    draw_notices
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

  def draw_menu_bar
    @gfx.clear(0x01)  # Transparent (clear foreground, 0x01 = transparent color key)
    paint_bar(0, @window_width)
    draw_logo
    draw_taskbar
    draw_clock
    draw_wifi_icon
    draw_meminfo
    draw_battery
    draw_ble_icon
    draw_kana_icon
    draw_rshell_icon
    draw_sound_icon
    draw_power_icon
    @gfx.draw_line(0, MENU_BAR_HEIGHT - 1, @window_width, MENU_BAR_HEIGHT - 1, FmrbConst::THEME_BORDER)
  end

  # The bar's face: three bands of 4 rows above the bottom border line -- the
  # theme's menu bar colour one step lighter, the colour itself, one step
  # darker -- as distinct bands rather than a smooth ramp. The two outer
  # colours are worked out on every call (bar_step) rather than kept in
  # constants: on Spinel a constant is a static in internal RAM, and this is
  # a few shifts. A cell that the 1Hz tick repaints without the whole bar
  # under it (clock, RAM, battery, wifi, speaker, power) calls this for its
  # own columns first and then draws with a transparent text background.
  # (Rows 0-3, 4-7 and 8-11 as literals, not a band-height constant, for the
  # same reason.)
  def paint_bar(x, w)
    @gfx.fill_rect(x, 0, w, 4, bar_step(MENU_BG, 1))
    @gfx.fill_rect(x, 4, w, 4, MENU_BG)
    @gfx.fill_rect(x, 8, w, 4, bar_step(MENU_BG, -1))
  end

  # One step lighter (dir 1) or darker (dir -1) in RGB332: R and G (3 bits,
  # about 14% a step) move by one and stop at their ends; B (2 bits, 33% a
  # step, too coarse) moves only when R and G are both already at the end
  # they are going to. 0x01 is the canvas's transparent key, so a result of
  # 0x01 becomes black (0x00) instead.
  def bar_step(color, dir)
    r = (color >> 5) & 7
    g = (color >> 2) & 7
    b = color & 3
    nr = r + dir
    nr = 0 if nr < 0
    nr = 7 if nr > 7
    ng = g + dir
    ng = 0 if ng < 0
    ng = 7 if ng > 7
    # B is too coarse a step (2 bits) to move with R and G: it moves only
    # when both are at their end. Where one of R and G is at its end the step
    # is the other one alone (cyberpunk's bottom band, 0x02: chosen on the
    # device from candidates, 2026-11-17 user).
    if nr == r && ng == g
      b += dir
      b = 0 if b < 0
      b = 3 if b > 3
    end
    out = (nr << 5) | (ng << 2) | b
    out == 0x01 ? 0x00 : out
  end

  # The system menu's button at the left end: a small red gem (a ruby), drawn
  # from code like the other cells so it costs no constant data (on Spinel a
  # constant is a static in internal RAM). It has no cell of its own: the gem
  # sits on the bar's bands, open menu or not. A 1 px divider in the theme's
  # border colour, inset from the top and bottom, keeps the button apart from
  # the running apps' indicators that follow (TaskbarMixin); clicks left of it
  # open the menu (LOGO_HIT_W).
  #
  # The gem's pixel art is all in draw_logo, from its top-left corner (x, y)
  # there: to change the picture, change only that method's body.
  LOGO_DIVIDER_X = 18
  LOGO_HIT_W = LOGO_DIVIDER_X

  def draw_logo
    @gfx.fill_rect(LOGO_DIVIDER_X, 2, 1, 9, FmrbConst::THEME_BORDER)
    # The gem, 9 x 8 (. transparent, A outline 0x40, B highlight white,
    # C red 0xC0, D light red 0xED):
    #   ..AAAAA..
    #   .ABCCCCA.
    #   ABDDCCCCA
    #   ADCCCCCCA
    #   .ADCCCCA.
    #   ..ADCCA..
    #   ...ACA...
    #   ....A....
    # The outline first, as the whole silhouette; the inside over it.
    x = 5
    y = 2
    # Dark red: on the light bar, the dark one's grey and cyberpunk's navy
    # alike it parts from what is behind it (by hue on the two dark bars,
    # where black would by brightness).
    c = 0x40
    @gfx.fill_rect(x + 2, y, 5, 1, c)
    @gfx.fill_rect(x + 1, y + 1, 7, 1, c)
    @gfx.fill_rect(x, y + 2, 9, 2, c)
    @gfx.fill_rect(x + 1, y + 4, 7, 1, c)
    @gfx.fill_rect(x + 2, y + 5, 5, 1, c)
    @gfx.fill_rect(x + 3, y + 6, 3, 1, c)
    @gfx.fill_rect(x + 4, y + 7, 1, 1, c)
    # C: the red body.
    c = 0xC0
    @gfx.fill_rect(x + 3, y + 1, 4, 1, c)
    @gfx.fill_rect(x + 4, y + 2, 4, 1, c)
    @gfx.fill_rect(x + 2, y + 3, 6, 1, c)
    @gfx.fill_rect(x + 3, y + 4, 4, 1, c)
    @gfx.fill_rect(x + 4, y + 5, 2, 1, c)
    @gfx.fill_rect(x + 4, y + 6, 1, 1, c)
    # D: the lit left edge.
    c = 0xED
    @gfx.fill_rect(x + 2, y + 2, 2, 1, c)
    @gfx.fill_rect(x + 1, y + 3, 1, 1, c)
    @gfx.fill_rect(x + 2, y + 4, 1, 1, c)
    @gfx.fill_rect(x + 3, y + 5, 1, 1, c)
    # B: the highlight.
    @gfx.fill_rect(x + 2, y + 1, 1, 1, FmrbGfx::WHITE)
    @gfx.fill_rect(x + 1, y + 2, 1, 1, FmrbGfx::WHITE)
  end

  def draw_clock
    # Entirely in C (one text command formatted on the C stack): the 1Hz
    # tick is the desktop's steady state and must create no Ruby object.
    # The Ruby route cost a wallclock Hash + a sprintf String per second.
    # The 84 px "MM/DD hh:mm:ss" cell gets its bands back first, then the
    # text goes on with no background (-1) so the bands show between strokes.
    x = @window_width - CLOCK_RIGHT
    paint_bar(x, 84)
    @gfx.draw_wallclock(x, 2, FmrbGfx::WHITE, -1)
  end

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

  # Free internal RAM readout, leftmost of the status cells, always shown --
  # internal RAM is the scarce resource here (one running app costs ~25KB),
  # so this answers "can I open another app" at a glance. Fetch, format and
  # draw all happen in C (allocation-free); the Linux sim shows "---KB".
  # Order left-to-right: RAM, kana, BLE, wifi, speaker, clock -- the readout
  # sits apart so the icon cells line up.
  MEMINFO_W = 30  # 5 chars x 6px, fixed width

  # ---- Start indicator ----
  #
  # Raised by the kernel when a spawn begins and taken down when the app has
  # its canvas ("app_started"), when it fails ("show_error") or when it dies
  # (the kernel clears it). This timeout is the backstop for a clear that
  # never arrives: it must never be possible to leave the plate on screen.
  STARTING_TIMEOUT_MS = 25000
  # How much longer direct boot waits once the app has told us it has a
  # canvas. Up to that point it may still be compiling and the full
  # STARTING_TIMEOUT_MS applies; afterwards, either the kernel is about to
  # suspend this task (the app took the screen) or the .app.toml said
  # fullscreen and the app did not, and nobody should stare at a plate for
  # 25 s over that.
  DIRECT_BOOT_GRACE_MS = 2000
  STARTING_H = 20
  STARTING_PAD = 8
  STARTING_Y = MENU_BAR_HEIGHT + 6

  # Where the plate goes. Under the menu bar normally; in the middle of the
  # screen while direct boot waits, because there is nothing else on screen
  # for it to belong to. update_composite_regions asks the same question, so
  # the region always follows the plate.
  def starting_plate_y
    return STARTING_Y unless @direct_boot
    (@window_height - STARTING_H) / 2
  end

  def clear_starting
    return unless @starting_name
    @starting_name = nil
    @starting_at = nil
    update_composite_regions
    draw_foreground if @boot_anim_state == :done
  end

  # Stop waiting for the fullscreen startup app and give the desktop it was
  # standing in for. Every way out of direct boot comes through here: the app
  # failed, the app started but never took the screen, or nothing happened at
  # all. Not the happy path -- when the app does take the screen the kernel
  # suspends this task, and on_resume paints when it hands the screen back.
  def end_direct_boot
    return unless @direct_boot
    @direct_boot = false
    @direct_boot_until = nil
    @starting_name = nil
    @starting_at = nil
    @composite_regions_enabled = true
    update_composite_regions
    draw_background
    draw_foreground
  end

  def tick_starting
    if @direct_boot
      return unless @direct_boot_until
      return if Machine.board_millis < @direct_boot_until
      Log.warn("Direct boot: #{@starting_name} never took the screen")
      end_direct_boot
      return
    end
    return unless @starting_at
    return if Machine.board_millis - @starting_at < STARTING_TIMEOUT_MS
    Log.warn("Start indicator timed out: #{@starting_name}")
    clear_starting
  end

  # A plate under the menu bar rather than a dialog: it is information, it
  # must not take the focus, and the foreground canvas is cleared and redrawn
  # whole, so taking it away is just not drawing it.
  def draw_starting
    label = "#{@starting_name} #{FmrbI18n.t(:starting)}"
    # Measured and drawn the way every localized label here is: mixed: true
    # puts ASCII on Font0 and the Japanese on misaki_8, and FmrbI18n.text_width
    # is the matching measurement.
    w = FmrbI18n.text_width(label) + STARTING_PAD * 2
    w = @window_width - 8 if w > @window_width - 8
    x = (@window_width - w) / 2
    y = starting_plate_y
    @gfx.fill_rect(x, y, w, STARTING_H, FmrbConst::THEME_WINDOW_BG)
    @gfx.draw_rect(x, y, w, STARTING_H, FmrbConst::THEME_BORDER)
    @gfx.draw_text(x + STARTING_PAD, y + 6, label,
                   FmrbConst::THEME_TEXT, FmrbConst::THEME_WINDOW_BG, mixed: true)
  end

  def draw_meminfo
    # Nothing to say in a browser: there is no internal RAM figure to fetch,
    # so the cell would sit there reading "---KB" for ever. An empty slot is
    # better than a broken-looking one.
    return if ON_WEB
    x = @window_width - STATUS_RIGHT - WIFI_ICON_W - 7 - BLE_CELL_W - 1 - 4 - KANA_CELL_W - 4 - MEMINFO_W -
        rshell_pad
    paint_bar(x, MEMINFO_W)
    @gfx.draw_free_iram(x, 2, FmrbGfx::WHITE, -1)
  end

  # Battery, left of the free-RAM readout, only where the OS gives a value
  # (FmrbApp.battery_level: the native program on a machine with a battery,
  # L6). Elsewhere it is nil and nothing is drawn, so the bar is as before.
  # A small battery outline filled to the charge, the percent beside it, and
  # a "+" while charging. Allocation free but for the number's String.
  BATTERY_W = 38

  def draw_battery
    level = FmrbApp.battery_level
    return unless level
    x = @window_width - STATUS_RIGHT - WIFI_ICON_W - 7 - BLE_CELL_W - 1 - 4 - KANA_CELL_W - 4 -
        MEMINFO_W - 4 - BATTERY_W - rshell_pad
    paint_bar(x, BATTERY_W)
    @gfx.draw_rect(x, 3, 9, 6, FmrbGfx::WHITE)
    @gfx.fill_rect(x + 9, 5, 1, 2, FmrbGfx::WHITE)
    fill = level * 7 / 100
    @gfx.fill_rect(x + 1, 4, fill, 4, FmrbGfx::WHITE) if fill > 0
    label = FmrbApp.battery_charging? ? "#{level}+" : "#{level}%"
    @gfx.draw_text(x + 12, 2, label, FmrbGfx::WHITE)
  end

  # BLE indicator, left of the free-RAM readout, drawn as a filled box so
  # it cannot be misread as part of the neighboring RAM digits. Three
  # states: off/unavailable = empty gray box (no letter, so it reads as an
  # inactive slot and keeps the three icon cells from leaving a gap where
  # BLE is off -- e.g. the Linux sim, or Retro before a manual start),
  # gray box + white B = enabled and waiting for a central, white box +
  # bar-colored B (inverted) = client connected. A letterless box is what
  # tells "off" apart from "waiting", which also uses the gray box. The
  # state read is a bare fixnum, the label a constant -- the 1Hz repaint
  # stays allocation-free.
  BLE_LABEL = "B"
  BLE_CELL_W = 10
  # While the settings window is open the cell turns yellow, so a board that
  # takes settings over BLE says so without opening the menu.
  BLE_SETUP_BG = 0xFC
  BLE_SETUP_SECONDS = 300

  def draw_ble_icon
    # Right of the RAM readout, next to the wifi icon (7px gap to wifi)
    x = @window_width - STATUS_RIGHT - WIFI_ICON_W - 7 - BLE_CELL_W - 1
    state = FmrbSystem.ble_state
    if state == 0
      @gfx.fill_rect(x, 1, BLE_CELL_W, 10, FmrbGfx::GRAY)
      return
    end
    box = (state == 2) ? FmrbGfx::WHITE : FmrbGfx::GRAY
    fg  = (state == 2) ? MENU_BG : FmrbGfx::WHITE
    if FmrbSystem.ble_settings_left > 0
      box = BLE_SETUP_BG
      fg = FmrbGfx::BLACK
    end
    @gfx.fill_rect(x, 1, BLE_CELL_W, 10, box)
    @gfx.draw_text(x + 2, 2, BLE_LABEL, fg, box)
  end

  # Kana input mode, between the free-RAM readout and the BLE cell so the
  # three icon cells (kana, BLE, wifi) sit together. Drawn like the BLE cell
  # so it reads as an indicator and not as a stray letter: gray box + white
  # "A" for ASCII, white box + inverted kana while kana input is on.
  # Mode 3 (FMRB_KANA_MODE_IME): a PC's or the browser's IME types instead and
  # its own state is not known here, so the cell says only that one is in use
  # ("漢": one glyph, so it fits the cell like the kana do).
  KANA_CELL_W = 10
  KANA_LABELS = ["A", "あ", "ア", "漢"]

  def draw_kana_icon
    if @kana_mode.nil?
      @kana_icon_x = nil
      return
    end
    x = @window_width - STATUS_RIGHT - WIFI_ICON_W - 7 - BLE_CELL_W - 1 - 4 - KANA_CELL_W
    @kana_icon_x = x
    # One fixed style for every mode: white box, menu-colored glyph. The old
    # gray direct-input cell sat next to the BLE icon's disconnected gray and
    # read as "this feature is off/unavailable", when the indicator is a live
    # clickable control in either mode. The glyph alone carries the mode.
    @gfx.fill_rect(x, 1, KANA_CELL_W, 10, FmrbGfx::WHITE)
    @gfx.draw_text(x + 1, 2, KANA_LABELS[@kana_mode] || "A", MENU_BG, FmrbGfx::WHITE, mixed: true)
  end

  # Click the indicator to step off -> hiragana -> katakana -> off ("漢", the
  # IME's mark, steps to hiragana like off does). The host
  # owns the mode, so this only asks; the indicator redraws when the answer
  # comes back as a kana_mode event.
  def cycle_kana_mode
    FmrbApp.set_kana_mode(((@kana_mode || 0) + 1) % 3)
  end

  # Machine-wide mute, immediately left of the clock. A speaker with sound
  # waves while sound is on; while muted the cell turns white and the waves
  # become a cross, so a silenced machine is visible at a glance. Read every
  # second rather than told: a mute set remotely (devctl, debugd) shows up
  # here within one tick. Allocation-free (one bool and a few rectangles and
  # lines).
  def draw_sound_icon
    x = @window_width - CLOCK_RIGHT - 4 - SOUND_CELL_W
    @sound_icon_x = x
    muted = FmrbApp.audio_muted?
    fg = muted ? MENU_BG : FmrbGfx::WHITE
    if muted
      @gfx.fill_rect(x, 1, SOUND_CELL_W, 10, FmrbGfx::WHITE)
    else
      paint_bar(x, SOUND_CELL_W)
    end
    # Speaker: a small magnet and a cone opening to the right.
    @gfx.fill_rect(x + 1, 4, 2, 4, fg)
    @gfx.draw_line(x + 3, 4, x + 5, 2, fg)
    @gfx.draw_line(x + 3, 7, x + 5, 9, fg)
    @gfx.draw_line(x + 5, 2, x + 5, 9, fg)
    if muted
      @gfx.draw_line(x + 7, 4, x + 9, 7, fg)
      @gfx.draw_line(x + 7, 7, x + 9, 4, fg)
    else
      @gfx.draw_line(x + 7, 4, x + 7, 7, fg)
      @gfx.draw_line(x + 9, 3, x + 9, 8, fg)
    end
  end

  # The power button: a circle open at the top with a bar through the gap, in
  # a cell the size of the speaker's and drawn the same way (white on the bar
  # color; inverted while its menu is open, as the muted speaker is). Only
  # drawn when there are power entries; @power_icon_x stays nil otherwise, so
  # nothing there takes a click.
  def draw_power_icon
    if POWER_ITEMS.empty?
      @power_icon_x = nil
      return
    end
    x = @window_width - POWER_CELL_RIGHT
    @power_icon_x = x
    lit = @dropdown_open && @dropdown_menu == :power
    fg = lit ? MENU_BG : FmrbGfx::WHITE
    if lit
      @gfx.fill_rect(x, 1, POWER_CELL_W, 10, FmrbGfx::WHITE)
    else
      paint_bar(x, POWER_CELL_W)
    end
    # The ring, centered on x + 5, broken at the top.
    @gfx.draw_line(x + 3, 3, x + 2, 4, fg)
    @gfx.draw_line(x + 7, 3, x + 8, 4, fg)
    @gfx.draw_line(x + 1, 5, x + 1, 8, fg)
    @gfx.draw_line(x + 9, 5, x + 9, 8, fg)
    @gfx.draw_line(x + 2, 9, x + 2, 9, fg)
    @gfx.draw_line(x + 8, 9, x + 8, 9, fg)
    @gfx.draw_line(x + 3, 10, x + 7, 10, fg)
    # The bar.
    @gfx.draw_line(x + 5, 1, x + 5, 6, fg)
  end

  # The menu's BLE Setup: open the settings window, or close it when it is
  # open. Retro starts BLE first when it is off (Modern's runs from boot).
  def toggle_ble_setup
    if FmrbSystem.ble_settings_left > 0
      FmrbSystem.ble_settings_window(0)
      Log.info("Desktop: BLE settings window closed")
    else
      FmrbSystem.ble_start if FmrbSystem.ble_state == 0 && FmrbConst::CHIP_MODEL != "ESP32-P4"
      left = FmrbSystem.ble_settings_window(BLE_SETUP_SECONDS)
      if left > 0
        Log.info("Desktop: BLE settings window open (#{left} s)")
      else
        Log.warn("Desktop: BLE settings window not opened (BLE is off)")
      end
    end
    draw_ble_icon
    @gfx.present
  end

  # Click the speaker cell (or choose the menu entry) to flip the mute. The C
  # side stops what is sounding, mutes the codec and saves the setting.
  def toggle_audio_mute
    on = !FmrbApp.audio_muted?
    Log.info("Desktop: audio mute #{on ? 'on' : 'off'}")
    FmrbSystem.set_audio_mute(on)
    draw_sound_icon
    @gfx.present
  end

  def draw_wifi_icon
    # Capability probe once (wifi_info allocates a Hash + 3 Strings); the
    # 1Hz redraw then only needs the allocation-free connected? bool.
    # 0 = not asked yet, 1 = has WiFi, 2 = none. An Integer, not nil/true/
    # false: Spinel types the ivar as a bool, where .nil? is always false, so
    # the probe never ran and every Spinel desktop showed the no-WiFi box.
    if @wifi_probe == 0
      @wifi_probe = FmrbApp.wifi_info ? 1 : 2
    end
    unless @wifi_probe == 1
      # No WiFi on this build: an empty gray box, like the BLE cell, so the
      # three status icons keep a uniform row instead of leaving a gap.
      # @wifi_icon_x stays nil -- with no radio there is no network dialog
      # to open, so the placeholder is not clickable.
      @wifi_icon_x = nil
      x = @window_width - STATUS_RIGHT - WIFI_ICON_W - 4
      @gfx.fill_rect(x, 1, WIFI_ICON_W, 10, FmrbGfx::GRAY)
      return
    end
    x = @window_width - STATUS_RIGHT - WIFI_ICON_W - 4
    @wifi_icon_x = x
    # Clear the icon cell first: this draw must be self-contained now that
    # the 1Hz tick repaints it without a full menu-bar repaint underneath
    # (stale disconnect slashes would linger otherwise).
    paint_bar(x - 1, WIFI_ICON_W + 2)
    connected = FmrbApp.wifi_connected?
    if connected && FmrbSystem.rd_stream_state > 0
      # Remote desktop video (MJPEG or H.264) is going out: a small screen
      # pictogram instead of the signal bars, so "someone is watching this
      # display over the network" is visible at a glance.
      @gfx.draw_rect(x, 2, 9, 6, FmrbGfx::WHITE)   # screen outline
      @gfx.fill_rect(x + 2, 4, 5, 2, FmrbGfx::WHITE) # lit panel
      @gfx.fill_rect(x + 2, 9, 5, 1, FmrbGfx::WHITE) # stand base
      return
    end
    color = connected ? FmrbGfx::WHITE : FmrbGfx::GRAY
    @gfx.fill_rect(x,     7, 2, 3, color)   # bars grow up from y=10
    @gfx.fill_rect(x + 3, 5, 2, 5, color)
    @gfx.fill_rect(x + 6, 3, 2, 7, color)
    unless connected
      @gfx.draw_line(x, 10, x + 8, 2, FmrbGfx::RED)
    end
  end

  # Two menus open from the bar and share everything below: the system menu
  # under the gem at the left end (DROPDOWN_ITEMS) and the power menu under
  # the power button (POWER_ITEMS, right-aligned with the button).
  # @dropdown_menu says which one is open; it keeps its value after closing,
  # nothing reads it then.
  def dropdown_items
    @dropdown_menu == :power ? POWER_ITEMS : DROPDOWN_ITEMS
  end

  def dropdown_x
    return DROPDOWN_X unless @dropdown_menu == :power
    @window_width - POWER_CELL_RIGHT + POWER_CELL_W - DROPDOWN_W
  end

  def dropdown_h
    DROPDOWN_ITEM_H * dropdown_items.size + 2
  end

  def draw_dropdown
    x = dropdown_x
    y = DROPDOWN_Y
    h = dropdown_h

    @gfx.fill_rect(x, y, DROPDOWN_W, h, DROPDOWN_BG)
    @gfx.draw_rect(x, y, DROPDOWN_W, h, 0x00)

    dropdown_items.each_with_index do |item, i|
      item_y = y + 1 + i * DROPDOWN_ITEM_H
      label = dropdown_label(item[:key])
      if i == @dropdown_hover_idx
        @gfx.fill_rect(x + 1, item_y, DROPDOWN_W - 2, DROPDOWN_ITEM_H, DROPDOWN_HIGHLIGHT)
        @gfx.draw_text(x + 6, item_y + 2, label, DROPDOWN_TEXT, DROPDOWN_HIGHLIGHT, mixed: true)
      else
        @gfx.draw_text(x + 6, item_y + 2, label, DROPDOWN_TEXT, DROPDOWN_BG, mixed: true)
      end
    end
  end

  # A menu entry's label. Only the mute entry changes with the state: it says
  # what choosing it will do.
  def dropdown_label(key)
    if key == :audio_mute
      return FmrbI18n.t(FmrbApp.audio_muted? ? :audio_unmute : :audio_mute)
    end
    if key == :ble_setup
      left = FmrbSystem.ble_settings_left
      if left > 0
        sec = left % 60
        return "#{FmrbI18n.t(:ble_setup_stop)} #{left / 60}:#{sec < 10 ? '0' : ''}#{sec}"
      end
    end
    FmrbI18n.t(key)
  end

  def dropdown_item_at(x, y)
    return -1 unless hit_dropdown?(x, y)
    idx = (y - DROPDOWN_Y - 1) / DROPDOWN_ITEM_H
    return -1 if idx < 0 || idx >= dropdown_items.size
    idx
  end

  # ---- State management ----

  # menu: :main (the system menu) or :power (the power button's).
  def open_dropdown(menu = :main)
    return if @dropdown_open
    @dropdown_open = true
    @dropdown_menu = menu
    close_launcher

    notify_overlay_state(true, dropdown_x, DROPDOWN_Y, DROPDOWN_W, dropdown_h)
    update_composite_regions
    draw_foreground
  end

  # The menu bar from the keyboard: F10 opens it with the first entry picked,
  # arrows move, Enter runs, Esc or F10 again closes. The highlight is the same
  # @dropdown_hover_idx the mouse moves, so the two ways of driving the menu
  # cannot disagree about what is selected.
  def open_dropdown_from_key(menu = :main)
    open_dropdown(menu)
    @dropdown_hover_idx = 0
    draw_foreground
  end

  # Left and Right go from one menu of the bar to the other, the way a menu
  # bar is walked on a desktop: the system menu is the left end, the power
  # menu the right end, and with only the two of them either arrow reaches
  # the other one. Not where there is no power menu: there is nowhere to go.
  def switch_dropdown_from_key
    return if POWER_ITEMS.empty?
    other = @dropdown_menu == :power ? :main : :power
    close_dropdown
    open_dropdown_from_key(other)
  end

  # Returns true when the key was spent on the menu.
  def handle_dropdown_key(scancode)
    case scancode
    when FmrbConst::KEY_UP    then dropdown_move(-1)
    when FmrbConst::KEY_DOWN  then dropdown_move(1)
    when FmrbConst::KEY_HOME  then dropdown_move_to(0)
    when FmrbConst::KEY_END   then dropdown_move_to(dropdown_items.size - 1)
    when FmrbConst::KEY_LEFT, FmrbConst::KEY_RIGHT then switch_dropdown_from_key
    when FmrbConst::KEY_ENTER
      item = dropdown_items[@dropdown_hover_idx] if @dropdown_hover_idx >= 0
      close_dropdown
      run_dropdown_item(item)
    when FmrbConst::KEY_ESC, FmrbConst::KEY_F10
      close_dropdown
    else
      return false
    end
    true
  end

  # Wraps at both ends: the menu is short, and a list that stops dead at the
  # bottom makes the last entries the awkward ones to reach.
  def dropdown_move(delta)
    n = dropdown_items.size
    return if n == 0
    idx = @dropdown_hover_idx
    idx = (delta > 0 ? -1 : 0) if idx < 0
    dropdown_move_to((idx + delta + n) % n)
  end

  # Hover moved: repaint only the two rows that changed, not the whole
  # foreground. A full draw_foreground here (clear + menu bar + every status
  # cell + all rows) cost more than the 33ms between mouse moves, so the
  # event queue backed up and the highlight froze, then jumped. The dropdown
  # is an opaque box, so repainting single rows is safe.
  def dropdown_move_to(idx)
    old = @dropdown_hover_idx
    return if idx == old
    @dropdown_hover_idx = idx
    draw_dropdown_row(old) if old >= 0
    draw_dropdown_row(idx) if idx >= 0
    @gfx.present
  end

  # One dropdown row, highlighted or not according to @dropdown_hover_idx.
  def draw_dropdown_row(i)
    items = dropdown_items
    return if i < 0 || i >= items.size
    x = dropdown_x
    item_y = DROPDOWN_Y + 1 + i * DROPDOWN_ITEM_H
    label = dropdown_label(items[i][:key])
    if i == @dropdown_hover_idx
      @gfx.fill_rect(x + 1, item_y, DROPDOWN_W - 2, DROPDOWN_ITEM_H, DROPDOWN_HIGHLIGHT)
      @gfx.draw_text(x + 6, item_y + 2, label, DROPDOWN_TEXT, DROPDOWN_HIGHLIGHT, mixed: true)
    else
      @gfx.fill_rect(x + 1, item_y, DROPDOWN_W - 2, DROPDOWN_ITEM_H, DROPDOWN_BG)
      @gfx.draw_text(x + 6, item_y + 2, label, DROPDOWN_TEXT, DROPDOWN_BG, mixed: true)
    end
  end

  def close_dropdown
    return unless @dropdown_open
    @dropdown_open = false
    @dropdown_hover_idx = -1
    unless @launcher_open
      notify_overlay_state(false, 0, 0, 0, 0)
    end
    update_composite_regions
    draw_foreground
  end

  # keyless: the overlay takes no keys (the error dialog), so a click inside it
  # must not move the keyboard to the desktop; the kernel then routes the
  # click here without changing the focus.
  # take_keys: the overlay holds the keyboard while it is up and the kernel
  # gives it back to whoever had it when the overlay goes (the error dialog,
  # so that Return closes it).
  def notify_overlay_state(active, x, y, w, h, keyless = false, take_keys = false)
    data = {
      "cmd" => "overlay_state",
      "active" => active,
      "rect_x" => x, "rect_y" => y,
      "rect_w" => w, "rect_h" => h,
      "keyless" => keyless,
      "take_keys" => take_keys
    }
    send_message(FmrbConst::PROC_ID_KERNEL, FmrbConst::MSG_TYPE_APP_CONTROL, data)
  end

  # What the compositor takes in one list (FMRB_LINK_MAX_COMPOSITE_REGIONS).
  MAX_COMPOSITE_REGIONS = 8

  # Rebuild the desktop canvas composite region list from the current UI
  # state. Called after every open_*/close_* (paired with notify_overlay_state).
  # Sends one opaque region per visible UI element (three for a rounded
  # panel, round_panel_regions); everything else on the
  # canvas is left as color-key 0x01 and skipped by the compositor.
  #
  # The fmgr right-click context menu is positioned inside the file manager
  # window (see handle_file_manager_right_click clamp), so it is implicitly
  # covered by the file_manager region and does not need its own entry.
  #
  # Constants defined in mixin modules are referenced via the explicit
  # ModuleName::CONST form because picoruby does not resolve bare mixin
  # constants from the including class (see feedback memory).
  def update_composite_regions
    return unless @composite_regions_enabled
    return unless @gfx

    # While the user is dragging a window resize handle, the preview frame
    # is drawn at arbitrary screen coordinates on the desktop canvas. Fall
    # back to full-area transparent push so the outline is visible anywhere
    # on screen; region compositing is restored on resize_preview_end.
    if @resize_preview_active
      @gfx.set_composite_regions(nil)
      return
    end

    regions = [
      { dst_x: 0, dst_y: 0, w: @window_width, h: MENU_BAR_HEIGHT, transparent: false }
    ]
    if @starting_name
      # The plate sits below the menu bar, which is outside every other
      # region: without this it is drawn on the canvas and never composited,
      # which is exactly what "the indicator never appeared" turned out to be.
      # transparent: true so the band around the plate stays the wallpaper
      # rather than a full width bar.
      regions << { dst_x: 0, dst_y: starting_plate_y, w: @window_width,
                   h: STARTING_H, transparent: true }
    end
    if @dropdown_open
      regions << { dst_x: dropdown_x, dst_y: DROPDOWN_Y, w: DROPDOWN_W, h: dropdown_h, transparent: false }
    end
    if @launcher_open
      round_panel_regions(regions, @launcher_x, @launcher_y, @lnc_w, @lnc_h)
    end
    if @file_selector_open
      round_panel_regions(regions, @fsel_x, @fsel_y,
                          FileSelectorMixin::FSEL_W, FileSelectorMixin::FSEL_H)
    end
    if @file_manager_open
      round_panel_regions(regions, @fmgr_x, @fmgr_y,
                          FileManagerMixin::FMGR_W, FileManagerMixin::FMGR_H)
    end
    if @cdlg_open
      regions << { dst_x: @cdlg_x, dst_y: @cdlg_y,
                   w: ConfirmDialogMixin::CDLG_W, h: ConfirmDialogMixin::CDLG_H, transparent: false }
    end
    if @clk_open
      round_panel_regions(regions, @clk_x, @clk_y,
                          ClockSettingMixin::CLK_W, ClockSettingMixin::CLK_H)
    end
    if @cfg_open
      round_panel_regions(regions, @cfg_x, @cfg_y, ConfigDialogMixin::CFG_W, @cfg_h)
    end
    if @str_open
      round_panel_regions(regions, @str_x, @str_y,
                          StorageDialogMixin::STR_W, StorageDialogMixin::STR_H)
    end
    if @net_open
      round_panel_regions(regions, @net_x, @net_y,
                          NetworkDialogMixin::NET_W, NetworkDialogMixin::NET_H)
    end
    if @about_open
      round_panel_regions(regions, @about_x, @about_y, AboutDialogMixin::ABOUT_W, @about_h)
    end
    if @skey_open
      round_panel_regions(regions, @skey_x, @skey_y, ShortcutsDialogMixin::SKEY_W, @skey_h)
    end
    if @error_dlg_open
      regions << { dst_x: @error_dlg_x, dst_y: @error_dlg_y,
                   w: ErrorDialogMixin::EDLG_W, h: @error_dlg_h, transparent: false }
    end
    if @tbd_open
      regions << { dst_x: @tbd_x, dst_y: @tbd_y,
                   w: TbdDialogMixin::TBD_W, h: TbdDialogMixin::TBD_H, transparent: false }
    end

    window_menu_regions(regions)
    notice_regions(regions)
    # More than the compositor takes (FMRB_LINK_MAX_COMPOSITE_REGIONS) would
    # be cut off there, and what is cut off is not shown at all: fall back
    # to the whole canvas, colour-keyed, which shows everything.
    if regions.size > MAX_COMPOSITE_REGIONS
      @gfx.set_composite_regions(nil)
      return
    end
    @gfx.set_composite_regions(regions)
  end

  # A panel the desktop draws with rounded corners (draw_panel_frame), as
  # three regions: the CORNER_R rows at the top and at the bottom compare
  # against the colour key, so the wallpaper shows outside the arcs, and
  # the middle is copied as it is. Per-pixel work on 2 * CORNER_R rows only.
  def round_panel_regions(regions, x, y, w, h)
    c = FmrbApp::CORNER_R
    regions << { dst_x: x, dst_y: y, w: w, h: c, transparent: true }
    regions << { dst_x: x, dst_y: y + c, w: w, h: h - 2 * c, transparent: false }
    regions << { dst_x: x, dst_y: y + h - c, w: w, h: c, transparent: true }
    nil
  end

  # A desktop panel (the launcher, the file selector, the file manager, the
  # settings dialogs, a notice) framed the way an app's window is
  # (fmrb-app.rb _build_frame_block): a title bar with rounded top corners
  # (none when title_h is 0), the rounded border over it, and the five pixels
  # outside each r=4 arc put back to the colour key (the corner clear block).
  #
  # A corner that lies on another open panel keeps what that panel drew
  # there: keyed, it would be copied as it is by that panel's opaque region
  # and show as a dark dot. Panels are drawn bottom first (draw_foreground),
  # so the pixel is already the lower panel's.
  def draw_panel_frame(x, y, w, h, title_h, bg, title_bg)
    c = FmrbApp::CORNER_R
    g = @gfx
    g.fill_rect(x, y, w, h, bg)
    if title_h > 0
      g.fill_round_rect(x, y, w, title_h, c, title_bg)
      g.fill_rect(x, y + c, w, title_h - c, title_bg)
    end
    g.draw_round_rect(x, y, w, h, c, FmrbConst::THEME_BORDER)
    t = FmrbApp::TRANSPARENT_COLOR
    r = x + w - 1
    b = y + h - 1
    unless point_on_other_panel?(x, y, x, y)
      g.draw_line(x,     y,     x + 2, y,     t)
      g.draw_line(x,     y + 1, x,     y + 2, t)
    end
    unless point_on_other_panel?(r, y, x, y)
      g.draw_line(r - 2, y,     r,     y,     t)
      g.draw_line(r,     y + 1, r,     y + 2, t)
    end
    unless point_on_other_panel?(x, b, x, y)
      g.draw_line(x,     b - 2, x,     b,     t)
      g.draw_line(x + 1, b,     x + 2, b,     t)
    end
    unless point_on_other_panel?(r, b, x, y)
      g.draw_line(r,     b - 2, r,     b,     t)
      g.draw_line(r - 2, b,     r - 1, b,     t)
    end
    nil
  end

  # Whether draw_panel_frame rounds the corners (the keys desktop's panels
  # are square). A scrollbar that would run down to the bottom border stops
  # above the rows of the bottom-right arc then, as the launcher's does.
  def panel_round?
    true
  end

  # Is (px, py) on an open panel other than the one at (sx, sy)? Only the
  # panels that can sit under another one are asked (the menus and the
  # dialogs the desktop draws itself); the order does not matter, since a
  # panel drawn later covers the corner anyway.
  def point_on_other_panel?(px, py, sx, sy)
    if @dropdown_open
      return true if panel_has_point?(dropdown_x, DROPDOWN_Y, DROPDOWN_W, dropdown_h,
                                      px, py, sx, sy)
    end
    if @launcher_open
      return true if panel_has_point?(@launcher_x, @launcher_y, @lnc_w, @lnc_h,
                                      px, py, sx, sy)
    end
    if @file_selector_open
      return true if panel_has_point?(@fsel_x, @fsel_y, FileSelectorMixin::FSEL_W,
                                      FileSelectorMixin::FSEL_H, px, py, sx, sy)
    end
    if @file_manager_open
      return true if panel_has_point?(@fmgr_x, @fmgr_y, FileManagerMixin::FMGR_W,
                                      FileManagerMixin::FMGR_H, px, py, sx, sy)
    end
    if @cdlg_open
      return true if panel_has_point?(@cdlg_x, @cdlg_y, ConfirmDialogMixin::CDLG_W,
                                      ConfirmDialogMixin::CDLG_H, px, py, sx, sy)
    end
    if @clk_open
      return true if panel_has_point?(@clk_x, @clk_y, ClockSettingMixin::CLK_W,
                                      ClockSettingMixin::CLK_H, px, py, sx, sy)
    end
    if @cfg_open
      return true if panel_has_point?(@cfg_x, @cfg_y, ConfigDialogMixin::CFG_W, @cfg_h,
                                      px, py, sx, sy)
    end
    if @str_open
      return true if panel_has_point?(@str_x, @str_y, StorageDialogMixin::STR_W,
                                      StorageDialogMixin::STR_H, px, py, sx, sy)
    end
    if @net_open
      return true if panel_has_point?(@net_x, @net_y, NetworkDialogMixin::NET_W,
                                      NetworkDialogMixin::NET_H, px, py, sx, sy)
    end
    if @error_dlg_open
      return true if panel_has_point?(@error_dlg_x, @error_dlg_y, ErrorDialogMixin::EDLG_W,
                                      @error_dlg_h, px, py, sx, sy)
    end
    if @about_open
      return true if panel_has_point?(@about_x, @about_y, AboutDialogMixin::ABOUT_W, @about_h,
                                      px, py, sx, sy)
    end
    if @skey_open
      return true if panel_has_point?(@skey_x, @skey_y, ShortcutsDialogMixin::SKEY_W, @skey_h,
                                      px, py, sx, sy)
    end
    if @tbd_open
      return true if panel_has_point?(@tbd_x, @tbd_y, TbdDialogMixin::TBD_W,
                                      TbdDialogMixin::TBD_H, px, py, sx, sy)
    end
    false
  end

  # The panel at (x, y, w, h) holds (px, py) and is not the one at (sx, sy).
  def panel_has_point?(x, y, w, h, px, py, sx, sy)
    return false if x == sx && y == sy
    px >= x && py >= y && px < x + w && py < y + h
  end

  # FmrbUI's bg_painter: paint the ground where a widget used to be.
  #
  # This canvas is the foreground one. What is "behind" a widget is almost
  # always nothing at all: the pixel is left as the colour key and the
  # compositor shows the wallpaper from the canvas below. Filling such a hole
  # with the window background is what put white rectangles on the wallpaper.
  #
  # The exception is a widget that goes away while its panel stays open -- a
  # scrollbar that stopped being needed, the file selector's Save field in
  # open mode, the storage dialog swapping Yes/No for Close. There the ground
  # is the panel, and the key would punch a hole through it.
  #
  # Called from FmrbUI#flush, so: no allocation, no present, integer
  # comparisons only. The static dialogs (about, shortcuts, error, tbd) are
  # not listed because none of their widgets is ever hidden while they are
  # open; add one here if that changes.
  def paint_bg_rect(gfx, x, y, w, h)
    c = FmrbApp::TRANSPARENT_COLOR
    if launcher_title_hole?(x, y, w, h)
      # The launcher's Reload button lives in its title bar and hides when the
      # launcher closes; the ground there is the title bar, not the panel.
      c = LauncherMixin::LAUNCHER_TITLE_BG
    elsif hole_inside_open_panel?(x, y, w, h)
      c = PANEL_BG
    end
    gfx.fill_rect(x, y, w, h, c)
    nil
  end

  def launcher_title_hole?(x, y, w, h)
    return false unless @launcher_open
    rect_covers?(@launcher_x, @launcher_y, @lnc_w,
                 LauncherMixin::LAUNCHER_TITLE_H, x, y, w, h)
  end

  def hole_inside_open_panel?(x, y, w, h)
    if @launcher_open
      return true if rect_covers?(@launcher_x, @launcher_y,
                                  @lnc_w,
                                  @lnc_h, x, y, w, h)
    end
    if @file_selector_open
      return true if rect_covers?(@fsel_x, @fsel_y,
                                  FileSelectorMixin::FSEL_W,
                                  FileSelectorMixin::FSEL_H, x, y, w, h)
    end
    if @file_manager_open
      return true if rect_covers?(@fmgr_x, @fmgr_y,
                                  FileManagerMixin::FMGR_W,
                                  FileManagerMixin::FMGR_H, x, y, w, h)
    end
    if @cdlg_open
      return true if rect_covers?(@cdlg_x, @cdlg_y,
                                  ConfirmDialogMixin::CDLG_W,
                                  ConfirmDialogMixin::CDLG_H, x, y, w, h)
    end
    if @clk_open
      return true if rect_covers?(@clk_x, @clk_y,
                                  ClockSettingMixin::CLK_W,
                                  ClockSettingMixin::CLK_H, x, y, w, h)
    end
    if @cfg_open
      return true if rect_covers?(@cfg_x, @cfg_y,
                                  ConfigDialogMixin::CFG_W,
                                  @cfg_h, x, y, w, h)
    end
    if @str_open
      return true if rect_covers?(@str_x, @str_y,
                                  StorageDialogMixin::STR_W,
                                  StorageDialogMixin::STR_H, x, y, w, h)
    end
    if @net_open
      return true if rect_covers?(@net_x, @net_y,
                                  NetworkDialogMixin::NET_W,
                                  NetworkDialogMixin::NET_H, x, y, w, h)
    end
    false
  end

  # Is the second rectangle wholly inside the first?
  def rect_covers?(px, py, pw, ph, x, y, w, h)
    x >= px && y >= py && x + w <= px + pw && y + h <= py + ph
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

    #draw_memory_stats
    @counter += 1
    # The PC's notices (L14): nothing on the devices (setup_notices).
    tick_notices
    # The plate that says what came of a Send to (window_menu.rb).
    tick_window_menu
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
      taskbar_changed = update_taskbar_apps
      tick_config_dialog if @cfg_open
      tick_network_dialog if @net_open
      if taskbar_changed || @net_open
        # Process set changed (taskbar layout moved) or the network dialog
        # is showing live info: repaint everything.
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

  def on_control(msg)
    if msg["cmd"] == "file_select"
      open_file_selector(msg["requester_pid"], msg["mode"] || "open", (msg["dir"] || "").to_s)
    elsif msg["cmd"] == "show_error"
      # The startup app failed. The dialog needs a desktop behind it, and
      # this is the failure direct boot exists to survive.
      end_direct_boot
      clear_starting
      err = FmrbApp.last_error
      if err
        open_error_dialog(err[:name] || "Unknown", err[:error] || "Unknown error")
      end
    elsif msg["cmd"] == "app_starting"
      # An app is being spawned. Loading and compiling its script takes
      # seconds on the device, and until now the screen said nothing about it.
      # The kernel decides who gets one (never a headless app) and clears it
      # again through "app_started"; @starting_at is only the backstop for a
      # clear that never arrives.
      @starting_name = msg["name"] || ""
      @starting_at = Machine.board_millis
      if @direct_boot
        # Same message, better name: the kernel knows what it actually
        # spawned. Redraw the notice, NOT the desktop -- drawing the desktop
        # here is the flash direct boot removes.
        draw_direct_boot
      else
        update_composite_regions
        draw_foreground if @boot_anim_state == :done
      end
    elsif msg["cmd"] == "app_started"
      if @direct_boot
        # The app has its canvas. The kernel sends this BEFORE it hands over
        # the screen and suspends us (on_app_started clears the indicator
        # first on purpose, so a fast app cannot leave the raise queued), so
        # painting the desktop here would show it one moment before the app
        # covers it. Keep waiting -- but not for another 25 s: from here the
        # app either takes the screen or never will.
        #
        # Take the notice off the canvas though. It has said what it had to
        # say, and leaving it there means it is still on the foreground layer
        # underneath the app: it was seen again for an instant when the app
        # exited, before the desktop repainted over it.
        @starting_name = nil
        @starting_at = nil
        @gfx.clear(0x01)
        @gfx.present
        @direct_boot_until = Machine.board_millis + DIRECT_BOOT_GRACE_MS
      else
        clear_starting
      end
    elsif msg["cmd"] == "apps_changed"
      # A process started or ended. The taskbar used to pick this up on its own
      # once-a-second poll, so an app's icon appeared up to a second after its
      # window did. update_taskbar_apps still gates on ps_gen, so a redundant
      # notification costs one counter read.
      #
      # The list is kept current either way, but nothing is painted until the
      # boot animation is done: it owns the foreground canvas (black, revealed
      # by the iris) and finish_boot_animation draws the real one. Painting
      # here put the menu bar and taskbar on screen before the logo appeared.
      rebuilt = update_taskbar_apps
      draw_foreground if rebuilt && @boot_anim_state == :done && !@direct_boot
    elsif msg["cmd"] == "rshell_state"
      rshell_state_changed(msg)  # the remote shell's mark (rshell_mark.rb)
    elsif msg["cmd"] == "apps_installed"
      # An app came over Asterism and was placed in /app/usr (doc/wasm_apps
      # W6): the launcher reads /app again, now when it is open, else the
      # next time it opens.
      launcher_apps_changed(msg["name"].to_s)
    elsif msg["cmd"] == "focus_changed"
      # The kernel reports every focus move (spawn, Ctrl+Tab, a click on a
      # window, an app exiting). Before this the taskbar only knew about its
      # own clicks, so the white frame around the focused icon was usually
      # missing or stuck on whatever was clicked last.
      pid = msg["pid"]
      if pid != @taskbar_focused_pid
        @taskbar_focused_pid = pid
        draw_foreground if @boot_anim_state == :done && !@direct_boot
      end
    elsif msg["cmd"] == "spawn_failed"
      # The kernel says why (it has the spawner's error code); this used to
      # blame a missing .toml whatever the cause. In the user's language.
      open_error_dialog(msg["app"] || "Unknown", spawn_failed_text(msg))
    elsif msg["cmd"] == "confirm_dialog"
      # Build callback data hash from message fields
      cb_data = {}
      msg.each do |k, v|
        next if k == "cmd" || k == "message" || k == "on_yes_cmd"
        cb_data[k] = v
      end
      open_confirm_dialog(msg["message"], msg["on_yes_cmd"], cb_data)
    elsif msg["cmd"] == "close_confirm"
      # A long press on a frameless window (doc/frameless_window/ W3b): ask
      # "Close <name>?"; Yes sends "close_confirmed" back to the kernel, which
      # gives the app its quit request. No and a click outside do nothing.
      # The answer's data is filled from the message's own values, the way
      # the confirm_dialog branch above builds it (one hash type for Spinel).
      cb_data = {}
      cb_data["close_pid"] = msg["pid"]
      cb_data["close_name"] = msg["name"]
      open_confirm_dialog(close_app_question(msg["name"].to_s), "close_confirmed",
                          cb_data)
    elsif msg["cmd"] == "window_menu"
      # A window's menu (doc/window_menu): the kernel says where and what.
      open_window_menu(msg)
    elsif msg["cmd"] == "wm_peers"
      window_menu_peers(msg)
    elsif msg["cmd"] == "wm_peer"
      window_menu_peer(msg)
    elsif msg["cmd"] == "checkpoint_result"
      # The answer to a Send to from the window menu (FmrbApp.move).
      window_menu_moved(msg)
    elsif msg["cmd"] == "do_reboot"
      Log.info("Desktop: do_reboot received, calling FmrbSystem.reboot")
      FmrbSystem.reboot
    elsif msg["cmd"] == "do_power"
      action = msg["action"].to_s
      Log.info("Desktop: do_power #{action}")
      FmrbSystem.power(action.to_sym) unless action.empty?
    elsif msg["cmd"] == "resize_preview_start" || msg["cmd"] == "resize_preview_update"
      was_active = @resize_preview_active
      @resize_preview_active = true
      @resize_preview_x = msg["x"] || 0
      @resize_preview_y = msg["y"] || 0
      @resize_preview_w = msg["w"] || 0
      @resize_preview_h = msg["h"] || 0
      # State edge only: disable region compositing once at drag start so
      # the preview outline is not clipped to the menu bar / overlay rects.
      update_composite_regions unless was_active
      draw_foreground
    elsif msg["cmd"] == "resize_preview_end"
      @resize_preview_active = false
      update_composite_regions
      draw_foreground
    end
    nil  # keep a concrete return: a branch (FmrbSystem.reboot) is noreturn, which
         # would otherwise make the if/elsif value void (Spinel)
  end

  # "Close <name>?" in the user's language, "%s" replaced by hand the way
  # fmgr_delete_question does it.
  def close_app_question(name)
    t = FmrbI18n.t(:close_app_confirm)
    at = t.index("%s")
    return "#{t} #{name}" unless at
    t[0, at] + name + t[at + 2, t.length - at - 2]
  end

  # ---- Questions answered inside the desktop (ConfirmDialogMixin) ----

  # The File Manager's delete asks on the confirm dialog (L7c).
  def fmgr_ask_delete(message)
    open_local_confirm_dialog(message, :fmgr_delete)
    nil
  end

  def confirm_local_yes(action)
    fmgr_delete_confirmed if action == :fmgr_delete
    launcher_delete_confirmed if action == :lnc_delete
    nil
  end

  def confirm_local_no(action)
    fmgr_delete_cancelled if action == :fmgr_delete
    launcher_delete_cancelled if action == :lnc_delete
    nil
  end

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
      if @file_manager_open && hit_file_manager?(ev[:x], ev[:y])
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
      if button == 3 && @file_manager_open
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
      # F5 reloads, Esc closes. See handle_launcher_key in launcher.rb.
      if @launcher_open
        return if handle_launcher_key(keycode, character, scancode)
      end

      # File selector: arrows and Enter first. In save mode whatever is left
      # goes into the name field, which FmrbUI owns -- the widget takes the
      # key only because the dialog gave it the focus when it opened.
      if @file_selector_open
        return if handle_file_selector_key(scancode)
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

    # TBD dialog — any click closes it
    if @tbd_open
      close_tbd_dialog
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

  def hit_dropdown?(x, y)
    mx = dropdown_x
    x >= mx && x < mx + DROPDOWN_W &&
      y >= DROPDOWN_Y && y < DROPDOWN_Y + dropdown_h
  end

  def handle_dropdown_click(x, y)
    items = dropdown_items
    item_idx = (y - DROPDOWN_Y - 1) / DROPDOWN_ITEM_H
    return if item_idx < 0 || item_idx >= items.size
    item = items[item_idx]
    close_dropdown
    run_dropdown_item(item)
  end

  # What a menu entry does, whether it was clicked or chosen with the keyboard,
  # in either menu of the bar. The item is taken before the menu closes.
  def run_dropdown_item(item)
    return unless item

    case item[:key]
    when :launcher
      open_launcher
    when :editor
      # Windowed: F11 (or the menu bar's Full) takes it fullscreen from there.
      spawn_app("default/editor")
    when :file_manager
      open_file_manager
    when :log_viewer
      spawn_app("default/logviewer")
    when :monitor
      spawn_app("default/monitor")
    when :set_clock
      open_clock_setting
    when :about
      open_about_dialog
    when :shortcuts
      open_shortcuts_dialog
    when :config
      open_config_dialog
    when :storage
      open_storage_dialog
    when :network
      open_network_dialog
    when :bluetooth
      FmrbSystem.linux_settings("bluetooth")
    when :display_look
      FmrbSystem.linux_settings("display")
    when :audio_mute
      toggle_audio_mute
    when :ble_start
      Log.info("Desktop: manual BLE start requested")
      FmrbSystem.ble_start
    when :ble_setup
      toggle_ble_setup
    when :reset
      open_confirm_dialog(FmrbI18n.t(:reboot_confirm), "reboot", {})
    when :power_lock
      # Nothing to lose, so no question: the lock program takes the screen.
      Log.info("Desktop: lock the screen")
      FmrbSystem.power(:lock)
    when :power_exit, :power_logout, :power_off, :power_restart, :power_suspend
      # Confirmed, then the kernel hands it back as do_power (forward_power).
      open_confirm_dialog(FmrbI18n.t(:"#{item[:key]}_confirm"), "power",
                          { "action" => item[:power].to_s })
    else
      spawn_app(item[:app]) if item[:app]
    end
  end

  # The desktop's size changed (a screen mode switch, the browser build's
  # size): the launcher is sized from the screen, so it is worked out again,
  # and an open one is shut rather than left drawn at the old size.
  def on_resize(new_width, new_height)
    close_launcher if @launcher_open
    launcher_layout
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
