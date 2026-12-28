# The arm as a 3D picture: lines (the firmware's draw_mesh and draw_lines3d) or
# filled faces (ArmSolids' triangles), and between two readings of its angles
# the way from one to the other. Knows nothing of the arm's calls.
#
# It is drawn into an image of its own that is laid over the window at the
# place of the picture: what goes past its edge is cut there. place makes the
# image, close gives it back.
class ArmPicture
  BACK = 0x25          # dark blue
  DESK = 0x72
  GRID = 0x96
  WIRE_GRID = 0x4A
  GUIDE = 0xE0
  IDLE_GUIDE = 0x92
  # The arm's parts, in the dark to in the light: its shell, the base and the
  # dark ones of wrist and gripper, the fingers.
  SHELL = [0x6D, 0x92, 0xB6, 0xFF]
  DARK = [0x25, 0x29, 0x4E, 0x73]
  FINGER = [0x64, 0x88, 0xD0, 0xF9]
  ARM_COLORS = [DARK, SHELL, SHELL, SHELL, SHELL, SHELL, DARK, DARK, SHELL, SHELL, FINGER, FINGER]
  # The things': red, green, blue, and how much of it is left in each light.
  THING_COLORS = [[250, 110, 60], [90, 210, 110], [230, 110, 220], [80, 190, 240]]
  LIGHT = [0.35, 0.55, 0.78, 1.0]
  # The desk's lines, mm: forward from, to; to each side; from one to the next.
  NEAR = -200
  FAR = 400
  SIDE = 300
  STEP = 100
  TILT = [-1.45, -0.1] # the eye stays over the desk
  POST_EDGES = [0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 0, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13, 14, 14, 15, 15, 8,
                0, 8, 1, 9, 2, 10, 3, 11, 4, 12, 5, 13, 6, 14, 7, 15]
  BOX_EDGES = [0, 1, 1, 3, 3, 2, 2, 0, 4, 5, 5, 7, 7, 6, 6, 4, 0, 4, 1, 5, 2, 6, 3, 7]

  def self.shades(color)
    LIGHT.map { |l| (color[0] * l).to_i >> 5 << 5 | (color[1] * l).to_i >> 5 << 2 | (color[2] * l).to_i >> 6 }
  end

  attr_reader :solids

  def initialize(gfx, solids_class = ArmSolids)
    @gfx = gfx
    shades = []
    ARM_COLORS.each { |c| shades += c }
    @solids = solids_class.new(shades)
    @cam = FmrbGfx::Camera3D.new(near: 100)
    @meshes = []
    i = 0
    while i < ArmSolids::ARM
      @meshes << mesh(i, shades[4 * i + 3])
      i += 1
    end
    @thing_colors = []
    @grid3 = grid
    @yaw = -0.8
    @pitch = -0.45
  end

  # Where the picture is in the window, and its size.
  def place(x, y, w, h)
    if @image.nil? || @w != w || @h != h
      close
      @image = SpriteImage.new(@gfx, width: w, height: h)
      @shown = SpriteInstance.new(@gfx, @image, x: x, y: y)
      @w = w
      @h = h
      @solids.view(w, h)
      @cam.focal = @solids.focal.round
      @cam.cx = w / 2
      @cam.cy = h / 2
      turn(0, 0)
    end
    @shown.move(x, y)
    @shown.visible = true
  end

  def hide
    @shown.visible = false if @shown
  end

  def close
    return if @image.nil?
    @shown.destroy
    @image.destroy
    @image = @shown = nil
  end

  # The picture follows the hand that drags it, dots.
  def turn(dx, dy)
    @yaw += dx * 3.0 / @w
    @pitch -= dy * 3.0 / @w
    @pitch = TILT[0] if @pitch < TILT[0]
    @pitch = TILT[1] if @pitch > TILT[1]
    @solids.look(@yaw, @pitch)
    cy = Math.cos(@yaw)
    cp = Math.cos(@pitch)
    m = ArmSolids::MIDDLE
    e = ArmSolids::EYE * 10
    @cam.move_to((-10 * m[1] - e * Math.sin(@yaw) * cp).round, (10 * m[2] - e * Math.sin(@pitch)).round,
                 (10 * m[0] - e * cy * cp).round)
    @cam.turn_to((@yaw * ArmSolids::TURN).round, (@pitch * ArmSolids::TURN).round, 0)
    @desk = corner(FAR, SIDE) + corner(FAR, -SIDE) + corner(NEAR, -SIDE) + corner(NEAR, SIDE)
    @grid = []
    i = 0
    while i < @grid3.size
      @grid += corner(@grid3[i + 2] / 10, @grid3[i] / -10)
      i += 3
    end
  end

  # What is on the desk, as the arm's motion tells it.
  def things=(list)
    shades = []
    @thing_colors = []
    known = []
    list.each do |t|
      next if t["pos"].nil? || t["size"].nil?
      s = ArmPicture.shades(THING_COLORS[known.size % THING_COLORS.size])
      shades += s
      @thing_colors << s[3]
      known << t
    end
    @solids.put_things(known, shades)
    @meshes = @meshes[0, ArmSolids::ARM]
    i = 0
    while i < known.size
      @meshes << mesh(ArmSolids::ARM + i, @thing_colors[i])
      i += 1
    end
  end

  # The arm as it stands: six degrees, 0 (closed) to 100. nil: only the desk.
  def pose(angles, grip)
    @known = !angles.nil?
    @solids.pose(angles, grip) if angles
  end

  # Draws all of it. marks: name => where the hand was (m). live: the keys
  # steer the hand. The caller presents.
  def draw(fill, marks, live)
    start(fill, marks, live)
    step(nil)
  end

  # The same a piece at a time, for a caller that has something else to do
  # every few ms: start, then step until it returns true. Not to be
  # presented before that.
  def start(fill, marks, live)
    @fill = fill
    @marks = marks
    @live = live
    @done = 0
    @count = @known ? (fill ? @solids.paint : @meshes.size) : 0
    @image.set_target
    backdrop
    @image.reset_target
  end

  # Goes on until all is drawn or limit (Machine.board_millis) is reached.
  def step(limit)
    @image.set_target
    while @done < @count && (limit.nil? || Machine.board_millis < limit)
      @fill ? faces : wire
    end
    ended = @done >= @count
    guides if ended && @known
    @image.reset_target
    ended
  end

  def backdrop
    @gfx.fill_rect(0, 0, @w, @h, BACK)
    if @fill
      d = @desk
      @gfx.fill_triangle(d[0], d[1], d[2], d[3], d[4], d[5], DESK)
      @gfx.fill_triangle(d[0], d[1], d[4], d[5], d[6], d[7], DESK)
      @gfx.draw_lines(@grid, GRID)
    else
      @gfx.draw_lines3d(@grid3, @cam, WIRE_GRID)
    end
  end

  # The next few of the triangles.
  def faces
    g = @gfx
    t = @solids.tri
    c = @solids.tint
    i = @done
    k = 6 * i
    last = i + 10
    last = @count if last > @count
    while i < last
      color = c[i]
      if color >= 0
        g.fill_triangle(t[k], t[k + 1], t[k + 2], t[k + 3], t[k + 4], t[k + 5], color)
      else
        g.fill_circle(t[k], t[k + 1], t[k + 2], -1 - color)
      end
      i += 1
      k += 6
    end
    @done = i
  end

  # The next part as lines.
  def wire
    i = @done
    s = @solids
    x, y, z, yaw, pitch, roll = s.stand(i)
    if @meshes[i]
      @gfx.draw_mesh(@meshes[i], @cam, x, y, z, yaw: yaw, pitch: pitch, roll: roll)
    else
      at = s.spot(z / 10.0, x / -10.0, y / 10.0)
      r = s.h[3 * i] * s.focal / ArmSolids::EYE
      @gfx.draw_circle(at[0], at[1], r < 1 ? 1 : r.round, @thing_colors[i - ArmSolids::ARM])
    end
    @done += 1
  end

  # How high the hand is: a line down to the desk and a cross there. The kept
  # places the same way, with their letters.
  def guides
    @marks.each do |name, t|
      next if t.nil?
      a = @solids.spot(t[0] * 1000.0, t[1] * 1000.0, t[2] * 1000.0)
      b = @solids.spot(t[0] * 1000.0, t[1] * 1000.0, 0.0)
      @gfx.draw_line(a[0], a[1], b[0], b[1], 0xFF)
      @gfx.draw_text(a[0] - 3, a[1] - 9, name, 0xFF)
    end
    x, y, z = @solids.tool
    color = @live ? GUIDE : IDLE_GUIDE
    lines = @solids.spot(x, y, z) + @solids.spot(x, y, 0.0)
    lines += @solids.spot(x - 25, y, 0.0) + @solids.spot(x + 25, y, 0.0)
    lines += @solids.spot(x, y - 25, 0.0) + @solids.spot(x, y + 25, 0.0)
    @gfx.draw_lines(lines, color)
  end

  # ------------------------------------------------------------ the shapes

  def corner(forward, left) = @solids.spot(forward, left, 0.0)

  # As draw_lines3d takes them: x right, y up, z away, 0.1 mm.
  def grid
    g = []
    v = NEAR
    while v <= FAR
      g += [-10 * SIDE, 0, 10 * v, 10 * SIDE, 0, 10 * v]
      v += STEP
    end
    v = -SIDE
    while v <= SIDE
      g += [10 * v, 0, 10 * NEAR, 10 * v, 0, 10 * FAR]
      v += STEP
    end
    g
  end

  # nil for a ball.
  def mesh(part, color)
    kind = @solids.kind[part]
    return nil if kind == ArmSolids::BALL
    hx = @solids.h[3 * part] * 10
    hy = @solids.h[3 * part + 1] * 10
    hz = @solids.h[3 * part + 2] * 10
    points = []
    faces = []
    if kind == ArmSolids::BOX
      8.times { |i| points += [(i & 2) == 0 ? hy : -hy, (i & 4) == 0 ? -hz : hz, (i & 1) == 0 ? -hx : hx] }
      6.times { |i| faces << ArmSolids::FACES[4 * i, 4] }
    else
      16.times { |i| points += [-ArmSolids::RIM_Y[i & 7] * hx, i < 8 ? -hz : hz, ArmSolids::RIM_X[i & 7] * hx] }
      8.times { |i| faces << [i, (i + 1) & 7, ((i + 1) & 7) + 8, i + 8] }
      faces << [7, 6, 5, 4, 3, 2, 1, 0] << [8, 9, 10, 11, 12, 13, 14, 15]
    end
    FmrbGfx::Mesh.new(points.map { |v| v.round }, kind == ArmSolids::BOX ? BOX_EDGES : POST_EDGES, color, faces: faces)
  end
end

# The angles between two readings: the way to the newest one takes as long as
# the one before was ago.
class ArmGlide
  SHORT = 60
  LONG = 250

  attr_reader :now

  def initialize
    @from = @to = @now = nil
    @at = 0
    @span = SHORT
  end

  # values: six angles and the gripper.
  def take(values, ms)
    span = ms - @at
    @span = span < SHORT ? SHORT : (span > LONG ? LONG : span)
    @at = ms
    @from = @now || values
    @to = values
  end

  # Goes on to where it is at ms; false when it already was there.
  def go(ms)
    return false if @to.nil? || @now.equal?(@to)
    if @now.nil?
      @now = @to
      return true
    end
    k = (ms - @at) / @span.to_f
    if k >= 1.0 || @from == @to
      @now = @to
      return @from != @to
    end
    v = []
    i = 0
    while i < @to.size
      v << @from[i] + (@to[i] - @from[i]) * k
      i += 1
    end
    @now = v
    true
  end
end
