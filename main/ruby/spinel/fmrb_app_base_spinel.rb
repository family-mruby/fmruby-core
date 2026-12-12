# Spinel base layer for application VMs (system_desktop and, later, other
# Spinel apps).
#
# The mruby app framework gets FmrbApp / FmrbGfx / GfxBlock / Log / Machine from
# C extensions and mrblib (picoruby-fmrb-app). A Spinel-compiled app has no such
# layer, so this file re-implements the pieces the app framework needs, on top of
# the FmrbSpxApp / FmrbSpxGfx FFI shims (fmrb_app_ffi.rb / main/app/fmrb_spx_*.c).
# The dual-build seam is confined here; system_desktop.app.rb and its mixins sit
# on top unchanged.
#
# Spliced before this file in the combined build (T4-3):
#   fmrb_ffi.rb (FmrbSpx: reused for Log / board_millis),
#   fmrb_app_ffi.rb (FmrbSpxApp / FmrbSpxGfx),
#   fmrb_const_generated.rb (FmrbConst), msgpack_pure.rb (MessagePack)
#
# All the language features used here (keyword args, block.call with kwargs,
# Enumerable#partition, Math.sqrt, splat def, String#bytes, setbyte, ::Const)
# were verified against the Spinel compiler before authoring.

# Log is on the app boundary (sig/fmrb_misc.rbs): the *_raw functions write
# one line tagged with the app's name; debug / info / warn / error are their
# wrappers, as in mruby.
module Log
  # Return nil (not the FFI's status): a method whose tail is a Log call is
  # used as a value now and then (e.g. a rescue arm feeding an expression).
  def self.debug_raw(msg); FmrbBoundary.fmrb_bnd_log_debug_raw(msg, msg.bytesize); nil; end
  def self.info_raw(msg);  FmrbBoundary.fmrb_bnd_log_info_raw(msg, msg.bytesize); nil; end
  def self.warn_raw(msg);  FmrbBoundary.fmrb_bnd_log_warn_raw(msg, msg.bytesize); nil; end
  def self.error_raw(msg); FmrbBoundary.fmrb_bnd_log_error_raw(msg, msg.bytesize); nil; end
  def self.debug(msg); FmrbBoundary.fmrb_bnd_log_debug_raw(msg, msg.bytesize); nil; end
  def self.info(msg);  FmrbBoundary.fmrb_bnd_log_info_raw(msg, msg.bytesize); nil; end
  def self.warn(msg);  FmrbBoundary.fmrb_bnd_log_warn_raw(msg, msg.bytesize); nil; end
  def self.error(msg); FmrbBoundary.fmrb_bnd_log_error_raw(msg, msg.bytesize); nil; end
end

module Machine
  def self.board_millis
    FmrbSpx.fmrb_spx_board_millis
  end

  # Microseconds from the same monotonic clock. Named to match the picoruby
  # machine gem so app code (the editor's edit_lat instrumentation) reads the
  # same on both engines.
  def self.uptime_us
    FmrbSpx.fmrb_spx_board_micros
  end

  # Coarse busy wait against board_millis (used by the desktop boot animation
  # for frame pacing). Each Spinel app is its own preemptive FreeRTOS task, so
  # this only spins the app's own task; a vTaskDelay FFI would be lighter and is
  # a future improvement (see phase4 report).
  def self.delay_ms(ms)
    target = board_millis + ms
    while board_millis < target
      # spin
    end
    nil
  end
end

# Minimal FmrbKernel for the Spinel app VM. In the mruby build FmrbKernel is the
# kernel's global C-extension class (available to every VM); a Spinel app program
# has no such class, so provide the subset apps call. system_desktop only calls
# boot_complete! (status LED: fast-blink -> heartbeat).
module FmrbKernel
  def self.boot_complete!
    FmrbSpxApp.fmrb_spx_app_boot_complete
    nil
  end
end

# Little-endian readers/writers and NUL-padded name fields over byte Strings.
# NOTE: never define a helper named `name` here -- Spinel resolves e.g.
# `SpxBytes.name` to the built-in Module#name, silently corrupting parsing
# (Phase 2 GUI bug). Use distinct verbs (read_name).
module SpxBytes
  def self.u16(s, off)
    s.getbyte(off) | (s.getbyte(off + 1) << 8)
  end

  def self.u32(s, off)
    s.getbyte(off) | (s.getbyte(off + 1) << 8) |
      (s.getbyte(off + 2) << 16) | (s.getbyte(off + 3) << 24)
  end

  def self.i16(s, off)
    v = u16(s, off)
    v >= 0x8000 ? v - 0x10000 : v
  end

  def self.i32(s, off)
    v = u32(s, off)
    v >= 0x80000000 ? v - 0x100000000 : v
  end

  # Copy `len` bytes from offset into a fresh String (Spinel has no sp_str_chr,
  # so build with setbyte rather than Integer#chr).
  def self.slice(s, off, len)
    out = "\x00" * len
    i = 0
    while i < len
      out.setbyte(i, s.getbyte(off + i))
      i += 1
    end
    out
  end

  # NUL-padded fixed-width field -> String (stops at first NUL).
  def self.read_name(s, off, width)
    len = 0
    while len < width && s.getbyte(off + len) != 0
      len += 1
    end
    slice(s, off, len)
  end

  def self.set_u16(s, off, v)
    s.setbyte(off, v & 0xFF)
    s.setbyte(off + 1, (v >> 8) & 0xFF)
  end

  def self.set_i16(s, off, v)
    set_u16(s, off, v & 0xFFFF)
  end
end

# Graphics API: FFI reimplementation of gfx.c (C methods) + fmrb-gfx.rb (Ruby
# wrapper). The canvas id is a plain instance variable (no boxed mrb_gfx_data).
# GC.start is a Spinel built-in (a full collection). GC.step is the mruby
# incremental collector's single step; Spinel's collector has no such phase,
# so the desktop's time-boxed stepping loop is a no-op here, the same call the
# mruby build makes and nothing more.
class GC
  def self.step; nil; end
end

# Asked at call time rather than frozen into the generated constants: on the
# Modern board the Bluetooth address belongs to a separate radio chip and is
# known only once the BLE host has synced. "-" until then, and on Linux.
module FmrbConst
  def self.bt_mac
    FmrbSpxApp.fmrb_spx_app_bt_mac
  end
end

# Per-app colour overrides: /home/colors.toml.
#
# [theme] in system_conf.toml sets the look of the whole machine, and every
# app takes its defaults from there. This is the one place a user can
# disagree with it for a single app -- without a rebuild, and without the
# reboot the system theme needs. A missing file, a missing section and a
# missing key all mean "use the theme", so the file only ever holds what
# somebody deliberately changed, and deleting a line is how you go back.
#
#   [editor]
#   bg = "midnightblue"   # a colour name, or
#   text = 0xFC           # RGB332, as in system_conf.toml
#   [shell]
#   bg = black
#
# It lives in /home because it is the user's: on the browser build that is
# also the only directory that survives a reload, and it travels in the
# exported tar with everything else they made.
#
# Read once, where an app resolves its colour constants. The parser is the
# same small toml subset SvcConf.parse handles, for the same reason: there is
# no Ruby binding for the C toml reader and this is twenty lines. Base-16
# String#to_i and String#downcase are avoided on purpose -- the digits are
# looked up by hand so this file compiles under Spinel as well as mruby.
module FmrbColors
  PATH = "/home/colors.toml"
  HEX = "0123456789abcdefABCDEF"

  # ---- colour names -------------------------------------------------------
  #
  # The names are the web's, which is the one palette vocabulary most people
  # already have, mapped onto the 256 colours this machine can show. Doing
  # that collapses some of them (a 3-3-2 bit grid cannot tell ivory from
  # snow), so the list is in two parts: PALETTE is one name per distinct
  # colour -- what a picker offers -- and ALIAS holds the other spellings
  # that land on a colour already in it, so a name somebody knows is
  # understood even when it is not the one offered back.
  #
  # Two string literals rather than a hash of 101 entries: about a kilobyte,
  # no objects, and the only lookups happen when a colours file is read or a
  # picker is open. Nothing here is on a drawing path.
  PALETTE_NAMES =
    " black white red lime blue yellow cyan magenta silver gray maroon " \
    "olive green purple teal navy orange gold pink hotpink deeppink " \
    "crimson firebrick tomato salmon orangered darkorange khaki tan peru " \
    "chocolate saddlebrown sienna darkkhaki yellowgreen olivedrab " \
    "greenyellow chartreuse springgreen limegreen forestgreen darkgreen " \
    "seagreen mediumseagreen lightgreen darkseagreen aquamarine turquoise " \
    "darkturquoise lightseagreen lightcyan paleturquoise powderblue " \
    "skyblue deepskyblue dodgerblue cornflowerblue steelblue royalblue " \
    "midnightblue slateblue mediumpurple blueviolet darkorchid " \
    "mediumorchid orchid violet plum thistle lavender indigo " \
    "mediumvioletred palevioletred mistyrose lightgray dimgray " \
    "lightslategray darkslategray "
  PALETTE_VALUES = "\x00\xFF\xE0\x1C\x03\xFC\x1F\xE3\xB6\x92\x80\x90\x10\x82\x12\x02\xF4\xF8\xF6\xEE\xE6\xC5\xA4\xED\xF1\xE8\xF0\xFA\xD6\xD1\xCC\x88\x89\xB5\x99\x70\xBD\x7C\x1D\x39\x30\x0C\x31\x55\x9E\x96\x7E\x5A\x1A\x36\xDF\xBF\xBB\x9B\x17\x33\x73\x52\x4F\x25\x6A\x8F\x87\x86\xAA\xCF\xF3\xD3\xD7\xDB\x42\xA6\xCE\xFB\xDA\x6D\x72\x29"

  ALIAS_NAMES =
    " darkred coral lightyellow ivory beige wheat brown lawngreen " \
    "palegreen darkcyan mediumblue darkblue darkviolet darkmagenta " \
    "lightpink darkgray slategray gainsboro whitesmoke snow azure " \
    "honeydew linen "
  ALIAS_VALUES = "\x80\xED\xFF\xFF\xFF\xFA\xA4\x7C\x9E\x12\x02\x02\x82\x82\xF6\xB6\x72\xDB\xFF\xFF\xFF\xFF\xFF"
  # 0..255 for a name, nil when it is not one of ours. The names strings
  # carry a leading and a trailing space so " name " can be searched for
  # without building a padded copy.
  def self.by_name(name)
    v = lookup(PALETTE_NAMES, PALETTE_VALUES, name)
    return v unless v.nil?
    lookup(ALIAS_NAMES, ALIAS_VALUES, name)
  end

  def self.lookup(names, values, name)
    at = names.index(" " + name + " ")
    return nil if at.nil?
    i = 0
    n = 0
    while i < at
      n += 1 if names.getbyte(i) == 32
      i += 1
    end
    values.getbyte(n)
  end

  # The name a picker should show for a colour, or nil for one with no name.
  def self.name_of(value)
    i = 0
    while i < PALETTE_VALUES.bytesize
      return name_at(i) if PALETTE_VALUES.getbyte(i) == value
      i += 1
    end
    nil
  end

  # The nth name in PALETTE_NAMES.
  def self.name_at(index)
    i = 1                     # skip the leading space
    n = 0
    start = 1
    while i < PALETTE_NAMES.bytesize
      if PALETTE_NAMES.getbyte(i) == 32
        return PALETTE_NAMES[start, i - start] if n == index
        n += 1
        start = i + 1
      end
      i += 1
    end
    nil
  end

  # The value strings are bytes, not text: String#length would count them as
  # UTF-8 and merge some (0xE0 starts a three-byte sequence), so every walk
  # over them uses bytesize and getbyte.
  def self.palette_size
    PALETTE_VALUES.bytesize
  end

  def self.palette_value(index)
    PALETTE_VALUES.getbyte(index)
  end


  # A step darker than a theme colour, for a bar that must not merge with what
  # is next to it: the editor's menu row sits directly under the window title
  # bar, and with both on THEME_MENU_BG there was no edge between them.
  #
  # Down two of the seven red/green steps and one of the three blue ones, then
  # three results are refused and sent the other way instead:
  #   0x01   the desktop's transparent key -- a window painted with it goes
  #          see-through (that one becomes plain black)
  #   the colour itself, which is what a colour already at the bottom gives
  #   `avoid`, for the caller's other neighbour: on the neon theme the menu
  #          colour darkens to exactly the page colour, so the bar would have
  #          vanished into the page instead of into the title bar
  # The point is to differ from both, not to be dark.
  def self.shade(color, avoid = nil)
    r = (color >> 5) & 7
    g = (color >> 2) & 7
    b = color & 3
    dr = r > 1 ? r - 2 : 0
    dg = g > 1 ? g - 2 : 0
    db = b > 0 ? b - 1 : 0
    out = (dr << 5) | (dg << 2) | db
    out = 0x00 if out == 0x01
    if out == color || out == avoid
      ur = r < 6 ? r + 2 : 7
      ug = g < 6 ? g + 2 : 7
      ub = b < 3 ? b + 1 : 3
      up = (ur << 5) | (ug << 2) | ub
      out = up unless up == avoid || up == color
    end
    out
  end

  # ---- the file -----------------------------------------------------------

  # { "bg" => 0x24, ... } for one section; empty when there is nothing to say.
  def self.section(name)
    parse(read, name)
  end

  def self.read
    text = nil
    begin
      f = File.open(PATH, "r")
      text = f.read
      f.close
    rescue => e
      return nil
    end
    text
  end

  def self.parse(text, name)
    out = {}
    return out if text.nil?
    want = "[" + name + "]"
    inside = false
    lines = text.split("\n")
    i = 0
    while i < lines.size
      line = lines[i].strip
      i += 1
      next if line.length == 0
      next if line.start_with?("#")
      if line.start_with?("[")
        inside = (line == want)
        next
      end
      next unless inside
      eq = line.index("=")
      next if eq.nil?
      key = line[0, eq].strip
      val = line[eq + 1, line.length - eq - 1].strip
      cut = val.index("#")
      val = val[0, cut].strip unless cut.nil?
      next if key.length == 0 || val.length == 0
      col = to_color(val)
      out[key] = col unless col.nil?
    end
    out
  end

  # "0x24", "36", "black" or "\"black\"" -> 36. nil for anything else, so a
  # typo leaves the theme colour in place instead of painting the app black.
  def self.to_color(val)
    if val.start_with?("\"") && val.length > 1 && val.end_with?("\"")
      val = val[1, val.length - 2]
    end
    return nil if val.length == 0
    if val.start_with?("0x") || val.start_with?("0X")
      n = 0
      i = 2
      digits = 0
      while i < val.length
        d = HEX.index(val[i, 1])
        return nil if d.nil?
        d -= 6 if d > 15
        n = n * 16 + d
        digits += 1
        i += 1
      end
      return nil if digits == 0
      return n & 0xFF
    end
    first = val.getbyte(0)
    if first >= 48 && first <= 57      # a digit: a plain number
      i = 0
      while i < val.length
        b = val.getbyte(i)
        return nil if b < 48 || b > 57
        i += 1
      end
      return val.to_i & 0xFF
    end
    by_name(val)
  end

  # ---- writing it back ----------------------------------------------------
  #
  # Line-level edits of whatever is already in the file, so comments, the
  # other app's section and keys nobody here knows about all survive -- the
  # same rule the system Config dialog follows for system_conf.toml. A file
  # somebody wrote by hand must still look like theirs afterwards.

  # value nil removes the key. Returns true when the file was written.
  def self.set(section, key, value)
    want = "[" + section + "]"
    text = read
    lines = text.nil? ? [] : text.split("\n")
    seen = false
    i = 0
    while i < lines.size
      seen = true if lines[i].strip == want
      i += 1
    end
    out = []
    in_sec = false
    placed = false
    i = 0
    while i < lines.size
      line = lines[i]
      t = line.strip
      i += 1
      if t.start_with?("[")
        if in_sec && !placed && !value.nil?
          out << (key + " = " + to_text(value))
          placed = true
        end
        in_sec = (t == want)
        out << line
        next
      end
      if in_sec && !t.start_with?("#")
        eq = t.index("=")
        if !eq.nil? && t[0, eq].strip == key
          if !value.nil? && !placed
            out << (key + " = " + to_text(value))
            placed = true
          end
          next                  # the old line goes, duplicates with it
        end
      end
      out << line
    end
    if !value.nil? && !placed
      out << "" if out.size > 0 && out[out.size - 1].strip.length > 0 && !seen
      out << want unless seen
      out << (key + " = " + to_text(value))
    end
    write(out)
  end

  # Everything this app had to say goes away, so it follows the theme again.
  def self.clear(section)
    want = "[" + section + "]"
    text = read
    return true if text.nil?
    out = []
    in_sec = false
    lines = text.split("\n")
    i = 0
    while i < lines.size
      line = lines[i]
      t = line.strip
      i += 1
      if t.start_with?("[")
        in_sec = (t == want)
        next if in_sec
      end
      next if in_sec
      out << line
    end
    write(out)
  end

  def self.write(lines)
    body = ""
    i = 0
    while i < lines.size
      body = body + lines[i] + "\n"
      i += 1
    end
    begin
      f = File.open(PATH, "w")
      f.write(body)
      f.close
    rescue => e
      return false
    end
    true
  end

  # The text to write back for a colour: its name when it has one, so a file
  # a person edits stays a file a person can read.
  def self.to_text(value)
    n = name_of(value)
    return n unless n.nil?
    "0x" + HEX[(value >> 4) & 15, 1] + HEX[value & 15, 1]
  end
end

class FmrbGfx
  # Color constants (RGB332). Both the gfx.c names (WHITE...) and the
  # fmrb-gfx.rb names (COLOR_WHITE...) are provided so callers of either work.
  BLACK   = 0x00
  WHITE   = 0xFF
  RED     = 0xE0
  GREEN   = 0x1C
  BLUE    = 0x03
  YELLOW  = 0xFC
  CYAN    = 0x1F
  MAGENTA = 0xE3
  GRAY    = 0x6D
  COLOR_BLACK   = 0x00
  COLOR_WHITE   = 0xFF
  COLOR_RED     = 0xE0
  COLOR_GREEN   = 0x1C
  COLOR_BLUE    = 0x03
  COLOR_YELLOW  = 0xFC
  COLOR_CYAN    = 0x1F
  COLOR_MAGENTA = 0xE3
  COLOR_GRAY    = 0x6D

  BLEND_ADD = 0
  BLEND_XOR = 1

  # char_w is the full-width (CJK) cell, half_w the ASCII cell. Both :ja fonts
  # are dual width -- misaki draws ASCII at 4px and kanji at 8, efont at 6 and
  # 12 -- and treating ASCII as full width made every measurement of a mixed
  # string too wide, which is what places a menu label or a truncation point.
  #
  # kana_w is half-width katakana (U+FF61-U+FF9F) and is NOT simply half_w:
  # misaki has those glyphs and draws them in a half cell, efontJA_12 does not
  # and falls back to a full-width box. Measured on the simulator with
  # flash/app/test/ja_width.app.rb, "ｱｲｳｴｵ|": misaki 26px (5x4 + 6),
  # efont 66px (5x12 + 6) -- the same as five kanji.
  FONT_METRICS = {
    [:default] => { char_w: 6,  half_w: 6, kana_w: 4,  line_h: 8  },
    [:ja, 8]   => { char_w: 8,  half_w: 4, kana_w: 4,  line_h: 8  },
    [:ja, 10]  => { char_w: 10, half_w: 5, kana_w: 10, line_h: 10 },
    [:ja, 12]  => { char_w: 12, half_w: 6, kana_w: 12, line_h: 12 },
    [:ja, 16]  => { char_w: 16, half_w: 8, kana_w: 16, line_h: 16 },
    # The bold cut is the same metal-width as the regular one (fmrb-gfx.rb).
    [:ja_bold, 12] => { char_w: 12, half_w: 6, kana_w: 12, line_h: 12 },
  }

  attr_reader :current_font, :current_text_size, :canvas_width, :canvas_height

  # What this object draws on is a drawer of the firmware (@d, its number;
  # main/app/fmrb_boundary_gfx.c, doc/app_boundary W4b): the canvas, the
  # drawing origin and the size of its area (doc/codebase_tidy T4), and
  # whether the target is a sprite image now. They are kept there, as for the
  # mruby class, and the firmware adds the origin to every draw call: nothing
  # here adds it.
  def initialize(canvas_id, width: 0, height: 0)
    @d = FmrbSpxGfx.fmrb_spx_gfx_drawer_open(canvas_id, width, height)
    # An app has FMRB_GFX_DRAWERS_MAX (fmrb_gfx_drawer.h) at most; the same
    # words as the mruby and MicroPython FmrbGfx.
    raise RuntimeError, "no room for another FmrbGfx (8 at most)" if @d < 0
    @canvas_width = width
    @canvas_height = height
    @current_font = [:default]
    @asked_font = [:default]
    @current_text_size = 1
  end

  # The canvas this object draws on has another size now (the window was
  # resized): what canvas_width / canvas_height answer. Same as the mruby base.
  def _canvas_size(width, height)
    @canvas_width = width
    @canvas_height = height
    nil
  end

  def canvas_id; FmrbBoundary.fmrb_bnd_gfx_canvas_id(@d); end
  def origin_x; FmrbBoundary.fmrb_bnd_gfx_origin_x(@d); end
  def origin_y; FmrbBoundary.fmrb_bnd_gfx_origin_y(@d); end
  def area_width; FmrbBoundary.fmrb_bnd_gfx_area_width(@d); end
  def area_height; FmrbBoundary.fmrb_bnd_gfx_area_height(@d); end

  # The area this FmrbGfx draws in (FmrbApp#_layout_user_area).
  def _set_origin(x, y, w, h)
    FmrbSpxGfx.fmrb_spx_gfx_drawer_set_origin(@d, x, y, w, h)
    self
  end

  # ---- primitives: the app boundary's flat functions (sig/fmrb_gfx.rbs,
  # doc/app_boundary) on the drawer ----
  def clear(color); FmrbBoundary.fmrb_bnd_gfx_clear(@d, color); self; end
  def set_pixel(x, y, color); FmrbBoundary.fmrb_bnd_gfx_set_pixel(@d, x, y, color); self; end
  def draw_line(x1, y1, x2, y2, color); FmrbBoundary.fmrb_bnd_gfx_draw_line(@d, x1, y1, x2, y2, color); self; end
  def draw_rect(x, y, w, h, color); FmrbBoundary.fmrb_bnd_gfx_draw_rect(@d, x, y, w, h, color); self; end
  def fill_rect(x, y, w, h, color); FmrbBoundary.fmrb_bnd_gfx_fill_rect(@d, x, y, w, h, color); self; end
  def blend_rect(x, y, w, h, color, mode); FmrbBoundary.fmrb_bnd_gfx_blend_rect(@d, x, y, w, h, color, mode); self; end
  def draw_circle(x, y, r, color); FmrbBoundary.fmrb_bnd_gfx_draw_circle(@d, x, y, r, color); self; end
  def fill_circle(x, y, r, color); FmrbBoundary.fmrb_bnd_gfx_fill_circle(@d, x, y, r, color); self; end
  def draw_round_rect(x, y, w, h, r, color); FmrbBoundary.fmrb_bnd_gfx_draw_round_rect(@d, x, y, w, h, r, color); self; end
  def fill_round_rect(x, y, w, h, r, color); FmrbBoundary.fmrb_bnd_gfx_fill_round_rect(@d, x, y, w, h, r, color); self; end
  def draw_ellipse(x, y, rx, ry, color); FmrbBoundary.fmrb_bnd_gfx_draw_ellipse(@d, x, y, rx, ry, color); self; end
  def fill_ellipse(x, y, rx, ry, color); FmrbBoundary.fmrb_bnd_gfx_fill_ellipse(@d, x, y, rx, ry, color); self; end
  def draw_triangle(x0, y0, x1, y1, x2, y2, color); FmrbBoundary.fmrb_bnd_gfx_draw_triangle(@d, x0, y0, x1, y1, x2, y2, color); self; end
  def fill_triangle(x0, y0, x1, y1, x2, y2, color); FmrbBoundary.fmrb_bnd_gfx_fill_triangle(@d, x0, y0, x1, y1, x2, y2, color); self; end
  def draw_arc(x, y, r0, r1, a0, a1, color); FmrbBoundary.fmrb_bnd_gfx_draw_arc(@d, x, y, r0, r1, a0, a1, color); self; end
  def fill_arc(x, y, r0, r1, a0, a1, color); FmrbBoundary.fmrb_bnd_gfx_fill_arc(@d, x, y, r0, r1, a0, a1, color); self; end

  # ---- text (with font/size caching, like fmrb-gfx.rb) ----
  # The same as the mruby FmrbGfx#set_font (fmrb-gfx.rb, doc/app_boundary
  # "set_font の mruby と Spinel の違い"): the size left out is 8, the font
  # asked for becomes the nearest one this machine has (resolve_font) and the
  # answer is what was selected, [family, size] or [:default] -- also what
  # current_font, text_width and font_height then measure.
  def set_font(family, size = nil)
    if family == :default
      @asked_font = [:default]
      @current_font = [:default]
      set_font_raw(:default, 12)
      return @current_font
    end
    sz = size || 8
    @asked_font = [family, sz]
    key = resolve_font(family, sz)
    @current_font = key
    set_font_raw(key[0], key.length > 1 ? key[1] : 12)
    key
  end

  # Nearest font this machine has (FmrbGfx.resolve_font of the mruby class):
  # both families carry misaki 8, efont 10, 12 and 16 and the bold 12; a build
  # without the efontJA fonts has misaki 8 alone. A size it does not carry
  # falls back to 12, a bold it does not carry to the regular cut.
  def resolve_font(family, size)
    return [:default] unless family == :ja || family == :ja_bold
    return [:ja, 8] unless FmrbConst::FONT_JA
    return [:ja_bold, 12] if family == :ja_bold && size == 12
    return [:ja, size] if size == 8 || size == 10 || size == 12 || size == 16
    [:ja, 12]
  end

  # The font last asked for with set_font, before the nearest was picked
  # (current_font): what the frame puts back around itself.
  def _asked_font
    @asked_font
  end

  # The simple forms (the *_raw methods of sig/fmrb_gfx.rbs).
  def set_font_raw(family, size)
    fam = 0
    fam = 1 if family == :ja
    fam = 2 if family == :ja_bold
    FmrbBoundary.fmrb_bnd_gfx_set_font_raw(@d, fam, size)
    self
  end

  def set_text_size(size)
    @current_text_size = size
    set_text_size_raw(size)
    self
  end

  def set_text_size_raw(size)
    FmrbBoundary.fmrb_bnd_gfx_set_text_size_raw(@d, size)
    self
  end

  def draw_text(x, y, str, color, bg_color = nil, mixed: false)
    draw_text_raw(x, y, str, color, bg_color || -1, mixed)
  end

  def draw_text_raw(x, y, text, color, bg_color, mixed)
    s = text.to_s
    FmrbBoundary.fmrb_bnd_gfx_draw_text_raw(@d, x, y, s, s.bytesize, color, bg_color,
                                        mixed ? 1 : 0)
    self
  end

  # Periodic read-outs formatted in C (twins of the mruby Graphics methods), so
  # the desktop's 1Hz repaint allocates nothing. Return true when drawn.
  def draw_wallclock(x, y, color, bg_color)
    FmrbBoundary.fmrb_bnd_gfx_draw_wallclock(@d, x, y, color, bg_color) == 1
  end

  def draw_free_iram(x, y, color, bg_color)
    FmrbBoundary.fmrb_bnd_gfx_draw_free_iram(@d, x, y, color, bg_color) == 1
  end

  # Positional-argument form of draw_text(..., mixed: true). Keyword arguments
  # allocate a Hash per call, so the no-allocation redraw path (FmrbUI#flush)
  # uses this instead.
  def draw_text_mixed(x, y, str, color, bg_color = nil)
    draw_text_raw(x, y, str, color, bg_color || -1, true)
  end

  # Rendered pixel width of a string with the given (or current) font.
  def text_width(str, family = nil, size = nil)
    key = font_key(family, size)
    metrics = FONT_METRICS[key] || FONT_METRICS[[:default]]
    char_w = metrics[:char_w]
    half_w = metrics[:half_w] || char_w
    kana_w = metrics[:kana_w] || char_w
    # Font0 has no CJK glyphs, so the default font renders a multi-byte run
    # hybrid with misaki_8; count that at 8px to match what is drawn.
    wide_w = (key == [:default]) ? 8 : char_w
    bytes = str.bytes
    width = 0
    i = 0
    n = bytes.length
    while i < n
      b = bytes[i]
      if b < 0x80
        width += half_w
        i += 1
      elsif b < 0xC0
        # Stray continuation byte: skip
        i += 1
      else
        seq_len = if b < 0xE0 then 2
                  elsif b < 0xF0 then 3
                  else 4
                  end
        # Half-width katakana (U+FF61-U+FF9F) is EF BD A1..EF BE 9F and draws
        # in a half cell like ASCII, not a full one.
        b1 = (i + 1 < n) ? bytes[i + 1] : 0
        b2 = (i + 2 < n) ? bytes[i + 2] : 0
        halfkana = (seq_len == 3 && b == 0xEF &&
                    ((b1 == 0xBD && b2 >= 0xA1) || (b1 == 0xBE && b2 <= 0x9F)))
        width += halfkana ? kana_w : wide_w
        i += seq_len
      end
    end
    width * @current_text_size
  end

  def font_height(family = nil, size = nil)
    key = font_key(family, size)
    metrics = FONT_METRICS[key] || FONT_METRICS[[:default]]
    metrics[:line_h] * @current_text_size
  end

  # A rounded button: filled with fill, label centred in fg with the current
  # font. Only the picture; the click target is the app's. Same as the mruby
  # base.
  def draw_button(x, y, w, h, label, fill, fg, radius = 3)
    fill_round_rect(x, y, w, h, radius, fill)
    draw_text(x + (w - text_width(label)) / 2, y + (h - font_height) / 2, label, fg)
    self
  end

  def get_pixel(x, y)
    v = FmrbBoundary.fmrb_bnd_gfx_get_pixel(@d, x, y)
    v < 0 ? 0 : v
  end

  # ---- present ----
  def present(x = nil, y = nil)
    if x && y
      present_raw(x, y, true)
    else
      present_raw(0, 0, false)
    end
  end

  def present_raw(x, y, positioned)
    FmrbBoundary.fmrb_bnd_gfx_present_raw(@d, x, y, positioned ? 1 : 0)
    self
  end

  # ---- CVBS/NTSC output ----
  def set_output_level(level); FmrbBoundary.fmrb_bnd_gfx_set_output_level(@d, level); self; end
  def set_chroma_level(level); FmrbBoundary.fmrb_bnd_gfx_set_chroma_level(@d, level); self; end

  # ---- masks ----
  def create_mask(width, height, data)
    d = data.to_s
    FmrbBoundary.fmrb_bnd_gfx_create_mask(@d, width, height, d, d.bytesize)
  end

  def delete_mask(mask_id)
    FmrbBoundary.fmrb_bnd_gfx_delete_mask(@d, mask_id)
    self
  end

  def draw_image_masked(image_id, mask_id, x:, y:)
    draw_image_masked_raw(image_id, mask_id, x, y)
  end

  def draw_image_masked_raw(image_id, mask_id, x, y)
    FmrbBoundary.fmrb_bnd_gfx_draw_image_masked_raw(@d, image_id, mask_id, x, y)
    self
  end

  def draw_tile(image_id, src_x, src_y, w, h, dst_x:, dst_y:, scale: 1)
    if scale == 1
      draw_tile_raw(image_id, src_x, src_y, w, h, dst_x, dst_y)
    else
      draw_tile_scaled_raw(image_id, src_x, src_y, w, h, dst_x, dst_y, scale, 0, 0, 0, 0)
    end
  end

  def draw_tile_raw(image_id, src_x, src_y, w, h, dst_x, dst_y)
    FmrbBoundary.fmrb_bnd_gfx_draw_tile_raw(@d, image_id, src_x, src_y, w, h, dst_x, dst_y)
    self
  end

  def draw_tile_scaled_raw(image_id, src_x, src_y, w, h, dst_x, dst_y, scale, clip_x, clip_y, clip_w, clip_h)
    FmrbBoundary.fmrb_bnd_gfx_draw_tile_scaled_raw(@d, image_id, src_x, src_y, w, h, dst_x, dst_y, scale,
                                                   clip_x, clip_y, clip_w, clip_h)
    self
  end

  # Thick line (no native primitive; stack parallel 1px lines).
  def draw_thick_line(x0, y0, x1, y1, thickness, color)
    t = thickness.to_i
    if t <= 1
      draw_line(x0, y0, x1, y1, color)
      return self
    end
    dx = x1 - x0
    dy = y1 - y0
    len_sq = dx * dx + dy * dy
    if len_sq == 0
      fill_rect(x0 - t / 2, y0 - t / 2, t, t, color)
      return self
    end
    len = Math.sqrt(len_sq)
    nx = -dy.to_f / len
    ny = dx.to_f / len
    half = (t - 1) / 2
    k = -half
    while k <= (t - 1 - half)
      ox = (nx * k).round
      oy = (ny * k).round
      draw_line(x0 + ox, y0 + oy, x1 + ox, y1 + oy, color)
      k += 1
    end
    self
  end

  # ---- files / images ----
  # Transfers only when the graphics-side copy differs (size + CRC32). Use
  # this for assets; checking file_status[:exists] leaves an edited asset
  # stale forever.
  def sync_file(path, dest: nil)
    sync_file_raw(path, dest || path)
  end

  def sync_file_raw(path, dest)
    s = path.to_s
    d = dest.to_s
    FmrbBoundary.fmrb_bnd_gfx_sync_file_raw(@d, s, s.bytesize, d, d.bytesize) == 1
  end

  def transfer_file(path, dest: nil)
    transfer_file_raw(path, dest || path)
  end

  def transfer_file_raw(path, dest)
    s = path.to_s
    d = dest.to_s
    FmrbBoundary.fmrb_bnd_gfx_transfer_file_raw(@d, s, s.bytesize, d, d.bytesize) == 1
  end

  # The records come as their packed bytes (fmrb_boundary.h): file_info is
  # exists (1 byte) and size (uint32), image_info id, width, height (uint16).
  def file_status(path)
    s = path.to_s
    buf = FmrbBoundary.fmrb_spx_b_gfx_file_status(@d, s, s.bytesize)
    return { exists: false, size: 0 } if buf.bytesize < 5 || buf.getbyte(0) == 0
    { exists: true, size: SpxBytes.u32(buf, 1) }
  end

  def create_image(path)
    s = path.to_s
    buf = FmrbBoundary.fmrb_spx_b_gfx_create_image(@d, s, s.bytesize)
    return nil if buf.bytesize == 0
    { id: SpxBytes.u16(buf, 0), width: SpxBytes.u16(buf, 2), height: SpxBytes.u16(buf, 4) }
  end

  # picture_info is width, height (uint16), format (1 byte), bytes, mtime
  # (uint32).
  def picture_info(path)
    s = path.to_s
    buf = FmrbBoundary.fmrb_spx_b_gfx_picture_info(@d, s, s.bytesize)
    return nil if buf.bytesize < 13
    { width: SpxBytes.u16(buf, 0), height: SpxBytes.u16(buf, 2), format: buf.getbyte(4),
      bytes: SpxBytes.u32(buf, 5), mtime: SpxBytes.u32(buf, 9) }
  end

  # Play a file of concatenated JPEG frames into this canvas (Modern and the
  # hosted builds). Returns FmrbVideo or nil; nil means this backend cannot
  # play it.
  def video_open(path, x: 0, y: 0, fps: 15, loop: false)
    info = video_open_raw(path, x, y, fps, loop)
    return nil if info.nil?
    FmrbVideo.new(self, info[:width], info[:height])
  end

  # The app boundary's video functions (sig/fmrb_gfx.rbs).
  def video_open_raw(path, x, y, fps, loop)
    s = path.to_s
    buf = FmrbBoundary.fmrb_spx_b_gfx_video_open_raw(@d, s, s.bytesize, x, y, fps, loop ? 1 : 0)
    return nil if buf.bytesize == 0
    { width: SpxBytes.u16(buf, 0), height: SpxBytes.u16(buf, 2) }
  end

  def self.video_control(action)
    n = 0
    if action == :pause
      n = 1
    elsif action == :stop
      n = 2
    elsif action == :rewind
      n = 3
    end
    FmrbGfx._video_status_of(FmrbBoundary.fmrb_spx_b_gfx_video_control(n))
  end

  def self.video_status
    FmrbGfx._video_status_of(FmrbBoundary.fmrb_spx_b_gfx_video_status)
  end

  def self._video_status_of(buf)
    return nil if buf.bytesize == 0
    { state: buf.getbyte(0), shown: SpxBytes.u32(buf, 1), dropped: SpxBytes.u32(buf, 5) }
  end

  def export_frame(path)
    s = path.to_s
    FmrbBoundary.fmrb_bnd_gfx_export_frame(@d, s, s.bytesize)
    self
  end

  def draw_image(image_id, x: 0, y: 0, scale_x: 1.0, scale_y: 0.0)
    draw_image_raw(image_id, x, y, scale_x, scale_y)
  end

  # A scale_y of 0.0 is "as scale_x".
  def draw_image_raw(image_id, x, y, scale_x, scale_y)
    FmrbBoundary.fmrb_bnd_gfx_draw_image_raw(@d, image_id, x, y, scale_x * 1.0, scale_y * 1.0)
    self
  end

  def delete_image(image_id)
    FmrbBoundary.fmrb_bnd_gfx_delete_image(@d, image_id)
    self
  end

  # Same as the mruby base: sync_file (size + CRC32), so an edited picture is
  # sent again rather than shown stale.
  def load_image(path, coord: nil, mode: nil)
    sync_file(path)
    img = create_image(path)
    return if img.nil?
    img_id = img[:id]
    img_w = img[:width]
    img_h = img[:height]
    if coord == :center
      x = (area_width - img_w) / 2
      y = (area_height - img_h) / 2
    elsif coord
      x = coord[0]
      y = coord[1]
    else
      x = 0
      y = 0
    end
    draw_image(img_id, x: x, y: y)
    present
    delete_image(img_id)
  end

  # ---- composite regions / viewport ----
  # Both forms pack composite_region records (13 bytes: six int16 and a
  # byte) straight from the regions given. The wrapper fills in what a region
  # leaves out as it packs, so it makes no Hash per region; the simple form
  # takes every field.
  def set_composite_regions(regions)
    count = regions ? regions.length : 0
    buf = "\x00" * (count * 13)
    i = 0
    if regions
      regions.each do |r|
        base = i * 13
        dst_x = r[:dst_x] || 0
        dst_y = r[:dst_y] || 0
        SpxBytes.set_i16(buf, base + 0, r[:src_x] || dst_x)
        SpxBytes.set_i16(buf, base + 2, r[:src_y] || dst_y)
        SpxBytes.set_i16(buf, base + 4, dst_x)
        SpxBytes.set_i16(buf, base + 6, dst_y)
        SpxBytes.set_i16(buf, base + 8, r[:w] || 0)
        SpxBytes.set_i16(buf, base + 10, r[:h] || 0)
        buf.setbyte(base + 12, r[:transparent] ? 1 : 0)
        i += 1
      end
    end
    FmrbBoundary.fmrb_bnd_gfx_set_composite_regions_raw(@d, buf, count)
    self
  end

  def set_composite_regions_raw(regions)
    count = regions.length
    buf = "\x00" * (count * 13)
    i = 0
    regions.each do |r|
      base = i * 13
      SpxBytes.set_i16(buf, base + 0, r[:src_x])
      SpxBytes.set_i16(buf, base + 2, r[:src_y])
      SpxBytes.set_i16(buf, base + 4, r[:dst_x])
      SpxBytes.set_i16(buf, base + 6, r[:dst_y])
      SpxBytes.set_i16(buf, base + 8, r[:w])
      SpxBytes.set_i16(buf, base + 10, r[:h])
      buf.setbyte(base + 12, r[:transparent] ? 1 : 0)
      i += 1
    end
    FmrbBoundary.fmrb_bnd_gfx_set_composite_regions_raw(@d, buf, count)
    self
  end

  def set_viewport(src_x, src_y, w, h)
    FmrbBoundary.fmrb_bnd_gfx_set_viewport(@d, src_x, src_y, w, h)
    self
  end

  def clear_viewport
    FmrbBoundary.fmrb_bnd_gfx_clear_viewport(@d)
    self
  end

  # Confine this canvas's sprites to the (x, y, w, h) sub-rect. Sprites are
  # composited above everything the canvas drew, so without this they paint
  # over the window frame the app drew into the same canvas. Coordinates match
  # SpriteInstance#move. FmrbApp sets the user area by default; narrow it
  # further to keep sprites out of an app-drawn status bar.
  def set_sprite_clip(x, y, w, h)
    # sprite coordinates: from the origin, which the firmware adds (also while
    # drawing into a sprite image); w == 0 clears
    FmrbBoundary.fmrb_bnd_gfx_set_sprite_clip(@d, x, y, w, h)
    self
  end

  def clear_sprite_clip
    FmrbBoundary.fmrb_bnd_gfx_clear_sprite_clip(@d)
    self
  end

  # ---- sprites: the app boundary's functions (SpriteImage / SpriteInstance
  # in fmrb-sprite.rb wrap them). Nothing raises: a negative number is the
  # firmware's error, as before. ----
  def create_sprite_image(width, height, transparent_color, use_transparent)
    FmrbBoundary.fmrb_bnd_gfx_create_sprite_image(@d, width, height, transparent_color,
                                                  use_transparent ? 1 : 0)
  end

  def delete_sprite_image(image_id)
    FmrbBoundary.fmrb_bnd_gfx_delete_sprite_image(@d, image_id)
    self
  end

  def load_sprite_image(image_id, path)
    s = path.to_s
    FmrbBoundary.fmrb_bnd_gfx_load_sprite_image(@d, image_id, s, s.bytesize)
    self
  end

  def write_sprite_image(image_id, x, y, w, h, pixels)
    s = pixels.to_s
    FmrbBoundary.fmrb_bnd_gfx_write_sprite_image(@d, image_id, x, y, w, h, s, s.bytesize)
    self
  end

  def set_sprite_image_target(image_id)
    # drawing into a sprite image: its own coordinates (the drawer adds no
    # origin until the target is 0 again)
    FmrbBoundary.fmrb_bnd_gfx_set_sprite_image_target(@d, image_id)
    self
  end

  def set_sprite_image_transparent(image_id, transparent_color, use_transparent)
    FmrbBoundary.fmrb_bnd_gfx_set_sprite_image_transparent(@d, image_id, transparent_color,
                                                           use_transparent ? 1 : 0)
    self
  end

  def create_sprite_instance(image_ids, x, y, z)
    n = image_ids.length
    buf = "\x00" * (n * 2)
    i = 0
    image_ids.each do |id|
      SpxBytes.set_u16(buf, i * 2, id)
      i += 1
    end
    FmrbBoundary.fmrb_bnd_gfx_create_sprite_instance(@d, buf, n, x, y, z)
  end

  def delete_sprite_instance(instance_id)
    FmrbBoundary.fmrb_bnd_gfx_delete_sprite_instance(@d, instance_id)
    self
  end

  def move_sprite(instance_id, x, y)
    FmrbBoundary.fmrb_bnd_gfx_move_sprite(@d, instance_id, x, y)
    self
  end

  def set_sprite_visible(instance_id, visible)
    FmrbBoundary.fmrb_bnd_gfx_set_sprite_visible(@d, instance_id, visible ? 1 : 0)
    self
  end

  def set_sprite_frame(instance_id, frame)
    FmrbBoundary.fmrb_bnd_gfx_set_sprite_frame(@d, instance_id, frame)
    self
  end

  def delete_all_sprites
    FmrbBoundary.fmrb_bnd_gfx_delete_all_sprites(@d)
    self
  end

  # Lets the drawer go (the canvas is owned by the app context and freed in
  # _cleanup; the app's drawers go with the app too).
  def destroy
    FmrbSpxGfx.fmrb_spx_gfx_drawer_close(@d)
    @d = -1
    nil
  end

  # Color utilities (were FmrbGfx class methods in gfx.c). Pure integer math, so
  # reimplemented in Ruby here rather than crossing the FFI boundary. Kept
  # integer-typed so callers like `LAUNCHER_ICON_SEL = FmrbGfx.rgb_to_332(...)`
  # get an Integer constant (a poly return breaks a `cond ? sel : bg` ternary).
  def self.rgb_to_332(r, g, b)
    r = 0 if r < 0
    r = 255 if r > 255
    g = 0 if g < 0
    g = 255 if g > 255
    b = 0 if b < 0
    b = 255 if b > 255
    ((r >> 5) << 5) | ((g >> 5) << 2) | (b >> 6)
  end

  # h: 0-360, s: 0-255, v: 0-255 -> [r, g, b]
  def self.hsv_to_rgb(h, s, v)
    h = 0 if h < 0
    h = h % 360 if h >= 360
    s = 0 if s < 0
    s = 255 if s > 255
    v = 0 if v < 0
    v = 255 if v > 255
    if s == 0
      return [v, v, v]
    end
    region = h / 60
    remainder = (h - region * 60) * 255 / 60
    p = v * (255 - s) / 255
    q = v * (255 - s * remainder / 255) / 255
    t = v * (255 - s * (255 - remainder) / 255) / 255
    if region == 0
      [v, t, p]
    elsif region == 1
      [q, v, p]
    elsif region == 2
      [p, v, t]
    elsif region == 3
      [p, q, v]
    elsif region == 4
      [t, p, v]
    else
      [v, p, q]
    end
  end

  private

  def font_key(family, size)
    return @current_font if family.nil?
    family == :default ? [:default] : [family, (size || 8)]
  end
end

# GfxBlock: immediate-mode port. The mruby version compiles the drawing block to
# a WROVER program and re-sends only changed registers; the Spinel port simply
# replays the block against the real gfx on every draw. Functionally identical
# (same pixels), without the define-program shim. Slower (re-sends all ops), but
# correct; batching can be added later if profiling shows it matters.
# Handle for a motion-JPEG file being played into a canvas (FmrbGfx#video_open).
# Mirrors the mruby class in picoruby-fmrb-app/mrblib/fmrb-gfx.rb: one player,
# reached through FmrbGfx.video_control / video_status (the app boundary).
# The state is the protocol's number (0 idle / 1 playing / 2 paused /
# 3 finished).
class FmrbVideo
  def initialize(gfx, width, height)
    @gfx = gfx
    @width = width
    @height = height
  end

  def width
    @width
  end

  def height
    @height
  end

  def play
    FmrbGfx.video_control(:play)
    self
  end

  def pause
    FmrbGfx.video_control(:pause)
    self
  end

  def stop
    FmrbGfx.video_control(:stop)
    self
  end

  def rewind
    FmrbGfx.video_control(:rewind)
    self
  end

  def status
    FmrbGfx.video_status
  end

  def playing?
    st = FmrbGfx.video_status
    st ? st[:state] == 1 : false
  end

  def finished?
    st = FmrbGfx.video_status
    st ? st[:state] == 3 : false
  end
end

class GfxBlock
  # Recorder that forwards the block's DSL calls straight to the gfx instance.
  # Provides the same method names + aliases the mruby Recorder exposes.
  class Recorder
    def initialize(gfx); @g = gfx; end
    def clear(color); @g.clear(color); end
    def fill_rect(x, y, w, h, color); @g.fill_rect(x, y, w, h, color); end
    def draw_rect(x, y, w, h, color); @g.draw_rect(x, y, w, h, color); end
    alias rect draw_rect
    def fill_round_rect(x, y, w, h, r, color); @g.fill_round_rect(x, y, w, h, r, color); end
    def draw_round_rect(x, y, w, h, r, color); @g.draw_round_rect(x, y, w, h, r, color); end
    def draw_line(x0, y0, x1, y1, color); @g.draw_line(x0, y0, x1, y1, color); end
    alias line draw_line
    def fill_circle(x, y, r, color); @g.fill_circle(x, y, r, color); end
    def draw_text(x, y, str, color); @g.draw_text(x, y, str, color); end
    alias text draw_text
  end

  def initialize(gfx, **initial_values, &block)
    @gfx = gfx
    @block = block
    @rec = Recorder.new(gfx)
    @destroyed = false
    # Initial draw with the sample values (mruby issues an initial EXEC too).
    block.call(@rec, **initial_values)
  end

  def draw(**kwargs)
    return if @destroyed
    @block.call(@rec, **kwargs)
    nil
  end

  def destroy
    @destroyed = true
  end

  def destroyed?
    @destroyed
  end
end

# Application framework: FFI reimplementation of app.c (C methods) + fmrb-app.rb
# (Ruby framework). Subclasses override on_create / on_update / on_event / etc.
# FmrbHitMask: a pixel-by-pixel hit shape for a frameless window
# (doc/frameless_window/ W3b). A grid of cells, each one pixel or a square of
# `scale` pixels; a set cell takes a press. Bits are kept row by row,
# (width + 7) / 8 bytes per row, the leftmost cell in the most significant
# bit -- the layout the kernel reads (fmrb_app.h, FMRB_HIT_*).
#
# Given to FmrbApp#set_hit_mask or FmrbApp#add_hit_sprite. Same as the mruby
# class (picoruby-fmrb-app/mrblib/fmrb-hit-mask.rb).
class FmrbHitMask
  KIND_RECT = 1
  KIND_MASK = 2
  HIDDEN = 0x80
  ENTRY_HDR = 12
  SHAPE_MAX = 2048

  attr_reader :width, :height, :scale, :bits

  # width, height: cells. bits: height rows of (width + 7) / 8 bytes.
  def initialize(width, height, bits, scale = 1)
    @width = width
    @height = height
    @scale = scale < 1 ? 1 : scale
    @bits = bits
  end

  # A mask from dot-art rows (one ASCII character per cell): every character
  # not in `transparent` takes a press. Each cell is scale x scale pixels.
  def self.from_art(rows, transparent: ".", scale: 1)
    h = rows.size
    w = 0
    y = 0
    while y < h
      n = rows[y].bytesize
      w = n if n > w
      y += 1
    end
    stride = (w + 7) / 8
    bits = "\x00" * (stride * h)
    tn = transparent.bytesize
    y = 0
    while y < h
      row = rows[y]
      n = row.bytesize
      x = 0
      while x < n
        c = row.getbyte(x)
        see = false
        k = 0
        while k < tn
          if transparent.getbyte(k) == c
            see = true
            break
          end
          k += 1
        end
        unless see
          i = y * stride + (x >> 3)
          bits.setbyte(i, bits.getbyte(i) | (0x80 >> (x & 7)))
        end
        x += 1
      end
      y += 1
    end
    FmrbHitMask.new(w, h, bits, scale)
  end

  # Whether the cell at (cx, cy) takes a press.
  def set?(cx, cy)
    return false if cx < 0 || cy < 0 || cx >= @width || cy >= @height
    b = @bits.getbyte(cy * ((@width + 7) / 8) + (cx >> 3))
    (b & (0x80 >> (cx & 7))) != 0
  end

  # One entry header of the kernel's layout, written at off.
  def self._put_entry(buf, off, kind, scale, x, y, w, h, id)
    buf.setbyte(off, kind)
    buf.setbyte(off + 1, scale)
    buf.setbyte(off + 2, x & 0xFF)
    buf.setbyte(off + 3, (x >> 8) & 0xFF)
    buf.setbyte(off + 4, y & 0xFF)
    buf.setbyte(off + 5, (y >> 8) & 0xFF)
    buf.setbyte(off + 6, w & 0xFF)
    buf.setbyte(off + 7, (w >> 8) & 0xFF)
    buf.setbyte(off + 8, h & 0xFF)
    buf.setbyte(off + 9, (h >> 8) & 0xFF)
    buf.setbyte(off + 10, id & 0xFF)
    buf.setbyte(off + 11, (id >> 8) & 0xFF)
    off + ENTRY_HDR
  end

  # A mask entry (header and rows) at off; returns the offset after it.
  def _put(buf, off, x, y, id, hidden)
    kind = hidden ? (KIND_MASK | HIDDEN) : KIND_MASK
    off = FmrbHitMask._put_entry(buf, off, kind, @scale, x, y, @width, @height, id)
    n = @bits.bytesize
    i = 0
    while i < n
      buf.setbyte(off + i, @bits.getbyte(i))
      i += 1
    end
    off + n
  end
end

# FmrbFile: whole files by path, the app boundary's (sig/fmrb_file.rbs). The
# results that may be longer than the boundary's Spinel adaptor gives (256
# bytes) -- a file, a listing -- are read in pieces (fmrb_spx_file_chunk).
module FmrbFile
  def self.read(path)
    _pieces(0, path)
  end

  def self.write(path, data)
    FmrbBoundary.fmrb_bnd_file_write(path, path.bytesize, data, data.bytesize) == 1
  end

  def self.append(path, data)
    FmrbBoundary.fmrb_bnd_file_append(path, path.bytesize, data, data.bytesize) == 1
  end

  def self.exist?(path)
    FmrbBoundary.fmrb_bnd_file_exist(path, path.bytesize) == 1
  end

  def self.size(path)
    n = FmrbBoundary.fmrb_bnd_file_size(path, path.bytesize)
    return nil if n < 0
    n
  end

  def self.delete(path)
    FmrbBoundary.fmrb_bnd_file_delete(path, path.bytesize) == 1
  end

  def self.mkdir(path)
    FmrbBoundary.fmrb_bnd_file_mkdir(path, path.bytesize) == 1
  end

  def self.list(dir)
    s = list_raw(dir)
    return nil if s.nil?
    s.split("\n")
  end

  def self.list_raw(dir)
    _pieces(1, dir)
  end

  def self.path_read_only?(path)
    FmrbBoundary.fmrb_bnd_file_path_read_only(path, path.bytesize) == 1
  end

  def self.free_bytes(path)
    n = FmrbBoundary.fmrb_bnd_file_free_bytes(path, path.bytesize)
    return nil if n < 0
    n
  end

  def self._pieces(kind, path)
    total = FmrbSpxApp.fmrb_spx_file_length(kind, path, path.bytesize)
    return nil if total < 0
    out = ""
    off = 0
    while off < total
      part = FmrbSpxApp.fmrb_spx_file_chunk(kind, path, path.bytesize, off)
      n = part.bytesize
      break if n == 0
      out = out + part
      off += n
    end
    out
  end
end

# FmrbAudio's methods on the app boundary (sig/fmrb_audio.rbs): what is C in
# the mruby build. The class itself, its constants and the wrappers with
# optional arguments (play, play_slot, note_on) are the mrblib's
# (lib/gems/picoruby-fmrb-app/mrblib/fmrb-audio.rb), spliced after this file
# and opening the class again. The receiver number is 0: nothing reads it yet
# (the sound is the app's; the number keeps the shape for sound state of an
# app's own).
class FmrbAudio
  def play_raw(path, track)
    FmrbBoundary.fmrb_bnd_audio_play_raw(0, path, path.bytesize, track)
    nil
  end

  def stop
    FmrbBoundary.fmrb_bnd_audio_stop(0)
    nil
  end

  def pause
    FmrbBoundary.fmrb_bnd_audio_pause(0)
    nil
  end

  def resume
    FmrbBoundary.fmrb_bnd_audio_resume(0)
    nil
  end

  # The boundary's record (FmrbAudio::nsf_status): four u8, two u16, a u32.
  def nsf_status
    buf = FmrbBoundary.fmrb_spx_b_audio_nsf_status(0)
    return nil if buf.bytesize < 12
    { state: buf.getbyte(0), reason: buf.getbyte(1), track: buf.getbyte(2), laps: buf.getbyte(3),
      gen: SpxBytes.u16(buf, 4), period: SpxBytes.u16(buf, 6), frames: SpxBytes.u32(buf, 8) }
  end

  def load_fmsq(slot_id, binary_data)
    FmrbBoundary.fmrb_bnd_audio_load_fmsq(0, slot_id, binary_data, binary_data.bytesize)
    nil
  end

  def load_fmsq_file(slot_id, path)
    FmrbBoundary.fmrb_bnd_audio_load_fmsq_file(0, slot_id, path, path.bytesize)
    nil
  end

  def play_slot_raw(slot_id, instance)
    FmrbBoundary.fmrb_bnd_audio_play_slot_raw(0, slot_id, instance)
    nil
  end

  def main_volume=(percent)
    FmrbBoundary.fmrb_bnd_audio_set_main_volume(0, percent)
  end

  def play_wav(path)
    FmrbBoundary.fmrb_bnd_audio_play_wav(0, path, path.bytesize) == 1
  end

  def stop_wav
    FmrbBoundary.fmrb_bnd_audio_stop_wav(0) == 1
  end

  def note_on_raw(channel, freq, volume, duty, sweep)
    FmrbBoundary.fmrb_bnd_audio_note_on_raw(0, channel, freq, volume, duty, sweep)
    nil
  end

  def note_off(channel)
    FmrbBoundary.fmrb_bnd_audio_note_off(0, channel)
    nil
  end
end

class FmrbApp
  TITLE_BAR_H = 11
  CORNER_R = 4
  TRANSPARENT_COLOR = 0x01
  SCROLLBAR_W = 10
  SCROLLBAR_BTN_H = 10
  # The resize mark's legs (same as the mruby base, fmrb-app.rb).
  RESIZE_MARK = 8

  # :gfx matches the mruby base: apps may write gfx.draw_text as well as
  # @gfx.draw_text, and the method form is what sig/ describes.
  attr_reader :window_width, :window_height, :pos_x, :pos_y, :platform, :gfx

  # Same as the mruby base: the two most dangerous names leave the shared
  # namespace, readers go through methods.
  def running?; @_running; end
  def name; @_name; end

  # Same shape as the mruby base: predicates over @_-prefixed internals.
  def fullscreen?; @_fullscreen; end
  def rounded_corners?; @_rounded_corners; end
  def closable?; @_closable; end
  # Whether the kernel resizes this window from its bottom-right corner; the
  # frame shows the mark. Same as the mruby base.
  def resizable?; @_resizable; end
  # Whether the window has no frame (window_frame = "none"). Same as the
  # mruby base.
  def frameless?; @_frameless; end
  # What an app keeps free in the bottom-right corner of its user area so the
  # resize mark shows and no control sits under the kernel's resize grab.
  # Same as the mruby base.
  def resize_corner
    return 0 unless @_resizable
    return 0 if @_fullscreen
    RESIZE_MARK + 1
  end
  # The size of the area the app owns; its top-left is (0, 0) of @gfx and of
  # the pointer events. Same as the mruby base.
  attr_reader :user_area_width, :user_area_height
  # The drawer with its origin at the window's top-left (the frame's). Same
  # as the mruby base.
  attr_reader :window_gfx
  # Whether a click on the close-button area may stop the app. System apps
  # that own the screen (the desktop) set this to false: for them the
  # top-right corner is ordinary UI, not a close button. Same as the mruby
  # base.
  def closable=(v); @_closable = v; end

  CLOSE_BTN_CX_OFFSET = 6
  CLOSE_BTN_CY        = 5
  CLOSE_BTN_R         = 3
  CLOSE_BTN_HIT_R     = 5
  CLOSE_BTN_NORMAL_COLOR  = 0xFF
  CLOSE_BTN_PRESSED_COLOR = 0x49

  def initialize
    Log.debug("initialize")
    @_running = false
    @_close_btn_pressed = false
    @_closable = true
    @_spin_break = false
    @_timers = []
    @_attached_uis = []
    # The hit shape of a frameless window (set_hit_shape and the rest).
    @_hit_rects = nil
    @_hit_mask = nil
    @_hit_mask_x = 0
    @_hit_mask_y = 0
    @_hit_sprites = nil

    buf = FmrbSpxApp.fmrb_spx_app_init   # 52-byte snapshot; creates canvas(es)
    @_name = SpxBytes.read_name(buf, 0, 32)
    @_fullscreen = buf.getbyte(32) != 0
    @_rounded_corners = buf.getbyte(33) != 0
    @_resizable = buf.getbyte(50) != 0
    @_frameless = buf.getbyte(51) != 0
    @platform = buf.getbyte(34) == 1 ? :esp32 : :linux
    @window_width = SpxBytes.u16(buf, 36)
    @window_height = SpxBytes.u16(buf, 38)
    @pos_x = SpxBytes.u16(buf, 40)
    @pos_y = SpxBytes.u16(buf, 42)
    @_canvas = buf.getbyte(44) != 0 ? SpxBytes.u16(buf, 46) : nil
    @_bg_canvas = buf.getbyte(45) != 0 ? SpxBytes.u16(buf, 48) : nil
    Log.debug("name=#{@_name}")

    if @_canvas
      @gfx = FmrbGfx.new(@_canvas, width: @window_width, height: @window_height)
      @window_gfx = FmrbGfx.new(@_canvas, width: @window_width, height: @window_height)

      if @_bg_canvas
        @bg_gfx = FmrbGfx.new(@_bg_canvas, width: @window_width, height: @window_height)
      else
        @bg_gfx = nil
      end

      _layout_user_area

      if @_fullscreen
        # nothing to frame
      elsif @_frameless
        # The ground is the key: nothing shows until the app draws.
        @gfx.clear(TRANSPARENT_COLOR)
        _apply_rounded_corner_regions
      else
        draw_window_frame
      end
    else
      @gfx = nil
      @window_gfx = nil
      @bg_gfx = nil
      Log.debug("Headless app: no graphics initialized")
    end
  end

  # The area the app owns and its drawing origin, worked out in this one
  # place (initialize, a resize). Same as the mruby base: a fullscreen or
  # frameless window and the desktop (the wallpaper's window) own it all, a
  # framed one loses the border and the title bar. The sprite clip follows.
  def _layout_user_area
    w = @window_width
    h = @window_height
    x0 = 1
    y0 = TITLE_BAR_H
    if @_fullscreen || @_frameless || @_bg_canvas
      x0 = 0
      y0 = 0
      @user_area_width = w
      @user_area_height = h
    else
      @user_area_width = w - 2
      @user_area_height = h - TITLE_BAR_H - 1
    end
    g = @gfx
    wg = @window_gfx
    if g && wg
      g._set_origin(x0, y0, @user_area_width, @user_area_height)
      wg._set_origin(0, 0, w, h)
      wg._canvas_size(w, h)
      _apply_user_area_sprite_clip
    end
    nil
  end

  def draw_window_frame
    return if @_fullscreen
    return unless @gfx
    # Nothing to draw without a frame; only the whole-window region is kept.
    if @_frameless
      _apply_rounded_corner_regions
      return
    end
    saved_font = @gfx._asked_font
    saved_size = @gfx.current_text_size
    @gfx.set_font(:default)
    @gfx.set_text_size(1)
    _paint_frame
    if saved_font != [:default]
      if saved_font.length == 2
        @gfx.set_font(saved_font[0], saved_font[1])
      else
        @gfx.set_font(saved_font[0])
      end
    end
    @gfx.set_text_size(saved_size) unless saved_size == 1
    _apply_rounded_corner_regions
  end


  # Rows one wheel event asks for, signed: positive scrolls towards the start
  # of a list, which is the wheel pushed away from the user. nil when the
  # event is not a wheel, so an app reads it as
  #
  #   rows = wheel_rows(ev)
  #   if rows
  #     @scroll -= rows
  #     ...
  #
  # How far a notch reaches is the machine's setting (system_conf.toml
  # wheel_lines), not each app's opinion. The scrollbar widget deliberately
  # does NOT answer the wheel: in every app here the bar is a picture of the
  # app's own scroll position, written on each draw, so a value changed inside
  # the widget would be overwritten before it was seen.
  def wheel_rows(ev)
    return nil unless ev[:type] == :mouse_wheel
    d = ev[:delta].to_i
    return nil if d == 0
    d * FmrbConst::WHEEL_LINES
  end


  # The raw notch count, for a list whose rows are not text rows: the
  # launcher's are tiles as tall as several lines, and wheel_lines (a text
  # setting) sends it flying. nil when the event is not a wheel.
  def wheel_notches(ev)
    return nil unless ev[:type] == :mouse_wheel
    d = ev[:delta].to_i
    return nil if d == 0
    d
  end

  # ---- System colours ----
  #
  # The [theme] section of system_conf.toml, as FmrbConst::THEME_*. Apps that
  # show text and controls take their background and ink from here, so one
  # edit to the file restyles the desktop and every app together, and a white
  # page on a Retro NTSC screen can be toned down in one place. A game or a
  # visual piece that owns its whole picture passes explicit colours instead.
  def theme_bg;     FmrbConst::THEME_WINDOW_BG; end   # page background
  def theme_fg;     FmrbConst::THEME_TEXT; end        # ink on theme_bg
  def theme_accent; FmrbConst::THEME_HIGHLIGHT; end   # selection, emphasis
  def theme_border; FmrbConst::THEME_BORDER; end      # rules, boxes, muted text
  def theme_fg_light; FmrbConst::THEME_TEXT_LIGHT; end # ink on accent / button

  # ---- This app's remembered state ----
  #
  # Same three methods as the mruby base (fmrb-app.rb): a flat table of
  # strings, integers and true/false in /tmp/<who>.state.toml, {} when the
  # file is missing or does not read, written only when a value changed.
  # There is no FmrbToml binding here (an mrbgem C method), so this reads and
  # writes the one shape the mruby side writes -- `key = value` lines, a
  # string quoted -- by hand, as FmrbColors does for /home/colors.toml.
  # Methods only, and no new constants or modules: an ivar on the base shifts
  # every subclass's layout, and each non-integer constant or module costs
  # internal RAM in the generated C (ruby_writing_constraints.md).
  def app_handle_name
    @_name
  end

  def app_state(who = app_handle_name)
    out = {}
    text = nil
    begin
      f = File.open(app_state_path(who), "r")
      text = f.read
      f.close
    rescue => e
      return out
    end
    return out if text.nil?
    lines = text.split("\n")
    i = 0
    while i < lines.size
      line = lines[i].strip
      i += 1
      next if line.length == 0
      next if line.start_with?("#")
      eq = line.index("=")
      next if eq.nil?
      next if eq == 0
      key = line[0, eq].strip
      raw = line[eq + 1, line.length - eq - 1].strip
      if raw.start_with?("\"")
        s = _state_unquote(raw)
        out[key] = s unless s.nil?
      elsif raw == "true"
        out[key] = true
      elsif raw == "false"
        out[key] = false
      elsif _state_int?(raw)
        out[key] = raw.to_i
      end
    end
    out
  end

  def save_app_state(values, who = app_handle_name)
    cur = app_state(who)
    changed = false
    keys = values.keys
    i = 0
    while i < keys.size
      k = keys[i]
      i += 1
      v = values[k]
      next if cur[k] == v
      cur[k] = v
      changed = true
    end
    return true unless changed
    body = "# remembered by " + who + "; delete this file to forget\n"
    names = cur.keys
    i = 0
    while i < names.size
      k = names[i]
      i += 1
      v = cur[k]
      if v.is_a?(String)
        body = body + k + " = " + _state_quote(v) + "\n"
      elsif v == true
        body = body + k + " = true\n"
      elsif v == false
        body = body + k + " = false\n"
      elsif v.is_a?(Integer)
        body = body + k + " = " + v.to_s + "\n"
      end
    end
    begin
      f = File.open(app_state_path(who), "w")
      f.write(body)
      f.close
    rescue => e
      Log.warn("app_state: cannot write " + app_state_path(who))
      return false
    end
    true
  end

  def app_state_path(who = app_handle_name)
    "/tmp/" + who + ".state.toml"
  end

  # "-12" / "34": an integer as the mruby side writes it.
  def _state_int?(raw)
    n = raw.length
    return false if n == 0
    j = 0
    j = 1 if raw.getbyte(0) == 45
    return false if j >= n
    while j < n
      b = raw.getbyte(j)
      return false if b < 48 || b > 57
      j += 1
    end
    true
  end

  # The text inside a "..." with its escapes undone; nil when it never closes.
  def _state_unquote(raw)
    out = ""
    j = 1
    n = raw.bytesize
    while j < n
      b = raw.getbyte(j)
      return out if b == 34
      if b == 92 && j + 1 < n
        c = raw.getbyte(j + 1)
        if c == 110
          out = out + "\n"
        elsif c == 116
          out = out + "\t"
        else
          out = out + raw.byteslice(j + 1, 1)
        end
        j += 2
      else
        out = out + raw.byteslice(j, 1)
        j += 1
      end
    end
    nil
  end

  def _state_quote(s)
    out = "\""
    j = 0
    n = s.bytesize
    while j < n
      b = s.getbyte(j)
      if b == 34
        out = out + "\\\""
      elsif b == 92
        out = out + "\\\\"
      elsif b == 10
        out = out + "\\n"
      elsif b == 9
        out = out + "\\t"
      else
        out = out + s.byteslice(j, 1)
      end
      j += 1
    end
    out + "\""
  end

  # Same default as the mruby base: the theme's window background.
  # Same as the mruby base: wiping the user area includes putting the frame
  # and the attached widgets back. The wipe reaches the rounded corners'
  # outline and the transparent key pixels, and any widget in the wiped area
  # is gone from the screen while FmrbUI still believes it is drawn.
  # A frameless window's default is the colour key, its ground.
  def clear_user_area(color = (@_frameless ? TRANSPARENT_COLOR : FmrbConst::THEME_WINDOW_BG))
    return unless @gfx
    @gfx.fill_rect(0, 0, @user_area_width, @user_area_height, color)
    # @_bg_canvas is the desktop, which has no frame -- letting it through
    # draws a title bar across the wallpaper. @_fullscreen is refused inside
    # draw_window_frame too; it is named here so the reason is visible.
    draw_window_frame unless @_bg_canvas || @_fullscreen
    _invalidate_attached_uis
    nil
  end

  # The end of a drawing pass in one line: the frame put back, then present.
  # Same as the mruby base (no frame for a fullscreen window or the desktop's
  # background canvas, as in clear_user_area).
  def present_window
    return nil unless @gfx
    draw_window_frame unless @_bg_canvas || @_fullscreen
    @gfx.present
    nil
  end

  # The boundary's simple form: a negative color is the default.
  def clear_user_area_raw(color)
    if color < 0
      clear_user_area
    else
      clear_user_area(color)
    end
  end

  # FmrbUI calls this on itself when it is created, so clear_user_area can put
  # the widgets back without the app wiring anything up.
  def attach_ui(ui)
    @_attached_uis << ui
    nil
  end


  # The other half of attach_ui, for an app whose window can be resized: the
  # widgets are anchored to the user area at the moment they are built, so a
  # resize means building them again -- and the old set has to go, or
  # clear_user_area keeps repainting it at yesterday's coordinates.
  def detach_ui(ui)
    out = []
    i = 0
    n = @_attached_uis.size
    while i < n
      out << @_attached_uis[i] unless @_attached_uis[i] == ui
      i += 1
    end
    @_attached_uis = out
    nil
  end

  def _invalidate_attached_uis
    n = @_attached_uis.size
    i = 0
    while i < n
      @_attached_uis[i].invalidate_all
      i += 1
    end
    nil
  end

  private

  # Draw the window frame directly (immediate mode). The mruby build used a
  # cached GfxBlock program here, but Spinel cannot store a proc that captures
  # outer locals ("later slice"), so the base class draws frame/scrollbar
  # inline instead. Functionally identical; re-issues all ops each redraw.
  # The resize mark of a w x h window: a right triangle filling the
  # bottom-right corner inside the border, in the title bar's colour. Same as
  # the mruby base.
  def draw_resize_mark(w, h)
    x = w - 2
    y = h - 2
    m = RESIZE_MARK - 1
    @window_gfx.fill_triangle(x, y - m, x, y, x - m, y, FmrbConst::THEME_MENU_BG)
  end

  # Through @window_gfx: the frame is outside the area.
  def _paint_frame
    return unless @window_gfx
    g = @window_gfx
    w = @window_width
    h = @window_height
    # The frame is the system's, not the app's, so it takes the system's
    # colours -- the same four the mruby base uses (fmrb-app.rb). The values
    # it used to carry (0xC5 and 0x60) were the light theme's menu_bg and border
    # spelled out, which is why a changed theme left every title bar behind.
    bar = FmrbConst::THEME_MENU_BG
    on_bar = FmrbConst::THEME_TEXT_LIGHT
    # Title bar with rounded top corners.
    g.fill_round_rect(0, 0, w, TITLE_BAR_H, CORNER_R, bar)
    g.fill_rect(0, CORNER_R, w, TITLE_BAR_H - CORNER_R, bar)
    # Menu button (hamburger) + title text.
    g.fill_rect(3, 3, 9, 1, on_bar)
    g.fill_rect(3, 5, 9, 1, on_bar)
    g.fill_rect(3, 7, 9, 1, on_bar)
    g.draw_text(15, 2, @_name, on_bar)
    # Close button + rounded border.
    g.fill_circle(w - 6, 5, 3, on_bar)
    # The resize mark, under the border.
    draw_resize_mark(w, h) if @_resizable
    g.draw_round_rect(0, 0, w, h, CORNER_R, FmrbConst::THEME_BORDER)
    # Re-stamp the outer corner pixels with the canvas color key so the rounded
    # corners composite as transparent again after clears/resizes.
    t = TRANSPARENT_COLOR
    # The five pixels outside each r=4 arc (fmrb-app.rb's corner block).
    g.draw_line(0, 0, 2, 0, t)
    g.draw_line(0, 1, 0, 2, t)
    g.draw_line(w - 3, 0, w - 1, 0, t)
    g.draw_line(w - 1, 1, w - 1, 2, t)
    g.draw_line(0, h - 3, 0, h - 1, t)
    g.draw_line(1, h - 1, 2, h - 1, t)
    g.draw_line(w - 1, h - 3, w - 1, h - 1, t)
    g.draw_line(w - 3, h - 1, w - 2, h - 1, t)
  end

  def _apply_rounded_corner_regions
    return if @_fullscreen
    return unless @gfx
    return unless @_rounded_corners || @_frameless
    return if @_bg_canvas
    w = @window_width
    h = @window_height
    return if @_composite_region_w == w && @_composite_region_h == h
    if @_frameless
      # No frame: the whole window is one colour-keyed region (same as the
      # mruby base).
      @gfx.set_composite_regions([
        { dst_x: 0, dst_y: 0, w: w, h: h, transparent: true }
      ])
      @_composite_region_w = w
      @_composite_region_h = h
      return
    end
    c = CORNER_R
    @gfx.set_composite_regions([
      { dst_x: 0,     dst_y: 0,     w: c,         h: c,         transparent: true  },
      { dst_x: w - c, dst_y: 0,     w: c,         h: c,         transparent: true  },
      { dst_x: 0,     dst_y: h - c, w: c,         h: c,         transparent: true  },
      { dst_x: w - c, dst_y: h - c, w: c,         h: c,         transparent: true  },
      { dst_x: c,     dst_y: 0,     w: w - 2 * c, h: c,         transparent: false },
      { dst_x: c,     dst_y: h - c, w: w - 2 * c, h: c,         transparent: false },
      { dst_x: 0,     dst_y: c,     w: w,         h: h - 2 * c, transparent: false },
    ])
    @_composite_region_w = w
    @_composite_region_h = h
  end

  # Sprites are composited above everything the canvas drew, frame included,
  # so a windowed app's sprites would paint over its own title bar and border.
  # Bound them to the user area by default; apps wanting a narrower area (e.g.
  # keeping a playfield out of their own score bar) call set_sprite_clip after
  # startup. Re-applied on resize, which drops the clip on the backend.
  def _apply_user_area_sprite_clip
    return unless @gfx
    # system_desktop (the only app with a bg_canvas) draws no window frame and
    # places its own sprites - menu bar indicators, launcher icons - across the
    # whole canvas, so there is nothing to protect and a user-area rect would
    # only cut them.
    return if @_bg_canvas
    if @_fullscreen
      @gfx.clear_sprite_clip
    else
      # sprite coordinates are the area's
      @gfx.set_sprite_clip(0, 0, @user_area_width, @user_area_height)
    end
  end

  public



  # ---- modifier key helpers ----
  def ev_ctrl?(ev);  ((ev[:modifier] || 0) & 0x0C) != 0; end
  def ev_shift?(ev); ((ev[:modifier] || 0) & 0x03) != 0; end
  def ev_alt?(ev);   ((ev[:modifier] || 0) & 0x30) != 0; end

  # ---- lifecycle methods (override in subclass) ----
  def on_create; Log.debug("on_create"); end
  def on_update; 330; end
  def on_destroy; Log.debug("on_destroy"); end
  def on_suspend; Log.debug("on_suspend"); end
  def on_resume; Log.debug("on_resume"); end
  def on_resize(new_width, new_height); end
  # Default no-op so the Spinel build can statically resolve the call in
  # _dispatch_control (mruby relied on respond_to? + dynamic dispatch; Spinel
  # cannot compile a call to a method that is defined nowhere). Subclasses
  # override to handle custom APP_CONTROL commands.
  def on_control(msg); nil; end

  # The frame's own event handling; see the mruby base for the rationale.
  # This file is a separate implementation, so the same split exists twice.
  def _frame_event(ev)
    # Frameless: no close button, no title bar; a right click is the
    # pointer's way to the window menu (same as the mruby base).
    if @_frameless
      if ev[:type] == :mouse_up && ev[:button] == 3 && !@_fullscreen
        on_frameless_right_click(ev)
      end
      return
    end
    if @_closable && ev[:button] == 1 && (ev[:type] == :mouse_down || ev[:type] == :mouse_up)
      cx = @window_width - CLOSE_BTN_CX_OFFSET
      cy = CLOSE_BTN_CY
      # the window's coordinates: the button is on the frame
      hit = (ev[:wx] - cx).abs <= CLOSE_BTN_HIT_R && (ev[:wy] - cy).abs <= CLOSE_BTN_HIT_R
      case ev[:type]
      when :mouse_down
        if hit && !@_fullscreen && @gfx
          @_close_btn_pressed = true
          @window_gfx.fill_circle(cx, cy, CLOSE_BTN_R, CLOSE_BTN_PRESSED_COLOR)
          @gfx.present
        end
      when :mouse_up
        if @_close_btn_pressed
          @_close_btn_pressed = false
          if hit
            stop
          elsif @gfx
            # The frame drew this circle in THEME_TEXT_LIGHT, so putting it
            # back in CLOSE_BTN_NORMAL_COLOR (white) changed its colour
            # under any theme whose light ink is not white.
            @window_gfx.fill_circle(cx, cy, CLOSE_BTN_R, FmrbConst::THEME_TEXT_LIGHT)
            @gfx.present
          end
        elsif hit && !@_fullscreen && @gfx
          # Safety net for a missed down event. It needs the same guards as
          # the down path: without them a plain click on the top-right corner
          # of a fullscreen app (which draws no close button at all) silently
          # stopped it.
          stop
        end
      end
    end
    # A right click on the title bar opens the window menu (doc/window_menu).
    # A fullscreen app has no title bar -- y < 11 is just the top of its
    # picture -- so it needs the guard the close button always had.
    if ev[:type] == :mouse_up && ev[:button] == 3 && ev[:wy] < 11 && !@_fullscreen
      request_window_menu(ev[:wx], ev[:wy])
    end
  end

  # Frame first, then the app's hook.
  def _dispatch_event(ev)
    _frame_event(ev)
    on_event(ev)
  end

  def on_event(ev)
    # App hook, overridden freely; the base needs nothing here.
  end

  # A right click on a frameless window, or a left press held still on it for
  # a second (ev[:type] == :long_press). Same as the mruby base: the window
  # menu; an app using the right button overrides it.
  def on_frameless_right_click(ev)
    request_window_menu(ev[:wx], ev[:wy])
  end

  # The window menu on the desktop (the boundary's; a Spinel program is never
  # written to an image, so the body says it is not movable: no Send to).
  def request_window_menu(x, y)
    FmrbBoundary.fmrb_bnd_app_request_window_menu(x, y)
    nil
  end

  # Ask the desktop to put up "Close <this app>?" (Yes -> on_quit_request).
  def request_close_confirm
    FmrbBoundary.fmrb_bnd_app_request_close_confirm
    nil
  end

  # ---- hit shape (frameless windows, doc/frameless_window/ W3b) ----
  # A frameless window takes a press only inside the shape it declares here;
  # a press elsewhere goes to what is behind it. The shape is the union of a
  # list of rectangles, one mask and the sprites marked for it, in window
  # coordinates. With nothing declared the whole window rectangle is hit.
  # The kernel reads the shape on its own (no round trip to the drawing
  # side); a framed window ignores it. The lists are the app's state, so a
  # move (doc/checkpoint) takes them along and the base declares them again
  # on arrival -- except the sprite marks: on_restore makes the sprites again
  # and marks them again.

  # rects: [[x, y, w, h], ...]. Replaces the rectangles ([] drops them).
  def set_hit_shape(rects)
    list = []
    i = 0
    while i < rects.size
      r = rects[i]
      list << [r[0], r[1], r[2], r[3]]
      i += 1
    end
    @_hit_rects = list
    _send_hit_shape
  end

  # The mask (FmrbHitMask) with its top-left at (x, y); nil drops it.
  def set_hit_mask(mask, x = 0, y = 0)
    @_hit_mask = mask
    @_hit_mask_x = x
    @_hit_mask_y = y
    _send_hit_shape
  end

  # A mask from dot-art rows: every character not in transparent is hit.
  def hit_mask_from_art(rows, transparent: ".", scale: 1)
    FmrbHitMask.from_art(rows, transparent: transparent, scale: scale)
  end

  # Called by SpriteInstance (fmrb-sprite.rb) for a sprite with a hit mark.
  def self._hit_sprite_place(id, x, y, visible)
    FmrbSpxApp.fmrb_spx_app_hit_sprite_place(id, x, y, visible)
    nil
  end

  # Mark a sprite: its rectangle (or mask, an FmrbHitMask over the sprite's
  # top-left) is hit wherever the sprite is, while it is visible.
  def add_hit_sprite(sprite, mask = nil)
    list = (@_hit_sprites ||= [])
    list << sprite unless list.index(sprite)
    sprite._hit_mark(true, mask)
    _send_hit_shape
  end

  def remove_hit_sprite(sprite)
    list = @_hit_sprites
    return unless list
    i = list.index(sprite)
    return unless i
    list.delete_at(i)
    sprite._hit_mark(false, nil)
    _send_hit_shape
  end

  # Back to the window rectangle.
  def clear_hit_shape
    list = @_hit_sprites
    if list
      i = 0
      while i < list.size
        list[i]._hit_mark(false, nil)
        i += 1
      end
    end
    @_hit_rects = nil
    @_hit_mask = nil
    @_hit_sprites = nil
    _send_hit_shape
  end

  # Packs the lists into the kernel's layout (FmrbHitMask) and declares it.
  def _send_hit_shape
    hdr = FmrbHitMask::ENTRY_HDR
    rects = @_hit_rects
    mask = @_hit_mask
    sprites = @_hit_sprites
    total = 0
    total += rects.size * hdr if rects
    total += hdr + mask.bits.bytesize if mask
    if sprites
      i = 0
      while i < sprites.size
        sp = sprites[i]
        if sp.id
          m = sp._hit_mask
          total += hdr + (m ? m.bits.bytesize : 0)
        end
        i += 1
      end
    end
    if total > FmrbHitMask::SHAPE_MAX
      Log.warn("App #{@_name}: hit shape of #{total} bytes is over #{FmrbHitMask::SHAPE_MAX}; not declared")
      return false
    end
    buf = "\x00" * total
    off = 0
    if rects
      i = 0
      while i < rects.size
        r = rects[i]
        off = FmrbHitMask._put_entry(buf, off, FmrbHitMask::KIND_RECT, 1, r[0], r[1], r[2], r[3], 0)
        i += 1
      end
    end
    off = mask._put(buf, off, @_hit_mask_x, @_hit_mask_y, 0, false) if mask
    if sprites
      i = 0
      while i < sprites.size
        sp = sprites[i]
        if sp.id
          m = sp._hit_mask
          if m
            off = m._put(buf, off, sp.x, sp.y, sp.id, !sp.visible?)
          else
            kind = FmrbHitMask::KIND_RECT
            kind |= FmrbHitMask::HIDDEN unless sp.visible?
            off = FmrbHitMask._put_entry(buf, off, kind, 1, sp.x, sp.y, sp.width, sp.height, sp.id)
          end
        end
        i += 1
      end
    end
    FmrbSpxApp.fmrb_spx_app_set_hit_shape(buf, buf.bytesize) == 1
  end

  def request_reload
    FmrbBoundary.fmrb_bnd_app_request_reload
    nil
  end

  # ---- main loop (poll form; C _spin's dispatch is reimplemented below) ----
  def main_loop
    Log.debug("main_loop started")
    @_suspended = false
    loop do
      return if !@_running
      if @_suspended
        _spin(500)
        next
      end
      timeout_ms = on_update
      _spin(timeout_ms)
    end
  end

  # Poll messages up to timeout_ms and dispatch them, then run due timers.
  # Replaces FmrbApp#_spin (which dispatched via mrb_funcall in C).
  def _spin(timeout_ms)
    target = Machine.board_millis + timeout_ms
    # Cleared on entry so only a request made from inside this wait counts;
    # one made from on_update is about to be answered by the next sleep.
    @_spin_break = false
    loop do
      now = Machine.board_millis
      break if now >= target
      remaining = target - now
      msg = _poll_message(remaining)
      break if msg.nil?
      _dispatch_message(msg)
      break if @_spin_break
    end
    _run_timers
    nil
  end

  # Same contract as FmrbApp#request_early_update in the mruby base: end this
  # wait now so on_update runs and can act on a deadline the callback set.
  def request_early_update
    @_spin_break = true
    nil
  end

  # { type:, src_pid:, data: } or nil on timeout.
  def _poll_message(timeout_ms)
    data = FmrbSpxApp.fmrb_spx_app_recv_message(timeout_ms, FmrbSpxApp.type_out, FmrbSpxApp.src_out)
    type = FmrbSpxApp.read_i32(FmrbSpxApp.type_out)
    return nil if type < 0
    src = FmrbSpxApp.read_i32(FmrbSpxApp.src_out)
    { type: type, src_pid: src, data: data }
  end

  def _dispatch_message(msg)
    t = msg[:type]
    if t == FmrbConst::MSG_TYPE_HID_EVENT
      ev = _parse_hid_event(msg[:data])
      _dispatch_event(ev) if ev
    elsif t == FmrbConst::MSG_TYPE_APP_CONTROL
      _dispatch_control(msg[:data])
    end
  end

  # A pointer's place comes in window coordinates; x and y are put in the
  # area the app draws in (the origin of @gfx), wx and wy keep the window's.
  # Same as app.c for the mruby base.
  def _event_ox
    g = @gfx
    g ? g.origin_x : 0
  end

  def _event_oy
    g = @gfx
    g ? g.origin_y : 0
  end

  # Parse a raw HID event payload into the same symbol-keyed Hash the mruby C
  # dispatcher built (fmrb_hid_msg.h layouts). Returns nil for unknown/short.
  def _parse_hid_event(data)
    return nil if data.bytesize < 1
    subtype = data.getbyte(0)
    case subtype
    when 1, 2  # KEY_DOWN / KEY_UP
      return nil if data.bytesize < 5
      { type: (subtype == 1 ? :key_down : :key_up),
        keycode: data.getbyte(1),
        scancode: data.getbyte(2),
        modifier: data.getbyte(3),
        character: data.getbyte(4) }
    when 4, 5  # MOUSE_BUTTON_DOWN / UP
      return nil if data.bytesize < 6
      wx = SpxBytes.u16(data, 2)
      wy = SpxBytes.u16(data, 4)
      { type: (subtype == 4 ? :mouse_down : :mouse_up),
        button: data.getbyte(1),
        x: wx - _event_ox, y: wy - _event_oy, wx: wx, wy: wy }
    when 3  # MOUSE_MOVE (kernel sends 6-byte [subtype,button,x_lo,x_hi,y_lo,y_hi])
      return nil if data.bytesize < 6
      wx = SpxBytes.u16(data, 2)
      wy = SpxBytes.u16(data, 4)
      { type: :mouse_move, x: wx - _event_ox, y: wy - _event_oy, wx: wx, wy: wy }
    when 10  # MOUSE_WHEEL (notches in the button slot, signed)
      return nil if data.bytesize < 6
      d = data.getbyte(1)
      d -= 256 if d > 127
      wx = SpxBytes.u16(data, 2)
      wy = SpxBytes.u16(data, 4)
      { type: :mouse_wheel, delta: d,
        x: wx - _event_ox, y: wy - _event_oy, wx: wx, wy: wy }
    when 6, 7  # GAMEPAD_BUTTON_DOWN / UP
      return nil if data.bytesize < 3
      { type: (subtype == 6 ? :gamepad_down : :gamepad_up),
        gamepad_id: data.getbyte(1),
        button: data.getbyte(2) }
    when 9  # KANA_MODE (JP layout: kana input turned on/off or switched)
      return nil if data.bytesize < 2
      { type: :kana_mode, mode: data.getbyte(1) }
    when 8  # GAMEPAD_AXIS
      return nil if data.bytesize < 5
      { type: :gamepad_axis,
        gamepad_id: data.getbyte(1),
        axis: data.getbyte(2),
        value: SpxBytes.i16(data, 3) }
    else
      nil
    end
  end

  def _dispatch_control(data)
    h = MessagePack.unpack(data)
    return unless h.is_a?(Hash)
    cmd = h["cmd"]
    return unless cmd.is_a?(String)
    if cmd == "resize"
      w = h["width"]
      ht = h["height"]
      if w.is_a?(Integer) && ht.is_a?(Integer)
        # A runtime window <-> fullscreen switch carries the new mode (P2's
        # fmrb_app_set_fullscreen); a plain resize omits it and stays windowed.
        # The user area follows: fullscreen has no title bar and no border.
        fs = h["fullscreen"]
        @_fullscreen = (fs == true) unless fs.nil?
        @window_width = w
        @window_height = ht
        # the area, the origin and the sprite clip the backend dropped
        _layout_user_area
        on_resize(w, ht)
      end
    elsif cmd == "moved"
      # The kernel dragged the window; where it ended (no hook). Same as the
      # mruby base, which reads it from the context.
      mx = h["x"]
      my = h["y"]
      @pos_x = mx if mx.is_a?(Integer)
      @pos_y = my if my.is_a?(Integer)
    elsif cmd == "quit_request" || cmd == "long_press"
      _handle_system_control(h)
    elsif cmd == "suspend" || cmd == "resume" || cmd == "stop" || cmd == "clear_and_stop"
      _handle_system_control(h)
    else
      on_control(h)
    end
  end

  def _handle_system_control(msg)
    case msg["cmd"]
    when "suspend"
      @_suspended = true
      on_suspend
      Log.info("App #{@_name} suspended")
    when "resume"
      @_suspended = false
      on_resume
      Log.info("App #{@_name} resumed")
    when "stop"
      Log.info("App #{@_name} received stop command")
      stop
    when "clear_and_stop"
      Log.info("App #{@_name} clearing canvas and stopping")
      if @gfx
        @gfx.clear(0x00)
        @gfx.present
      end
      stop
    when "quit_request"
      # Ctrl+Q on a built-in app: the kernel asks instead of stopping it, so an
      # app holding unsaved state can put a question to the user first (P2).
      on_quit_request
    when "long_press"
      # A left press held still for a second on this frameless window. Same
      # as the mruby base.
      if @_frameless && !@_fullscreen
        lx = msg["x"]
        ly = msg["y"]
        # a frameless window's area is the whole window: x is wx
        px = lx.is_a?(Integer) ? lx : 0
        py = ly.is_a?(Integer) ? ly : 0
        on_frameless_right_click({ type: :long_press, button: 1,
                                   x: px, y: py, wx: px, wy: py })
      end
    end
  end

  # Ctrl+Q. Override to confirm before closing; the default is to close.
  def on_quit_request
    Log.info("App #{@_name} quit request")
    stop
  end

  # ---- timers (Ruby-side; C cannot call a Ruby block) ----
  # NOTE: the mruby FmrbApp#set_timer was a non-functional stub. This gives a
  # working implementation; when unused, @_timers stays empty and _run_timers
  # is a no-op, so no behavior diverges for apps that never call set_timer.
  def set_timer(interval, &blk)
    id = (@_timer_seq ||= 0) + 1
    @_timer_seq = id
    @_timers << { id: id, at: Machine.board_millis + interval, interval: interval, blk: blk }
    id
  end

  def clear_timer(timer_id)
    @_timers.reject! { |t| t[:id] == timer_id } if @_timers
    nil
  end

  # Runs on every turn of the app loop, so it is written to cost nothing when
  # nothing is due: no blocks (passing one costs ~0.4 ms here) and no arrays
  # until there is actually a timer to fire.
  #
  # The split is explicit rather than `due, rest = ...partition` -- Spinel
  # cannot multi-assign from a partition on a poly (Hash-element) array.
  def _run_timers
    timers = @_timers
    return if timers.nil?
    count = timers.size
    return if count == 0

    now = Machine.board_millis
    i = 0
    due_count = 0
    while i < count
      due_count += 1 if timers[i][:at] <= now
      i += 1
    end
    return if due_count == 0

    due = []
    keep = []
    i = 0
    while i < count
      t = timers[i]
      if t[:at] <= now
        due << t
      else
        keep << t
      end
      i += 1
    end
    # Swap the list in before running anything: a callback that arms a new
    # timer has to land in the list that survives, not in the one being
    # replaced.
    @_timers = keep
    i = 0
    while i < due.size
      blk = due[i][:blk]
      blk.call if blk
      i += 1
    end
  end

  def subscribe(topic)
    send_message(FmrbConst::PROC_ID_KERNEL, FmrbConst::MSG_TYPE_APP_CONTROL,
      { "cmd" => "subscribe", "topic" => topic })
  end

  def unsubscribe(topic)
    send_message(FmrbConst::PROC_ID_KERNEL, FmrbConst::MSG_TYPE_APP_CONTROL,
      { "cmd" => "unsubscribe", "topic" => topic })
  end

  def publish(topic, data = nil)
    send_message(FmrbConst::PROC_ID_KERNEL, FmrbConst::MSG_TYPE_APP_CONTROL,
      { "cmd" => "publish", "topic" => topic, "data" => data })
  end

  def request_file_select(mode = "open", dir: "")
    return request_file_select_raw(mode) if dir.empty?
    send_message(FmrbConst::PROC_ID_KERNEL, FmrbConst::MSG_TYPE_APP_CONTROL,
      { "cmd" => "file_select", "mode" => mode, "dir" => dir })
    nil
  end

  def request_file_select_raw(mode)
    FmrbBoundary.fmrb_bnd_app_request_file_select_raw(mode, mode.bytesize)
    nil
  end

  # Run a file, replacing the instance this app started last time (editor F5).
  def request_run(path, prev_pid = nil)
    request_run_raw(path, prev_pid.nil? ? -1 : prev_pid)
  end

  def request_run_raw(path, prev_pid)
    FmrbBoundary.fmrb_bnd_app_request_run_raw(path, path.bytesize, prev_pid)
    nil
  end

  # An app's checkpoint image (doc/checkpoint) is for apps on the mruby VM
  # only (D16): here the answer is always why not, as the mruby side answers
  # when it cannot ask.
  def checkpoint(restart: false)
    "only an app on the mruby VM can be written"
  end

  # Ask the kernel to switch this app between windowed and fullscreen (P2). The
  # VM keeps running; the answer arrives as on_resize with @_fullscreen and the
  # user area already updated.
  def request_fullscreen(on)
    FmrbBoundary.fmrb_bnd_app_request_fullscreen(on ? 1 : 0)
    nil
  end

  def toggle_fullscreen
    request_fullscreen(!@_fullscreen)
  end

  # FmrbGfx#sync_file's transfer (size + CRC32) for an app with no canvas.
  # Same as the mruby base. The boundary's gfx function is the one there is;
  # it does not use the drawer, so none is passed (-1).
  def sync_file(path, dest: nil)
    s = path.to_s
    d = (dest || path).to_s
    FmrbBoundary.fmrb_bnd_gfx_sync_file_raw(-1, s, s.bytesize, d, d.bytesize) == 1
  end

  def send_message(dest_pid, msg_type, data)
    binary_data = MessagePack.pack(data)
    _send_message(dest_pid, msg_type, binary_data)
  end

  def set_window_position(x, y)
    _set_window_param(:pos_x, x)
    _set_window_param(:pos_y, y)
    @gfx.present if @gfx
    self
  end

  def create_canvas_gfx(width:, height:, z_offset: 1, transparent: false, transparent_color: 0)
    id = _create_canvas(width, height, z_offset, transparent ? 1 : 0, transparent_color)
    FmrbGfx.new(id, width: width, height: height)
  end

  def delete_canvas_gfx(gfx)
    _delete_canvas(gfx.canvas_id)
  end

  def destroy
    Log.debug("destroy() called")
    begin
      # Same as the mruby base: reaching destroy means stop was called.
      exit_data = MessagePack.pack({ "cmd" => "exit", "expected" => true })
      _send_message(0, FmrbConst::MSG_TYPE_APP_CONTROL, exit_data)
    rescue => e
      Log.error("Failed to send exit notification: #{e}")
    end
    if @gfx
      @gfx.destroy
      @gfx = nil
    end
    on_destroy
    _cleanup
  end

  def start
    Log.debug("start() called")
    @_running = true
    on_create
    main_loop
    destroy
  end

  # Same contract as FmrbApp#stop in the mruby base: every intended end goes
  # through here, and marking it is what lets the kernel tell an app that was
  # asked to stop from one that died.
  def stop
    @_running = false
    FmrbSpxApp.fmrb_spx_app_mark_expected_stop
    nil
  end

  # ---- instance FFI wrappers (were C methods in app.c) ----
  def _send_message(dest_pid, msg_type, data)
    s = data.to_s
    FmrbSpxApp.fmrb_spx_app_send_message(dest_pid, msg_type, s, s.bytesize) == 1
  end

  def _set_window_param(param, value)
    which = param == :pos_y ? 1 : 0
    FmrbSpxApp.fmrb_spx_app_set_window_param(which, value)
    # The readers follow, as the mruby binding sets them.
    if which == 1
      @pos_y = value
    else
      @pos_x = value
    end
    self
  end

  def _is_file_app
    FmrbSpxApp.fmrb_spx_app_is_file_app == 1
  end

  def _create_canvas(w, h, z_offset, use_transparent, transparent_color)
    FmrbSpxApp.fmrb_spx_app_create_canvas(w, h, z_offset, use_transparent, transparent_color)
  end

  def _delete_canvas(canvas_id)
    FmrbSpxApp.fmrb_spx_app_delete_canvas(canvas_id)
    nil
  end

  def _cleanup
    FmrbSpxApp.fmrb_spx_app_cleanup
    nil
  end

  # Collect while this app waits in _spin (FmrbApp#idle_gc= in the mruby base).
  #
  # There is nothing to turn on here: Spinel's collector is not incremental
  # and has no scheduler-driven mode or step limit, so it never runs inside
  # _spin. The setter is kept so an app that asks for it (system_desktop does)
  # compiles and behaves the same on both engines, and #idle_gc answers
  # honestly with false. Apps that need to reclaim a burst call FmrbApp.gc.
  def idle_gc=(enable)
    @_idle_gc = false
    nil
  end

  def idle_gc
    false
  end

  # Force a full GC on this task's Spinel heap.
  def self.gc
    FmrbSpxApp.fmrb_spx_app_gc
  end

  # The caller's own process id (the number ps reports as :id), -1 outside an
  # app.
  def self.pid
    FmrbBoundary.fmrb_bnd_app_pid
  end

  # The file this app was started from ("" for one built into the firmware).
  def self.script_path
    FmrbBoundary.fmrb_spx_b_app_script_path.to_s
  end

  # Microseconds since boot, for timing short sections (the boundary's, 64
  # bits).
  def self.uptime_us
    FmrbBoundary.fmrb_bnd_app_uptime_us
  end

  def self.uptime_ms
    FmrbBoundary.fmrb_bnd_app_uptime_ms
  end

  # Bytes that can still be written where path lives, nil when unknown (the
  # same answer as the mruby binding).
  def self.free_bytes(path)
    FmrbFile.free_bytes(path)
  end

  # Post a notice to the PC's notification list (the native program only;
  # false elsewhere).
  def self.notify(summary, body = "")
    notify_raw(summary.to_s, body.to_s)
  end

  def self.notify_raw(summary, body)
    FmrbBoundary.fmrb_bnd_app_notify_raw(summary, summary.bytesize, body, body.bytesize) == 1
  end

  # Linux commands in a terminal (the Shell's; doc/linux_native), the same
  # calls as the mruby binding: linux_available? says whether this machine
  # runs them; linux_start(cmd, cwd, cols, rows) gives a handle (raises when
  # it cannot start); linux_read the output so far ("" none yet, nil once it
  # ended); linux_exit_code nil while it runs.
  LINUX_SIGNALS = [:int, :term, :kill, :hup]
  LINUX_RUNNING = -1000000   # FMRB_SPX_APP_LINUX_RUNNING (fmrb_spx_app.h)

  def self.linux_available?
    FmrbBoundary.fmrb_bnd_app_linux_available == 1
  end

  def self.linux_start(cmd, cwd, cols, rows)
    c = cmd.nil? ? "" : cmd.to_s
    d = cwd.to_s
    id = FmrbSpxApp.fmrb_spx_app_linux_start(cmd.nil? ? 0 : 1, c, c.bytesize, d, d.bytesize, cols, rows)
    if id < 0
      why = FmrbSpxApp.fmrb_spx_app_linux_last_error.to_s
      raise RuntimeError, (why.empty? ? "cannot start" : why)
    end
    id
  end

  def self.linux_read(id)
    buf = FmrbSpxApp.fmrb_spx_app_linux_read(id)
    return nil if FmrbSpxApp.fmrb_spx_app_linux_read_ended == 1
    buf
  end

  def self.linux_write(id, str)
    s = str.to_s
    FmrbSpxApp.fmrb_spx_app_linux_write(id, s, s.bytesize)
  end

  def self.linux_signal(id, sig)
    i = 0
    while i < LINUX_SIGNALS.size
      return FmrbSpxApp.fmrb_spx_app_linux_signal(id, i) == 1 if LINUX_SIGNALS[i] == sig
      i += 1
    end
    false
  end

  def self.linux_exit_code(id)
    code = FmrbSpxApp.fmrb_spx_app_linux_exit_code(id)
    code == LINUX_RUNNING ? nil : code
  end

  def self.linux_resize(id, cols, rows)
    FmrbSpxApp.fmrb_spx_app_linux_resize(id, cols, rows) == 1
  end

  def self.linux_close(id)
    FmrbSpxApp.fmrb_spx_app_linux_close(id)
    nil
  end

  # ---- class methods (were C class methods; parse packed :binstr records) ----
  def self.ps
    buf = FmrbSpxApp.fmrb_spx_app_ps
    # FMRB_SPX_APP_PS_RECORD_SIZE (fmrb_spx_app.h)
    count = buf.bytesize / 64
    list = []
    i = 0
    while i < count
      b = i * 64
      list << {
        id: buf.getbyte(b + 0),
        state: buf.getbyte(b + 1),
        type: buf.getbyte(b + 2),
        vm_type: buf.getbyte(b + 3),
        gen: SpxBytes.u32(buf, b + 4),
        stack_water: SpxBytes.u32(buf, b + 8),
        mem_total: SpxBytes.u32(buf, b + 12),
        mem_used: SpxBytes.u32(buf, b + 16),
        mem_free: SpxBytes.u32(buf, b + 20),
        mem_frag: SpxBytes.i32(buf, b + 24),
        name: SpxBytes.read_name(buf, b + 28, 32),
        headless: buf.getbyte(b + 60) != 0,
      }
      i += 1
    end
    list
  end

  def self.heap_info
    buf = FmrbSpxApp.fmrb_spx_app_heap_info
    {
      free: SpxBytes.u32(buf, 0),
      total: SpxBytes.u32(buf, 4),
      min_free: SpxBytes.u32(buf, 8),
      largest_block: SpxBytes.u32(buf, 12),
      iram_free: SpxBytes.u32(buf, 16),
      iram_total: SpxBytes.u32(buf, 20),
    }
  end

  # Percent of this VM's pool in use (-1 when unavailable), matching the mruby
  # FmrbApp.pool_usage so app-side logging reads the same on both engines.
  def self.pool_usage
    FmrbSpxApp.fmrb_spx_app_pool_usage
  end

  # Bytes of this VM's pool in use (-1 when unavailable), matching the mruby
  # FmrbApp.pool_used. The launcher's rescan logs the difference across a
  # scan, which a percent cannot show.
  def self.pool_used
    FmrbSpxApp.fmrb_spx_app_pool_used
  end

  # The boundary's record (FmrbApp::sys_pool_info): five u32.
  def self.sys_pool_info
    buf = FmrbBoundary.fmrb_spx_b_app_sys_pool_info
    {
      total: SpxBytes.u32(buf, 0),
      used: SpxBytes.u32(buf, 4),
      free: SpxBytes.u32(buf, 8),
      used_blocks: SpxBytes.u32(buf, 12),
      free_blocks: SpxBytes.u32(buf, 16),
    }
  end

  # The boundary's record (FmrbApp::gfx_stats): two u32.
  def self.gfx_stats
    buf = FmrbBoundary.fmrb_spx_b_app_gfx_stats
    { cmds: SpxBytes.u32(buf, 0), presents: SpxBytes.u32(buf, 4) }
  end

  # The boundary's record (FmrbApp::wasm_stats): u8 running, apps, modules,
  # u16 natives, then four u32.
  def self.wasm_stats
    buf = FmrbBoundary.fmrb_spx_b_app_wasm_stats
    {
      running: buf.getbyte(0),
      apps: buf.getbyte(1),
      modules: buf.getbyte(2),
      natives: SpxBytes.u16(buf, 3),
      pool_total: SpxBytes.u32(buf, 5),
      pool_used: SpxBytes.u32(buf, 9),
      pool_high: SpxBytes.u32(buf, 13),
      traps: SpxBytes.u32(buf, 17),
    }
  end

  # The boundary's record (FmrbApp::wasm_app_stats): six u32; nil when pid
  # is not a wasm app.
  def self.wasm_app_stats(pid)
    buf = FmrbBoundary.fmrb_spx_b_app_wasm_app_stats(pid)
    return nil if buf.bytesize < 24
    {
      pages: SpxBytes.u32(buf, 0),
      max_pages: SpxBytes.u32(buf, 4),
      binary_size: SpxBytes.u32(buf, 8),
      hook_us: SpxBytes.u32(buf, 12),
      hook_max_us: SpxBytes.u32(buf, 16),
      calls: SpxBytes.u32(buf, 20),
    }
  end

  def self.last_error
    buf = FmrbSpxApp.fmrb_spx_app_last_error
    return nil if buf.bytesize == 0
    { name: SpxBytes.read_name(buf, 0, 64), error: SpxBytes.read_name(buf, 64, 112) }
  end

  def self.config(section)
    s = section.to_s
    buf = FmrbSpxApp.fmrb_spx_app_config(s, s.bytesize)
    return nil if buf.bytesize == 0
    off = 0
    table_count = buf.getbyte(off)
    off += 1
    tables = []
    t = 0
    while t < table_count
      kv_count = buf.getbyte(off)
      off += 1
      h = {}
      k = 0
      while k < kv_count
        klen = buf.getbyte(off)
        off += 1
        key = SpxBytes.slice(buf, off, klen)
        off += klen
        vlen = SpxBytes.u16(buf, off)
        off += 2
        val = SpxBytes.slice(buf, off, vlen)
        off += vlen
        h[key] = val
        k += 1
      end
      tables << h
      t += 1
    end
    tables
  end

  # The machine's clipboard (doc/linux_native L12a), the same as the mruby
  # FmrbApp's (lib/gems/picoruby-fmrb-app): the text every app shares, at
  # most limit bytes when limit > 0 (cut before a character that would not
  # fit whole); set_clipboard is false when over the maximum (64 KB);
  # clipboard_gen counts the changes. set_clipboard and clipboard_gen are the
  # boundary's. clipboard_raw reads the text in pieces of its own, again if it
  # changed meanwhile: the boundary's Spinel adaptor gives at most 256 bytes.
  def self.clipboard(limit = 0)
    clipboard_raw(limit)
  end

  def self.clipboard_raw(limit)
    tries = 0
    while tries < 4
      gen = FmrbBoundary.fmrb_bnd_app_clipboard_gen
      out = ""
      off = 0
      loop_on = true
      while loop_on
        part = FmrbSpxApp.fmrb_spx_app_clipboard_chunk(off, limit)
        n = part.bytesize
        if n == 0
          loop_on = false
        else
          out = out + part
          off += n
        end
      end
      return out if FmrbBoundary.fmrb_bnd_app_clipboard_gen == gen
      tries += 1
    end
    ""
  end

  def self.set_clipboard(text)
    FmrbBoundary.fmrb_bnd_app_set_clipboard(text, text.bytesize) == 1
  end

  def self.clipboard_gen
    FmrbBoundary.fmrb_bnd_app_clipboard_gen
  end

  # UI language ("en" / "ja"). Read at run time rather than from FmrbConst:
  # that table is generated when the Spinel program is compiled, and the
  # language is a setting the Config app changes.
  def self.language
    FmrbBoundary.fmrb_spx_b_app_language.to_s
  end

  # Kana input mode: 0 = off, 1 = hiragana, 2 = katakana. Behind the
  # clickable mode indicators.
  def self.set_kana_mode(mode)
    FmrbSpxApp.fmrb_spx_app_set_kana_mode(mode)
    nil
  end

  # Where the app's text cursor is (canvas coordinates, h the line's height;
  # 0 = no text input now), for a PC's IME. Nothing on the devices.
  def self.set_text_cursor(x, y, h)
    FmrbBoundary.fmrb_bnd_app_set_text_cursor(x, y, h)
    nil
  end

  # The machine-wide mute (doc/reference/audio_output.md), applied at the output stage;
  # set_audio_mute saves the setting.
  def self.audio_muted?
    FmrbBoundary.fmrb_bnd_app_audio_muted == 1
  end

  # Whether the entry at a virtual path cannot be deleted or renamed (the
  # native build's distribution tree and /mnt/root; false on the devices).
  def self.path_read_only?(path)
    FmrbFile.path_read_only?(path)
  end

  # An app's metadata as the spawner reads it: its .app.toml, or the
  # "#---fmrb" comment of its .rb when there is no .app.toml.
  # String keys and values (an array's items joined by a space); nil when the
  # file has neither form. Same answer as the mruby binding.
  def self.app_meta(path)
    s = path.to_s
    buf = FmrbSpxApp.fmrb_spx_app_meta(s, s.bytesize)
    return nil if buf.bytesize == 0
    count = buf.getbyte(0)
    off = 1
    h = {}
    i = 0
    while i < count
      klen = buf.getbyte(off)
      off += 1
      key = SpxBytes.slice(buf, off, klen)
      off += klen
      vlen = SpxBytes.u16(buf, off)
      off += 2
      h[key] = SpxBytes.slice(buf, off, vlen)
      off += vlen
      i += 1
    end
    h
  end

  # Move app pid to another machine over Asterism (its node ID), as the
  # mruby binding: hold ms the app waits there (0: the kernel's default); nil
  # when asked (the answer comes as "checkpoint_result"), else why not.
  def self.move(pid, to, hold: 0)
    s = to.to_s
    why = FmrbSpxApp.fmrb_spx_app_move(pid, s, s.bytesize, hold)
    why.empty? ? nil : why
  end

  # Ask for app pid's checkpoint image, as the mruby binding (an app on the
  # mruby VM writes it; with restart the kernel starts the image again): nil
  # when asked (the answer comes as "checkpoint_result"), else why not.
  def self.checkpoint(pid, restart: false)
    why = FmrbSpxApp.fmrb_spx_app_checkpoint(pid, restart ? 1 : 0)
    why.empty? ? nil : why
  end

  # Volume step 0-10 (0 = silence); independent of the mute.
  def self.audio_volume
    FmrbBoundary.fmrb_bnd_app_audio_volume
  end

  # The boundary's record (FmrbApp::wallclock): year u16, then five u8.
  def self.wallclock
    buf = FmrbBoundary.fmrb_spx_b_app_wallclock
    return nil if buf.bytesize < 7
    {
      year: SpxBytes.u16(buf, 0),
      month: buf.getbyte(2),
      day: buf.getbyte(3),
      hour: buf.getbyte(4),
      minute: buf.getbyte(5),
      second: buf.getbyte(6),
    }
  end

  def self._decode_wallclock(buf)
    {
      year: SpxBytes.u16(buf, 0),
      month: SpxBytes.u16(buf, 2),
      day: SpxBytes.u16(buf, 4),
      hour: SpxBytes.u16(buf, 6),
      minute: SpxBytes.u16(buf, 8),
      second: SpxBytes.u16(buf, 10),
    }
  end

  def self.enable_cursor
    FmrbSpxApp.fmrb_spx_app_enable_cursor
    nil
  end

  def self.set_cursor_visible(visible)
    FmrbSpxApp.fmrb_spx_app_set_cursor_visible(visible ? 1 : 0)
    nil
  end

  # The battery's charge in percent, nil without a value.
  def self.battery_level
    b = FmrbBoundary.fmrb_bnd_app_battery_level
    return nil if b < 0
    b
  end

  def self.battery_charging?
    FmrbBoundary.fmrb_bnd_app_battery_charging == 1
  end

  # The native compositor's CRT look (doc/web_crt, C5), "" where it cannot be
  # drawn.
  def self.crt_state
    FmrbBoundary.fmrb_spx_b_app_crt_state.to_s
  end

  def self.wifi_connected?
    FmrbBoundary.fmrb_bnd_app_wifi_connected == 1
  end

  # Process-set generation: bumped by the kernel on every state transition, so
  # a 1Hz poll can skip the allocating ps call while nothing changed.
  def self.ps_gen
    FmrbBoundary.fmrb_bnd_app_ps_gen
  end

  def self.wifi_info
    buf = FmrbSpxApp.fmrb_spx_app_wifi_info
    return nil if buf.bytesize == 0
    {
      connected: buf.getbyte(0) != 0,
      ip: SpxBytes.read_name(buf, 1, 16),
      ssid: SpxBytes.read_name(buf, 17, 33),
      hostname: SpxBytes.read_name(buf, 50, 32),
    }
  end

  def self._clear_cache(path)
    s = path.to_s
    buf = FmrbSpxApp.fmrb_spx_app_clear_cache(s, s.bytesize)
    {
      ok: buf.getbyte(0) != 0,
      deleted: SpxBytes.u32(buf, 1),
      status: SpxBytes.i32(buf, 5),
    }
  end

  def self.usb_devices
    buf = FmrbSpxApp.fmrb_spx_app_usb_devices
    count = buf.bytesize / 10
    list = []
    i = 0
    while i < count
      b = i * 10
      list << {
        type: _usb_type_str(buf.getbyte(b + 0)),
        layout_valid: buf.getbyte(b + 1) != 0,
        vid: SpxBytes.u16(buf, b + 2),
        pid: SpxBytes.u16(buf, b + 4),
        addr: buf.getbyte(b + 6),
        slot: buf.getbyte(b + 7),
        report_len: SpxBytes.u16(buf, b + 8),
      }
      i += 1
    end
    list
  end

  def self._usb_type_str(code)
    case code
    when 1 then "KBD"
    when 2 then "MOUSE"
    when 3 then "GAMEPAD"
    else "OTHER"
    end
  end

  def self.hid_raw_subscribe(slot)
    FmrbSpxApp.fmrb_spx_app_hid_raw_subscribe(slot) == 1
  end

  def self.hid_raw_unsubscribe(slot)
    FmrbSpxApp.fmrb_spx_app_hid_raw_unsubscribe(slot) == 1
  end
end

# The machine's settings and services (doc/codebase_tidy T5), as the mruby
# FmrbSystem (lib/gems/picoruby-fmrb-app). Reading the state stays on FmrbApp.
module FmrbSystem
  # The Linux PC's applications for the launcher (doc/linux_native L9b): only
  # the native program as the compositor has them, and its desktop is the
  # mruby one (lib/gems/picoruby-fmrb-app: FmrbSystem.linux_apps). A Spinel
  # desktop answers as every machine without them does.
  def self.linux_apps(mode, lang)
    ""
  end

  def self.linux_launch(id)
    -1
  end

  # Opening a file in a Linux application (L11): the same, none here.
  def self.linux_handlers(path)
    ""
  end

  def self.linux_open(id, path)
    ""
  end

  def self.set_audio_mute(on)
    FmrbSpxApp.fmrb_spx_app_set_audio_mute(on ? 1 : 0)
    nil
  end

  def self.set_audio_volume(step)
    FmrbSpxApp.fmrb_spx_app_set_audio_volume(step)
    nil
  end

  # Apply a volume without saving it (Config's live preview).
  def self.preview_audio_volume(step)
    FmrbSpxApp.fmrb_spx_app_preview_audio_volume(step)
    nil
  end

  # The caller wrote the mute and volume into system_conf itself.
  def self.audio_conf_saved
    FmrbSpxApp.fmrb_spx_app_audio_conf_saved
    nil
  end

  # The release build's WiFi remote control (Config, doc/remote_guard G2):
  # -1 not here (a development build, or no server), 0 off, 1 on (kept
  # across restarts until turned off).
  def self.remote_access
    FmrbSpxApp.fmrb_spx_app_remote_access
  end

  # The pairing number to show while "Pair a PC" is open, -1 when there is
  # none, -2 when wrong numbers locked it.
  def self.remote_access_code
    FmrbSpxApp.fmrb_spx_app_remote_access_code
  end

  def self.set_remote_access(on)
    FmrbSpxApp.fmrb_spx_app_set_remote_access(on ? 1 : 0)
    nil
  end

  # Open or close "Pair a PC": new PCs pair only while it is open.
  def self.set_remote_pairing(on)
    FmrbSpxApp.fmrb_spx_app_set_remote_pairing(on ? 1 : 0)
    nil
  end

  # How many PCs hold a token.
  def self.remote_access_paired
    FmrbSpxApp.fmrb_spx_app_remote_access_paired
  end

  def self.revoke_remote_access
    FmrbSpxApp.fmrb_spx_app_revoke_remote_access != 0
  end

  # Remote desktop video going out: 0 = none, 1 = MJPEG, 2 = H.264.
  def self.rd_stream_state
    FmrbSpxApp.fmrb_spx_app_rd_stream_state
  end

  def self.set_wallclock(year, month, day, hour, minute, second)
    buf = FmrbSpxApp.fmrb_spx_app_set_wallclock(year, month, day, hour, minute, second)
    return nil if buf.bytesize == 0
    FmrbApp._decode_wallclock(buf)
  end

  def self.reboot
    FmrbSpxApp.fmrb_spx_app_reboot
    nil
  end

  # The OS services' power menu (doc/linux_native L6), as the mruby
  # FmrbSystem's (lib/gems/picoruby-fmrb-app): power_actions lists what this
  # machine offers ([:reset] on a device, [] in the simulation and the
  # browser), power(action) does one of them (false when not offered).
  # FmrbApp.battery_level reads the charge.
  POWER_ACTION_NAMES = [:reset, :exit, :power_off, :restart, :suspend, :lock]

  def self.power_actions
    bits = FmrbSpxApp.fmrb_spx_app_power_actions
    out = []
    i = 0
    while i < POWER_ACTION_NAMES.size
      out << POWER_ACTION_NAMES[i] if (bits & (1 << i)) != 0
      i += 1
    end
    out
  end

  def self.power(action)
    i = 0
    while i < POWER_ACTION_NAMES.size
      return FmrbSpxApp.fmrb_spx_app_power(1 << i) == 1 if POWER_ACTION_NAMES[i] == action
      i += 1
    end
    false
  end

  # The Wi-Fi page's text (doc/wifi_settings): the same source as the mruby
  # binding, so a Spinel desktop on a device with Wi-Fi offers the Wi-Fi
  # window in its Network dialog too. "" where the network is not chosen
  # here (the simulation, the browser).
  def self.wifi_networks(scan = false)
    FmrbSpxApp.fmrb_spx_app_wifi_networks(scan ? 1 : 0)
  end

  # Join, leave and forget a network, Bluetooth's power and a device's link:
  # the same calls as the mruby binding (fmrb_platform_sys.h), false where
  # this machine cannot (the simulation, the browser).
  def self.wifi_connect(ssid, password = "")
    s = ssid.to_s
    pw = password.to_s
    FmrbSpxApp.fmrb_spx_app_wifi_connect(s, s.bytesize, pw, pw.bytesize) == 1
  end

  def self.wifi_disconnect
    FmrbSpxApp.fmrb_spx_app_wifi_disconnect == 1
  end

  def self.wifi_forget(ssid)
    s = ssid.to_s
    FmrbSpxApp.fmrb_spx_app_wifi_forget(s, s.bytesize) == 1
  end

  def self.bt_power(on)
    FmrbSpxApp.fmrb_spx_app_bt_power(on ? 1 : 0) == 1
  end

  def self.bt_connect(addr, on)
    s = addr.to_s
    FmrbSpxApp.fmrb_spx_app_bt_connect(s, s.bytesize, on ? 1 : 0) == 1
  end

  # The PC's settings and notices (doc/linux_native L14): only the native
  # program has them, and its desktop is the mruby one. A Spinel desktop
  # answers as every machine without them does: "" for the texts, -1 for
  # notices_gen, false for opening the PC's settings window.

  def self.bt_devices
    ""
  end

  def self.notices_gen
    -1
  end

  def self.notices
    ""
  end

  def self.notice_dismiss(id)
    nil
  end

  def self.linux_settings(page)
    false
  end

  def self.ble_start
    FmrbSpxApp.fmrb_spx_app_ble_start != 0
  end

  # BLE host UI state, 0 = off (same source as the mruby binding).
  def self.ble_state
    FmrbSpxApp.fmrb_spx_app_ble_state
  end

  # The BLE settings window (doc/ruby_asterism/report/cf2.md): open it for
  # seconds (0 closes), seconds left; same source as the mruby binding.
  def self.ble_settings_window(seconds)
    FmrbSpxApp.fmrb_spx_app_ble_settings_window(seconds)
  end

  def self.ble_settings_left
    FmrbSpxApp.fmrb_spx_app_ble_settings_left
  end
end
