# ArmSolids of arm_pilot's solids.rb written as one would without thinking of
# PicoAOT: small arrays for points and axes, methods that return them, a list
# of faces per kind. Same results, same interface for picture.rb. For the
# comparison in ../p3.md only.
class ArmSolidsPlain
  S = ArmSolids
  JOINTS = [
    [[0.0, 0.0, 157.56], [[1.0, 0.0, 0.0], [0.0, 1.0, 0.0], [0.0, 0.0, 1.0]]],
    [[0.0, 0.0, -1.0], [[0.0, 0.0, -1.0], [1.0, 0.0, 0.0], [0.0, -1.0, 0.0]]],
    [[-110.4, 0.0, 0.0], [[1.0, 0.0, 0.0], [0.0, 1.0, 0.0], [0.0, 0.0, 1.0]]],
    [[-96.0, 0.0, 64.62], [[0.0, -1.0, 0.0], [1.0, 0.0, 0.0], [0.0, 0.0, 1.0]]],
    [[0.0, -73.18, 0.0], [[0.0, 0.0, 1.0], [-1.0, 0.0, 0.0], [0.0, -1.0, 0.0]]],
    [[0.0, 45.6, 0.0], [[1.0, 0.0, 0.0], [0.0, 0.0, -1.0], [0.0, 1.0, 0.0]]]
  ]
  GRIP = [[0.0, 0.0, S::GRIP_OUT], [[1.0, 0.0, 0.0], [0.0, S::GRIP_C, S::GRIP_S], [0.0, -S::GRIP_S, S::GRIP_C]]]
  # The corners round each side: post
  SIDES = [[7, 0, 8, 15], [0, 1, 9, 8], [1, 2, 10, 9], [2, 3, 11, 10], [3, 4, 12, 11], [4, 5, 13, 12], [5, 6, 14, 13], [6, 7, 15, 14]]

  class Part
    attr_reader :kind, :half, :shades
    attr_accessor :at, :axes, :seen, :turned, :dots, :edge, :wait

    def initialize(kind, half, at, axes, shades)
      @kind = kind
      @half = half
      @at = at
      @axes = axes
      @shades = shades
    end
  end

  attr_reader :tri, :tint, :focal

  def initialize(shades)
    @arm = []
    S::ARM.times { |i| @arm << Part.new(S::KINDS[i], S::HALVES[3 * i, 3], nil, nil, shades[4 * i, 4]) }
    @parts = @arm
    view(100, 100)
    look(0.0, 0.0)
  end

  def view(w, h)
    @w = w
    @tall = h
    @focal = (w < h ? w : h) * S::EYE / S::SEEN
  end

  def look(yaw, pitch)
    cy = Math.cos(yaw)
    sy = Math.sin(yaw)
    cp = Math.cos(pitch)
    sp = Math.sin(pitch)
    @right = [-sy, -cy, 0.0]
    @up = [-cy * sp, sy * sp, cp]
    @away = [cy * cp, -sy * cp, sp]
    @shift = [-dot(@right, S::MIDDLE), -dot(@up, S::MIDDLE), S::EYE - dot(@away, S::MIDDLE)]
    @sun = seen(S::LIGHT)
  end

  def put_things(things, shades)
    @parts = @arm.dup
    things.each_with_index do |t, i|
      p = t["pos"].map { |v| v * 1000.0 }
      half = t["size"].map { |v| v * 500.0 }
      w, x, y, z = t["quat"] || [1.0, 0.0, 0.0, 0.0]
      kind = t["shape"] == "cylinder" ? S::POST : (t["shape"] == "sphere" ? S::BALL : S::BOX)
      axes = [[1.0 - 2 * (y * y + z * z), 2.0 * (x * y + w * z), 2.0 * (x * z - w * y)],
              [2.0 * (x * y - w * z), 1.0 - 2 * (x * x + z * z), 2.0 * (y * z + w * x)],
              [2.0 * (x * z + w * y), 2.0 * (y * z - w * x), 1.0 - 2 * (x * x + y * y)]]
      @parts << Part.new(kind, half, p, axes, shades[4 * i, 4])
    end
  end

  def pose(angles, grip)
    frame = [[0.0, 0.0, 0.0], [[1.0, 0.0, 0.0], [0.0, 1.0, 0.0], [0.0, 0.0, 1.0]]]
    frames = [frame]
    i = 0
    while i < JOINTS.size
      frame = turn(inside(frame, JOINTS[i]), angles[i] * S::DEG)
      frames << frame
      i += 1
    end
    @grip = inside(frame, GRIP)
    frames << @grip
    i = 0
    while i < 8
      put(i, frames[i], S::MIDDLES[3 * i, 3])
      i += 1
    end
    g = S::CLOSED + S::OPENING * grip / 100.0
    c = Math.cos(g)
    s = Math.sin(g)
    x = 13.5 * c + 8.0 * s
    y = 5.0 - 13.5 * s + 8.0 * c
    put(8, turn([point(@grip, [-12.0 - x, y, -5.0]), @grip[1]], g + S::LINK_LEAN), [0.0, 0.0, 0.0])
    put(9, turn([point(@grip, [12.0 + x, y, -5.0]), @grip[1]], -g - S::LINK_LEAN), [0.0, 0.0, 0.0])
    x = 27.0 * c + 16.0 * s
    y = 33.0 - 27.0 * s + 16.0 * c
    put(10, @grip, [2.23 - x, y, -8.2])
    put(11, @grip, [-3.44 + x, y, -8.2])
  end

  def tool = point(@grip, S::TOOL)

  def kind = @parts.map { |p| p.kind }

  def h = @parts.flat_map { |p| p.half }

  def spot(x, y, z)
    p = [x, y, z]
    k = @focal / (dot(@away, p) + @shift[2])
    [(@w / 2 + (dot(@right, p) + @shift[0]) * k).round, (@tall / 2 - (dot(@up, p) + @shift[1]) * k).round]
  end

  def stand(part)
    at = @parts[part].at
    a, b, c = @parts[part].axes
    if a[2] > 0.99999 || a[2] < -0.99999
      yaw = 0.0
      roll = Math.atan2(c[1], b[1])
    else
      yaw = Math.atan2(-a[1], a[0])
      roll = Math.atan2(-b[2], c[2])
    end
    pitch = Math.atan2(a[2], Math.sqrt(a[0] * a[0] + a[1] * a[1]))
    [(at[1] * -10).round, (at[2] * 10).round, (at[0] * 10).round,
     (yaw * S::TURN).round, (pitch * S::TURN).round, (roll * S::TURN).round]
  end

  def paint
    @tri = []
    @tint = []
    @parts.each { |p| look_at(p) }
    in_order.each do |p|
      e = p.edge
      next if e[2] < 0 || e[0] >= @w || e[3] < 0 || e[1] >= @tall
      if p.kind == S::BOX
        show_box(p)
      elsif p.kind == S::POST
        show_post(p)
      else
        x, y = p.dots[0]
        r = p.dots[1]
        @tri << x << y << r << y << x << y
        @tint << -1 - p.shades[2]
      end
    end
    @tint.size
  end

  private

  def dot(a, b) = a[0] * b[0] + a[1] * b[1] + a[2] * b[2]

  # A direction from the eye.
  def seen(v) = [dot(@right, v), dot(@up, v), dot(@away, v)]

  def point(frame, v)
    p, (a, b, c) = frame
    x, y, z = v
    [p[0] + a[0] * x + b[0] * y + c[0] * z, p[1] + a[1] * x + b[1] * y + c[1] * z, p[2] + a[2] * x + b[2] * y + c[2] * z]
  end

  def inside(frame, place)
    o = [[0.0, 0.0, 0.0], frame[1]]
    [point(frame, place[0]), place[1].map { |v| point(o, v) }]
  end

  # About its own z.
  def turn(frame, angle)
    c = Math.cos(angle)
    s = Math.sin(angle)
    a, b, z = frame[1]
    [frame[0], [[a[0] * c + b[0] * s, a[1] * c + b[1] * s, a[2] * c + b[2] * s],
                [b[0] * c - a[0] * s, b[1] * c - a[1] * s, b[2] * c - a[2] * s], z]]
  end

  def put(i, frame, middle)
    @arm[i].at = point(frame, middle)
    @arm[i].axes = frame[1]
  end

  def look_at(p)
    v = seen(p.at)
    p.seen = [v[0] + @shift[0], v[1] + @shift[1], v[2] + @shift[2]]
    p.turned = p.axes.map { |a| seen(a) }
    x, y, z = p.half
    if p.kind == S::BOX
      dots = [[-x, -y, -z], [x, -y, -z], [-x, y, -z], [x, y, -z], [-x, -y, z], [x, -y, z], [-x, y, z], [x, y, z]]
    elsif p.kind == S::POST
      dots = []
      [-z, z].each { |h| 8.times { |i| dots << [S::RIM_X[i] * x, S::RIM_Y[i] * x, h] } }
    else
      at = on_screen([p.seen, p.turned], [0.0, 0.0, 0.0])
      r = (x * @focal / p.seen[2] + 0.5).to_i
      p.dots = [at, r]
      p.edge = [at[0] - r, at[1] - r, at[0] + r, at[1] + r]
      return
    end
    frame = [p.seen, p.turned]
    p.dots = dots.map { |d| on_screen(frame, d) }
    xs = p.dots.map { |d| d[0] }
    ys = p.dots.map { |d| d[1] }
    p.edge = [xs.min, ys.min, xs.max, ys.max]
  end

  def on_screen(frame, d)
    x, y, z = point(frame, d)
    k = @focal / z
    [(x * k + 1000.5).to_i - 1000 + @w / 2, @tall / 2 + 1000 - (y * k + 1000.5).to_i]
  end

  # The farthest first.
  def in_order
    @parts.each { |p| p.wait = [] }
    i = 0
    while i < @parts.size
      a = @parts[i]
      j = i + 1
      while j < @parts.size
        b = @parts[j]
        if overlap?(a.edge, b.edge)
          front?(a, b) ? a.wait << b : b.wait << a
        end
        j += 1
      end
      i += 1
    end
    left = @parts.dup
    order = []
    until left.empty?
      free = left.select { |p| p.wait.empty? }
      free = left if free.empty?
      best = free[0]
      free.each { |p| best = p if p.seen[2] > best.seen[2] }
      left.delete(best)
      left.each { |p| p.wait.delete(best) }
      order << best
    end
    order
  end

  def overlap?(a, b) = a[0] <= b[2] && b[0] <= a[2] && a[1] <= b[3] && b[1] <= a[3]

  # Is a nearer than b? By the face that has them farthest apart.
  def front?(a, b)
    gap = nil
    in_front = true
    [[a, b], [b, a]].each do |p, q|
      p.turned.each_with_index do |axis, j|
        at = dot(p.seen, axis)
        d = dot(q.seen, axis) - at
        sign = d < 0.0 ? -1.0 : 1.0
        reach = 0.0
        q.turned.each_with_index { |r, i| reach += dot(r, axis).abs * q.half[i] }
        apart = d * sign - p.half[j] - reach
        if gap.nil? || apart > gap
          gap = apart
          eye_at_q = -at * sign - p.half[j] - apart / 2.0 > 0.0
          in_front = eye_at_q != p.equal?(a)
        end
      end
    end
    in_front
  end

  def shade(p, v)
    l = dot(v, @sun)
    p.shades[l > 0.65 ? 3 : (l > 0.3 ? 2 : (l > -0.1 ? 1 : 0))]
  end

  def four(p, a, b, c, d, color)
    a = p.dots[a]
    b = p.dots[b]
    c = p.dots[c]
    d = p.dots[d]
    @tri << a[0] << a[1] << b[0] << b[1] << c[0] << c[1] << a[0] << a[1] << c[0] << c[1] << d[0] << d[1]
    @tint << color << color
  end

  def show_box(p)
    p.turned.each_with_index do |axis, j|
      at = dot(p.seen, axis)
      if at < -p.half[j]
        four(p, *S::FACES[8 * j, 4], shade(p, axis))
      elsif at > p.half[j]
        four(p, *S::FACES[8 * j + 4, 4], shade(p, axis.map { |v| -v }))
      end
    end
  end

  def show_post(p)
    a, b, c = p.turned
    ax = dot(p.seen, a)
    ay = dot(p.seen, b)
    az = dot(p.seen, c)
    8.times do |i|
      x = S::SIDE_X[i]
      y = S::SIDE_Y[i]
      next unless ax * x + ay * y < -p.half[0] * 0.9238795
      four(p, *SIDES[i], shade(p, [a[0] * x + b[0] * y, a[1] * x + b[1] * y, a[2] * x + b[2] * y]))
    end
    if az < -p.half[2]
      cap(p, 8, shade(p, c))
    elsif az > p.half[2]
      cap(p, 0, shade(p, c.map { |v| -v }))
    end
  end

  def cap(p, q, color)
    four(p, q, q + 1, q + 2, q + 3, color)
    four(p, q, q + 3, q + 4, q + 5, color)
    four(p, q, q + 5, q + 6, q + 7, color)
  end
end
