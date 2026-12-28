# frozen_string_literal: true
#
# recorder.rb - FmrbGfx's C half, as a recorder.
#
# The Ruby half (lib/gems/picoruby-fmrb-app/mrblib/fmrb-gfx.rb and
# fmrb-gfx-common.rb: draw_text, set_font, text_width with FONT_METRICS, ...)
# is loaded as it ships; the methods gfx.c defines are defined here and
# write one line per call into the record, in the order called. A text line
# carries the font and the text size in effect (not the set_font calls
# themselves), so a change that only sets the same font again does not
# show; a change of what is drawn does.
require_relative "gfx3d_host"
module Regress
  module Rec
    class << self
      attr_reader :lines

      def reset
        @lines = []
        @last_present = false
      end

      def add(line)
        @lines << line
        @last_present = false
      end

      # Consecutive presents with nothing between show one picture.
      def present(prefix)
        return if @last_present
        @lines << "#{prefix}present"
        @last_present = true
      end

      def mark(line)
        @lines << "== #{line}"
        @last_present = false
      end
    end
    reset
  end

  module Fmt
    module_function

    def v(x)
      case x
      when Float then format("%.2f", x)
      when Integer, NilClass, TrueClass, FalseClass, Symbol then x.inspect
      when String then x.inspect
      when Array then "[#{x.map { |e| v(e) }.join(',')}]"
      when Hash then "{#{x.map { |k, e| "#{k}:#{v(e)}" }.join(',')}}"
      else x.class.name
      end
    end

    def c(x) = x.is_a?(Integer) ? format("#%02X", x & 0xFF) : v(x)

    def args(a) = a.map { |e| v(e) }.join(" ")
  end
end

class FmrbGfx
  GFXVM_OP_CLEAR = 1
  GFXVM_OP_FILL_RECT = 2
  GFXVM_OP_DRAW_RECT = 3
  GFXVM_OP_FILL_ROUND_RECT = 4
  GFXVM_OP_DRAW_ROUND_RECT = 5
  GFXVM_OP_DRAW_LINE = 6
  GFXVM_OP_FILL_CIRCLE = 7
  GFXVM_OP_DRAW_TEXT = 8

  BLACK = 0x00
  WHITE = 0xFF
  RED = 0xE0
  GREEN = 0x1C
  BLUE = 0x03
  YELLOW = 0xFC
  CYAN = 0x1F
  MAGENTA = 0xE3
  GRAY = 0x6D

  def self.rgb_to_332(r, g, b) = ((r >> 5) << 5) | ((g >> 5) << 2) | (b >> 6)

  def self.hsv_to_rgb(h, s, v)
    h = h.to_f % 360
    s = s.to_f
    v = v.to_f
    s /= 255.0 if s > 1
    v /= 255.0 if v > 1
    c = v * s
    x = c * (1 - ((h / 60.0) % 2 - 1).abs)
    m = v - c
    r, g, b = case (h / 60).floor
              when 0 then [c, x, 0]
              when 1 then [x, c, 0]
              when 2 then [0, c, x]
              when 3 then [0, x, c]
              when 4 then [x, 0, c]
              else [c, 0, x]
              end
    [((r + m) * 255).round, ((g + m) * 255).round, ((b + m) * 255).round]
  end

  def _init(id)
    @canvas_id = id
    @__prefix = id == 1 ? "" : "[c#{id}] "
    @__size = 1
    @__font = [:default]
    @__ox = @__oy = @__aw = @__ah = 0
    @__image = false
  end

  # The drawing origin gfx.c keeps (doc/codebase_tidy T4): what a draw call
  # adds to its coordinates, so the record holds the canvas's, as the
  # display side gets them.
  def _set_origin(x, y, w, h) = (@__ox, @__oy, @__aw, @__ah = x, y, w, h; self)
  def canvas_id = @canvas_id
  def origin_x = @__ox
  def origin_y = @__oy
  def area_width = @__aw
  def area_height = @__ah
  def __dx = @__image ? 0 : @__ox
  def __dy = @__image ? 0 : @__oy

  # Coordinates in a list of arguments: which ones are x and which y.
  def __at(a, xs, ys)
    a = a.dup
    xs.each { |i| a[i] += __dx if a[i].is_a?(Numeric) }
    ys.each { |i| a[i] += __dy if a[i].is_a?(Numeric) }
    a
  end

  def __rec(name, *a) = Regress::Rec.add("#{@__prefix}#{name} #{Regress::Fmt.args(a)}".rstrip)

  def __font_tag
    f = @__font.length > 1 ? "#{@__font[0]}#{@__font[1]}" : @__font[0].to_s
    "#{f}x#{@__size}"
  end

  # The methods on the app boundary are generated C methods in the firmware
  # (sig/fmrb_gfx.rbs, doc/app_boundary); these stand in for them.
  def set_font_raw(family, size) = (@__font = family == :default ? [:default] : [family, size]; self)
  def set_text_size_raw(n) = (@__size = n; self)

  # An empty text draws nothing (and is not recorded). mixed: Font0 for ASCII
  # and misaki 8 for the rest, whatever the font. A negative bg is none.
  def draw_text_raw(x, y, s, c, bg, mixed)
    return self if s.to_s.empty?
    x += __dx
    y += __dy
    t = "#{@__prefix}#{mixed ? 'textm' : 'text'} #{Regress::Fmt.v(x)} #{Regress::Fmt.v(y)} #{s.to_s.inspect} #{Regress::Fmt.c(c)}"
    t += " bg=#{Regress::Fmt.c(bg)}" if bg >= 0
    Regress::Rec.add(mixed ? "#{t} x#{@__size}" : "#{t} #{__font_tag}")
    self
  end

  # Shapes: the coordinates, then the colour last.
  %i[set_pixel draw_line draw_rect fill_rect draw_circle fill_circle draw_round_rect fill_round_rect
     draw_ellipse fill_ellipse draw_triangle fill_triangle draw_arc fill_arc].each do |m|
    pts = %i[draw_line draw_triangle fill_triangle].include?(m) ? (m == :draw_line ? 2 : 3) : 1
    define_method(m) do |*a|
      a = __at(a, (0...pts).map { |k| 2 * k }, (0...pts).map { |k| 2 * k + 1 })
      Regress::Rec.add("#{@__prefix}#{m} #{Regress::Fmt.args(a[0..-2])} #{Regress::Fmt.c(a[-1])}")
      self
    end
  end

  # draw_lines (gfx.c in the firmware): the same checks and messages, and one
  # line in the record with the canvas's coordinates and the colors (one, or
  # a list a line).
  def self.draw_lines_max = Regress::Env.target&.family == "modern" ? 4096 : 1024

  def draw_lines(coords, colors)
    raise ArgumentError, "draw_lines: coords has #{coords.length} numbers, not 4 a line" if coords.length % 4 != 0
    n = coords.length / 4
    max = FmrbGfx.draw_lines_max
    raise ArgumentError, "draw_lines: too many lines (#{n}, max #{max})" if n > max
    if colors.is_a?(Array) && colors.length != n
      raise ArgumentError, "draw_lines: #{colors.length} colors for #{n} lines"
    end
    at = coords.each_with_index.map { |v, i| v + (i.even? ? __dx : __dy) }
    c = colors.is_a?(Array) ? "[#{colors.map { |e| Regress::Fmt.c(e) }.join(',')}]" : Regress::Fmt.c(colors)
    Regress::Rec.add("#{@__prefix}draw_lines #{Regress::Fmt.v(at)} #{c}")
    n
  end

  # fill_triangles, as draw_lines.
  def fill_triangles(coords, colors)
    if coords.length % 6 != 0
      raise ArgumentError, "fill_triangles: coords has #{coords.length} numbers, not 6 a triangle"
    end
    n = coords.length / 6
    max = FmrbGfx.draw_lines_max
    raise ArgumentError, "fill_triangles: too many triangles (#{n}, max #{max})" if n > max
    if colors.is_a?(Array) && colors.length != n
      raise ArgumentError, "fill_triangles: #{colors.length} colors for #{n} triangles"
    end
    at = coords.each_with_index.map { |v, i| v + (i.even? ? __dx : __dy) }
    c = colors.is_a?(Array) ? "[#{colors.map { |e| Regress::Fmt.c(e) }.join(',')}]" : Regress::Fmt.c(colors)
    Regress::Rec.add("#{@__prefix}fill_triangles #{Regress::Fmt.v(at)} #{c}")
    n
  end

  # draw_mesh, draw_lines3d and fill_mesh (gfx3d.c in the firmware): the same checks and
  # messages, and the firmware's own calculation (Regress::Gfx3dHost, the
  # boundary's C built for the host): the record holds the 2D lines (triangles) it
  # sends, in the canvas's coordinates, with their colors.
  def draw_mesh(mesh, cam, x, y, z, yaw: 0, pitch: 0, roll: 0, scale: 256, color: nil)
    raise TypeError, "draw_mesh: not a FmrbGfx::Mesh" unless mesh.is_a?(FmrbGfx::Mesh)
    raise TypeError, "not a FmrbGfx::Camera3D" unless cam.is_a?(FmrbGfx::Camera3D)
    pose = __pose(x, y, z, yaw, pitch, roll, scale, color)
    lines, n = Regress::Gfx3dHost.draw_mesh(@__aw, @__ah, FmrbGfx.draw_lines_max, cam._packed,
                                            mesh._points, mesh._edges, mesh._colors, mesh._cull, pose)
    __rec_3d(:draw_mesh, lines)
    n
  end

  def __pose(x, y, z, yaw, pitch, roll, scale, color)
    num = FmrbGfx::Camera3D.method(:num)
    sc = scale.is_a?(Float) ? num.call(scale * 256) : num.call(scale)
    [num.call(x), num.call(y), num.call(z), num.call(yaw), num.call(pitch), num.call(roll), sc,
     color.nil? ? -1 : (num.call(color) & 0xFF)].pack("l<8")
  end

  def fill_mesh(mesh, cam, x, y, z, yaw: 0, pitch: 0, roll: 0, scale: 256, color: nil, light: nil)
    raise TypeError, "fill_mesh: not a FmrbGfx::Mesh" unless mesh.is_a?(FmrbGfx::Mesh)
    raise ArgumentError, "fill_mesh: the Mesh has no faces" if mesh.face_count == 0
    pose = __pose(x, y, z, yaw, pitch, roll, scale, color)
    l = __light(light)
    raise TypeError, "not a FmrbGfx::Camera3D" unless cam.is_a?(FmrbGfx::Camera3D)
    tris, n = Regress::Gfx3dHost.fill_mesh(@__aw, @__ah, FmrbGfx.draw_lines_max, cam._packed, mesh._points,
                                           mesh._faces, mesh._face_colors, mesh._cull, pose, l)
    __rec_3d(:fill_mesh, tris)
    n
  end

  def __light(light)
    return "".b if light.nil?
    light = [0, 0, 0] if light == false
    raise TypeError, "fill_mesh: light is not an Array" unless light.is_a?(Array)
    unless light.length.between?(3, 5)
      raise ArgumentError, "fill_mesh: light has #{light.length} numbers, not 3 to 5"
    end
    (light.map { |v| FmrbGfx::Camera3D.num(v) } + [32, 16][(light.length - 3)..]).pack("l<5")
  end

  def fill_meshes(shapes, cam, light: nil)
    raise TypeError, "not a FmrbGfx::Camera3D" unless cam.is_a?(FmrbGfx::Camera3D)
    raise ArgumentError, "fill_meshes: too many shapes (#{shapes.length}, max 1024)" if shapes.length > 1024
    packed = shapes.each_with_index.map do |e, i|
      unless e.is_a?(Array) && e.length.between?(4, 9)
        raise ArgumentError, "fill_meshes: shape #{i} is not [mesh, x, y, z, ...]"
      end
      mesh = e[0]
      raise TypeError, "fill_meshes: not a FmrbGfx::Mesh" unless mesh.is_a?(FmrbGfx::Mesh)
      raise ArgumentError, "fill_meshes: the Mesh of shape #{i} has no faces" if mesh.face_count == 0
      pose = __pose(*e[1, 3], e[4] || 0, e[5] || 0, e[6] || 0, e.length > 7 ? e[7] : 256, e[8])
      [pose, mesh._points, mesh._faces, mesh._face_colors, mesh._cull, mesh.face_count]
    end
    tris, n = Regress::Gfx3dHost.fill_shapes(@__aw, @__ah, FmrbGfx.draw_lines_max, cam._packed, packed, __light(light))
    __rec_3d(:fill_meshes, tris)
    n
  end

  def draw_lines3d(coords, cam, colors)
    raise ArgumentError, "draw_lines3d: coords has #{coords.length} numbers, not 6 a line" if coords.length % 6 != 0
    n = coords.length / 6
    max = FmrbGfx.draw_lines_max
    raise ArgumentError, "draw_lines3d: too many lines (#{n}, max #{max})" if n > max
    if colors.is_a?(Array) && colors.length != n
      raise ArgumentError, "draw_lines3d: #{colors.length} colors for #{n} lines"
    end
    num = FmrbGfx::Camera3D.method(:num)
    packed = coords.map { |v| num.call(v) }.pack("l<*")
    cols = colors.is_a?(Array) ? colors.map { |c| c & 0xFF }.pack("C*") : [colors & 0xFF].pack("C")
    lines, drawn = Regress::Gfx3dHost.draw_lines3d(@__aw, @__ah, max, cam._packed, packed, cols)
    __rec_3d(:draw_lines3d, lines)
    drawn
  end

  def __rec_3d(name, lines)
    at = lines.flat_map { |l| l[0..-2].each_with_index.map { |v, i| v + (i.even? ? __dx : __dy) } }
    cs = lines.map(&:last).uniq
    c = case cs.size
        when 0 then ""
        when 1 then " #{Regress::Fmt.c(cs[0])}"
        else " [#{lines.map { |l| Regress::Fmt.c(l.last) }.join(',')}]"
        end
    Regress::Rec.add("#{@__prefix}#{name} #{lines.size} #{Regress::Fmt.v(at)}#{c}")
  end

  def blend_rect(*a) = (__rec(:blend_rect, *__at(a, [0], [1])); self)
  def clear(c = 0) = (Regress::Rec.add("#{@__prefix}clear #{Regress::Fmt.c(c)}"); self)
  def present_raw(_x, _y, _positioned) = (Regress::Rec.present(@__prefix); self)
  # present([x, y]) is a C method in the firmware too (gfx.c), not mrblib.
  def present(_x = nil, _y = nil) = (Regress::Rec.present(@__prefix); self)
  def destroy = (__rec(:destroy); nil)
  def draw_wallclock(*a) = (__rec(:draw_wallclock, *__at(a, [0], [1])); self)
  def draw_free_iram(*a) = (__rec(:draw_free_iram, *__at(a, [0], [1])); self)
  def set_output_level(*) = self
  def set_chroma_level(*) = self
  def get_pixel(_x, _y) = 0

  def sync_file_raw(_path, _dest) = true
  def transfer_file_raw(_path, _dest) = true

  def file_status(path)
    host = Regress::FakeFS.read_path(path)
    host ? { exists: true, size: File.__regress_size(host) } : { exists: false, size: 0 }
  end

  def __next_id = (Regress::Env.ids += 1)

  def create_image(path)
    w, h = Regress::Env.image_size(path)
    return nil unless w
    id = __next_id
    __rec(:create_image, id, path)
    { id: id, width: w, height: h }
  end

  # The head of a picture file (FmrbGfx's picture store asks before it
  # reads one onto the display side).
  def picture_info(path)
    w, h = Regress::Env.image_size(path)
    return nil unless w
    host = Regress::FakeFS.read_path(path)
    { width: w, height: h, format: 1, bytes: host ? File.__regress_size(host) : 0, mtime: 0 }
  end

  def draw_image_raw(id, x, y, sx, sy) = (__rec(:draw_image, id, x + __dx, y + __dy, sx, sy); self)
  def delete_image(id) = (__rec(:delete_image, id); self)
  def create_mask(w, h, _data) = (id = __next_id; __rec(:create_mask, id, w, h); id)
  def delete_mask(id) = (__rec(:delete_mask, id); self)
  def draw_image_masked_raw(img, mask, x, y) = (__rec(:draw_image_masked, img, mask, x + __dx, y + __dy); self)
  def draw_tile_raw(id, sx, sy, w, h, dx, dy) = (__rec(:draw_tile, id, sx, sy, w, h, dx + __dx, dy + __dy); self)
  def draw_tile_scaled_raw(id, sx, sy, w, h, dx, dy, k, cx, cy, cw, ch)
    clip = cw > 0 && ch > 0 ? [cx + __dx, cy + __dy, cw, ch] : [0, 0, 0, 0]
    __rec(:draw_tile_scaled, id, sx, sy, w, h, dx + __dx, dy + __dy, k, *clip)
    self
  end
  def video_open_raw(path, x, y, fps, lp) = (__rec(:video_open, path, x + __dx, y + __dy, fps, lp); Regress::Env.video_info)
  # One player for the whole app, so no FmrbGfx (the protocol's numbers in
  # the record, as before the boundary).
  VIDEO_ACTIONS = { play: 0, pause: 1, stop: 2, rewind: 3 }.freeze
  def self.video_control(a) = (Regress::Rec.add("video_control #{VIDEO_ACTIONS.fetch(a)}"); nil)
  def self.video_status = Regress::Env.video_status

  # Recorded as the flat list the display gets, seven numbers a region.
  def set_composite_regions_raw(list)
    flat = list.flat_map { |r| [r[:src_x], r[:src_y], r[:dst_x], r[:dst_y], r[:w], r[:h], r[:transparent] ? 1 : 0] }
    __rec(:composite_regions, flat)
    self
  end
  def set_viewport(*a) = (__rec(:viewport, *a); self)
  def clear_viewport = set_viewport(0, 0, 0, 0)
  def set_sprite_clip(x, y, w, h) = (w > 0 ? __rec(:sprite_clip, x + @__ox, y + @__oy, w, h) : __rec(:sprite_clip, x, y, w, h); self)
  def clear_sprite_clip = set_sprite_clip(0, 0, 0, 0)
  def export_frame(path) = (__rec(:export_frame, path); self)

  # Sprites (the app boundary's functions under SpriteImage / SpriteInstance).
  # The record keeps the names it had before the boundary.
  def create_sprite_image(w, h, tc, use) = (id = __next_id; __rec(:sprite_image, id, w, h, tc, use ? 1 : 0); id)
  def delete_sprite_image(id) = (__rec(:delete_sprite_image, id); self)
  def load_sprite_image(id, path) = (__rec(:load_bmp, id, path); self)
  # The pixels as a short digest, so a record stays one line.
  def write_sprite_image(id, x, y, w, h, px) = (__rec(:sprite_pixels, id, x, y, w, h, px.to_s.bytesize, px.to_s.sum); self)
  def set_sprite_image_target(id) = (@__image = id != 0; __rec(:sprite_target, id); self)
  def set_sprite_image_transparent(id, tc, use) = (__rec(:sprite_transparent, id, tc, use ? 1 : 0); self)
  def create_sprite_instance(imgs, x, y, z) = (id = __next_id; __rec(:sprite, id, imgs, x + @__ox, y + @__oy, z); id)
  def delete_sprite_instance(id) = (__rec(:delete_sprite, id); self)
  def move_sprite(id, x, y) = (__rec(:sprite_move, id, x + @__ox, y + @__oy); self)
  def set_sprite_visible(id, v) = (__rec(:sprite_visible, id, v); self)
  def set_sprite_frame(id, i) = (__rec(:sprite_frame, id, i); self)
  def set_sprite_source(id, x, y, w, h) = (__rec(:sprite_source, id, x, y, w, h); self)
  def set_sprite_z(id, z) = (__rec(:sprite_z, id, z); self)
  def delete_all_sprites = (__rec(:delete_all_sprites); self)
end

# FmrbGfx::Mesh and FmrbGfx::Camera3D (gfx3d.c in the firmware): the same
# checks, messages and packed forms.
class FmrbGfx::Mesh
  def initialize(points, edges, color = nil, faces: nil, face_colors: nil)
    max = FmrbGfx.draw_lines_max
    raise ArgumentError, "Mesh: points has #{points.length} numbers, not 3 a point" if points.length % 3 != 0
    raise ArgumentError, "Mesh: edges has #{edges.length} numbers, not 2 a line" if edges.length % 2 != 0
    np = points.length / 3
    ne = edges.length / 2
    raise ArgumentError, "Mesh: too many points (#{np}, max #{max})" if np > max
    raise ArgumentError, "Mesh: too many lines (#{ne}, max #{max})" if ne > max
    if color.is_a?(Array) && color.length != ne
      raise ArgumentError, "Mesh: #{color.length} colors for #{ne} lines"
    end
    edges.each_with_index do |v, i|
      next if v >= 0 && v < np
      raise ArgumentError, "Mesh: line #{i / 2} goes to point #{v}, not one of the #{np} points"
    end
    @_p = points.map { |v| FmrbGfx::Camera3D.num(v) }.pack("l<*")
    @_e = edges.pack("S<*")
    @_c = color.is_a?(Array) ? color.map { |c| c & 0xFF }.pack("C*") : [color.nil? ? 0xFF : color & 0xFF].pack("C")
    @_f = __faces(faces, np, max)
    nf = faces.nil? ? 0 : faces.length
    if face_colors.is_a?(Array) && face_colors.length != nf
      raise ArgumentError, "Mesh: #{face_colors.length} colors for #{nf} faces"
    end
    face_colors ||= color.is_a?(Array) || color.nil? ? 0xFF : color
    @_k = [*face_colors].map { |c| c & 0xFF }.pack("C*")
    @_u = Regress::Gfx3dHost.cull(@_p, @_e, @_f)
  end

  def __faces(faces, np, max)
    return "" if faces.nil?
    raise TypeError, "Mesh: faces is not an Array of faces" unless faces.is_a?(Array)
    raise ArgumentError, "Mesh: too many faces (#{faces.length}, max #{max})" if faces.length > max
    faces.each_with_index.map do |face, f|
      raise TypeError, "Mesh: face #{f} is not an Array of point numbers" unless face.is_a?(Array)
      raise ArgumentError, "Mesh: face #{f} has #{face.length} points, not 3 or more" if face.length < 3
      face.each do |v|
        next if v >= 0 && v < np
        raise ArgumentError, "Mesh: face #{f} goes to point #{v}, not one of the #{np} points"
      end
      [face.length, *face].pack("S<*")
    end.join
  end

  def point_count = @_p.bytesize / 12
  def line_count = @_e.bytesize / 4
  def face_count = @_u.byteslice(16, 4).unpack1("l<")
  def _points = @_p
  def _edges = @_e
  def _faces = @_f
  def _face_colors = @_k
  def _colors = @_c
  def _cull = @_u
end

class FmrbGfx::Camera3D
  FIELDS = %i[x y z yaw pitch roll focal cx cy near far fog_near fog_far fog_color fog_steps].freeze unless const_defined?(:FIELDS)

  # An Integer kept inside int32, or a Float rounded half away from zero.
  def self.num(v)
    v = v.round if v.is_a?(Float)
    v.clamp(-0x80000000, 0x7fffffff)
  end

  def initialize(x: 0, y: 0, z: 0, yaw: 0, pitch: 0, roll: 0, focal: 256, cx: 0, cy: 0, near: 10, far: 0,
                 fog_near: 0, fog_far: 0, fog_color: 0, fog_steps: 8)
    @v = [x, y, z, yaw, pitch, roll, focal, cx, cy, near, far, fog_near, fog_far, fog_color, fog_steps]
         .map { |e| self.class.num(e) }
  end

  FIELDS.each_with_index do |f, i|
    define_method(f) { @v[i] }
    define_method(:"#{f}=") { |e| @v[i] = self.class.num(e) }
  end

  def move_to(x, y, z) = (@v[0, 3] = [x, y, z].map { |e| self.class.num(e) }; self)
  def turn_to(yaw, pitch, roll) = (@v[3, 3] = [yaw, pitch, roll].map { |e| self.class.num(e) }; self)
  def project(x, y, z) = Regress::Gfx3dHost.project(_packed, self.class.num(x), self.class.num(y), self.class.num(z))
  def depth(x, y, z) = Regress::Gfx3dHost.depth(_packed, self.class.num(x), self.class.num(y), self.class.num(z))
  def _packed = @v.pack("l<15")
end

# A drawing block (gfx_block.rb compiles it into a program on the display
# side): here the block draws on the canvas. The first draw (and one with
# other values) is recorded in full; a draw with the same values as the
# last is one line, as it is one command to the display.
class GfxBlock
  @@n = 0

  class Error < StandardError; end
  class StructureError < Error; end
  class TooManyRegsError < Error; end
  class UnsupportedKwargError < Error; end
  class PayloadTooLargeError < Error; end

  def initialize(gfx, **initial_values, &block)
    @gfx = gfx
    @values = initial_values
    @block = block
    @destroyed = false
    @id = (@@n += 1)
    @drawn = nil
  end

  def draw(**kwargs)
    @values = @values.merge(kwargs)
    if @drawn == @values
      Regress::Rec.add("gfxblock #{@id} again")
    else
      Regress::Rec.add("gfxblock #{@id} #{Regress::Fmt.v(@values)}")
      @block.call(@gfx, **@values)
      @drawn = @values.dup
    end
    nil
  end

  def destroy = (@destroyed = true; nil)
  def destroyed? = @destroyed
end
