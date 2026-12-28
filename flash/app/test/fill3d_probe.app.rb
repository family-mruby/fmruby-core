# What filled triangles and filled 3D shapes cost (doc/line_batch_3d L5). Not
# a game: a measurement that writes its numbers to the log (serial) and ends
# by itself, in about a minute.
#
# The picture is a part of the window: small (97x100, as arm_pilot's in its
# window) and large (393x289, as arm_pilot's in full screen). Drawn into it:
# - one n: n triangles, one fill_triangle each
# - batch n: the same n triangles in one fill_triangles, a color each
# - mesh n: n shapes (every third a box, the others 10-sided posts) by
#   fill_mesh, put in order by cam.depth, turning. 12 is an arm of plain
#   parts, 40 one of rounder ones
# The ways the firmware does not have are left out, so the same file measures
# one from before them.
# A phase is FRAMES frames, one every 33.3 ms. Its log line: cmds (the drawing
# calls alone), work (on_update from its start to after present), period (the
# frame interval: 33.3 is 30 fps) and the triangles of the last frame.

class Fill3dProbeApp < FmrbApp
  FRAMES = 50
  PLAN = [[:one, 100], [:one, 300], [:batch, 100], [:batch, 300], [:mesh, 12], [:mesh, 40]]
  SIZES = [[97, 100], [393, 289]]
  BOX_FACES = [[1, 3, 7, 5], [0, 4, 6, 2], [2, 6, 7, 3], [0, 1, 5, 4], [4, 5, 7, 6], [0, 2, 3, 1]]
  # 1024 * cos, sin of a tenth of a turn
  COS10 = [1024, 828, 316, -316, -828, -1024, -828, -316, 316, 828]
  SIN10 = [0, 602, 974, 974, 602, 0, -602, -974, -974, -602]

  def on_create
    @new = @gfx.respond_to?(:fill_triangles)
    @plan = []
    SIZES.each { |s| PLAN.each { |m, n| @plan << [m, n, s[0], s[1]] if m == :one || @new } }
    @step = 0
    @frame = 0
    if @new
      @cam = FmrbGfx::Camera3D.new(near: 10)
      @box = FmrbGfx::Mesh.new(box_points(16, 30, 12), [], 0xB6, faces: BOX_FACES)
      @post = post(14, 34)
    end
    Log.info("f3d: start #{user_area_width}x#{user_area_height}")
  end

  def box_points(x, y, z)
    p = []
    8.times { |i| p.push((i & 1) == 0 ? -x : x, (i & 2) == 0 ? -y : y, (i & 4) == 0 ? z : -z) }
    p
  end

  def post(r, h)
    p = []
    2.times { |k| 10.times { |i| p.push(COS10[i] * r / 1024, k == 0 ? -h : h, SIN10[i] * r / 1024) } }
    f = []
    10.times { |i| f << [i, (i + 1) % 10, (i + 1) % 10 + 10, i + 10] }
    f << [9, 8, 7, 6, 5, 4, 3, 2, 1, 0] << [10, 11, 12, 13, 14, 15, 16, 17, 18, 19]
    FmrbGfx::Mesh.new(p, [], 0xF4, faces: f)
  end

  # n triangles of all shapes and directions, about a ninth of the picture's
  # smaller side from their middles
  def triangles(n, w, h)
    r = (w < h ? w : h) / 9
    @xy = []
    @colors = []
    seed = 12345
    n.times do |i|
      seed = (seed * 1103 + 12347) % 65521
      x = r + seed % (w - 2 * r)
      seed = (seed * 1103 + 12347) % 65521
      y = r + seed % (h - 2 * r)
      3.times do |j|
        a = (i * 3 + j * 3 + (j == 2 ? i % 3 : 0)) % 10
        @xy.push(x + COS10[a] * r / 1024, y + SIN10[a] * r / 1024)
      end
      @colors << 0x24 + (i * 37) % 200
    end
  end

  def start_phase(mode, n, w, h)
    if mode == :mesh
      @cam.focal = (w < h ? w : h) * 2
      @cam.cx = w / 2
      @cam.cy = h / 2
      @places = []
      n.times { |i| @places << [i % 2 == 0 ? @post : @box, (i * 47) % 160 - 80, (i * 71) % 160 - 80, 360 + (i * 31) % 90, i] }
    else
      triangles(n, w, h)
    end
    @sum_cmds = @sum_work = @sum_period = @max_cmds = 0
    @next_t = nil
  end

  def draw(mode, n)
    g = @gfx
    if mode == :batch
      g.fill_triangles(@xy, @colors)
    elsif mode == :one
      t = @xy
      c = @colors
      i = 0
      k = 0
      while i < n
        g.fill_triangle(t[k], t[k + 1], t[k + 2], t[k + 3], t[k + 4], t[k + 5], c[i])
        i += 1
        k += 6
      end
      n
    else
      cam = @cam
      turn = @frame * 9
      sum = 0
      @places.sort_by { |p| -cam.depth(p[1], p[2], p[3]) }.each do |p|
        sum += g.fill_mesh(p[0], cam, p[1], p[2], p[3], yaw: turn + p[4] * 50, pitch: turn / 2, roll: p[4] * 90)
      end
      sum
    end
  end

  def on_update
    t0 = FmrbApp.uptime_us
    if @step >= @plan.size
      Log.info("f3d: done")
      stop
      return 100
    end
    mode, n, w, h = @plan[@step]
    start_phase(mode, n, w, h) if @frame == 0
    @sum_period += t0 - @t_prev if @frame > 1
    @t_prev = t0
    @gfx.fill_rect(0, 0, user_area_width, user_area_height, 0x25)
    t1 = FmrbApp.uptime_us
    count = draw(mode, n)
    t2 = FmrbApp.uptime_us
    @gfx.present
    if @frame > 0
      @sum_cmds += t2 - t1
      @max_cmds = t2 - t1 if t2 - t1 > @max_cmds
      @sum_work += FmrbApp.uptime_us - t0
    end
    @frame += 1
    if @frame >= FRAMES
      Log.info("f3d: #{w}x#{h} #{mode} n=#{n} tris=#{count} cmds=#{ms(@sum_cmds, FRAMES - 1)} max=#{ms(@max_cmds, 1)} " \
               "work=#{ms(@sum_work, FRAMES - 1)} period=#{ms(@sum_period, FRAMES - 2)}")
      @step += 1
      @frame = 0
      return 200
    end
    @next_t = t0 if @next_t.nil?
    @next_t += 33333
    left = (@next_t - FmrbApp.uptime_us) / 1000
    left < 1 ? 1 : left
  end

  def ms(us, n)
    v = us / n / 10
    "#{v / 100}.#{v % 100 < 10 ? '0' : ''}#{v % 100}"
  end
end
