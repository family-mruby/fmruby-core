# How many 3D lines fit 30 fps (doc/line_batch_3d L2). Not a game: a
# measurement that writes its numbers to the log (serial) and ends by itself.
#
# The scene is vector_wing's (family-mruby-apps dev/games): a ground grid
# that flows toward the camera (42 lines), a rolling ship (12) and n cubes
# (12 lines each) standing on the grid; 16 cubes make the 246 lines of the
# request. It is drawn three ways:
# - line: the integer maths in Ruby (as vector_wing does), one draw_line a
#   line (what the request measured)
# - lines: the same Ruby maths, the 2D lines into one draw_lines call
# - c: draw_lines3d for the grid and draw_mesh for the ship and the cubes
#   (the maths in the firmware's C)
# and, the c way, with what L4 added (doc/line_batch_3d L4):
# - fog: the camera's fog (every line a color of its own: 15 a command)
# - cull: the cubes with their faces (the lines of the faces turned away
#   are left out)
# - off: 48 more cubes off the view (to the sides, behind, past the far
#   plane), left out whole by their bounding spheres
# - offsph: the same 48 through draw_mesh_raw with the shape's cull data
# - offraw: the same 48 through draw_mesh_raw without it (what they cost
#   when every line is worked out and dropped, as in L2); offsph and offraw
#   pack the pose in Ruby the same way, so only the sphere differs
# - rawsph, rawnone: the cubes (all on the view) through draw_mesh_raw with
#   and without the cull data: what the sphere test costs a shape it keeps
# Each phase is FRAMES frames paced to one every 33.3 ms (the wait runs to
# the next frame's time, as vector_wing does). The log line per phase:
# period (the frame interval: 33.3 is 30 fps), work (on_update from its
# start to after present) and the lines drawn in the last frame.

class Wire3dProbeApp < FmrbApp
  FRAMES = 60
  PLAN = [[:line, 16], [:lines, 16], [:c, 16], [:fog, 16], [:cull, 16], [:off, 16], [:offsph, 16], [:offraw, 16],
          [:rawsph, 64], [:rawnone, 64],
          [:line, 8], [:lines, 24], [:c, 32], [:c, 48], [:c, 64], [:c, 80], [:c, 96], [:c, 128]]
  OFF = 48
  FOCAL = 220
  NEAR = 12
  GROUND = -60
  GRID = 60
  FAR = 1500
  GRID_X = 480
  SHIP_Z = 130
  SPEED = 12
  # cos, sin * 256 of the ship's roll, and the same as an angle (1024 a turn)
  ROLL = [241, -88, 252, -44, 256, 0, 252, 44, 241, 88]
  ROLL_A = [-57, -28, 0, 28, 57]
  SHIP_PTS = [0, 0, 34, -32, -4, -8, 32, -4, -8, 0, 9, -6, 0, -5, -10, -12, -2, -8, 12, -2, -8]
  SHIP_EDGES = [0, 1, 0, 2, 0, 3, 0, 4, 1, 5, 2, 6, 5, 3, 6, 3, 5, 4, 6, 4, 1, 3, 2, 3]
  CUBE_PTS = [-20, -20, -20, 20, -20, -20, 20, 20, -20, -20, 20, -20,
              -20, -20, 20, 20, -20, 20, 20, 20, 20, -20, 20, 20]
  CUBE_EDGES = [0, 1, 1, 2, 2, 3, 3, 0, 4, 5, 5, 6, 6, 7, 7, 4, 0, 4, 1, 5, 2, 6, 3, 7]
  # counter-clockwise as seen from outside
  CUBE_FACES = [[0, 1, 2, 3], [5, 4, 7, 6], [4, 0, 3, 7], [1, 5, 6, 2], [4, 5, 1, 0], [3, 2, 6, 7]]

  def on_create
    @w = user_area_width
    @h = user_area_height
    @cx = @w / 2
    @cy = @h * 2 / 5
    @ship = FmrbGfx::Mesh.new(SHIP_PTS, SHIP_EDGES, 0x1F)
    @cube = FmrbGfx::Mesh.new(CUBE_PTS, CUBE_EDGES, 0xE8)
    @faced = FmrbGfx::Mesh.new(CUBE_PTS, CUBE_EDGES, 0xE8, faces: CUBE_FACES)
    @cam = FmrbGfx::Camera3D.new(focal: FOCAL, cx: @cx, cy: @cy, near: NEAR)
    @fog_cam = FmrbGfx::Camera3D.new(focal: FOCAL, cx: @cx, cy: @cy, near: NEAR,
                                     fog_near: 200, fog_far: FAR, fog_color: 0)
    @pose = "\x00" * 32
    @wx = Array.new(16, 0)
    @wy = Array.new(16, 0)
    @wz = Array.new(16, 0)
    @sx = Array.new(16, 0)
    @sy = Array.new(16, 0)
    @step = 0
    @frame = 0
    @scroll = 0
    @t_prev = 0
    @sum_period = 0
    @sum_work = 0
    @max_period = 0
    @next_t = nil
    Log.info("w3d: start #{@w}x#{@h}")
  end

  # ---- the Ruby maths (vector_wing's VwView) ----

  def out_line(x0, y0, x1, y1, c)
    if @mode == :line
      @gfx.draw_line(x0, y0, x1, y1, c)
    else
      co = @coords
      co << x0
      co << y0
      co << x1
      co << y1
      @colors << c
    end
    @lines += 1
  end

  def line3(x0, y0, z0, x1, y1, z1, c)
    if z0 < NEAR
      return if z1 < NEAR
      t = (NEAR - z0) * 256 / (z1 - z0)
      x0 += (x1 - x0) * t / 256
      y0 += (y1 - y0) * t / 256
      z0 = NEAR
    elsif z1 < NEAR
      t = (NEAR - z1) * 256 / (z0 - z1)
      x1 += (x0 - x1) * t / 256
      y1 += (y0 - y1) * t / 256
      z1 = NEAR
    end
    out_line(@cx + x0 * FOCAL / z0, @cy - y0 * FOCAL / z0, @cx + x1 * FOCAL / z1, @cy - y1 * FOCAL / z1, c)
  end

  def model(pts, edges, c, ox, oy, oz, rc, rs)
    n = pts.size
    wx = @wx
    wy = @wy
    wz = @wz
    sx = @sx
    sy = @sy
    cx = @cx
    cy = @cy
    ox -= @cam_x
    oy -= @cam_y
    i = 0
    k = 0
    while k < n
      x = pts[k]
      y = pts[k + 1]
      px = (x * rc - y * rs) / 256 + ox
      py = (x * rs + y * rc) / 256 + oy
      pz = pts[k + 2] + oz
      wx[i] = px
      wy[i] = py
      wz[i] = pz
      if pz >= NEAR
        sx[i] = cx + px * FOCAL / pz
        sy[i] = cy - py * FOCAL / pz
      end
      i += 1
      k += 3
    end
    i = 0
    n = edges.size
    while i < n
      a = edges[i]
      b = edges[i + 1]
      if wz[a] >= NEAR && wz[b] >= NEAR
        out_line(sx[a], sy[a], sx[b], sy[b], c)
      else
        line3(wx[a], wy[a], wz[a], wx[b], wy[b], wz[b], c)
      end
      i += 2
    end
  end

  def draw_ruby(cubes)
    @coords = []
    @colors = []
    z = GRID - @scroll
    while z < FAR
      if z >= NEAR
        sy = @cy - (GROUND - @cam_y) * FOCAL / z
        out_line(@cx + (-GRID_X - @cam_x) * FOCAL / z, sy, @cx + (GRID_X - @cam_x) * FOCAL / z, sy,
                 z < FAR / 3 ? 0x14 : 0x0C)
      end
      z += GRID
    end
    x = -GRID_X
    while x <= GRID_X
      line3(x - @cam_x, GROUND - @cam_y, NEAR, x - @cam_x, GROUND - @cam_y, FAR, 0x0C)
      x += GRID
    end
    i = 0
    while i < cubes
      model(CUBE_PTS, CUBE_EDGES, 0xE8, (i % 8 - 4) * 70 + 35, GROUND + 20,
            (i / 8) * 180 + 200 - (@scroll * 3) % 180, 256, 0)
      i += 1
    end
    r = @roll * 2
    model(SHIP_PTS, SHIP_EDGES, 0x1F, @ship_x, @ship_y, SHIP_Z, ROLL[r], ROLL[r + 1])
    @gfx.draw_lines(@coords, @colors) if @mode == :lines
  end

  # ---- the firmware's maths ----

  # draw_mesh_raw without the cull data (offraw)
  def put32(s, o, v)
    s.setbyte(o, v & 0xFF)
    s.setbyte(o + 1, (v >> 8) & 0xFF)
    s.setbyte(o + 2, (v >> 16) & 0xFF)
    s.setbyte(o + 3, (v >> 24) & 0xFF)
  end

  def mesh_raw(mesh, cam, x, y, z, cull)
    pose = @pose
    put32(pose, 0, x)
    put32(pose, 4, y)
    put32(pose, 8, z)
    put32(pose, 24, 256)
    put32(pose, 28, -1)
    @gfx.draw_mesh_raw(cam.instance_variable_get(:@_c), mesh.instance_variable_get(:@_p),
                       mesh.instance_variable_get(:@_e), mesh.instance_variable_get(:@_c),
                       cull ? mesh.instance_variable_get(:@_u) : "", pose)
  end

  # the 48 cubes off the view: to the left and right, behind the camera
  # raw: nil (draw_mesh), :sph (draw_mesh_raw with the cull data) or :none
  def draw_off(cam, raw)
    n = 0
    i = 0
    while i < OFF
      k = i % 3
      x = k == 0 ? -1400 - (i % 5) * 60 : (k == 1 ? 1400 + (i % 5) * 60 : (i % 8 - 4) * 70)
      z = k == 2 ? -300 - (i % 6) * 50 : 200 + (i % 6) * 150
      n += raw ? mesh_raw(@cube, cam, x, GROUND + 20, z, raw == :sph) : @gfx.draw_mesh(@cube, cam, x, GROUND + 20, z)
      i += 1
    end
    n
  end

  def draw_c(cubes)
    mode = @mode
    cam = mode == :fog ? @fog_cam : @cam
    cam.move_to(@cam_x, @cam_y, 0)
    co = []
    cols = []
    z = GRID - @scroll
    while z < FAR
      co.push(-GRID_X, GROUND, z, GRID_X, GROUND, z)
      cols << (z < FAR / 3 ? 0x14 : 0x0C)
      z += GRID
    end
    x = -GRID_X
    while x <= GRID_X
      co.push(x, GROUND, NEAR, x, GROUND, FAR)
      cols << 0x0C
      x += GRID
    end
    g = @gfx
    n = g.draw_lines3d(co, cam, cols)
    i = 0
    cube = mode == :cull ? @faced : @cube
    raw = mode == :rawsph || mode == :rawnone
    while i < cubes
      x = (i % 8 - 4) * 70 + 35
      z = (i / 8) * 180 + 200 - (@scroll * 3) % 180
      n += raw ? mesh_raw(cube, cam, x, GROUND + 20, z, mode == :rawsph) : g.draw_mesh(cube, cam, x, GROUND + 20, z)
      i += 1
    end
    n += g.draw_mesh(@ship, cam, @ship_x, @ship_y, SHIP_Z, roll: ROLL_A[@roll])
    if mode == :off || mode == :offsph || mode == :offraw
      n += draw_off(cam, mode == :off ? nil : (mode == :offsph ? :sph : :none))
    end
    @lines = n
  end

  def on_update
    t_start = FmrbApp.uptime_us
    if @step >= PLAN.size
      Log.info("w3d: done")
      stop
      return 100
    end
    mode, cubes = PLAN[@step]
    @mode = mode
    if @frame > 1
      period = t_start - @t_prev
      @sum_period += period
      @max_period = period if period > @max_period
    end
    @t_prev = t_start
    # the ship sways and rolls, the camera follows it halfway
    ph = (@frame * 3) % 40
    @ship_x = (ph < 20 ? ph : 40 - ph) * 8 - 80
    @ship_y = 10
    @roll = (@frame / 8) % 5
    @cam_x = @ship_x / 2
    @cam_y = @ship_y / 2 + 20
    @scroll = (@scroll + SPEED) % GRID
    @lines = 0
    @gfx.fill_rect(0, 0, @w, @h, 0)
    if mode != :line && mode != :lines
      draw_c(cubes)
    else
      draw_ruby(cubes)
    end
    @gfx.draw_text(4, 4, "#{mode} cubes #{cubes} lines #{@lines}", 0xFF)
    @gfx.present
    @sum_work += FmrbApp.uptime_us - t_start if @frame > 0
    @frame += 1
    if @frame >= FRAMES
      n = FRAMES - 2
      p10 = @sum_period * 10 / n / 1000
      w10 = @sum_work * 10 / (FRAMES - 1) / 1000
      Log.info("w3d: #{mode} cubes=#{cubes} lines=#{@lines} period=#{p10 / 10}.#{p10 % 10}ms " \
               "work=#{w10 / 10}.#{w10 % 10}ms max_period=#{@max_period / 1000}ms")
      @step += 1
      @frame = 0
      @sum_period = 0
      @sum_work = 0
      @max_period = 0
      @next_t = nil
      return 100
    end
    @next_t = t_start if @next_t.nil?
    @next_t += 33333
    left = (@next_t - FmrbApp.uptime_us) / 1000
    left < 1 ? 1 : left
  end
end
