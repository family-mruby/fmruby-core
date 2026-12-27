# Arm pilot (doc/arm_twin): moves a robot arm that another machine exposes as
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

class ArmPilotApp < FmrbApp
  ARMS = "*/arm/body"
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
  rescue ::Asterism::Error => e
    @note = e.message
  end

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
    when FmrbConst::KEY_SPACE, FmrbConst::KEY_S
      @target = @accepted = nil
      @flight << ["stop", @body.stop]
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

  # Only the lines that changed are drawn. true when something was.
  def draw_lines
    lines = [head]
    i = 0
    while i < 6
      lines << joint_line(i)
      i += 1
    end
    lines << servo_line
    lines << job_line
    lines << @note
    lines << "arrows:joint O/C:gripper Space:stop"
    changed = false
    i = 0
    while i < lines.size
      if lines[i] != @shown[i]
        changed = true
        y = 3 + i * LINE_H
        @gfx.fill_rect(4, y, @user_area_width - 8, LINE_H, theme_bg)
        color = theme_fg
        color = theme_accent if i == @joint + 1
        color = theme_border if i >= 9
        @gfx.draw_text(4, y, @gfx.fit_text(lines[i], @user_area_width - 8, ".."), color)
      end
      i += 1
    end
    @shown = lines
    changed
  end

  def on_event(ev)
    @keys << ev if ev[:type] == :key_down
  end

  def on_resize(w, h)
    clear_user_area
    @shown = []
    draw_lines
    present_window
  end

  def on_update
    if @link.update
      find_arms
      collect
      run_key(@keys.shift) until @keys.empty?
      ask
    else
      @keys = []
    end
    @gfx.present if draw_lines
    30
  end

  def on_destroy
    @link.close
  end
end
