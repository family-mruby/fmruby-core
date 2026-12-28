# Arm pilot (doc/arm_twin, doc/arm_motion, doc/arm_pilot_window): moves a robot
# arm that another machine exposes as the Asterism object <node>/arm/body
# (asterism examples/arm: a myCobot 280 or its MuJoCo twin; the calls are the
# same, so this app does not care which). It is a window beside the others;
# what the keys do is on the screen of its "?" button.
#
# - The router and the ID are the machine's settings (FmrbAsterism::Link).
# - The arms are the objects alive that match */arm/body, looked at again
#   when a node joins or leaves; Tab goes to the next one.
# - The arm checks ranges and the desk's height; what it refuses is shown.
# - Calls are async (Future): on_update never waits on the network.
#
# The hand (<node>_motion/arm/motion, asterism examples/arm/motion.rb) moves
# while a key or a USB controller's stick is held:
# - jog goes out every update while something is held, one zero when it is let
#   go. The arm stops 0.3 s after the last one, whatever happens to this app.
# - Only while this app has the keyboard. When that goes to another window
#   (on_blur) a key let go is never told here: what was held is forgotten and
#   a hand that was steered is stopped. A motion that was asked for (to A or B,
#   to the ready posture) goes on.
# - Put behind from the full screen this app stands still: no jog goes out and
#   the arm stops. It finds out by the time that is missing (AWAY_MS).
# - Stop goes to the arm's body itself, not through motion.rb, and at once. What
#   is held then does nothing until it was let go once.
#
# A joint alone: every press is one call, move(angles) with the joint changed.
# The next press goes on from the target asked last while that job is the arm's
# newest one, else from the angles read, so quick presses add up.
#
# arm_pilot/stick.rb: what is held; arm_pilot/screen.rb: the screen;
# arm_pilot/words.rb: its words in English and Japanese.
require "/app/test/arm_pilot/stick"

class ArmPilotApp < FmrbApp
  ARMS = "*/arm/body"
  MOTIONS = "*/arm/motion"
  JOGS_ON_THE_WAY = 4  # not answered yet: no more are sent
  DRAW_MS = 100
  AWAY_MS = 150        # between two updates: this app stood still
  CALL_TIMEOUT = 1.0
  STATE_EVERY_MS = 200
  SCENE_EVERY_MS = 2000
  STEP = 5.0
  FINE_STEP = 1.0
  SPEED = 20

  def on_create
    add_words
    @link = ::FmrbAsterism::Link.new(self, "arm_pilot", tag: "arm_pilot")
    @arms = []
    @arm = nil         # the chosen arm's node
    @body = nil        # its async proxy
    @scan = false
    @joint = 0
    @keys = []
    @flight = []       # [label, Future]
    @note = ""
    @drawn_at = 0
    @updated_at = Machine.board_millis
    @focused = false
    @hand = true       # the hand's picture, else the joints
    @help = false
    @stick = ArmPilotStick.new
    @motions = {}      # arm's node => its motion's node
    @asked = []        # [motion's node, Future of info]
    forget_arm
    lay_out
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
    @scene_f = nil
    @scene_at = 0
    @things = []       # on the desk
    @places = {}       # "A", "B" => the angles kept
    @marks = {}        # and where the hand was
    @jogging = false
    @job_told = nil    # what was said last of the arm's job,
    @plan_told = nil   # the plan
    @why_told = nil    # and the hand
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
      info = value_of(:motion, f)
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
    @note = ""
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
    return if @motion.nil? || @jogging
    @hand_f = @motion.state if @hand_f.nil?
    if @scene_f.nil? && now - @scene_at >= SCENE_EVERY_MS
      @scene_at = now
      @scene_f = @motion.scene
    end
  rescue ::Asterism::Error => e
    @note = e.message
  end

  # ------------------------------------------------------------ the hand

  def steering?
    @focused && @hand && !@help
  end

  def steer
    v = steering? ? @stick.velocity : [0.0, 0.0, 0.0]
    moving = v[0] != 0.0 || v[1] != 0.0 || v[2] != 0.0
    return unless moving || @jogging
    if @motion.nil?
      @note = tr(:no_motion) if moving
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
      st = value_of(:steer, @jogs.shift)
      @hand_st = st if st
    end
    f = @hand_f
    if f && f.done?
      @hand_f = nil
      st = value_of(:hand, f)
      @hand_st = st if st
    end
    f = @scene_f
    if f && f.done?
      @scene_f = nil
      list = value_of(:desk, f)
      @things = list if list
    end
    tell_hand if @hand_st
  end

  # What became of the plan, and why the hand does not go on, said once.
  def tell_hand
    p = @hand_st["plan"]
    now = p ? "#{p['id']} #{p['status']}" : ""
    if now != @plan_told
      # A plan made before this app came is nobody's news.
      tell_plan(p) if p && @plan_told
      @plan_told = now
    end
    why = @hand_st["why"]
    if why != @why_told
      if why
        @note = why
      elsif @note == @why_told
        @note = ""
      end
      @why_told = why
    end
  end

  def tell_plan(p)
    case p["status"]
    when "done" then @note = tr(:arrived)
    when "failed", "refused", "stopped" then @note = "#{tr(:plan)}: #{p['why'] || p['status']}"
    end
  end

  # What is held has to be let go first when the screen changes.
  def show(hand, help)
    @stick.lock
    @hand = hand
    @help = help
    lay_out
  end

  # The arm halts now; what is held has to be let go first.
  def stop_arm
    @stick.lock
    return if @body.nil?
    @target = @accepted = nil
    @flight << [:stop, @body.stop]
  rescue ::Asterism::Error => e
    @note = e.message
  end

  # Nobody steers here any more.
  def leave_hand
    was = @jogging
    @stick.lose
    @jogging = false
    stop_arm if was
  end

  def go_ready
    to = @motion_info ? @motion_info["ready"] : nil
    if to.nil?
      @note = tr(:no_motion)
      return
    end
    @stick.lock
    @flight << [:move, @body.move(to, speed: SPEED), to]
  end

  # The angles, not only the place of the hand: it comes back turned as it was.
  def keep(name)
    a = @st ? @st["angles"] : nil
    return if a.nil?
    @places[name] = a
    @marks[name] = @hand_st ? @hand_st["tool"] : nil
    @ui.set_enabled(name == "A" ? :go_a : :go_b, true)
    @note = "#{name}: #{tr(:kept)}"
  end

  def go_to(name)
    to = @places[name]
    if to.nil?
      @note = "#{name}: #{tr(:not_kept)}"
    elsif @motion.nil?
      @note = tr(:no_motion)
    else
      @stick.lock
      @flight << [name, @motion.go([{ "angles" => to }], speed: SPEED)]
    end
  end

  def place_key(ev, name)
    ev_shift?(ev) ? go_to(name) : keep(name)
  end

  def grip(value)
    @flight << [:grip, @body.grip(value)]
  end

  def gear(n)
    @stick.gear = n
    @ui.set_on([:slow, :middle, :fast][n], true)
  end

  def run_hand_key(ev)
    if ev[:type] == :gamepad_down
      case ev[:button]
      when FmrbConst::GP_L1 then grip(100)
      when FmrbConst::GP_R1 then grip(0)
      when FmrbConst::GP_TRIANGLE then go_ready
      end
      return
    end
    case ev[:scancode]
    when FmrbConst::KEY_1 then gear(0)
    when FmrbConst::KEY_2 then gear(1)
    when FmrbConst::KEY_3 then gear(2)
    when FmrbConst::KEY_H then go_ready
    when FmrbConst::KEY_A then place_key(ev, "A")
    when FmrbConst::KEY_B then place_key(ev, "B")
    when FmrbConst::KEY_O then grip(100)
    when FmrbConst::KEY_C then grip(0)
    end
  end

  def run_button(id)
    case id
    when :help then return show(@hand, !@help)
    when :joints then return show(!@hand, false)
    when :full then return toggle_fullscreen
    when :slow then return gear(0)
    when :middle then return gear(1)
    when :fast then return gear(2)
    end
    return if @body.nil?
    case id
    when :ready then go_ready
    when :keep_a then keep("A")
    when :keep_b then keep("B")
    when :go_a then go_to("A")
    when :go_b then go_to("B")
    when :open then grip(100)
    when :close then grip(0)
    end
  rescue ::Asterism::Error => e
    @note = e.message
  end

  # ------------------------------------------------------------ the calls

  # Looks at the calls on their way.
  def collect
    f = @info_f
    if f && f.done?
      @info_f = nil
      @info = value_of(:arm, f)
    end
    f = @state_f
    if f && f.done?
      @state_f = nil
      @st = value_of(:arm, f)
      tell_job if @st
    end
    while @flight.size > 0 && @flight[0][1].done?
      label, f, to = @flight.shift
      v = value_of(label, f)
      if v.nil?
        @target = @accepted if label == :move
        next
      end
      if label == :move
        @job_id = v
        @accepted = to
      end
      @note = tr(:stopped) if label == :stop
    end
  end

  # How the arm's motion ended, said once.
  def tell_job
    j = @st["job"]
    now = j && j["kind"] == "move" ? "#{j['id']} #{j['status']}" : ""
    return if now == @job_told
    if now != "" && @job_told
      case j["status"]
      when "running" then @note = tr(:moving)
      when "done" then @note = tr(:arrived)
      when "failed" then @note = j["why"].to_s
      end
    end
    @job_told = now
  end

  def value_of(label, future)
    future.value
  rescue ::Asterism::RemoteError => e
    @note = "#{tr(label)}: #{e.remote_message}"
    nil
  rescue ::Asterism::Error => e
    @note = "#{tr(label)}: #{e.message}"
    nil
  end

  def moving_calls?
    i = 0
    while i < @flight.size
      return true if @flight[i][0] == :move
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
    @flight << [:move, @body.move(to, speed: SPEED), to]
  end

  def run_key(ev)
    if ev[:type] == :key_down && ev[:scancode] == FmrbConst::KEY_M
      return show(!@hand, false)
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
    when FmrbConst::KEY_O then grip(100)
    when FmrbConst::KEY_C then grip(0)
    end
  rescue ::Asterism::Error => e
    @note = e.message
  end

  # ------------------------------------------------------------ the app

  # Stop does not wait for the next update, nor for the button to be let go.
  def stop_event?(ev)
    case ev[:type]
    when :key_down then ev[:scancode] == FmrbConst::KEY_SPACE || ev[:scancode] == FmrbConst::KEY_S
    when :gamepad_down then ev[:button] == FmrbConst::GP_CROSS
    when :mouse_down then ev[:button] == 1 && @ui.find(:stop).hit?(ev[:x].to_i, ev[:y].to_i)
    else false
    end
  end

  def on_event(ev)
    @stick.take(ev)
    id = @ui.handle(ev)
    if stop_event?(ev)
      stop_arm
    elsif ev[:type] == :key_down || ev[:type] == :gamepad_down
      @keys << ev
    elsif id
      run_button(id)
    end
    @drawn_at = 0 if ev[:type] == :mouse_down || ev[:type] == :mouse_up
  end

  def on_focus
    @focused = true
  end

  def on_blur
    @focused = false
    leave_hand
  end

  def on_resize(w, h)
    lay_out
  end

  def on_update
    now = Machine.board_millis
    if now - @updated_at > AWAY_MS
      leave_hand
      @keys = []
    end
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
    if now - @drawn_at >= DRAW_MS
      @drawn_at = now
      draw_changes
    end
    steering? ? 20 : 30
  end

  def on_destroy
    leave_hand
    @link.close
  end
end

require "/app/test/arm_pilot/words"
require "/app/test/arm_pilot/screen"
