# Raycaster - Wolfenstein 3D style FPS demo
# Controls:
#   Keyboard: Left/Right = Turn, Up/Down = Move, Space = Shoot, B = engine
#   Gamepad: Left stick/D-pad = Move+Turn
#
# B goes round the engines that cast the rays, mid-game:
#   - "aot": this file's own cast_all, on a machine that turns marked methods
#     (# @native) into machine code (mruby-pico-aot). The first one there.
#   - "spinel": the picoruby-fmrb-raycast gem, the same loop in Ruby compiled
#     into the firmware by Spinel (doc/raycast_spinel/plan.md).
#   - "ruby": the mruby VM interprets it. Where nothing is made native that is
#     cast_all and the first one; where it is, the gem's copy of the loop.
# The HUD shows how long the last frame's rays took, so the difference appears
# under a picture that does not change.
#
# Every value in the cast is a fixed-point integer, so there is no double
# arithmetic being emulated in software underneath -- what the two numbers
# differ by is the engine.

class RaycasterApp < FmrbApp
  # Fixed-point scale (multiply by 256)
  FP_SHIFT = 8
  FP_ONE = 256
  FP_HALF = 128

  # Viewport
  VP_W = 160
  VP_H = 150
  STRIP_W = 4
  # VP_W / STRIP_W, and it must equal RaycastCore::NUM_RAYS -- on Spinel the
  # gem decides how many rays come back. Changing one without the other leaves
  # strips undrawn or reads past the buffer.
  NUM_RAYS = 40

  # Player
  MOVE_SPEED = 40   # fixed-point units per step
  ROT_SPEED = 8     # degrees per step

  # Map cell size in fixed-point
  CELL_SIZE = 256   # = FP_ONE

  # Colors (RGB332)
  C_BLACK   = 0x00
  C_WHITE   = 0xFF
  C_CEIL    = 0x24  # dark gray-blue
  C_FLOOR   = 0x49  # dark gray-brown
  C_HUD_BG  = 0x00
  C_HUD_TXT = 0xFF
  C_RED     = 0xE0
  C_GREEN   = 0x1C
  C_BLUE    = 0x03
  C_YELLOW  = 0xFC
  C_ENEMY   = 0xE3  # magenta
  C_ENEMY_D = 0x61  # dark magenta
  C_CROSS   = 0xFF  # crosshair

  # Wall colors, two for each map value: a vertical face, a horizontal one
  WALL_COLORS = [
    0xFF, 0xFF,  # 0: the ray hit nothing
    0xE0, 0x80,  # 1: red wall, dark red
    0x1C, 0x08,  # 2: green wall, dark green
    0x17, 0x03,  # 3: cyan-blue wall, dark blue
    0xFC, 0x90,  # 4: yellow wall, dark yellow
  ]

  # 32x32 map (0=empty, 1-4=wall types). Small rooms off two long corridors,
  # a hall at each end. Built and checked by a generator rather than by hand:
  # every open cell is reachable from the player's start, and the long runs are
  # deliberate -- a ray down the 30-cell corridor reaches MAX_STEPS, which is
  # what makes the cast heavy enough to see the engine in the frame rate.
  MAP_W = 32
  MAP_H = 32
  WORLD_MAP = [
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
    1, 0, 0, 0, 0, 0, 0, 2, 0, 0, 2, 0, 0, 0, 0, 0, 0, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 1,
    1, 0, 0, 0, 0, 0, 0, 2, 0, 0, 2, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1,
    1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1,
    1, 0, 0, 0, 0, 0, 0, 2, 0, 0, 2, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1,
    1, 0, 0, 0, 0, 0, 0, 2, 0, 0, 2, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, 4, 4, 0, 0, 0, 0, 4, 4, 0, 0, 1,
    1, 0, 0, 0, 0, 0, 0, 2, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 4, 4, 0, 0, 0, 0, 4, 4, 0, 0, 1,
    1, 2, 2, 2, 2, 2, 2, 2, 0, 0, 2, 2, 2, 2, 2, 2, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1,
    1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 1, 1, 1, 1, 1, 1, 1, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1,
    1, 0, 0, 0, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1,
    1, 0, 0, 0, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, 4, 4, 0, 0, 0, 0, 4, 4, 0, 0, 1,
    1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, 4, 4, 0, 0, 0, 0, 4, 4, 0, 0, 1,
    1, 0, 0, 0, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1,
    1, 0, 0, 0, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1,
    1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 1, 1, 1, 0, 1, 1, 1, 3, 3, 3, 3, 3, 3, 3, 0, 3, 3, 3, 3, 3, 3, 1,
    1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1,
    1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1,
    1, 4, 4, 4, 4, 4, 4, 4, 0, 0, 4, 4, 4, 4, 4, 0, 2, 2, 2, 2, 0, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 1,
    1, 0, 0, 0, 0, 0, 0, 4, 0, 0, 4, 0, 0, 0, 4, 0, 2, 2, 2, 2, 0, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 1,
    1, 0, 0, 0, 0, 0, 0, 4, 0, 0, 4, 0, 0, 0, 4, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1,
    1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 4, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1,
    1, 0, 0, 0, 0, 0, 0, 4, 0, 0, 4, 0, 0, 0, 4, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1,
    1, 0, 0, 0, 0, 0, 0, 4, 0, 0, 4, 0, 0, 0, 4, 0, 2, 0, 0, 0, 3, 3, 0, 0, 0, 0, 3, 3, 0, 0, 0, 1,
    1, 0, 0, 0, 0, 0, 0, 4, 0, 0, 4, 0, 0, 0, 4, 0, 2, 0, 0, 0, 3, 3, 0, 0, 0, 0, 3, 3, 0, 0, 0, 1,
    1, 4, 4, 4, 4, 4, 4, 4, 0, 0, 4, 4, 4, 4, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1,
    1, 0, 0, 0, 0, 0, 0, 4, 0, 0, 4, 4, 4, 4, 4, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1,
    1, 0, 0, 0, 0, 0, 0, 4, 0, 0, 4, 0, 0, 0, 4, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1,
    1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 4, 0, 0, 0, 4, 0, 2, 0, 0, 0, 3, 3, 0, 0, 0, 0, 3, 3, 0, 0, 0, 1,
    1, 0, 0, 0, 0, 0, 0, 4, 0, 0, 4, 0, 0, 0, 0, 0, 2, 0, 0, 0, 3, 3, 0, 0, 0, 0, 3, 3, 0, 0, 0, 1,
    1, 0, 0, 0, 0, 0, 0, 4, 0, 0, 4, 0, 0, 0, 4, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1,
    1, 0, 0, 0, 0, 0, 0, 4, 0, 0, 4, 0, 0, 0, 4, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1,
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
  ]

  # FOV = 60 degrees
  FOV = 60
  HALF_FOV = 30
  MAX_STEPS = 24    # a ray gives up after this many grid cells

  # @rbs @sin: Array[int32]
  # @rbs @cos: Array[int32]
  # @rbs @ray_dist: Array[int32]
  # @rbs @ray_color: Array[int32]
  # @rbs @strip_top: Array[int32]
  # @rbs @strip_h: Array[int32]

  # How long on_update asks to sleep between frames. The old 100ms was three
  # quarters of a frame on any machine, which hid everything else: the ray cast
  # was 7% of a frame even on mruby, so making it 49x faster moved nothing you
  # could see. At 33ms the frame is the work rather than the wait, and the
  # engine shows up as a frame rate.
  #
  # Only on the boards with the headroom for it. FmrbConst::BOARD is the
  # hardware identity an app gets ("tab5" / "naryav4" / "narya_v3" / "linux");
  # add a name here to opt another machine in. Note the Linux simulator reports
  # "linux" whatever it is simulating, so it keeps the slower frame.
  FAST_BOARDS = ["tab5"]
  FRAME_MS_FAST = 33
  FRAME_MS_SLOW = 100

  def initialize
    super()
    @input = {}

    # What B goes round. PicoAOT is there when methods were made native.
    @engines = Object.const_defined?(:PicoAOT) ? [:aot, :spinel, :ruby] : [:ruby, :spinel]
    @engine = @engines[0]
    @caster = nil      # the gem's caster while Spinel casts
    @core = nil        # the gem's loop while the VM is to run it on a machine with "aot"
    make_tables
    @last_us = 0
    @draw_us = 0
    @draw_count = 0
    @last_log_us = 0
    @update_us = 0
    @gap_us = 0
    @last_exit_us = 0
    @acc_update = 0
    @acc_gap = 0
    @tick_count = 0

    # Player position in fixed-point (start at cell 1.5, 1.5)
    @px = FP_ONE + FP_HALF  # 1.5 cells
    @py = FP_ONE + FP_HALF
    @pa = 0  # angle in degrees (0=right, 90=down)
    @frame_count = 0
    @needs_draw = true
    @shoot_pressed = false
    @shoot_flash = 0
    @hit_flash = 0
    @score = 0

    # Enemies: array of {x:, y:, alive:}  (fixed-point positions). One in each
    # hall, one in each corridor -- all cells checked open against the map
    # above, since a wall is a fine place to stand and a poor place to be shot.
    @enemies = [
      { x: 24 * CELL_SIZE + FP_HALF, y: 5 * CELL_SIZE + FP_HALF, alive: true },
      { x: 25 * CELL_SIZE + FP_HALF, y: 11 * CELL_SIZE + FP_HALF, alive: true },
      { x: 20 * CELL_SIZE + FP_HALF, y: 15 * CELL_SIZE + FP_HALF, alive: true },
      { x: 8 * CELL_SIZE + FP_HALF, y: 20 * CELL_SIZE + FP_HALF, alive: true },
      { x: 24 * CELL_SIZE + FP_HALF, y: 26 * CELL_SIZE + FP_HALF, alive: true },
    ]
  end

  def on_create
    Log.info("Raycaster on_create")
    FmrbApp.set_cursor_visible(false)   # played with keys only
    @frame_ms = FAST_BOARDS.include?(FmrbConst::BOARD) ? FRAME_MS_FAST : FRAME_MS_SLOW
    Log.info("Raycaster board=#{FmrbConst::BOARD} frame=#{@frame_ms}ms")
    Log.info("Raycaster engine: #{@engine}")
    cast_rays
    draw_frame
  end

  # ---- Ray engine ----

  # Whole degrees to fixed-point sine and cosine, and what a cast leaves for
  # the drawing: a distance and a colour for each ray.
  def make_tables
    @sin = []
    @cos = []
    deg = 0
    while deg < 360
      rad = deg * Math::PI / 180.0
      @sin << (Math.sin(rad) * FP_ONE).to_i
      @cos << (Math.cos(rad) * FP_ONE).to_i
      deg += 1
    end
    @ray_dist = Array.new(NUM_RAYS, 1)
    @ray_color = Array.new(NUM_RAYS, C_WHITE)
    @strip_top = Array.new(NUM_RAYS, 0)
    @strip_h = Array.new(NUM_RAYS, 0)
  end

  # The engine after this one. Spinel is passed over when this build has not
  # got it or another app holds it.
  def next_engine
    i = @engines.index(@engine) + 1
    i = 0 if i == @engines.size
    @caster.close if @caster
    @caster = nil
    @core = nil
    if @engines[i] == :spinel && !open_spinel
      i += 1
      i = 0 if i == @engines.size
    end
    if i > 0 && @engines[i] == :ruby
      @core = RaycastCore.new(Fmrb::Raycast.pack_map(WORLD_MAP, MAP_W, MAP_H), MAP_W, MAP_H, 0)
    end
    @engine = @engines[i]
    Log.info("Raycaster engine: #{@engine}")
  end

  def open_spinel
    return false unless Fmrb::Raycast.available?(:spinel)
    c = Fmrb::Raycast.new(backend: :spinel)
    return false unless c.backend == :spinel
    c.set_map(WORLD_MAP, MAP_W, MAP_H)
    @caster = c
    true
  end

  def cast_rays
    if @caster
      # The gem's own call under Raycast#cast, for the packed rays: reading
      # them with dist/wall/side is three calls a ray.
      r = RaycastNative.cast(@px, @py, @pa)
      @last_us = r[0]
      unpack_rays(r[1])
    elsif @core
      t0 = Fmrb::Raycast.micros
      buf = @core.cast_packed(@px, @py, @pa)
      @last_us = Fmrb::Raycast.micros - t0
      unpack_rays(buf)
    else
      t0 = Fmrb::Raycast.micros
      cast_all(@px, @py, @pa)
      @last_us = Fmrb::Raycast.micros - t0
    end
  end

  # Six bytes a ray: the distance (int32, little-endian), the wall, the side
  # @native
  #: (String) -> void
  def unpack_rays(buf)
    i = 0
    o = 0
    while i < NUM_RAYS
      @ray_dist[i] = buf.getbyte(o) | (buf.getbyte(o + 1) << 8) |
                     (buf.getbyte(o + 2) << 16) | (buf.getbyte(o + 3) << 24)
      @ray_color[i] = WALL_COLORS[buf.getbyte(o + 4) * 2 + buf.getbyte(o + 5)]
      i += 1
      o += 6
    end
  end

  # @native
  #: (int32, int32, int32) -> void
  def cast_all(px, py, pa)
    i = 0
    while i < NUM_RAYS
      cast_ray(i, px, py, pa, pa - HALF_FOV + (i * FOV / NUM_RAYS))
      i += 1
    end
  end

  # One ray, by DDA over the grid, as RaycastCore#cast_ray_into. Every
  # comparison is a cross-multiplication so the loop never divides to compare:
  # `dx/cos < dy/sin` becomes `dx*sin < dy*cos`.
  # @native
  #: (int32, int32, int32, int32, int32) -> void
  def cast_ray(i, px, py, pa, angle)
    a = angle % 360
    sin_a = @sin[a]
    cos_a = @cos[a]
    # A zero component would divide by zero below
    cos_a = 1 if cos_a == 0
    sin_a = 1 if sin_a == 0

    map_x = px / CELL_SIZE
    map_y = py / CELL_SIZE

    # Along each axis: the way to the next cell edge, over the ray's component
    if cos_a > 0
      step_x = 1
      t_x_num = (map_x + 1) * CELL_SIZE - px
      t_x_den = cos_a
    else
      step_x = -1
      t_x_num = px - map_x * CELL_SIZE
      t_x_num = 1 if t_x_num == 0
      t_x_den = -cos_a
    end
    if sin_a > 0
      step_y = 1
      t_y_num = (map_y + 1) * CELL_SIZE - py
      t_y_den = sin_a
    else
      step_y = -1
      t_y_num = py - map_y * CELL_SIZE
      t_y_num = 1 if t_y_num == 0
      t_y_den = -sin_a
    end

    side = 0     # 0 = hit a vertical wall face, 1 = horizontal
    hit = 0
    depth = 0
    step_n = 0
    while step_n < MAX_STEPS
      if t_x_num * t_y_den < t_y_num * t_x_den
        map_x += step_x
        depth = t_x_num * FP_ONE / t_x_den
        t_x_num += CELL_SIZE
        side = 0
      else
        map_y += step_y
        depth = t_y_num * FP_ONE / t_y_den
        t_y_num += CELL_SIZE
        side = 1
      end
      hit = map_at(map_x, map_y)
      break if hit > 0
      step_n += 1
    end

    # Fisheye: the distance that matters for the wall's height on screen is the
    # one perpendicular to the view, not along the ray.
    depth = depth * @cos[(angle - pa) % 360] / FP_ONE
    depth = 1 if depth == 0
    @ray_dist[i] = depth
    @ray_color[i] = WALL_COLORS[hit * 2 + side]
  end

  # ---- Helpers ----

  def fp_sin(deg)
    @sin[deg % 360]
  end

  def fp_cos(deg)
    @cos[deg % 360]
  end

  # @native
  #: (int32, int32) -> int32
  def map_at(mx, my)
    return 1 if mx < 0 || mx >= MAP_W || my < 0 || my >= MAP_H
    WORLD_MAP[my * MAP_W + mx]
  end

  # ---- Input ----

  def on_event(ev)
    case ev[:type]
    when :gamepad_down
      case ev[:button]
      when FmrbConst::GP_UP    then @input[:up]    = true
      when FmrbConst::GP_DOWN  then @input[:down]  = true
      when FmrbConst::GP_LEFT  then @input[:left]  = true
      when FmrbConst::GP_RIGHT then @input[:right] = true
      when FmrbConst::GP_CIRCLE then @shoot_pressed = true
      when FmrbConst::GP_START  then stop
      end
    when :gamepad_up
      case ev[:button]
      when FmrbConst::GP_UP    then @input[:up]    = false
      when FmrbConst::GP_DOWN  then @input[:down]  = false
      when FmrbConst::GP_LEFT  then @input[:left]  = false
      when FmrbConst::GP_RIGHT then @input[:right] = false
      end
    when :gamepad_axis
      if ev[:axis] == FmrbConst::GP_AXIS_LX
        v = ev[:value]
        @input[:left] = v < -30
        @input[:right] = v > 30
      elsif ev[:axis] == FmrbConst::GP_AXIS_LY
        v = ev[:value]
        @input[:up] = v < -30
        @input[:down] = v > 30
      end
    when :key_down
      case ev[:scancode]
      when FmrbConst::KEY_LEFT  then @input[:left]  = true
      when FmrbConst::KEY_RIGHT then @input[:right] = true
      when FmrbConst::KEY_UP    then @input[:up]    = true
      when FmrbConst::KEY_DOWN  then @input[:down]  = true
      end
      # Command keys by scancode: the same on every machine, whatever the
      # layout, Shift or kana mode.
      sc = ev[:scancode]
      if sc == FmrbConst::KEY_SPACE  # shoot
        @shoot_pressed = true
      elsif sc == FmrbConst::KEY_Q  # quit
        stop
      elsif sc == FmrbConst::KEY_B  # next engine
        next_engine
        @needs_draw = true
      end
    when :key_up
      case ev[:scancode]
      when FmrbConst::KEY_LEFT  then @input[:left]  = false
      when FmrbConst::KEY_RIGHT then @input[:right] = false
      when FmrbConst::KEY_UP    then @input[:up]    = false
      when FmrbConst::KEY_DOWN  then @input[:down]  = false
      end
    end
  end

  # ---- Update ----

  def on_update
    # Split the frame into "what this method does" and "what happens between
    # calls" (Task.pass + _spin + _run_timers in FmrbApp#main_loop). The cast
    # and the draw together did not account for the measured frame time, and
    # guessing which side the rest was on is what this settles.
    t_enter = Fmrb::Raycast.micros
    if @last_exit_us > 0
      @gap_us = t_enter - @last_exit_us
      @acc_gap += @gap_us
    end
    @tick_count += 1

    @frame_count += 1
    moved = update_player
    shot = false
    if @shoot_pressed
      @shoot_pressed = false
      @shoot_flash = 3
      shot = true
      @needs_draw = true
    end
    if @shoot_flash > 0
      @shoot_flash -= 1
      @needs_draw = true
    end
    if @hit_flash > 0
      @hit_flash -= 1
      @needs_draw = true
    end
    if moved || @needs_draw
      cast_rays
      if shot
        try_shoot
      end
      t0 = Fmrb::Raycast.micros
      draw_frame
      @draw_us = Fmrb::Raycast.micros - t0
      @needs_draw = false
      # What a frame is actually made of, and what it adds up to. Counted in
      # drawn frames, not update ticks: the update runs whether or not anything
      # is redrawn, so keying the log off @frame_count almost never coincided
      # with a frame that did the work being reported.
      @draw_count += 1
      if (@draw_count % 32) == 0
        now = Fmrb::Raycast.micros
        span = now - @last_log_us
        @last_log_us = now
        # Every figure from this same frame. Reading @update_us here when it
        # was assigned on the way out printed the previous frame's total
        # against this frame's cast and draw, and the three stopped adding up.
        # Accumulated over the same 32 frames the span covers, so the parts
        # have to add up to the whole. Single-frame samples did not, and with
        # one sample each there was no telling whether the shortfall was a
        # frame that skipped the draw, time spent outside this task, or a
        # measurement that simply missed a stretch.
        Log.info("Raycaster frame: engine=#{@engine} cast=#{@last_us}us " \
                 "draw=#{@draw_us}us rest=#{now - t_enter - @last_us - @draw_us}us " \
                 "gap=#{@gap_us}us avg_frame=#{span / 32}us | acc: " \
                 "update=#{@acc_update / 32}us gap=#{@acc_gap / 32}us " \
                 "ticks=#{@tick_count} draws=32")
        @acc_update = 0
        @acc_gap = 0
        @tick_count = 0
      end
    end
    @acc_update += Fmrb::Raycast.micros - t_enter
    @last_exit_us = Fmrb::Raycast.micros
    @frame_ms
  end

  def update_player
    moved = false

    # Rotation
    if @input[:left]
      @pa = (@pa - ROT_SPEED) % 360
      moved = true
    end
    if @input[:right]
      @pa = (@pa + ROT_SPEED) % 360
      moved = true
    end

    # Movement (forward/backward along facing direction)
    if @input[:up]
      dx = fp_cos(@pa) * MOVE_SPEED / FP_ONE
      dy = fp_sin(@pa) * MOVE_SPEED / FP_ONE
      try_move(@px + dx, @py + dy)
      moved = true
    end
    if @input[:down]
      dx = fp_cos(@pa) * MOVE_SPEED / FP_ONE
      dy = fp_sin(@pa) * MOVE_SPEED / FP_ONE
      try_move(@px - dx, @py - dy)
      moved = true
    end
    moved
  end

  def try_move(nx, ny)
    # Check collision with wall (add margin of 20 FP units)
    margin = 20
    mx = nx / CELL_SIZE
    my = ny / CELL_SIZE
    # Check target cell
    if map_at(mx, my) == 0
      # Also check corners with margin
      mx1 = (nx - margin) / CELL_SIZE
      mx2 = (nx + margin) / CELL_SIZE
      my1 = (ny - margin) / CELL_SIZE
      my2 = (ny + margin) / CELL_SIZE
      if map_at(mx1, my1) == 0 && map_at(mx2, my1) == 0 &&
         map_at(mx1, my2) == 0 && map_at(mx2, my2) == 0
        @px = nx
        @py = ny
      end
    end
  end

  # ---- Enemies ----

  def try_shoot
    # Check if center ray (crosshair) hits an enemy
    # Find closest alive enemy near the center of view
    center_angle = @pa
    best_enemy = nil
    best_dist = 999999

    ei = -1
    en = @enemies.length
    while (ei += 1) < en
      e = @enemies[ei]
      next unless e[:alive]
      dx = e[:x] - @px
      dy = e[:y] - @py
      dist = isqrt(dx * dx + dy * dy)
      next if dist < 10  # too close

      # Angle to enemy
      enemy_angle = atan2_deg(dy, dx)
      angle_diff = (enemy_angle - center_angle) % 360
      angle_diff -= 360 if angle_diff > 180

      # Enemy must be within ~5 degrees of crosshair
      if angle_diff.abs < 5 && dist < best_dist
        # Check wall occlusion: is wall closer than enemy?
        wall_dist = @ray_dist[NUM_RAYS / 2]
        next if wall_dist > 0 && dist >= wall_dist   # wall is closer
        best_dist = dist
        best_enemy = e
      end
    end

    if best_enemy
      best_enemy[:alive] = false
      @score += 100
      @hit_flash = 5
    end
  end

  # Integer square root
  # @native
  #: (int32) -> int32
  def isqrt(n)
    return 0 if n <= 0
    x = n
    y = (x + 1) / 2
    while y < x
      x = y
      y = (x + n / x) / 2
    end
    x
  end

  # atan2 returning degrees (0-359), using LUT
  def atan2_deg(dy, dx)
    # Use Math.atan2 for accuracy (only called for enemies, not per-pixel)
    rad = Math.atan2(dy, dx)
    deg = (rad * 180.0 / Math::PI).to_i
    deg += 360 if deg < 0
    deg % 360
  end

  def draw_enemies(vp_x, vp_y)
    ei = -1
    en = @enemies.length
    while (ei += 1) < en
      e = @enemies[ei]
      next unless e[:alive]

      dx = e[:x] - @px
      dy = e[:y] - @py
      dist = isqrt(dx * dx + dy * dy)
      next if dist < 10

      # Angle to enemy relative to player
      enemy_angle = atan2_deg(dy, dx)
      angle_diff = (enemy_angle - @pa) % 360
      angle_diff -= 360 if angle_diff > 180

      # Skip if outside FOV
      next if angle_diff.abs > HALF_FOV + 5

      # Fisheye correction
      cos_diff = fp_cos(angle_diff)
      cos_diff = 1 if cos_diff == 0
      perp_dist = dist * cos_diff / FP_ONE
      perp_dist = 1 if perp_dist <= 0

      # Screen X position
      screen_x = VP_W / 2 + angle_diff * VP_W / FOV
      # Enemy height on screen
      enemy_h = VP_H * CELL_SIZE * 3 / (perp_dist * 4)
      enemy_h = VP_H if enemy_h > VP_H
      enemy_w = enemy_h / 2
      enemy_w = 4 if enemy_w < 4

      # Screen coordinates
      ex = vp_x + screen_x - enemy_w / 2
      ey = vp_y + (VP_H - enemy_h) / 2

      # Skip if completely outside viewport
      next if ex + enemy_w <= vp_x || ex >= vp_x + VP_W
      next if ey + enemy_h <= vp_y || ey >= vp_y + VP_H

      # Check wall occlusion using depth buffer
      strip_idx = screen_x / STRIP_W
      if strip_idx >= 0 && strip_idx < NUM_RAYS
        wall_dist = @ray_dist[strip_idx]
        next if perp_dist >= wall_dist
      end

      # Clamp draw rect to viewport
      draw_x = ex < vp_x ? vp_x : ex
      draw_y = ey < vp_y ? vp_y : ey
      draw_r = ex + enemy_w > vp_x + VP_W ? vp_x + VP_W : ex + enemy_w
      draw_b = ey + enemy_h > vp_y + VP_H ? vp_y + VP_H : ey + enemy_h
      draw_w = draw_r - draw_x
      draw_h = draw_b - draw_y
      next if draw_w <= 0 || draw_h <= 0

      @gfx.fill_rect(draw_x, draw_y, draw_w, draw_h, C_ENEMY)
      # Eyes
      eye_y = ey + enemy_h / 3
      eye_w = enemy_w / 4
      eye_w = 2 if eye_w < 2
      if eye_y >= vp_y && eye_y + eye_w <= vp_y + VP_H
        lx = ex + enemy_w / 3 - 1
        rx = ex + enemy_w * 2 / 3 - 1
        @gfx.fill_rect(lx, eye_y, eye_w, eye_w, C_BLACK) if lx >= vp_x && lx + eye_w <= vp_x + VP_W
        @gfx.fill_rect(rx, eye_y, eye_w, eye_w, C_BLACK) if rx >= vp_x && rx + eye_w <= vp_x + VP_W
      end
    end
  end

  # ---- Drawing ----

  def draw_frame
    ox = 0
    oy = 0

    # Viewport position (centered horizontally, top-aligned)
    vp_x = ox + (@user_area_width - VP_W) / 2
    vp_y = oy + 22

    # Draw ceiling and floor for entire viewport
    half_h = VP_H / 2
    @gfx.fill_rect(vp_x, vp_y, VP_W, half_h, C_CEIL)
    @gfx.fill_rect(vp_x, vp_y + half_h, VP_W, half_h, C_FLOOR)

    # Draw wall strips, one for each ray
    make_strips(vp_y)
    i = 0
    while i < NUM_RAYS
      @gfx.fill_rect(vp_x + i * STRIP_W, @strip_top[i], STRIP_W, @strip_h[i], @ray_color[i])
      i += 1
    end

    # Draw enemies (after walls, using depth buffer for occlusion)
    draw_enemies(vp_x, vp_y)

    # Crosshair + shoot beam
    cx = vp_x + VP_W / 2
    cy = vp_y + VP_H / 2
    if @shoot_flash > 0
      # Beam effect: vertical line from bottom to center
      @gfx.fill_rect(cx - 3, cy, 7, vp_y + VP_H - cy, C_YELLOW)
      @gfx.fill_rect(cx - 6, cy, 13, 1, C_YELLOW)
      @gfx.fill_rect(cx, cy - 6, 1, 13, C_YELLOW)
    else
      @gfx.fill_rect(cx - 4, cy, 9, 1, C_CROSS)
      @gfx.fill_rect(cx, cy - 4, 1, 9, C_CROSS)
    end

    # HIT! indicator
    if @hit_flash > 0
      @gfx.draw_text(cx - 10, vp_y + 10, "HIT!", C_YELLOW, C_RED)
    end

    # HUD area (below viewport)
    hud_y = vp_y + VP_H + 4
    @gfx.fill_rect(ox, hud_y, @user_area_width, 20, C_HUD_BG)
    alive_count = 0
    ei = 0
    en = @enemies.length
    while ei < en
      alive_count += 1 if @enemies[ei][:alive]
      ei += 1
    end
    @gfx.draw_text(ox + 4, hud_y + 2, "SCORE:#{@score} ENEMY:#{alive_count}", C_HUD_TXT, C_HUD_BG)
    # The engine and what the last cast cost. This line is the demo: press B
    # and only these two fields change.
    @gfx.draw_text(ox + 4, hud_y + 11,
                   "[B]#{@engine} cast:#{@last_us}us draw:#{@draw_us}us",
                   C_HUD_TXT, C_HUD_BG)

    # Mini-map (right side of viewport, every 4th frame to save draw calls)
    if (@frame_count % 4) == 0
      draw_minimap(vp_x + VP_W + 8, vp_y + 4)
    end

    @gfx.present
  end

  # Where each strip of wall starts, and its height
  # @native
  #: (int32) -> void
  def make_strips(vp_y)
    i = 0
    while i < NUM_RAYS
      h = VP_H * CELL_SIZE / @ray_dist[i]
      h = VP_H if h > VP_H
      @strip_h[i] = h
      @strip_top[i] = vp_y + (VP_H - h) / 2
      i += 1
    end
  end

  # A window on the map around the player, not the whole thing. The map is 32x32
  # now: drawing all of it would be 1024 cells scanned and several hundred
  # fill_rects every time, which would grow the frame by more than the faster
  # ray engine takes out of it -- and at three pixels a cell it would not fit
  # beside the viewport on a Retro screen either. Cost here is fixed whatever
  # the map's size.
  MINIMAP_CELLS = 16
  MINIMAP_PX = 3

  def draw_minimap(mx0, my0)
    span = MINIMAP_CELLS
    cell_px = MINIMAP_PX

    # Centre on the player, then pull back inside the map so the window is
    # always full rather than half off the edge.
    cx0 = @px / CELL_SIZE - span / 2
    cy0 = @py / CELL_SIZE - span / 2
    cx0 = 0 if cx0 < 0
    cy0 = 0 if cy0 < 0
    cx0 = MAP_W - span if cx0 > MAP_W - span
    cy0 = MAP_H - span if cy0 > MAP_H - span

    @gfx.fill_rect(mx0, my0, span * cell_px, span * cell_px, C_BLACK)

    ry = 0
    while ry < span
      rx = 0
      while rx < span
        wall = WORLD_MAP[(cy0 + ry) * MAP_W + (cx0 + rx)]
        if wall > 0
          @gfx.fill_rect(mx0 + rx * cell_px, my0 + ry * cell_px, cell_px, cell_px, WALL_COLORS[wall * 2])
        end
        rx += 1
      end
      ry += 1
    end

    # Enemy dots (magenta), only the ones inside the window
    ei = -1
    en = @enemies.length
    while (ei += 1) < en
      e = @enemies[ei]
      next unless e[:alive]
      edx = e[:x] * cell_px / CELL_SIZE - cx0 * cell_px
      edy = e[:y] * cell_px / CELL_SIZE - cy0 * cell_px
      next if edx < 0 || edy < 0 || edx >= span * cell_px || edy >= span * cell_px
      @gfx.fill_rect(mx0 + edx, my0 + edy, 2, 2, C_ENEMY)
    end

    # Player dot (white)
    pdx = @px * cell_px / CELL_SIZE - cx0 * cell_px
    pdy = @py * cell_px / CELL_SIZE - cy0 * cell_px
    @gfx.fill_rect(mx0 + pdx - 1, my0 + pdy - 1, 3, 3, C_WHITE)
  end

  def on_destroy
    @caster.close if @caster
    Log.info("Raycaster destroyed")
  end
end
