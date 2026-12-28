# The arm, its gripper and the things on the desk as boxes and posts: where
# each is for six joint angles, and the triangles that show them from a
# point of view. No drawing and no network in here (picture.rb draws;
# doc/tools/test_solids.rb runs this on the PC).
#
# Millimetres; x is forward, y left, z up, the arm's base stands on z = 0. The
# joints' places are those of asterism examples/arm/lib/kinematics.rb.
#
# The marked methods (# @native) become machine code when this file is
# required, where the firmware can do that; elsewhere they run as they are.
# That is why everything is in flat arrays of numbers: 12 floats a part (its
# middle, then its three axes), 16 points a part.
#
# What hides what: the parts are convex, so the faces of one that look at the
# eye never hide each other, and only the parts have to be put in order. For
# two that overlap on the screen, a plane between them says which is behind
# (sort_parts).
class ArmSolids
  DEG = 0.017453292519943295
  TURN = 162.97466172610083 # 1024 / 2 pi
  JOINTS = 6
  GRIPPER = 7          # the frame after the base's (0) and the links' (1 to 6)
  ARM = 12             # the arm's own parts; the things come after them
  BOX = 0
  POST = 1             # eight-sided, along its z
  BALL = 2

  # A joint in the link before it: its place, then its axes x, y, z.
  PLACES = [
    0.0, 0.0, 157.56, 1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0,
    0.0, 0.0, -1.0, 0.0, 0.0, -1.0, 1.0, 0.0, 0.0, 0.0, -1.0, 0.0,
    -110.4, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0,
    -96.0, 0.0, 64.62, 0.0, -1.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0,
    0.0, -73.18, 0.0, 0.0, 0.0, 1.0, -1.0, 0.0, 0.0, 0.0, -1.0, 0.0,
    0.0, 45.6, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, -1.0, 0.0, 1.0, 0.0
  ]
  # The gripper on the flange: 34 mm out, turned about x by 1.579.
  GRIP_OUT = 34.0
  GRIP_C = -0.008203581187197832
  GRIP_S = 0.9999663500616933
  TOOL = [-0.6, 71.0, -8.2]     # between the fingertips, in the gripper

  KINDS = [BOX, POST, BOX, BOX, BOX, BOX, BOX, BOX, BOX, BOX, BOX, BOX]
  # base, shoulder, upper arm, forearm, three of the wrist, palm: the frame
  # they are in, and their middle there. The fingers move (put_fingers).
  FRAMES = [0, 1, 2, 3, 4, 5, 6, 7]
  MIDDLES = [
    0.0, 0.0, 55.0, 0.0, 0.0, -21.0, -54.0, 0.0, 57.5, -47.0, 0.0, 6.5,
    0.0, -8.5, -7.3, 0.0, 6.5, -9.5, 0.0, 0.0, -3.0, 0.0, -1.2, 12.3
  ]
  # Half of what a part measures along its axes. The last four: the links that
  # carry the fingers, the fingers.
  HALVES = [
    55.0, 75.0, 54.0, 24.0, 24.0, 42.0, 76.0, 23.0, 26.0, 67.0, 21.0, 27.0,
    19.0, 28.0, 26.0, 19.0, 28.0, 28.0, 16.0, 16.0, 7.0, 29.0, 31.1, 25.5,
    18.0, 4.0, 6.0, 18.0, 4.0, 6.0, 4.5, 25.0, 10.3, 4.5, 25.0, 10.3
  ]
  CLOSED = -0.7        # rad, how the fingers' links stand at 0
  OPENING = 0.85       # and how much farther at 100
  LINK_LEAN = -0.5340707511102648 # -30.6 degrees

  # Corners of a post, and of its sides' middles.
  RIM_X = [0.9238795, 0.3826834, -0.3826834, -0.9238795, -0.9238795, -0.3826834, 0.3826834, 0.9238795]
  RIM_Y = [0.3826834, 0.9238795, 0.9238795, 0.3826834, -0.3826834, -0.9238795, -0.9238795, -0.3826834]
  SIDE_X = [1.0, 0.7071068, 0.0, -0.7071068, -1.0, -0.7071068, 0.0, 0.7071068]
  SIDE_Y = [0.0, 0.7071068, 1.0, 0.7071068, 0.0, -0.7071068, -1.0, -0.7071068]
  # The corners of a box (x is bit 0, y bit 1, z bit 2) round each face,
  # +x -x +y -y +z -z, counter-clockwise from outside.
  FACES = [1, 3, 7, 5, 0, 4, 6, 2, 2, 6, 7, 3, 0, 1, 5, 4, 4, 5, 7, 6, 0, 2, 3, 1]

  EYE = 1100.0         # mm from the middle of the picture
  MIDDLE = [80.0, 0.0, 140.0]
  SEEN = 500.0         # mm that fill the smaller side of the picture
  # Where the light comes from (one long).
  LIGHT = [-0.35, -0.45, 0.8216447]

  # @rbs @c: Array[float32]
  # @rbs @s: Array[float32]
  # @rbs @f: Array[float32]
  # @rbs @m: Array[float32]
  # @rbs @v: Array[float32]
  # @rbs @h: Array[float32]
  # @rbs @eye: Array[float32]
  # @rbs @sun: Array[float32]
  # @rbs @kind: Array[int32]
  # @rbs @x: Array[int32]
  # @rbs @y: Array[int32]
  # @rbs @edge: Array[int32]
  # @rbs @wait: Array[int32]
  # @rbs @over: Array[int32]
  # @rbs @order: Array[int32]
  # @rbs @shades: Array[int32]
  # @rbs @tri: Array[int32]
  # @rbs @tint: Array[int32]
  # @rbs @n: int32
  # @rbs @k: int32
  # @rbs @w: int32
  # @rbs @tall: int32
  # @rbs @focal: float32

  attr_reader :m, :h, :kind, :n, :tri, :tint, :order, :focal, :yaw, :pitch

  # shades: four colors for each of the arm's parts, dark to light.
  def initialize(shades)
    @c = Array.new(JOINTS, 1.0)
    @s = Array.new(JOINTS, 0.0)
    @f = Array.new(12 * (GRIPPER + 1), 0.0)
    @f[3] = @f[7] = @f[11] = 1.0
    @eye = Array.new(12, 0.0)
    @sun = Array.new(3, 0.0)
    @arm_shades = shades
    @k = 0
    view(100, 100)
    look(0.0, 0.0)
    put_things([], [])
  end

  # The size of the picture.
  def view(w, h)
    @w = w
    @tall = h
    @focal = (w < h ? w : h) * EYE / SEEN
  end

  # Turns the eye round the middle: yaw + looks to the right, pitch + up
  # (radians).
  def look(yaw, pitch)
    @yaw = yaw
    @pitch = pitch
    cy = Math.cos(yaw)
    sy = Math.sin(yaw)
    cp = Math.cos(pitch)
    sp = Math.sin(pitch)
    # what is right, up and away on the screen, then where the origin is
    e = [-sy, -cy, 0.0, -cy * sp, sy * sp, cp, cy * cp, -sy * cp, sp]
    i = 0
    while i < 3
      a = e[3 * i]
      b = e[3 * i + 1]
      c = e[3 * i + 2]
      @eye[3 * i] = a
      @eye[3 * i + 1] = b
      @eye[3 * i + 2] = c
      @eye[9 + i] = -(a * MIDDLE[0] + b * MIDDLE[1] + c * MIDDLE[2])
      @sun[i] = a * LIGHT[0] + b * LIGHT[1] + c * LIGHT[2]
      i += 1
    end
    @eye[11] += EYE
  end

  # The things on the desk as the arm's motion tells them (metres), shades
  # as in initialize, one set a thing.
  def put_things(things, shades)
    @n = ARM + things.size
    @m = Array.new(12 * @n, 0.0)
    @v = Array.new(12 * @n, 0.0)
    @h = HALVES + Array.new(3 * things.size, 0.0)
    @kind = KINDS + Array.new(things.size, BOX)
    @x = Array.new(16 * @n, 0)
    @y = Array.new(16 * @n, 0)
    @edge = Array.new(4 * @n, 0)
    @wait = Array.new(@n, 0)
    @over = Array.new(@n * @n, 0)
    @order = Array.new(@n, 0)
    @shades = @arm_shades + shades
    @tri = Array.new(6 * 14 * @n, 0)
    @tint = Array.new(14 * @n, 0)
    i = 0
    while i < things.size
      put_thing(ARM + i, things[i])
      i += 1
    end
  end

  def put_thing(part, t)
    p = t["pos"]
    size = t["size"]
    w, x, y, z = t["quat"] || [1.0, 0.0, 0.0, 0.0]
    @kind[part] = t["shape"] == "cylinder" ? POST : (t["shape"] == "sphere" ? BALL : BOX)
    a = [p[0] * 1000.0, p[1] * 1000.0, p[2] * 1000.0,
         1.0 - 2 * (y * y + z * z), 2.0 * (x * y + w * z), 2.0 * (x * z - w * y),
         2.0 * (x * y - w * z), 1.0 - 2 * (x * x + z * z), 2.0 * (y * z + w * x),
         2.0 * (x * z + w * y), 2.0 * (y * z - w * x), 1.0 - 2 * (x * x + y * y)]
    i = 0
    while i < 12
      @m[12 * part + i] = a[i]
      i += 1
    end
    i = 0
    while i < 3
      @h[3 * part + i] = size[i] * 500.0
      i += 1
    end
  end

  # The six angles in degrees, the gripper 0 (closed) to 100.
  def pose(angles, grip)
    i = 0
    while i < JOINTS
      a = angles[i] * DEG
      @c[i] = Math.cos(a)
      @s[i] = Math.sin(a)
      i += 1
    end
    g = CLOSED + OPENING * grip / 100.0
    put_arm(Math.cos(g), Math.sin(g), Math.cos(g + LINK_LEAN), Math.sin(g + LINK_LEAN))
  end

  # A point of a frame, in the world.
  def point(frame, x, y, z)
    k = 12 * frame
    f = @f
    [f[k] + f[k + 3] * x + f[k + 6] * y + f[k + 9] * z,
     f[k + 1] + f[k + 4] * x + f[k + 7] * y + f[k + 10] * z,
     f[k + 2] + f[k + 5] * x + f[k + 8] * y + f[k + 11] * z]
  end

  # How a part stands, for FmrbGfx#draw_mesh: x to the right, y up, z away
  # (0.1 mm), then yaw, pitch and roll (1024 a turn).
  def stand(part)
    k = 12 * part
    m = @m
    up = m[k + 5]
    if up > 0.99999 || up < -0.99999
      yaw = 0.0
      roll = Math.atan2(m[k + 10], m[k + 7])
    else
      yaw = Math.atan2(-m[k + 4], m[k + 3])
      roll = Math.atan2(-m[k + 8], m[k + 11])
    end
    pitch = Math.atan2(up, Math.sqrt(m[k + 3] * m[k + 3] + m[k + 4] * m[k + 4]))
    [(m[k + 1] * -10).round, (m[k + 2] * 10).round, (m[k] * 10).round,
     (yaw * TURN).round, (pitch * TURN).round, (roll * TURN).round]
  end

  def tool = point(GRIPPER, TOOL[0], TOOL[1], TOOL[2])

  # Where a point of the world is in the picture.
  def spot(x, y, z)
    e = @eye
    k = @focal / (e[6] * x + e[7] * y + e[8] * z + e[11])
    [(@w / 2 + (e[0] * x + e[1] * y + e[2] * z + e[9]) * k).round,
     (@tall / 2 - (e[3] * x + e[4] * y + e[5] * z + e[10]) * k).round]
  end

  # ------------------------------------------------------- where the parts are

  # @native
  #: (float32, float32, float32, float32) -> void
  def put_arm(gc, gs, lc, ls)
    chain
    part = 0
    while part < 8
      k = 3 * part
      put(part, FRAMES[part], MIDDLES[k], MIDDLES[k + 1], MIDDLES[k + 2])
      part += 1
    end
    # The links turn about the pins at (-12, 5) and (12, 5); the fingers hang on
    # their ends and stay parallel.
    put(8, 7, -12.0 - 13.5 * gc - 8.0 * gs, 5.0 - 13.5 * gs + 8.0 * gc, -5.0)
    put(9, 7, 12.0 + 13.5 * gc + 8.0 * gs, 5.0 - 13.5 * gs + 8.0 * gc, -5.0)
    turn(8, lc, ls)
    turn(9, lc, -ls)
    put(10, 7, 2.23 - 27.0 * gc - 16.0 * gs, 33.0 - 27.0 * gs + 16.0 * gc, -8.2)
    put(11, 7, -3.44 + 27.0 * gc + 16.0 * gs, 33.0 - 27.0 * gs + 16.0 * gc, -8.2)
  end

  # The frames, each from the one before.
  # @native
  #: () -> void
  def chain
    i = 0
    while i < 6
      p = 12 * i
      # turned about its own z: x and y mix
      c = @c[i]
      s = @s[i]
      j = 0
      while j < 3
        a = @f[p + 3 + j]
        b = @f[p + 6 + j]
        d = @f[p + 9 + j]
        x = a * PLACES[p + 3] + b * PLACES[p + 4] + d * PLACES[p + 5]
        y = a * PLACES[p + 6] + b * PLACES[p + 7] + d * PLACES[p + 8]
        @f[p + 12 + j] = @f[p + j] + a * PLACES[p] + b * PLACES[p + 1] + d * PLACES[p + 2]
        @f[p + 15 + j] = x * c + y * s
        @f[p + 18 + j] = y * c - x * s
        @f[p + 21 + j] = a * PLACES[p + 9] + b * PLACES[p + 10] + d * PLACES[p + 11]
        j += 1
      end
      i += 1
    end
    j = 0
    while j < 3
      y = @f[78 + j]
      z = @f[81 + j]
      @f[84 + j] = @f[72 + j] + z * GRIP_OUT
      @f[87 + j] = @f[75 + j]
      @f[90 + j] = y * GRIP_C + z * GRIP_S
      @f[93 + j] = z * GRIP_C - y * GRIP_S
      j += 1
    end
  end

  # @native
  #: (int32, int32, float32, float32, float32) -> void
  def put(part, frame, x, y, z)
    p = 12 * part
    k = 12 * frame
    j = 0
    while j < 3
      a = @f[k + 3 + j]
      b = @f[k + 6 + j]
      c = @f[k + 9 + j]
      @m[p + j] = @f[k + j] + a * x + b * y + c * z
      @m[p + 3 + j] = a
      @m[p + 6 + j] = b
      @m[p + 9 + j] = c
      j += 1
    end
  end

  # A part turned about its own z.
  # @native
  #: (int32, float32, float32) -> void
  def turn(part, c, s)
    p = 12 * part + 3
    j = 0
    while j < 3
      a = @m[p + j]
      b = @m[p + 3 + j]
      @m[p + j] = a * c + b * s
      @m[p + 3 + j] = b * c - a * s
      j += 1
    end
  end

  # ------------------------------------------------------- how they are seen

  # Fills tri (six numbers a triangle) and tint (its color), the farthest first,
  # and returns how many. A ball is a circle: its middle and its radius, the
  # color as -1 - color.
  # @native
  #: () -> int32
  def paint
    i = 0
    while i < @n
      see(i)
      corners(i)
      i += 1
    end
    sort_parts
    @k = 0
    i = 0
    while i < @n
      p = @order[i]
      if @edge[4 * p + 2] >= 0 && @edge[4 * p] < @w && @edge[4 * p + 3] >= 0 && @edge[4 * p + 1] < @tall
        if @kind[p] == BOX
          show_box(p)
        elsif @kind[p] == POST
          show_post(p)
        else
          show_ball(p)
        end
      end
      i += 1
    end
    @k
  end

  # A part from the eye: x right, y up, z away.
  # @native
  #: (int32) -> void
  def see(part)
    p = 12 * part
    i = 0
    while i < 3
      a = @eye[3 * i]
      b = @eye[3 * i + 1]
      c = @eye[3 * i + 2]
      @v[p + i] = a * @m[p] + b * @m[p + 1] + c * @m[p + 2] + @eye[9 + i]
      @v[p + 3 + i] = a * @m[p + 3] + b * @m[p + 4] + c * @m[p + 5]
      @v[p + 6 + i] = a * @m[p + 6] + b * @m[p + 7] + c * @m[p + 8]
      @v[p + 9 + i] = a * @m[p + 9] + b * @m[p + 10] + c * @m[p + 11]
      i += 1
    end
  end

  # Its corners on the screen, and the rectangle round them.
  # @native
  #: (int32) -> void
  def corners(part)
    @edge[4 * part] = 100000
    @edge[4 * part + 1] = 100000
    @edge[4 * part + 2] = -100000
    @edge[4 * part + 3] = -100000
    hx = @h[3 * part]
    hy = @h[3 * part + 1]
    hz = @h[3 * part + 2]
    kind = @kind[part]
    if kind == BOX
      i = 0
      while i < 8
        corner(part, i, (i & 1) == 0 ? -hx : hx, (i & 2) == 0 ? -hy : hy, (i & 4) == 0 ? -hz : hz)
        i += 1
      end
    elsif kind == POST
      i = 0
      while i < 8
        corner(part, i, RIM_X[i] * hx, RIM_Y[i] * hx, -hz)
        corner(part, i + 8, RIM_X[i] * hx, RIM_Y[i] * hx, hz)
        i += 1
      end
    else
      # the middle and the radius
      corner(part, 0, 0.0, 0.0, 0.0)
      r = (hx * @focal / @v[12 * part + 2] + 0.5).to_i
      @x[16 * part + 1] = r
      @edge[4 * part] -= r
      @edge[4 * part + 1] -= r
      @edge[4 * part + 2] += r
      @edge[4 * part + 3] += r
    end
  end

  # @native
  #: (int32, int32, float32, float32, float32) -> void
  def corner(part, i, x, y, z)
    p = 12 * part
    k = @focal / (@v[p + 2] + @v[p + 5] * x + @v[p + 8] * y + @v[p + 11] * z)
    # 1000 more and less: to_i cuts toward 0
    sx = ((@v[p] + @v[p + 3] * x + @v[p + 6] * y + @v[p + 9] * z) * k + 1000.5).to_i - 1000 + @w / 2
    sy = @tall / 2 + 1000 - ((@v[p + 1] + @v[p + 4] * x + @v[p + 7] * y + @v[p + 10] * z) * k + 1000.5).to_i
    @x[16 * part + i] = sx
    @y[16 * part + i] = sy
    e = 4 * part
    @edge[e] = sx if sx < @edge[e]
    @edge[e + 1] = sy if sy < @edge[e + 1]
    @edge[e + 2] = sx if sx > @edge[e + 2]
    @edge[e + 3] = sy if sy > @edge[e + 3]
  end

  # @order: the farthest first. @wait: how many are behind a part and not
  # drawn yet.
  # @native
  #: () -> void
  def sort_parts
    n = @n
    i = 0
    while i < n
      @wait[i] = 0
      i += 1
    end
    i = 0
    while i < n
      j = i + 1
      while j < n
        o = overlap(i, j) ? front(i, j) : 0
        @over[i * n + j] = o
        @over[j * n + i] = -o
        if o > 0
          @wait[i] += 1
        elsif o < 0
          @wait[j] += 1
        end
        j += 1
      end
      i += 1
    end
    k = 0
    while k < n
      # Of those that nothing is behind of, the farthest. When each has
      # something behind it (three round each other), the farthest of all.
      best = -1
      free = false
      i = 0
      while i < n
        w = @wait[i]
        if w >= 0
          if best < 0 || (w == 0 && !free) || ((w == 0) == free && @v[12 * i + 2] > @v[12 * best + 2])
            best = i
            free = w == 0
          end
        end
        i += 1
      end
      @order[k] = best
      @wait[best] = -1
      i = 0
      while i < n
        @wait[i] -= 1 if @wait[i] > 0 && @over[i * n + best] > 0
        i += 1
      end
      k += 1
    end
  end

  # @native
  #: (int32, int32) -> bool
  def overlap(a, b)
    a *= 4
    b *= 4
    @edge[a] <= @edge[b + 2] && @edge[b] <= @edge[a + 2] && @edge[a + 1] <= @edge[b + 3] && @edge[b + 1] <= @edge[a + 3]
  end

  # 1 when a is in front of b, -1 when it is behind.
  # @native
  #: (int32, int32) -> int32
  def front(a, b)
    gap = -1000000.0
    side = 1
    # Of the six directions the faces of the two look in, the one that has them
    # farthest apart: the plane halfway parts them, and what is on the eye's
    # side of it is in front.
    i = 0
    while i < 6
      p = i < 3 ? a : b
      q = i < 3 ? b : a
      j = i % 3
      k = 12 * p + 3 + 3 * j
      x = @v[k]
      y = @v[k + 1]
      z = @v[k + 2]
      at = @v[12 * p] * x + @v[12 * p + 1] * y + @v[12 * p + 2] * z
      d = @v[12 * q] * x + @v[12 * q + 1] * y + @v[12 * q + 2] * z - at
      sign = d < 0.0 ? -1.0 : 1.0
      half = @h[3 * p + j]
      apart = d * sign - half - reach(q, x, y, z)
      if apart > gap
        gap = apart
        # the eye is at 0: is it beyond the plane, where q is?
        eye_at_q = -at * sign - half - apart / 2.0 > 0.0
        side = eye_at_q == (i < 3) ? -1 : 1
      end
      i += 1
    end
    side
  end

  # How far a part goes from its middle in a direction.
  # @native
  #: (int32, float32, float32, float32) -> float32
  def reach(part, x, y, z)
    p = 12 * part
    r = 0.0
    j = 0
    while j < 3
      k = p + 3 + 3 * j
      r += (@v[k] * x + @v[k + 1] * y + @v[k + 2] * z).abs * @h[3 * part + j]
      j += 1
    end
    r
  end

  # Which of its four colors a face has that looks this way.
  # @native
  #: (int32, float32, float32, float32) -> int32
  def shade(part, x, y, z)
    l = x * @sun[0] + y * @sun[1] + z * @sun[2]
    @shades[4 * part + (l > 0.65 ? 3 : (l > 0.3 ? 2 : (l > -0.1 ? 1 : 0)))]
  end

  # @native
  #: (int32) -> void
  def show_box(part)
    p = 12 * part
    q = 16 * part
    j = 0
    while j < 3
      k = p + 3 + 3 * j
      x = @v[k]
      y = @v[k + 1]
      z = @v[k + 2]
      at = @v[p] * x + @v[p + 1] * y + @v[p + 2] * z
      half = @h[3 * part + j]
      if at < -half
        color = shade(part, x, y, z)
        f = 8 * j
        four(q + FACES[f], q + FACES[f + 1], q + FACES[f + 2], q + FACES[f + 3], color)
      elsif at > half
        color = shade(part, -x, -y, -z)
        f = 8 * j + 4
        four(q + FACES[f], q + FACES[f + 1], q + FACES[f + 2], q + FACES[f + 3], color)
      end
      j += 1
    end
  end

  # @native
  #: (int32) -> void
  def show_post(part)
    p = 12 * part
    q = 16 * part
    # its middle along its own axes, seen from the eye
    ax = @v[p] * @v[p + 3] + @v[p + 1] * @v[p + 4] + @v[p + 2] * @v[p + 5]
    ay = @v[p] * @v[p + 6] + @v[p + 1] * @v[p + 7] + @v[p + 2] * @v[p + 8]
    az = @v[p] * @v[p + 9] + @v[p + 1] * @v[p + 10] + @v[p + 2] * @v[p + 11]
    half = @h[3 * part + 2]
    r = @h[3 * part] * 0.9238795
    i = 0
    while i < 8
      # side i is between the corners i - 1 and i
      if ax * SIDE_X[i] + ay * SIDE_Y[i] < -r
        x = @v[p + 3] * SIDE_X[i] + @v[p + 6] * SIDE_Y[i]
        y = @v[p + 4] * SIDE_X[i] + @v[p + 7] * SIDE_Y[i]
        z = @v[p + 5] * SIDE_X[i] + @v[p + 8] * SIDE_Y[i]
        l = (i + 7) & 7
        four(q + l, q + i, q + i + 8, q + l + 8, shade(part, x, y, z))
      end
      i += 1
    end
    if az < -half
      cap(q + 8, shade(part, @v[p + 9], @v[p + 10], @v[p + 11]))
    elsif az > half
      cap(q, shade(part, -@v[p + 9], -@v[p + 10], -@v[p + 11]))
    end
  end

  # @native
  #: (int32, int32) -> void
  def cap(q, color)
    four(q, q + 1, q + 2, q + 3, color)
    four(q, q + 3, q + 4, q + 5, color)
    four(q, q + 5, q + 6, q + 7, color)
  end

  # @native
  #: (int32) -> void
  def show_ball(part)
    q = 16 * part
    three(q, q, q, -1 - @shades[4 * part + 2])
    @tri[6 * @k - 4] = @x[q + 1]
  end

  # @native
  #: (int32, int32, int32, int32, int32) -> void
  def four(a, b, c, d, color)
    three(a, b, c, color)
    three(a, c, d, color)
  end

  # @native
  #: (int32, int32, int32, int32) -> void
  def three(a, b, c, color)
    t = 6 * @k
    @tri[t] = @x[a]
    @tri[t + 1] = @y[a]
    @tri[t + 2] = @x[b]
    @tri[t + 3] = @y[b]
    @tri[t + 4] = @x[c]
    @tri[t + 5] = @y[c]
    @tint[@k] = color
    @k += 1
  end
end
