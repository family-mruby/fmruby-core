# Arm pilot (doc/arm_twin, doc/arm_motion): moves a robot arm that another machine exposes as
# the Asterism object <node>/arm/body (asterism examples/arm: a myCobot 280 or
# its MuJoCo twin; the calls are the same, so this app does not care which).
#
# - The router and the ID are the machine's settings (FmrbAsterism::Link).
# - The arms are the objects alive that match */arm/body, looked at again
#   when a node joins or leaves; Tab goes to the next one.
# - Keys: Up / Down pick a joint, Left / Right move it 5 degrees (1 with
#   Shift), O / C open / close the gripper, Space or S stops.
# - Every press is one call: move(angles) with the joint changed. The next
#   press goes on from the target asked last while that job is the arm's
#   newest one, else from the angles read, so quick presses add up.
# - The arm checks ranges and the desk's height; what it refuses is shown.
# - Calls are async (Future): on_update never waits on the network.
#
# M switches to the hand screen: the hand moves while a key or a USB
# controller's stick is held (<node>_motion/arm/motion, asterism
# examples/arm/motion.rb).
# - Arrows: forward, back, left, right; R / F: up, down; 1 2 3: the speed;
#   O / C, Space / S as above; H: the posture to begin from.
# - A / B: keeps where the arm is now as the place A / B; Shift+A / Shift+B
#   goes there: motion.rb plans the way, tries it and moves (go), and tells how
#   far it is in its state. Holding a direction meanwhile takes over.
# - The controller: left stick forward, back, left, right; right stick up,
#   down; L1 / R1 open / close; cross stops; triangle as H.
# - jog goes out every update while something is held, one zero when it is let
#   go. The arm stops 0.3 s after the last one, whatever happens to this app.
# - The hand screen is full screen, and only then steers: a key let go while
#   another window has the keyboard is never told to this app, and the hand
#   would go on. Leaving the full screen stops the arm.
# - Sent to the back (Ctrl+Tab) this app stands still, without a call to
#   on_suspend: no jog goes out and the arm stops. It finds out by the time
#   that is missing (AWAY_MS) and forgets what was held.
# - Stop goes to the arm's body itself, not through motion.rb, and what is
#   held then does nothing until it was let go once.

# What is held -> the hand's velocity. No network and no screen in here
# (doc/arm_motion/arm_pilot_test.rb runs it on the PC).
class ArmPilotStick
  DEAD = 20        # of 127: a stick at rest is not at 0, and the driver tells no change below 6
  FULL = 115       # not every stick reaches 127
  SPEEDS = [0.03, 0.08, 0.15] # m/s

  attr_reader :gear

  def initialize
    @gear = 1
    let_go
  end

  # Nothing is held (as far as this app can know).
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
      case ev[:axis]
      when FmrbConst::GP_AXIS_LX then @lx = ev[:value]
      when FmrbConst::GP_AXIS_LY then @ly = ev[:value]
      when FmrbConst::GP_AXIS_RY then @ry = ev[:value]
      end
    end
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

class ArmPilotApp < FmrbApp
  ARMS = "*/arm/body"
  MOTIONS = "*/arm/motion"
  JOGS_ON_THE_WAY = 4  # not answered yet: no more are sent
  HAND_DRAW_MS = 100
  AWAY_MS = 150        # between two updates: this app stood still
  CALL_TIMEOUT = 1.0
  STATE_EVERY_MS = 200
  STEP = 5.0
  FINE_STEP = 1.0
  SPEED = 20
  LINE_H = 13

  def on_create
    @link = ::FmrbAsterism::Link.new(self, "arm_pilot", tag: "arm_pilot")
    @arms = []
    @arm = nil         # the chosen arm's node
    @body = nil        # its async proxy
    @scan = false
    @joint = 0
    @keys = []
    @flight = []       # [label, Future]
    @note = ""
    @shown = []        # the lines on the screen
    @drawn_at = 0
    @updated_at = Machine.board_millis
    @hand = false      # the hand screen is wanted (see steering?)
    @widened = false   # this app asked for the full screen
    @stick = ArmPilotStick.new
    @motions = {}      # arm's node => its motion's node
    @asked = []        # [motion's node, Future of info]
    forget_arm
    clear_user_area
    draw_lines
    present_window
  end

  def link_up(link)
    link.conn.on_join { |n| @scan = true }
    link.conn.on_leave { |n| @scan = true }
    @scan = true
  end

  def link_down(link)
    @arms = []
    @motions = {}
    @asked = []
    choose(nil)
  end

  # ------------------------------------------------------------ the arm

  def forget_arm
    @info = nil
    @info_f = nil
    @st = nil
    @state_f = nil
    @state_at = 0
    @target = nil      # the angles asked last
    @accepted = nil    # the angles the arm took last (a refused press goes back to them)
    @job_id = nil      # the job they got
    @motion = nil      # the async proxy of the arm's motion
    @motion_info = nil
    @hand_st = nil     # what motion told last
    @hand_f = nil
    @jogs = []         # Futures
    @places = {}       # "A", "B" => the angles kept
    @jogging = false
  end

  def find_arms
    return unless @scan
    @scan = false
    list = @link.conn.each(ARMS)
    names = []
    i = 0
    while i < list.size
      names << list[i].asterism_path.split("/")[0]
      i += 1
    end
    @arms = names.sort
    choose(@arms[0]) if @arm.nil? || @arms.index(@arm).nil?
    find_motions
  end

  # Which arm a motion moves is in its info.
  def find_motions
    @motions = {}
    @asked = []
    list = @link.conn.each(MOTIONS)
    i = 0
    while i < list.size
      node = list[i].asterism_path.split("/")[0]
      @asked << [node, @link.conn["#{node}/arm/motion", timeout: CALL_TIMEOUT].async.info]
      i += 1
    end
    @motion = nil if list.size == 0
  end

  def collect_motions
    while @asked.size > 0 && @asked[0][1].done?
      node, f = @asked.shift
      info = value_of("motion", f)
      @motions[info["arm"]] = [node, info] if info
    end
    return if @motion || @arm.nil? || @motions[@arm].nil?
    node, @motion_info = @motions[@arm]
    @motion = @link.conn["#{node}/arm/motion", timeout: CALL_TIMEOUT].async
    Log.info("arm_pilot: #{node} moves the hand")
  end

  def choose(node)
    return if node == @arm
    @arm = node
    forget_arm
    @flight = []
    @body = node ? @link.conn["#{node}/arm/body", timeout: CALL_TIMEOUT].async : nil
    @note = node ? "arm: #{node}" : ""
    Log.info("arm_pilot: arm #{node ? node : 'none'}")
  end

  def next_arm
    return if @arms.size < 2
    i = @arms.index(@arm)
    choose(@arms[(i + 1) % @arms.size])
  end

  def ask
    now = Machine.board_millis
    return if @body.nil? || now - @state_at < STATE_EVERY_MS
    @state_at = now
    @info_f = @body.info if @info.nil? && @info_f.nil?
    @state_f = @body.state if @state_f.nil?
    @hand_f = @motion.state if @hand && @motion && @hand_f.nil? && !@jogging
  rescue ::Asterism::Error => e
    @note = e.message
  end

  # ------------------------------------------------------------ the hand

  # Only full screen (see the top of this file).
  def steering?
    @hand && fullscreen?
  end

  def steer
    v = steering? ? @stick.velocity : [0.0, 0.0, 0.0]
    moving = v[0] != 0.0 || v[1] != 0.0 || v[2] != 0.0
    return unless moving || @jogging
    if @motion.nil?
      @note = "no motion.rb for #{@arm}" if moving
      @jogging = false
      return
    end
    return if @jogs.size >= JOGS_ON_THE_WAY
    @jogs << @motion.jog(v)
    @jogging = moving
  rescue ::Asterism::Error => e
    @jogging = false
    @note = e.message
  end

  def collect_hand
    while @jogs.size > 0 && @jogs[0].done?
      st = value_of("jog", @jogs.shift)
      @hand_st = st if st
    end
    f = @hand_f
    if f && f.done?
      @hand_f = nil
      st = value_of("motion", f)
      @hand_st = st if st
    end
  end

  def show_hand(on)
    @hand = on
    @stick.let_go
    if on
      @stick.lock
      @widened = !fullscreen?
      request_fullscreen(true) if @widened
    elsif @widened
      @widened = false
      request_fullscreen(false)
    end
    clear_user_area
    @shown = []
    present_window
  end

  # The arm halts now; what is held has to be let go first.
  def stop_arm
    @stick.lock
    @target = @accepted = nil
    @flight << ["stop", @body.stop]
  end

  # Nobody sees or steers this app any more.
  def leave_hand
    was = @jogging
    @stick.let_go
    @jogging = false
    @keys = []
    stop_arm if was && @body
  rescue ::Asterism::Error => e
    @note = e.message
  end

  def go_ready
    to = @motion_info ? @motion_info["ready"] : nil
    return if to.nil?
    @stick.lock
    @flight << ["move", @body.move(to, speed: SPEED), to]
  end

  # The angles, not only the place of the hand: it comes back turned as it was.
  def keep(name)
    a = @st ? @st["angles"] : nil
    return if a.nil?
    @places[name] = a
    @note = "#{name}: kept"
  end

  def go_to(name)
    to = @places[name]
    if to.nil?
      @note = "#{name}: nothing kept yet"
    elsif @motion.nil?
      @note = "no motion.rb for #{@arm}"
    else
      @stick.lock
      @flight << ["go #{name}", @motion.go([{ "angles" => to }], speed: SPEED)]
    end
  end

  def place_key(ev, name)
    ev_shift?(ev) ? go_to(name) : keep(name)
  end

  def run_hand_key(ev)
    if ev[:type] == :gamepad_down
      case ev[:button]
      when FmrbConst::GP_L1 then @flight << ["grip", @body.grip(100)]
      when FmrbConst::GP_R1 then @flight << ["grip", @body.grip(0)]
      when FmrbConst::GP_TRIANGLE then go_ready
      end
      return
    end
    case ev[:scancode]
    when FmrbConst::KEY_1 then @stick.gear = 0
    when FmrbConst::KEY_2 then @stick.gear = 1
    when FmrbConst::KEY_3 then @stick.gear = 2
    when FmrbConst::KEY_H then go_ready
    when FmrbConst::KEY_A then place_key(ev, "A")
    when FmrbConst::KEY_B then place_key(ev, "B")
    when FmrbConst::KEY_O then @flight << ["grip", @body.grip(100)]
    when FmrbConst::KEY_C then @flight << ["grip", @body.grip(0)]
    end
  end

  # ------------------------------------------------------------ the calls

  # Looks at the calls on their way.
  def collect
    f = @info_f
    if f && f.done?
      @info_f = nil
      @info = value_of("info", f)
    end
    f = @state_f
    if f && f.done?
      @state_f = nil
      @st = value_of("state", f)
    end
    while @flight.size > 0 && @flight[0][1].done?
      label, f, to = @flight.shift
      v = value_of(label, f)
      if v.nil?
        @target = @accepted if label == "move"
        next
      end
      if label == "move"
        @job_id = v
        @accepted = to
      end
      if label.start_with?("go ")
        @note = "#{label}: plan #{v}"
        next
      end
      @note = "#{label}: #{v == true ? 'ok' : "job #{v}"}"
    end
  end

  def value_of(label, future)
    future.value
  rescue ::Asterism::RemoteError => e
    @note = "#{label}: #{e.remote_message}"
    nil
  rescue ::Asterism::Error => e
    @note = "#{label}: #{e.message}"
    nil
  end

  def moving_calls?
    i = 0
    while i < @flight.size
      return true if @flight[i][0] == "move"
      i += 1
    end
    false
  end

  # The angles the next press starts from.
  def base
    return nil if @st.nil? || @st["angles"].nil?
    return @target if @target && moving_calls?
    j = @st["job"]
    if @target && @job_id && j["id"].to_i <= @job_id && j["status"] != "stopped" && j["status"] != "failed"
      return @target
    end
    @st["angles"]
  end

  def turn(degrees)
    from = base
    return if from.nil? || @info.nil?
    range = @info["joints"][@joint]
    x = from[@joint] + degrees
    x = range["min"] if x < range["min"]
    x = range["max"] if x > range["max"]
    to = from.dup
    to[@joint] = x
    @target = to
    @flight << ["move", @body.move(to, speed: SPEED), to]
  end

  def run_key(ev)
    if ev[:type] == :gamepad_down && ev[:button] == FmrbConst::GP_CROSS ||
       ev[:type] == :key_down && (ev[:scancode] == FmrbConst::KEY_SPACE || ev[:scancode] == FmrbConst::KEY_S)
      stop_arm if @body
      return
    end
    if ev[:type] == :key_down && ev[:scancode] == FmrbConst::KEY_M
      return show_hand(!@hand)
    end
    if @hand
      return next_arm if ev[:type] == :key_down && ev[:scancode] == FmrbConst::KEY_TAB
      run_hand_key(ev) if @body
      return
    end
    return unless ev[:type] == :key_down
    case ev[:scancode]
    when FmrbConst::KEY_UP then @joint = (@joint + 5) % 6
    when FmrbConst::KEY_DOWN then @joint = (@joint + 1) % 6
    when FmrbConst::KEY_TAB then next_arm
    end
    return if @body.nil?
    step = ev_shift?(ev) ? FINE_STEP : STEP
    case ev[:scancode]
    when FmrbConst::KEY_LEFT then turn(-step)
    when FmrbConst::KEY_RIGHT then turn(step)
    when FmrbConst::KEY_O then @flight << ["grip", @body.grip(100)]
    when FmrbConst::KEY_C then @flight << ["grip", @body.grip(0)]
    end
  rescue ::Asterism::Error => e
    @note = e.message
  end

  # ------------------------------------------------------------ the screen

  def head
    return "#{@link.node}: #{@link.state} #{@link.reason}" unless @link.connected?
    return "#{@link.node}: looking for #{ARMS}" if @arm.nil?
    kind = @info ? " (#{@info['kind']}, speed <= #{@info['max_speed'].to_i})" : ""
    more = @arms.size > 1 ? "  Tab: next of #{@arms.size}" : ""
    "#{@arm}#{kind}#{more}"
  end

  def joint_line(i)
    a = @st ? @st["angles"] : nil
    s = "#{i == @joint ? '>' : ' '} J#{i + 1} "
    s += a ? format("%7.1f", a[i]) : "      -"
    s += format("  -> %6.1f", @target[i]) if @target
    s += format("   %d..%d", @info["joints"][i]["min"].to_i, @info["joints"][i]["max"].to_i) if @info
    s
  end

  def job_line
    j = @st ? @st["job"] : nil
    return "job -" if j.nil? || j["id"].to_i == 0
    "job #{j['id']} #{j['kind']} #{j['status']} #{j['why']}"
  end

  def servo_line
    return "-" if @st.nil?
    g = @st["gripper"]
    p = @st["power"]
    "gripper #{g ? g.round : '-'}  power #{p.nil? ? '?' : (p ? 'on' : 'OFF')}  #{@st['error']}"
  end

  def place_line
    t = @hand_st ? @hand_st["tool"] : nil
    return "forward    -   left    -   up    - mm" if t.nil?
    format("forward %4d   left %4d   up %4d mm", (t[0] * 1000).round, (t[1] * 1000).round, (t[2] * 1000).round)
  end

  def hand_line
    return "the hand steers only in full screen" unless fullscreen?
    return "no motion.rb for this arm" if @motion.nil?
    return "-" if @hand_st.nil?
    "#{@hand_st['status']}  #{@hand_st['why']}"
  end

  # The plan made last and what became of it; plan_why: why not.
  def plan_line
    kept = "A #{@places['A'] ? 'kept' : '-'}  B #{@places['B'] ? 'kept' : '-'}"
    p = @hand_st ? @hand_st["plan"] : nil
    return kept if p.nil?
    s = "#{kept}  plan #{p['id']} #{p['status']}"
    s += format(" %.1f of %.1f s", p["at"], p["seconds"]) if p["at"] && p["seconds"]
    s
  end

  def plan_why
    p = @hand_st ? @hand_st["plan"] : nil
    p && p["why"] ? "  #{p['why']}" : ""
  end

  def by_line
    by = @hand_st ? @hand_st["by"] : nil
    s = "speed #{(@stick.speed * 1000).round} mm/s"
    s += "   steered by #{by}" if by
    s
  end

  def hand_lines
    [head, place_line, hand_line, by_line, plan_line, plan_why, servo_line, job_line, @note,
     "arrows: forward back left right", "R / F: up / down   1 2 3: speed",
     "A / B: keep this place   Shift+A / B: go there",
     "O / C: gripper   H: go to the ready posture", "Space: STOP   M: joints",
     "controller: left stick, right stick up/down",
     "L1 / R1: gripper   triangle: ready   cross: STOP"]
  end

  # Only the lines that changed are drawn. true when something was.
  def draw_lines
    return draw_text_rows(hand_lines, 2, 9) if @hand
    draw_text_rows(joint_lines, @joint + 1, 9)
  end

  def joint_lines
    lines = [head]
    i = 0
    while i < 6
      lines << joint_line(i)
      i += 1
    end
    lines << servo_line
    lines << job_line
    lines << @note
    lines << "arrows:joint O/C:gripper Space:stop M:hand"
    lines
  end

  # strong: the row in the accent colour; from faint on they are help.
  def draw_text_rows(lines, strong, faint)
    changed = false
    i = 0
    while i < lines.size
      if lines[i] != @shown[i]
        changed = true
        y = 3 + i * LINE_H
        @gfx.fill_rect(4, y, @user_area_width - 8, LINE_H, theme_bg)
        color = theme_fg
        color = theme_accent if i == strong
        color = theme_border if i >= faint
        @gfx.draw_text(4, y, @gfx.fit_text(lines[i], @user_area_width - 8, ".."), color)
      end
      i += 1
    end
    @shown = lines
    changed
  end

  def on_event(ev)
    @stick.take(ev)
    @keys << ev if ev[:type] == :key_down || ev[:type] == :gamepad_down
  end

  def on_suspend
    leave_hand
  end

  def on_resume
    @stick.let_go
    on_resize(0, 0)
  end

  def on_resize(w, h)
    leave_hand if @hand && !fullscreen?
    clear_user_area
    @shown = []
    draw_lines
    present_window
  end

  def on_update
    now = Machine.board_millis
    leave_hand if now - @updated_at > AWAY_MS
    @updated_at = now
    if @link.update
      find_arms
      collect_motions
      collect_hand
      collect
      run_key(@keys.shift) until @keys.empty?
      steer
      ask
    else
      @keys = []
      @stick.lock
    end
    now = Machine.board_millis
    if !@hand || now - @drawn_at >= HAND_DRAW_MS
      @drawn_at = now
      @gfx.present if draw_lines
    end
    @hand ? 20 : 30
  end

  def on_destroy
    leave_hand
    @link.close
  end
end
