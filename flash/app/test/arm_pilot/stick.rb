# What is held -> the hand's velocity. No network and no screen in here
# (doc/arm_motion/arm_pilot_test.rb runs it on the PC). Part of
# /app/test/arm_pilot.app.rb.
class ArmPilotStick
  DEAD = 20        # of 127: a stick at rest is not at 0, and the driver tells no change below 6
  FULL = 115       # not every stick reaches 127
  SPEEDS = [0.03, 0.08, 0.15] # m/s

  attr_reader :gear

  def initialize
    @gear = 1
    @unsure = []
    let_go
  end

  # The keyboard and the controller went elsewhere, or this app stood still:
  # what is let go meanwhile is not told. A key tells itself when it is pressed
  # again; a stick may come back tilted, so an axis counts from where it was
  # at rest once.
  def lose
    let_go
    @unsure = [FmrbConst::GP_AXIS_LX, FmrbConst::GP_AXIS_LY, FmrbConst::GP_AXIS_RY]
  end

  # Nothing is held.
  def let_go
    @forward = @back = @left = @right = @up = @down = false
    @lx = @ly = @ry = 0
    @locked = false
  end

  # What is held now does nothing until all of it was let go.
  def lock
    @locked = true
  end

  def gear=(n)
    @gear = n if n >= 0 && n < SPEEDS.size
  end

  def speed
    SPEEDS[@gear]
  end

  def take(ev)
    case ev[:type]
    when :key_down then key(ev[:scancode], true)
    when :key_up then key(ev[:scancode], false)
    when :gamepad_axis
      return unless sure?(ev[:axis], ev[:value])
      case ev[:axis]
      when FmrbConst::GP_AXIS_LX then @lx = ev[:value]
      when FmrbConst::GP_AXIS_LY then @ly = ev[:value]
      when FmrbConst::GP_AXIS_RY then @ry = ev[:value]
      end
    end
  end

  def sure?(axis, v)
    i = @unsure.index(axis)
    return true if i.nil?
    @unsure.delete_at(i) if v >= -DEAD && v <= DEAD
    false
  end

  def key(code, on)
    case code
    when FmrbConst::KEY_UP then @forward = on
    when FmrbConst::KEY_DOWN then @back = on
    when FmrbConst::KEY_LEFT then @left = on
    when FmrbConst::KEY_RIGHT then @right = on
    when FmrbConst::KEY_R then @up = on
    when FmrbConst::KEY_F then @down = on
    end
  end

  # [forward, left, up] in m/s. A stick pushed away or to the left is
  # negative.
  def velocity
    x = both(@forward, @back) - tilt(@ly)
    y = both(@left, @right) - tilt(@lx)
    z = both(@up, @down) - tilt(@ry)
    n = Math.sqrt(x * x + y * y + z * z)
    if n == 0.0
      @locked = false
      return [0.0, 0.0, 0.0]
    end
    return [0.0, 0.0, 0.0] if @locked
    k = n > 1.0 ? speed / n : speed
    [x * k, y * k, z * k]
  end

  def both(plus, minus)
    (plus ? 1.0 : 0.0) - (minus ? 1.0 : 0.0)
  end

  # -1.0 to 1.0: 0 in the middle, from its edge on evenly.
  def tilt(v)
    a = v < 0 ? -v : v
    return 0.0 if a <= DEAD
    a = FULL if a > FULL
    t = (a - DEAD) / (FULL - DEAD).to_f
    v < 0 ? -t : t
  end
end
