# What both desktops share beyond the panels (doc/linux_native, L4): the
# mouse desktop (system_desktop.app.rb) and the keyboard-only one
# (system_desktop_keys.app.rb) include this.
#
#   builtin_app_catalog  the built-in apps a desktop offers, with what they
#                        declare about screens and the pointer
#   spawn_app            ask the kernel to start an app (and hand it a file)
#   read_conf_string     one top-level string of system_conf
#   click_ms             the clock double-clicks are measured on
#   draw_path_row        the folder the File Manager or the file dialog is in
#   draw_places          the column of places at their left, with place_at (the
#                        row under a click) and place_path (where it goes)
#   fit_name, fit_path   a name or a path cut to a width in pixels

module DesktopCommonMixin
  # Two clicks on the same item less than this many milliseconds apart are a
  # double-click: the desktop icons, the launcher, the file manager and the
  # file selector all use it (click_ms), so a double-tap is equally
  # forgiving everywhere. Before, they counted desktop ticks (500 ms each),
  # which took two clicks up to 2.5 s apart as one double-click.
  DOUBLE_CLICK_MS = 500

  # Milliseconds since boot, for DOUBLE_CLICK_MS.
  def click_ms
    Machine.uptime_us / 1000
  end

  # The row under the title of the File Manager and of the file dialog: the
  # folder it is showing, and a line below it. x, y, w: the panel's row.
  # taken: what a button at its right end takes of the path's width.
  PATH_ROW_H = 13

  def draw_path_row(x, y, w, dir, taken = 0)
    @gfx.draw_text_mixed(x + 6, y + 2, fit_path(dir, w - 12 - taken), FmrbConst::THEME_TEXT,
                         FmrbConst::THEME_WINDOW_BG)
    line_y = y + DesktopCommonMixin::PATH_ROW_H - 1
    @gfx.draw_line(x + 1, line_y, x + w - 2, line_y, FmrbConst::THEME_BORDER)
    nil
  end

  # ---- The column of places (doc/file_selector) ----
  #
  # At the left of the list in the File Manager and in the file dialog, under
  # the path row: Up, Home, Apps, Temp, Root, and the SD card's when there is
  # one (has_sd; the last, so that no gap is left without it). Nothing is kept
  # here: both panels can be open at once, and each passes what is its own.
  # x, y: the panel's left edge and the first line under its path row.

  # Up to the line between the column and the list. The list's part of the
  # panel begins at that line, as the panel does at its left border.
  PLACES_W = 32
  PLACE_H = 16
  PLACE_UP = 0

  def place_count(has_sd)
    has_sd ? 6 : 5
  end

  def place_label(i)
    case i
    when 0 then FmrbI18n.t(:place_up)
    when 1 then FmrbI18n.t(:place_home)
    when 2 then FmrbI18n.t(:place_apps)
    when 3 then FmrbI18n.t(:place_temp)
    when 4 then FmrbI18n.t(:place_root)
    else "SD"
    end
  end

  # Where a place goes. Up has no folder of its own (parent_dir).
  def place_path(i)
    case i
    when 1 then "/home"
    when 2 then "/app"
    when 3 then "/tmp"
    when 5 then "/mnt/sd"
    else "/"
    end
  end

  # The place dir is in: the deepest of them, so Root only when no other is.
  def place_of(dir, has_sd)
    i = place_count(has_sd) - 1
    while i > 0
      return i if i != 4 && (dir == place_path(i) || dir.start_with?("#{place_path(i)}/"))
      i -= 1
    end
    4
  end

  # The place under (px, py), or -1.
  def place_at(px, py, x, y, has_sd)
    return -1 if px <= x || px >= x + DesktopCommonMixin::PLACES_W || py <= y
    i = (py - y - 1) / DesktopCommonMixin::PLACE_H
    i < place_count(has_sd) ? i : -1
  end

  # h: down to where the line beside the list ends. mark: the place the
  # keyboard is on, or -1.
  def draw_places(x, y, h, dir, has_sd, mark)
    now = place_of(dir, has_sd)
    row_h = DesktopCommonMixin::PLACE_H
    n = place_count(has_sd)
    i = 0
    while i < n
      row_y = y + 1 + i * row_h
      fg = FmrbConst::THEME_TEXT
      bg = FmrbConst::THEME_WINDOW_BG
      if i == now
        fg = FmrbConst::THEME_TEXT_LIGHT
        bg = FmrbConst::THEME_HIGHLIGHT
        @gfx.fill_rect(x + 2, row_y, 29, row_h, bg)
      end
      @gfx.draw_text_mixed(x + 5, row_y + 4, place_label(i), fg, bg)
      @gfx.draw_rect(x + 1, row_y, 31, row_h, FmrbGfx::RED) if i == mark
      i += 1
    end
    line_x = x + DesktopCommonMixin::PLACES_W
    @gfx.draw_line(line_x, y, line_x, y + h - 1, soft_line_color)
    nil
  end

  # A line inside a panel, fainter than its frame: half way from the border's
  # colour to the panel's ground, channel by channel (RGB332).
  def soft_line_color
    a = FmrbConst::THEME_BORDER
    b = FmrbConst::THEME_WINDOW_BG
    r = ((a >> 5) + (b >> 5)) / 2
    g = (((a >> 2) & 7) + ((b >> 2) & 7)) / 2
    c = (r << 5) | (g << 2) | (((a & 3) + (b & 3)) / 2)
    c == 1 ? 0 : c  # 0x01 is the transparent colour
  end

  # Whether path is a folder that can be opened.
  def dir_listable?(path)
    return false unless path.start_with?("/")
    d = Dir.open(path)
    d.close
    true
  rescue
    false
  end

  # The folder dir is in. join comes out empty at the first level ("/app" ->
  # ["", "app"] -> [""]), and "" is not a path.
  def parent_dir(dir)
    parts = dir.split("/")
    parts.pop
    up = parts.join("/")
    up.empty? ? "/" : up
  end

  # name in at most px pixels: one that is too long loses its middle, so its
  # extension stays.
  def fit_name(name, px)
    s = name.to_s
    # No glyph takes more than 6 pixels a byte, so most names need no measuring.
    return s if s.bytesize * 6 <= px || FmrbI18n.text_width(s) <= px
    room = px - 18  # "..."
    return "" if room <= 0
    tail = fit_tail(s, room / 2)
    head = FmrbI18n.truncate_to(s, room - FmrbI18n.text_width(tail), "")
    "#{head}...#{tail}"
  end

  # A question about a file ("Delete <name>?") in the user's language, the
  # name cut to what the desktop's question has room for (question_px): the
  # question itself is always whole.
  # "%s" is replaced by hand: the slicing works the same on both engines.
  def question_with_name(key, name)
    t = FmrbI18n.t(key)
    at = t.index("%s")
    return t unless at
    head = t[0, at]
    tail = t[at + 2, t.length - at - 2]
    head + fit_name(name, question_px - FmrbI18n.text_width(head) - FmrbI18n.text_width(tail)) + tail
  end

  # path in at most px pixels: one that is too long loses its head, so the
  # folder it names stays.
  def fit_path(path, px)
    s = path.to_s
    return s if s.bytesize * 6 <= px || FmrbI18n.text_width(s) <= px
    "...#{fit_tail(s, px - 18)}"
  end

  # The end of s, as much of it as px pixels take.
  def fit_tail(s, px)
    n = s.bytesize
    i = n
    w = 0
    while i > 0
      j = i - 1
      while j > 0 && s.getbyte(j) >= 0x80 && s.getbyte(j) < 0xC0
        j -= 1
      end
      cw = FmrbI18n.text_width(s.byteslice(j, i - j).to_s)
      break if w + cw > px
      w += cw
      i = j
    end
    s.byteslice(i, n - i).to_s
  end

  # The built-ins' declarations live here, beside their names and icons:
  # a desktop is what offers them to the user, and nothing else reads these.
  # The same two keys an app's .app.toml carries:
  #   screens        the screen forms the app draws on ("426x240", "640x360",
  #                  "320x170")
  #   needs_pointer  whether it cannot be used without a mouse or touch
  # An entry without them is offered by the mouse desktop only. Labels are
  # resolved through FmrbI18n when this is called, so they follow the
  # language in system_conf.
  def builtin_app_catalog
    [
      { label: FmrbI18n.t(:shell), app: "default/shell",
        icon_file: "usr/share/icon/shell.icon",
        screens: ["426x240", "640x360", "320x170"], needs_pointer: false },
      { label: FmrbI18n.t(:editor), app: "default/editor",
        icon_file: "usr/share/icon/editor.icon",
        screens: ["426x240", "640x360", "320x170"], needs_pointer: false },
      # The store is built in like the other two: it installs apps, so it must
      # not be one of the things it can uninstall. Its .app.toml is gone, so
      # this list is the only place its name and icon now live.
      { label: FmrbI18n.t(:app_store), app: "default/appstore",
        icon_file: "usr/share/icon/appstore.icon",
        screens: nil, needs_pointer: nil },
    ]
  end

  # +open_path+ asks the kernel to hand that file to the new app as soon as it
  # has a queue, as a file_selected control message. The kernel does the
  # waiting (its spawn handler defers the send until the app can receive it),
  # which is why nothing here counts ticks any more. +open_line+ (from 1) is
  # the line the editor puts the cursor on.
  def spawn_app(app_name, open_path = nil, open_line = 0)
    Log.info("Requesting spawn: #{app_name}#{open_path ? " with #{open_path}" : ""}")
    data = { "cmd" => "spawn", "app_name" => app_name }
    data["open_path"] = open_path if open_path
    data["open_line"] = open_line if open_line > 0
    success = send_message(FmrbConst::PROC_ID_KERNEL, FmrbConst::MSG_TYPE_APP_CONTROL, data)
    if success
      Log.info("Spawn request sent successfully")
    else
      Log.error("Failed to send spawn request")
    end
  end

  # One top-level `key = "value"` out of system_conf. No Regexp on this
  # machine, so this walks the lines, the way the launcher reads a .app.toml.
  def read_conf_string(key)
    text = File.open("/etc/system_conf.toml", "r") { |f| f.read }
    return nil unless text
    lines = text.split("\n")
    i = 0
    while i < lines.size
      line = lines[i].strip
      i += 1
      next if line.empty?
      next if line.start_with?("#")
      # A section header means the top-level keys are behind us.
      break if line.start_with?("[")
      eq = line.index("=")
      next unless eq
      next unless line[0, eq].strip == key
      v = line[eq + 1, line.length - eq - 1].strip
      # Trim a trailing comment before the quotes are taken off.
      hash = v.index("#")
      v = v[0, hash].strip if hash && hash > 0
      len = v.length
      v = v[1, len - 2] if len >= 2 && v[0] == "\"" && v[len - 1] == "\""
      return v
    end
    nil
  rescue => e
    Log.warn("could not read #{key} from system_conf: #{e.message}")
    nil
  end
end
