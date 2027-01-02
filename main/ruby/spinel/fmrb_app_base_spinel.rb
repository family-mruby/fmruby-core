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
# and right after it fmrb_gen/fmrb_boundary_wrap.rb: the boundary methods that
# only pass their arguments on to FmrbBoundary, generated from sig/ by
# tools/boundary/gen.rb (doc/archive/app_base_unify B3). Only methods with Ruby of
# their own are written here.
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

  def self.set_i32(s, off, v)
    s.setbyte(off, v & 0xFF)
    s.setbyte(off + 1, (v >> 8) & 0xFF)
    s.setbyte(off + 2, (v >> 16) & 0xFF)
    s.setbyte(off + 3, (v >> 24) & 0xFF)
  end
end

# Graphics API: FFI reimplementation of gfx.c (C methods) + fmrb-gfx.rb (Ruby
# wrapper). The methods written in Ruby alone are the gem's fmrb-gfx-common.rb,
# which gen_app_combined takes in after this file. The canvas id is a plain instance variable (no boxed mrb_gfx_data).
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

  # OS_VERSION as shown to people: a trial build of the browser studio adds
  # "(dev <commit>)". From the C side, since the generated constants are
  # shared by the native program and the browser build.
  def self.os_version_label
    FmrbSpxApp.fmrb_spx_app_os_version_label
  end
end

# Per-app colour overrides: /home/colors.toml. The format and the module's
# shared part (names, shade, reading, writing, clearing) are in the gem's
# fmrb-colors-common.rb, which gen_app_combined takes in after this file.
# Only section and set are the Spinel base's own: there is no FmrbToml here,
# so a small line reader (the toml subset SvcConf.parse handles) reads the
# file and set edits it line by line. The mruby base's pair is in
# fmrb-colors.rb.
module FmrbColors
  # { "bg" => 0x24, ... } for one section; empty when there is nothing to say.
  def self.section(name)
    parse(read, name)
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

  # Line-level edits, so comments, other sections and unknown keys stay.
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

  # The area this FmrbGfx draws in (FmrbApp#_layout_user_area).
  def _set_origin(x, y, w, h)
    FmrbSpxGfx.fmrb_spx_gfx_drawer_set_origin(@d, x, y, w, h)
    self
  end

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

  # The records come as their packed bytes (fmrb_boundary.h); the methods
  # that only read one are generated (fmrb_gen/fmrb_boundary_wrap.rb,
  # doc/archive/app_base_unify B5). file_info is written here: its empty answer is
  # the record that says the file is not there.
  def file_status(path)
    s = path.to_s
    buf = FmrbBoundary.fmrb_spx_b_gfx_file_status(@d, s, s.bytesize)
    return { exists: false, size: 0 } if buf.bytesize < 5 || buf.getbyte(0) == 0
    { exists: true, size: SpxBytes.u32(buf, 1) }
  end

  # Play a file of concatenated JPEG frames into this canvas (Modern and the
  # hosted builds). Returns FmrbVideo or nil; nil means this backend cannot
  # play it.
  def video_open(path, x: 0, y: 0, fps: 15, loop: false)
    info = video_open_raw(path, x, y, fps, loop)
    return nil if info.nil?
    FmrbVideo.new(self, info[:width], info[:height])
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

  # ---- sprites: the app boundary's functions (SpriteImage / SpriteInstance
  # in fmrb-sprite.rb wrap them). Nothing raises: a negative number is the
  # firmware's error, as before. ----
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

  # ---- many lines (draw_lines) ----
  # The numbers go a command's worth at a time into a small String (17 lines
  # of one color, 15 with a color each: FMRB_GFX_LINES_MAX / _EACH_MAX), as
  # the mruby C method does, so no String the size of the list is made. The
  # counts are checked before anything is drawn.
  def draw_lines(coords, colors)
    len = coords.length
    if len % 4 != 0
      raise ArgumentError, "draw_lines: coords has #{len} numbers, not 4 a line"
    end
    n = len / 4
    max = FmrbBoundary.fmrb_bnd_gfx_draw_lines_max
    if n > max
      raise ArgumentError, "draw_lines: too many lines (#{n}, max #{max})"
    end
    if colors.is_a?(Array)
      if colors.length != n
        raise ArgumentError, "draw_lines: #{colors.length} colors for #{n} lines"
      end
      _draw_lines_each(coords, colors, n)
    else
      _draw_lines_one(coords, colors, n)
    end
    n
  end

  def _draw_lines_one(coords, color, n)
    col = "\x00" * 1
    col.setbyte(0, color & 0xFF)
    buf = "\x00" * (17 * 8)
    i = 0
    while i < n
      k = 0
      while k < 17 && i < n
        b = i * 4
        o = k * 8
        SpxBytes.set_i16(buf, o, coords[b])
        SpxBytes.set_i16(buf, o + 2, coords[b + 1])
        SpxBytes.set_i16(buf, o + 4, coords[b + 2])
        SpxBytes.set_i16(buf, o + 6, coords[b + 3])
        k += 1
        i += 1
      end
      FmrbBoundary.fmrb_bnd_gfx_draw_lines_raw(@d, buf, k * 8, col, 1)
    end
  end

  def _draw_lines_each(coords, colors, n)
    buf = "\x00" * (15 * 8)
    col = "\x00" * 15
    i = 0
    while i < n
      k = 0
      while k < 15 && i < n
        b = i * 4
        o = k * 8
        SpxBytes.set_i16(buf, o, coords[b])
        SpxBytes.set_i16(buf, o + 2, coords[b + 1])
        SpxBytes.set_i16(buf, o + 4, coords[b + 2])
        SpxBytes.set_i16(buf, o + 6, coords[b + 3])
        col.setbyte(k, colors[i] & 0xFF)
        k += 1
        i += 1
      end
      FmrbBoundary.fmrb_bnd_gfx_draw_lines_raw(@d, buf, k * 8, col, k)
    end
  end

  def draw_lines_raw(coords, colors)
    FmrbBoundary.fmrb_bnd_gfx_draw_lines_raw(@d, coords, coords.bytesize, colors, colors.bytesize)
  end

  # ---- many triangles (fill_triangles): 11 of one color or 10 with a color
  # each a command (FMRB_GFX_TRIANGLES_MAX / _EACH_MAX), as draw_lines ----
  def fill_triangles(coords, colors)
    len = coords.length
    if len % 6 != 0
      raise ArgumentError, "fill_triangles: coords has #{len} numbers, not 6 a triangle"
    end
    n = len / 6
    max = FmrbBoundary.fmrb_bnd_gfx_draw_lines_max
    if n > max
      raise ArgumentError, "fill_triangles: too many triangles (#{n}, max #{max})"
    end
    if colors.is_a?(Array)
      if colors.length != n
        raise ArgumentError, "fill_triangles: #{colors.length} colors for #{n} triangles"
      end
      _fill_triangles_each(coords, colors, n)
    else
      _fill_triangles_one(coords, colors, n)
    end
    n
  end

  def _fill_triangles_one(coords, color, n)
    col = "\x00" * 1
    col.setbyte(0, color & 0xFF)
    buf = "\x00" * (11 * 12)
    i = 0
    while i < n
      k = 0
      while k < 11 && i < n
        _put_triangle(buf, k * 12, coords, i * 6)
        k += 1
        i += 1
      end
      FmrbBoundary.fmrb_bnd_gfx_fill_triangles_raw(@d, buf, k * 12, col, 1)
    end
  end

  def _fill_triangles_each(coords, colors, n)
    buf = "\x00" * (10 * 12)
    col = "\x00" * 10
    i = 0
    while i < n
      k = 0
      while k < 10 && i < n
        _put_triangle(buf, k * 12, coords, i * 6)
        col.setbyte(k, colors[i] & 0xFF)
        k += 1
        i += 1
      end
      FmrbBoundary.fmrb_bnd_gfx_fill_triangles_raw(@d, buf, k * 12, col, k)
    end
  end

  def _put_triangle(buf, o, coords, b)
    j = 0
    while j < 6
      SpxBytes.set_i16(buf, o + j * 2, coords[b + j])
      j += 1
    end
  end

  def fill_triangles_raw(coords, colors)
    FmrbBoundary.fmrb_bnd_gfx_fill_triangles_raw(@d, coords, coords.bytesize, colors, colors.bytesize)
  end

  def self.draw_lines_max
    FmrbBoundary.fmrb_bnd_gfx_draw_lines_max
  end

  # ---- 3D lines (draw_mesh, draw_lines3d; FmrbGfx::Mesh, FmrbGfx::Camera3D
  # below) ----
  # The calculation is the firmware's (main/app/fmrb_boundary_gfx3d.c), as
  # for the mruby C methods (gfx3d.c): the shape and the camera are packed
  # Strings, the lines of draw_lines3d go 64 at a time into a small one.
  def self._g3d_pose(x, y, z, yaw, pitch, roll, scale, color)
    pose = "\x00" * 32
    SpxBytes.set_i32(pose, 0, FmrbGfx._g3d_num(x))
    SpxBytes.set_i32(pose, 4, FmrbGfx._g3d_num(y))
    SpxBytes.set_i32(pose, 8, FmrbGfx._g3d_num(z))
    SpxBytes.set_i32(pose, 12, FmrbGfx._g3d_num(yaw))
    SpxBytes.set_i32(pose, 16, FmrbGfx._g3d_num(pitch))
    SpxBytes.set_i32(pose, 20, FmrbGfx._g3d_num(roll))
    SpxBytes.set_i32(pose, 24, FmrbGfx._g3d_scale(scale))
    SpxBytes.set_i32(pose, 28, color.nil? ? -1 : (color & 0xFF))
    pose
  end

  def draw_mesh(mesh, cam, x, y, z, yaw: 0, pitch: 0, roll: 0, scale: 256, color: nil)
    pose = FmrbGfx._g3d_pose(x, y, z, yaw, pitch, roll, scale, color)
    c = cam._packed
    p = mesh._points
    e = mesh._edges
    k = mesh._colors
    u = mesh._cull
    n = FmrbBoundary.fmrb_bnd_gfx_draw_mesh_raw(@d, c, c.bytesize, p, p.bytesize, e, e.bytesize,
                                                k, k.bytesize, u, u.bytesize, pose, 32)
    raise RuntimeError, "draw_mesh failed" if n < 0
    n
  end

  # light: nil for the default, false for none, or [x, y, z(, dark(, steps))].
  def fill_mesh(mesh, cam, x, y, z, yaw: 0, pitch: 0, roll: 0, scale: 256, color: nil, light: nil)
    f = mesh._faces
    raise ArgumentError, "fill_mesh: the Mesh has no faces" if f.bytesize == 0
    pose = FmrbGfx._g3d_pose(x, y, z, yaw, pitch, roll, scale, color)
    l = FmrbGfx._g3d_light(light)
    c = cam._packed
    p = mesh._points
    k = mesh._face_colors
    u = mesh._cull
    r = FmrbBoundary.fmrb_bnd_gfx_fill_mesh_raw(@d, c, c.bytesize, p, p.bytesize, f, f.bytesize,
                                                k, k.bytesize, u, u.bytesize, pose, 32, l, l.bytesize)
    raise RuntimeError, "fill_mesh failed" if r < 0
    r
  end

  # 5 int32, or empty for the default.
  def self._g3d_light(light)
    return "" unless light.is_a?(Array) || light == false
    l = "\x00" * 20
    if light.is_a?(Array)
      n = light.length
      raise ArgumentError, "fill_mesh: light has #{n} numbers, not 3 to 5" if n < 3 || n > 5
      SpxBytes.set_i32(l, 12, 32)
      SpxBytes.set_i32(l, 16, 16)
      i = 0
      while i < n
        SpxBytes.set_i32(l, i * 4, FmrbGfx._g3d_num(light[i]))
        i += 1
      end
    end
    l
  end

  # shapes: [[mesh, x, y, z, yaw, pitch, roll, scale, color], ...], packed one
  # after the other for the C (fmrb_spx_g3d_fill_shapes).
  def fill_meshes(shapes, cam, light: nil)
    n = shapes.length
    raise ArgumentError, "fill_meshes: too many shapes (#{n}, max 1024)" if n > 1024
    list = ""
    i = 0
    while i < n
      e = shapes[i]
      len = e.length
      if len < 4 || len > 9
        raise ArgumentError, "fill_meshes: shape #{i} is not [mesh, x, y, z, ...]"
      end
      mesh = e[0]
      p = mesh._points
      f = mesh._faces
      k = mesh._face_colors
      u = mesh._cull
      raise ArgumentError, "fill_meshes: the Mesh of shape #{i} has no faces" if f.bytesize == 0
      yaw = len > 4 ? e[4] : 0
      pitch = len > 5 ? e[5] : 0
      roll = len > 6 ? e[6] : 0
      scale = len > 7 ? e[7] : 256
      color = len > 8 ? e[8] : nil
      list << FmrbGfx._g3d_pose(e[1], e[2], e[3], yaw, pitch, roll, scale, color)
      sizes = "\x00" * 16
      SpxBytes.set_i32(sizes, 0, p.bytesize)
      SpxBytes.set_i32(sizes, 4, f.bytesize)
      SpxBytes.set_i32(sizes, 8, k.bytesize)
      SpxBytes.set_i32(sizes, 12, u.bytesize)
      list << sizes
      list << p
      list << f
      list << k
      list << u
      i += 1
    end
    c = cam._packed
    l = FmrbGfx._g3d_light(light)
    room = "\x00" * (32 + 256 * n)
    r = FmrbSpxGfx.fmrb_spx_g3d_fill_shapes(@d, c, c.bytesize, list, list.bytesize, n, l, l.bytesize, room, room.bytesize)
    if r < -16
      room = "\x00" * (-16 - r)
      r = FmrbSpxGfx.fmrb_spx_g3d_fill_shapes(@d, c, c.bytesize, list, list.bytesize, n, l, l.bytesize, room, room.bytesize)
    end
    raise RuntimeError, "fill_meshes failed" if r < 0
    r
  end

  def draw_lines3d(coords, cam, colors)
    len = coords.length
    if len % 6 != 0
      raise ArgumentError, "draw_lines3d: coords has #{len} numbers, not 6 a line"
    end
    n = len / 6
    max = FmrbBoundary.fmrb_bnd_gfx_draw_lines_max
    if n > max
      raise ArgumentError, "draw_lines3d: too many lines (#{n}, max #{max})"
    end
    if colors.is_a?(Array)
      if colors.length != n
        raise ArgumentError, "draw_lines3d: #{colors.length} colors for #{n} lines"
      end
      _draw_lines3d_each(coords, cam._packed, colors, n)
    else
      _draw_lines3d_one(coords, cam._packed, colors, n)
    end
  end

  def _draw_lines3d_one(coords, c, color, n)
    col = "\x00" * 1
    col.setbyte(0, color & 0xFF)
    buf = "\x00" * (64 * 24)
    drawn = 0
    i = 0
    while i < n
      k = 0
      while k < 64 && i < n
        _g3d_put6(buf, k * 24, coords, i * 6)
        k += 1
        i += 1
      end
      r = FmrbBoundary.fmrb_bnd_gfx_draw_lines3d_raw(@d, c, c.bytesize, buf, k * 24, col, 1)
      raise RuntimeError, "draw_lines3d failed" if r < 0
      drawn += r
    end
    drawn
  end

  def _draw_lines3d_each(coords, c, colors, n)
    buf = "\x00" * (64 * 24)
    col = "\x00" * 64
    drawn = 0
    i = 0
    while i < n
      k = 0
      while k < 64 && i < n
        _g3d_put6(buf, k * 24, coords, i * 6)
        col.setbyte(k, colors[i] & 0xFF)
        k += 1
        i += 1
      end
      r = FmrbBoundary.fmrb_bnd_gfx_draw_lines3d_raw(@d, c, c.bytesize, buf, k * 24, col, k)
      raise RuntimeError, "draw_lines3d failed" if r < 0
      drawn += r
    end
    drawn
  end

  def _g3d_put6(buf, o, coords, b)
    j = 0
    while j < 6
      SpxBytes.set_i32(buf, o + j * 4, FmrbGfx._g3d_num(coords[b + j]))
      j += 1
    end
  end

  def draw_mesh_raw(cam, points, edges, colors, cull, pose)
    FmrbBoundary.fmrb_bnd_gfx_draw_mesh_raw(@d, cam, cam.bytesize, points, points.bytesize, edges,
                                            edges.bytesize, colors, colors.bytesize, cull, cull.bytesize,
                                            pose, pose.bytesize)
  end

  def fill_mesh_raw(cam, points, faces, colors, cull, pose, light)
    FmrbBoundary.fmrb_bnd_gfx_fill_mesh_raw(@d, cam, cam.bytesize, points, points.bytesize, faces,
                                            faces.bytesize, colors, colors.bytesize, cull, cull.bytesize,
                                            pose, pose.bytesize, light, light.bytesize)
  end

  def draw_lines3d_raw(cam, coords, colors)
    FmrbBoundary.fmrb_bnd_gfx_draw_lines3d_raw(@d, cam, cam.bytesize, coords, coords.bytesize,
                                               colors, colors.bytesize)
  end

  def self.project3d_raw(cam, x, y, z)
    s = FmrbBoundary.fmrb_spx_b_gfx_project3d_raw(cam, cam.bytesize, x, y, z)
    s.bytesize == 8 ? s : nil
  end

  # A shape's cull data (components/fmrb_gfx/fmrb_gfx3d.h): the bounding
  # sphere and each face's plane from the firmware's C, the faces each line
  # is a side of worked out here as fmrb_g3d_cull_build does.
  def self._g3d_cull(pts, edges, ne, faces, np, max)
    nf = faces.nil? ? 0 : faces.length
    raise ArgumentError, "Mesh: too many faces (#{nf}, max #{max})" if nf > max
    u = "\x00" * (20 + nf * 20 + (nf > 0 ? ne * 4 : 0))
    sphere = FmrbSpxGfx.fmrb_spx_g3d_bound(pts, pts.bytesize)
    i = 0
    while i < 16
      u.setbyte(i, sphere.getbyte(i))
      i += 1
    end
    SpxBytes.set_i32(u, 16, nf)
    return u if nf == 0
    base = 20 + nf * 20
    i = 0
    while i < ne * 4
      u.setbyte(base + i, 0xFF)
      i += 1
    end
    f = 0
    while f < nf
      face = faces[f]
      n = face.length
      raise ArgumentError, "Mesh: face #{f} has #{n} points, not 3 or more" if n < 3
      idx = "\x00" * (n * 2)
      j = 0
      while j < n
        v = face[j]
        if v < 0 || v >= np
          raise ArgumentError, "Mesh: face #{f} goes to point #{v}, not one of the #{np} points"
        end
        SpxBytes.set_u16(idx, j * 2, v)
        j += 1
      end
      pl = FmrbSpxGfx.fmrb_spx_g3d_face(pts, pts.bytesize, idx, idx.bytesize)
      k = 0
      while k < 20
        u.setbyte(20 + f * 20 + k, pl.getbyte(k))
        k += 1
      end
      _g3d_edge_faces(u, base, edges, ne, face, f)
      f += 1
    end
    u
  end

  # The lines along face f's sides get f (the first two faces a line meets).
  def self._g3d_edge_faces(u, base, edges, ne, face, f)
    n = face.length
    j = 0
    while j < n
      a = face[j]
      b = face[(j + 1) % n]
      e = 0
      while e < ne
        ea = SpxBytes.u16(edges, e * 4)
        eb = SpxBytes.u16(edges, e * 4 + 2)
        if (ea == a && eb == b) || (ea == b && eb == a)
          o = base + e * 4
          f0 = SpxBytes.u16(u, o)
          f1 = SpxBytes.u16(u, o + 2)
          if f0 != f && f1 != f
            if f0 == 0xFFFF
              SpxBytes.set_u16(u, o, f)
            elsif f1 == 0xFFFF
              SpxBytes.set_u16(u, o + 2, f)
            end
          end
        end
        e += 1
      end
      j += 1
    end
  end

  # An Integer, or a Float rounded (half away from zero, as Float#round).
  def self._g3d_num(v)
    if v.is_a?(Float)
      v >= 0 ? (v + 0.5).floor : -((0.5 - v).floor)
    else
      v
    end
  end

  # scale: 256 is 1x; a Float is a factor (1.5 is 384).
  def self._g3d_scale(v)
    if v.is_a?(Float)
      _g3d_num(v * 256)
    else
      v
    end
  end

  # Lets the drawer go, and an extra canvas (create_canvas_gfx) with it, its
  # slot freed. The app's own canvases are freed in _cleanup.
  def destroy
    FmrbSpxGfx.fmrb_spx_gfx_destroy(@d)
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
end

# A 3D shape (sig/fmrb_gfx.rbs): its points, lines and colors packed as the
# app boundary reads them (main/app/fmrb_boundary_gfx3d.c), checked once
# here, as the mruby C class does (gfx3d.c).
class FmrbGfx::Mesh
  def initialize(points, edges, color = nil, faces: nil, face_colors: nil)
    max = FmrbBoundary.fmrb_bnd_gfx_draw_lines_max
    pl = points.length
    el = edges.length
    raise ArgumentError, "Mesh: points has #{pl} numbers, not 3 a point" if pl % 3 != 0
    raise ArgumentError, "Mesh: edges has #{el} numbers, not 2 a line" if el % 2 != 0
    np = pl / 3
    ne = el / 2
    raise ArgumentError, "Mesh: too many points (#{np}, max #{max})" if np > max
    raise ArgumentError, "Mesh: too many lines (#{ne}, max #{max})" if ne > max
    if color.is_a?(Array) && color.length != ne
      raise ArgumentError, "Mesh: #{color.length} colors for #{ne} lines"
    end
    i = 0
    while i < el
      v = edges[i]
      if v < 0 || v >= np
        raise ArgumentError, "Mesh: line #{i / 2} goes to point #{v}, not one of the #{np} points"
      end
      i += 1
    end
    @_p = "\x00" * (pl * 4)
    i = 0
    while i < pl
      SpxBytes.set_i32(@_p, i * 4, FmrbGfx._g3d_num(points[i]))
      i += 1
    end
    @_e = "\x00" * (el * 2)
    i = 0
    while i < el
      SpxBytes.set_u16(@_e, i * 2, edges[i])
      i += 1
    end
    if color.is_a?(Array)
      @_c = "\x00" * ne
      i = 0
      while i < ne
        @_c.setbyte(i, color[i] & 0xFF)
        i += 1
      end
    else
      @_c = "\x00" * 1
      @_c.setbyte(0, color.nil? ? 0xFF : (color & 0xFF))
    end
    @_u = FmrbGfx._g3d_cull(@_p, @_e, ne, faces, np, max)
    # for fill_mesh: each face its count, then its point numbers; its color
    nf = faces.nil? ? 0 : faces.length
    len = 0
    i = 0
    while i < nf
      len += 2 + faces[i].length * 2
      i += 1
    end
    @_f = "\x00" * len
    o = 0
    i = 0
    while i < nf
      face = faces[i]
      n = face.length
      SpxBytes.set_u16(@_f, o, n)
      o += 2
      j = 0
      while j < n
        SpxBytes.set_u16(@_f, o, face[j])
        o += 2
        j += 1
      end
      i += 1
    end
    if face_colors.is_a?(Array)
      raise ArgumentError, "Mesh: #{face_colors.length} colors for #{nf} faces" if face_colors.length != nf
      @_k = "\x00" * nf
      i = 0
      while i < nf
        @_k.setbyte(i, face_colors[i] & 0xFF)
        i += 1
      end
    else
      @_k = "\x00" * 1
      if face_colors.nil?
        @_k.setbyte(0, color.is_a?(Array) ? 0xFF : @_c.getbyte(0))
      else
        @_k.setbyte(0, face_colors & 0xFF)
      end
    end
  end

  def point_count
    @_p.bytesize / 12
  end

  def line_count
    @_e.bytesize / 4
  end

  def face_count
    SpxBytes.i32(@_u, 16)
  end

  def _points
    @_p
  end

  def _edges
    @_e
  end

  def _colors
    @_c
  end

  def _cull
    @_u
  end

  def _faces
    @_f
  end

  def _face_colors
    @_k
  end
end

# The camera of a 3D scene (sig/fmrb_gfx.rbs): its 15 numbers packed as the
# app boundary reads them (x y z yaw pitch roll focal cx cy near far fog_near
# fog_far fog_color fog_steps).
class FmrbGfx::Camera3D
  def initialize(x: 0, y: 0, z: 0, yaw: 0, pitch: 0, roll: 0, focal: 256, cx: 0, cy: 0, near: 10, far: 0,
                 fog_near: 0, fog_far: 0, fog_color: 0, fog_steps: 8)
    @_c = "\x00" * 60
    _set(0, x)
    _set(1, y)
    _set(2, z)
    _set(3, yaw)
    _set(4, pitch)
    _set(5, roll)
    _set(6, focal)
    _set(7, cx)
    _set(8, cy)
    _set(9, near)
    _set(10, far)
    _set(11, fog_near)
    _set(12, fog_far)
    _set(13, fog_color)
    _set(14, fog_steps)
  end

  def _packed
    @_c
  end

  def _set(i, v)
    SpxBytes.set_i32(@_c, i * 4, FmrbGfx._g3d_num(v))
    v
  end

  def _get(i)
    SpxBytes.i32(@_c, i * 4)
  end

  def move_to(x, y, z)
    _set(0, x)
    _set(1, y)
    _set(2, z)
    self
  end

  def turn_to(yaw, pitch, roll)
    _set(3, yaw)
    _set(4, pitch)
    _set(5, roll)
    self
  end

  def project(x, y, z)
    s = FmrbGfx.project3d_raw(@_c, FmrbGfx._g3d_num(x), FmrbGfx._g3d_num(y), FmrbGfx._g3d_num(z))
    return nil if s.nil?
    [SpxBytes.i32(s, 0), SpxBytes.i32(s, 4)]
  end

  def depth(x, y, z)
    FmrbSpxGfx.fmrb_spx_g3d_depth(@_c, @_c.bytesize, FmrbGfx._g3d_num(x), FmrbGfx._g3d_num(y), FmrbGfx._g3d_num(z))
  end

  def x; _get(0); end
  def y; _get(1); end
  def z; _get(2); end
  def yaw; _get(3); end
  def pitch; _get(4); end
  def roll; _get(5); end
  def focal; _get(6); end
  def cx; _get(7); end
  def cy; _get(8); end
  def near; _get(9); end
  def far; _get(10); end
  def fog_near; _get(11); end
  def fog_far; _get(12); end
  def fog_color; _get(13); end
  def fog_steps; _get(14); end
  def x=(v); _set(0, v); end
  def y=(v); _set(1, v); end
  def z=(v); _set(2, v); end
  def yaw=(v); _set(3, v); end
  def pitch=(v); _set(4, v); end
  def roll=(v); _set(5, v); end
  def focal=(v); _set(6, v); end
  def cx=(v); _set(7, v); end
  def cy=(v); _set(8, v); end
  def near=(v); _set(9, v); end
  def far=(v); _set(10, v); end
  def fog_near=(v); _set(11, v); end
  def fog_far=(v); _set(12, v); end
  def fog_color=(v); _set(13, v); end
  def fog_steps=(v); _set(14, v); end
end

# GfxBlock: immediate-mode port. The mruby version compiles the drawing block to
# a WROVER program and re-sends only changed registers; the Spinel port simply
# replays the block against the real gfx on every draw. Functionally identical
# (same pixels), without the define-program shim. Slower (re-sends all ops), but
# correct; batching can be added later if profiling shows it matters.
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

# FmrbFile: whole files by path, the app boundary's (sig/fmrb_file.rbs). The
# results that may be longer than the boundary's Spinel adaptor gives (256
# bytes) -- a file, a listing -- are read in pieces (fmrb_spx_file_chunk).
module FmrbFile
  def self.read(path)
    _pieces(0, path)
  end

  def self.list(dir)
    s = list_raw(dir)
    return nil if s.nil?
    s.split("\n")
  end

  def self.list_raw(dir)
    _pieces(1, dir)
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
# the mruby build; those that only pass on are generated
# (fmrb_gen/fmrb_boundary_wrap.rb). The class itself, its constants and the wrappers with
# optional arguments (play, play_slot, note_on) are the mrblib's
# (lib/gems/picoruby-fmrb-app/mrblib/fmrb-audio.rb), spliced after this file
# and opening the class again. The receiver number is 0: nothing reads it yet
# (the sound is the app's; the number keeps the shape for sound state of an
# app's own).
class FmrbAudio
end

# Application framework: FFI reimplementation of app.c (C methods) + fmrb-app.rb
# (Ruby framework). Subclasses override on_create / on_update / on_event / etc.
# The flow both bases share (the window's helpers, the default hooks, the hit
# shape's lists, the timers, the requests) is the gem's fmrb-app-common.rb,
# taken in after this file (doc/archive/app_base_unify B4); this class keeps what is
# Spinel's own.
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
  # The size of the area the app owns; its top-left is (0, 0) of @gfx and of
  # the pointer events. Same as the mruby base.
  attr_reader :user_area_width, :user_area_height
  # The drawer with its origin at the window's top-left (the frame's). Same
  # as the mruby base.
  attr_reader :window_gfx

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
    # The maximize button, left of it (fmrb_app_layout.c: one picture for
    # every engine's frame).
    FmrbSpxApp.fmrb_spx_app_max_button_draw if @_resizable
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

  public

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
    # The maximize button's picture while it is pressed. What the press does
    # is the kernel's (input_router.rb).
    if @_resizable && ev[:button] == 1
      if ev[:type] == :mouse_down
        FmrbSpxApp.fmrb_spx_app_max_button_event(1, ev[:wx], ev[:wy])
      elsif ev[:type] == :mouse_up
        FmrbSpxApp.fmrb_spx_app_max_button_event(0, ev[:wx], ev[:wy])
      end
    end
    # A right click on the title bar opens the window menu (doc/window_menu).
    # A fullscreen app has no title bar -- y < 11 is just the top of its
    # picture -- so it needs the guard the close button always had.
    if ev[:type] == :mouse_up && ev[:button] == 3 && ev[:wy] < 11 && !@_fullscreen
      request_window_menu(ev[:wx], ev[:wy])
    end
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

  # Called by SpriteInstance (fmrb-sprite.rb) for a sprite with a hit mark.
  def self._hit_sprite_place(id, x, y, visible)
    FmrbSpxApp.fmrb_spx_app_hit_sprite_place(id, x, y, visible)
    nil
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
      # a maximized window that was moved is not maximized any more
      FmrbSpxApp.fmrb_spx_app_max_button_refresh if @_resizable
    elsif cmd == "quit_request" || cmd == "long_press" || cmd == "focus" || cmd == "blur" ||
          cmd == "before_park"
      _handle_system_control(h)
    elsif cmd == "suspend" || cmd == "resume" || cmd == "stop" || cmd == "clear_and_stop"
      _handle_system_control(h)
    else
      on_control(h)
    end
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

  def subscribe(topic)
    send_message(FmrbConst::PROC_ID_KERNEL, FmrbConst::MSG_TYPE_APP_CONTROL,
      { "cmd" => "subscribe", "topic" => topic })
  end

  def unsubscribe(topic)
    send_message(FmrbConst::PROC_ID_KERNEL, FmrbConst::MSG_TYPE_APP_CONTROL,
      { "cmd" => "unsubscribe", "topic" => topic })
  end

  # An app's checkpoint image (doc/checkpoint) is for apps on the mruby VM
  # only (D16): here the answer is always why not, as the mruby side answers
  # when it cannot ask.
  def checkpoint(restart: false)
    "only an app on the mruby VM can be written"
  end

  # FmrbGfx#sync_file's transfer (size + CRC32) for an app with no canvas.
  # Same as the mruby base. The boundary's gfx function is the one there is;
  # it does not use the drawer, so none is passed (-1).
  def sync_file(path, dest: nil)
    s = path.to_s
    d = (dest || path).to_s
    FmrbBoundary.fmrb_bnd_gfx_sync_file_raw(-1, s, s.bytesize, d, d.bytesize) == 1
  end

  def create_canvas_gfx(width:, height:, z_offset: 1, transparent: false, transparent_color: 0)
    id = _create_canvas(width, height, z_offset, transparent ? 1 : 0, transparent_color)
    FmrbGfx.new(id, width: width, height: height)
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

  # Linux commands in a terminal (the Shell's; doc/linux_native), the same
  # calls as the mruby binding: linux_available? says whether this machine
  # runs them; linux_start(cmd, cwd, cols, rows) gives a handle (raises when
  # it cannot start); linux_read the output so far ("" none yet, nil once it
  # ended); linux_exit_code nil while it runs.
  LINUX_SIGNALS = [:int, :term, :kill, :hup]
  LINUX_RUNNING = -1000000   # FMRB_SPX_APP_LINUX_RUNNING (fmrb_spx_app.h)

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

  # ---- class methods. Those that read a packed :binstr record (ps,
  # heap_info, the boundary's records ...) are generated from the record's
  # shape (fmrb_gen/fmrb_boundary_wrap.rb, doc/archive/app_base_unify B5). ----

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

  # Kana input mode: 0 = off, 1 = hiragana, 2 = katakana. Behind the
  # clickable mode indicators.
  def self.set_kana_mode(mode)
    FmrbSpxApp.fmrb_spx_app_set_kana_mode(mode)
    nil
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

  def self.enable_cursor
    FmrbSpxApp.fmrb_spx_app_enable_cursor
    nil
  end

  def self.set_cursor_visible(visible)
    FmrbSpxApp.fmrb_spx_app_set_cursor_visible(visible ? 1 : 0)
    nil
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

  def self.hid_config_reload
    FmrbSpxApp.fmrb_spx_app_hid_config_reload == 1
  end
end

# The machine's settings and services (doc/codebase_tidy T5), as the mruby
# FmrbSystem (lib/gems/picoruby-fmrb-app). Reading the state stays on FmrbApp.
module FmrbSystem
  # The methods that only pass their arguments on to FmrbSpxApp, or always
  # give one answer here, are written by tools/boundary/gen.rb from
  # tools/boundary/spx_records.rb (SPX_PASS) into fmrb_gen/fmrb_boundary_wrap.rb
  # (doc/archive/app_base_unify B6).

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
end
