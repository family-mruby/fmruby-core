# Network info dialog for SystemDesktopApp (Modern / ESP32-P4 and Linux).
#
# Read-only status view of the network: connection state, associated
# access point (SSID, Modern only), acquired IPv4 address, and the mDNS
# hostname used for the on-device web console (http://<hostname>.local/).
#
# The data comes from FmrbApp.wifi_info: WiFi STA state on Modern, host
# network state on the Linux dev build, nil on Retro (icon hidden, and the
# "Network" menu entry is only wired in on Modern via
# FmrbConst::CHIP_MODEL == "ESP32-P4"); net_refresh still guards against a
# nil result defensively.
#
# While open, on_update re-reads wifi_info every ~1s so the IP appears as
# soon as DHCP completes without the user reopening the dialog.
#
# Where Family mruby can choose the network (FmrbSystem.wifi_networks is not
# ""), a third button opens the Wi-Fi page (the networks in reach,
# connecting, disconnecting): on the PC (L14) the settings window's, on a
# device with Wi-Fi the built-in default/wifi window, the same page
# (doc/wifi_settings). The simulation and the browser have no such button.
# The device's Wi-Fi window is one: pressed again while it is open, the
# button brings that window to the front instead of opening a second.
#
# Where the C6 beside a P4 can be updated from a file on this board, the dialog
# is a row taller, with a button for it (c6_update.rb).
#
# In the browser build a third line says whether the router checks this
# page's name (asterism-console's door connected it with its user's
# certificate, doc/asterism_file_transfer/report/t8.md): the page writes the
# node ID to DOOR_FILE while that holds (web/main.js), the file the transfer
# app reads too. Re-read with the rest every ~1s while the dialog is open.

module NetworkDialogMixin
  NET_W       = 240
  NET_H       = 104
  NET_TITLE_H = 14
  NET_BG      = FmrbConst::THEME_WINDOW_BG
  NET_TEXT    = FmrbConst::THEME_TEXT
  NET_HEADER  = FmrbConst::THEME_MENU_BG
  NET_BTN     = FmrbConst::THEME_BUTTON
  NET_OK      = 0x1C  # green-ish: connected
  NET_WARN    = 0xE0  # red-ish: not connected
  NET_DOOR_FILE = "/tmp/.asterism_door"
  NET_WIFI_APP  = "default/wifi"
  NET_WIFI_NAME = "Wi-Fi"   # its name in the process list (fmrb_app_spawner.c)

  # ---- Lifecycle ----

  def open_network_dialog
    @net_open = true
    @net_info = nil
    @net_door = ""
    @net_h = NET_H + c6_update_net_h
    show_network_widgets(true)
    @net_x = (@window_width - NET_W) / 2
    @net_y = (@window_height - @net_h) / 2
    menu_h = self.class::MENU_BAR_HEIGHT
    @net_y = menu_h + 2 if @net_y < menu_h + 2
    net_refresh
    close_launcher
    close_dropdown
    notify_overlay_state(true, @net_x, @net_y, NET_W, @net_h)
    update_composite_regions
    draw_foreground
  end

  def close_network_dialog
    return unless @net_open
    @net_open = false
    show_network_widgets(false)
    @ui.flush
    notify_overlay_after_dialog
    update_composite_regions
    draw_foreground
  end

  def hit_network_dialog?(x, y)
    @net_open &&
      x >= @net_x && x < @net_x + NET_W &&
      y >= @net_y && y < @net_y + @net_h
  end

  def net_refresh
    @net_door = net_read_door if self.class::ON_WEB
    @net_info = FmrbApp.wifi_info
  rescue => e
    Log.error("Network: wifi_info failed: #{e.message}")
    @net_info = nil
  end

  # The node the router checks for this page, or "" (web/main.js writes it).
  def net_read_door
    return "" unless File.exist?(NET_DOOR_FILE)
    f = File.open(NET_DOOR_FILE, "r")
    text = f.read.to_s
    f.close
    text.strip
  rescue
    ""
  end

  # ---- Drawing ----

  def draw_network_dialog
    return unless @net_open
    x = @net_x
    y = @net_y
    draw_panel_frame(x, y, NET_W, @net_h, NET_TITLE_H, NET_BG, NET_HEADER)
    @gfx.draw_text(x + 4, y + 3, FmrbI18n.t(:network), FmrbConst::THEME_TEXT_LIGHT, NET_HEADER, mixed: true)

    body_y = y + NET_TITLE_H + 6
    if self.class::ON_WEB
      # The page has no network of its own to report -- the loopback address
      # the host port hands back would only invite a pointless Refresh. The
      # entry stays because this is where the browser's own connections
      # (HTTP, WebSocket) will be described when they arrive.
      @gfx.draw_text(x + 8, body_y, FmrbI18n.t(:net_browser), NET_TEXT, NET_BG, mixed: true)
      @gfx.draw_text(x + 8, body_y + 14, FmrbI18n.t(:net_browser2), NET_TEXT, NET_BG, mixed: true)
      door = @net_door
      if door != ""
        label = FmrbI18n.t(:net_door_ok)
        sw = FmrbI18n.text_width(label) + 10
        @gfx.fill_rect(x + 8, body_y + 31, sw, 12, NET_OK)
        @gfx.draw_text(x + 13, body_y + 33, label, FmrbGfx::BLACK, NET_OK, mixed: true)
        @gfx.draw_text(x + 8 + sw + 6, body_y + 33, FmrbI18n.truncate_to(door, NET_W - sw - 30), NET_TEXT, NET_BG,
                       mixed: true)
      else
        @gfx.draw_text(x + 8, body_y + 33, FmrbI18n.t(:net_door_none), NET_TEXT, NET_BG, mixed: true)
      end
    elsif @net_info.nil?
      @gfx.draw_text(x + 8, body_y, FmrbI18n.t(:wifi_unavailable), NET_TEXT, NET_BG, mixed: true)
    else
      connected = @net_info[:connected]
      status = connected ? FmrbI18n.t(:connected) : FmrbI18n.t(:disconnected)
      status_bg = connected ? NET_OK : NET_WARN
      # Status pill so the connected/disconnected state reads at a glance.
      sw = FmrbI18n.text_width(status) + 10
      @gfx.fill_rect(x + 8, body_y - 1, sw, 12, status_bg)
      # Black on the green pill: white vanished into the light green.
      @gfx.draw_text(x + 13, body_y + 1, status, FmrbGfx::BLACK, status_bg, mixed: true)
      c6 = c6_label
      if c6 != ""
        c6 = FmrbI18n.truncate_to(c6, NET_W - sw - 24)
        @gfx.draw_text(x + 16 + sw, body_y + 1, c6, NET_TEXT, NET_BG, mixed: true)
      end

      ssid = @net_info[:ssid]
      ssid = "-" if ssid.nil? || ssid.empty?
      # The signal, where the OS tells it (the native program, L6).
      signal = @net_info[:signal]
      ssid = "#{ssid} (#{signal}%)" if signal
      ip = @net_info[:ip] || "-"
      host = @net_info[:hostname]

      row_y = body_y + 16
      net_draw_row(x, row_y,      FmrbI18n.t(:access_point), ssid)
      net_draw_row(x, row_y + 14, FmrbI18n.t(:ip_address),   ip)
      if host && !host.empty?
        net_draw_row(x, row_y + 28, FmrbI18n.t(:hostname_label), "#{host}.local")
      end
    end

    c6_update_draw_net_row(x, y + NET_H - 24)
    net_draw_buttons
  end

  def net_draw_row(x, y, label, value)
    @gfx.draw_text(x + 8, y, "#{label}:", NET_TEXT, NET_BG, mixed: true)
    value = FmrbI18n.truncate_to(value, NET_W - 70)
    @gfx.draw_text(x + 62, y, value, NET_TEXT, NET_BG, mixed: true)
  end

  NET_BTN_H = 16

  def build_network_widgets
    lr = FmrbI18n.t(:refresh)
    lc = FmrbI18n.t(:close)
    @ui.button(:net_refresh, 0, 0, FmrbI18n.text_width(lr) + 12, NET_BTN_H, lr)
    @ui.button(:net_close, 0, 0, FmrbI18n.text_width(lc) + 12, NET_BTN_H, lc)
    @net_settings_ok = FmrbSystem.wifi_networks != ""
    if @net_settings_ok
      lw = FmrbI18n.t(:wifi_settings)
      @ui.button(:net_wifi, 0, 0, FmrbI18n.text_width(lw) + 12, NET_BTN_H, lw)
    end
    c6_update_build_widgets
    show_network_widgets(false)
    nil
  end

  def show_network_widgets(on)
    @ui.set_visible(:net_refresh, on && !self.class::ON_WEB)
    @ui.set_visible(:net_close, on)
    @ui.set_visible(:net_wifi, on) if @net_settings_ok
    c6_update_show_widgets(on)
    nil
  end

  def net_draw_buttons
    btn_y = @net_y + @net_h - 22
    rw = @ui.find(:net_refresh).w
    cw = @ui.find(:net_close).w
    ww = @net_settings_ok ? @ui.find(:net_wifi).w + 8 : 0
    bx = @net_x + (NET_W - (rw + 8 + ww + cw)) / 2
    @ui.move(:net_refresh, bx, btn_y, rw, NET_BTN_H)
    @ui.move(:net_wifi, bx + rw + 8, btn_y, ww - 8, NET_BTN_H) if @net_settings_ok
    @ui.move(:net_close, bx + rw + 8 + ww, btn_y, cw, NET_BTN_H)
    @ui.invalidate_all
  end

  # ---- Interaction ----

  def handle_network_dialog_widget(id)
    case id
    when :net_refresh
      net_refresh
      draw_foreground
    when :net_close then close_network_dialog
    when :net_c6
      close_network_dialog
      c6_update_ask
    when :net_wifi
      close_network_dialog
      return nil if c6_refuses?
      # FmrbSystem.linux_settings exists on the PC only (a device must not have
      # it: the checkpoint tests name it as missing there).
      if FmrbConst::PLATFORM == "esp32"
        net_open_wifi_window
      else
        FmrbSystem.linux_settings("wifi")
      end
    end
    nil
  end

  # The Wi-Fi window to the front if it is open, else open it.
  def net_open_wifi_window
    pid = net_wifi_window_pid
    if pid >= 0
      Log.info("Network: Wi-Fi window already open (pid=#{pid}), bringing it to the front")
      @taskbar_focused_pid = pid
      send_message(FmrbConst::PROC_ID_KERNEL, FmrbConst::MSG_TYPE_APP_CONTROL,
                   { "cmd" => "focus_app", "pid" => pid })
    else
      spawn_app(NET_WIFI_APP)
    end
    nil
  end

  # The pid of the open Wi-Fi window, -1 when there is none (starting,
  # running or suspended count, as in the taskbar).
  def net_wifi_window_pid
    procs = FmrbApp.ps
    i = 0
    while i < procs.size
      pr = procs[i]
      st = pr[:state]
      if st >= 1 && st <= 3 && pr[:name] == NET_WIFI_NAME
        return pr[:id]
      end
      i += 1
    end
    -1
  end

  # Periodic tick from on_update: refresh so a late DHCP lease shows up while
  # the dialog stays open. The caller repaints after this returns.
  def tick_network_dialog
    return unless @net_open
    net_refresh
  end
end
