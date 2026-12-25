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
  PATH_ROW_H = 13

  def draw_path_row(x, y, w, dir)
    @gfx.draw_text_mixed(x + 6, y + 2, fit_path(dir, w - 12), FmrbConst::THEME_TEXT,
                         FmrbConst::THEME_WINDOW_BG)
    line_y = y + DesktopCommonMixin::PATH_ROW_H - 1
    @gfx.draw_line(x + 1, line_y, x + w - 2, line_y, FmrbConst::THEME_BORDER)
    nil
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
