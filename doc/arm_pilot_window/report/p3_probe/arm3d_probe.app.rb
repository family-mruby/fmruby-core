# How long a frame of arm_pilot's 3D picture takes (../p3.md). No arm and no
# network: a fixed motion of 100 frames, as lines and as faces, in a window of
# arm_pilot's size and in the full screen. The picture is drawn by picture.rb
# and solids.rb, arm_pilot's of that time; push.rb makes five apps of it:
#
#   arm3d_a  solids_plain.rb, ordinary Ruby
#   arm3d_b  solids.rb, native = "off" in the .app.toml (of arm3d_a too)
#   arm3d_c  solids.rb, its marked methods as machine code
#   arm3d_d  hand_checked.c in their place: C on the Ruby arrays, with checks
#   arm3d_e  hand_packed.c in their place: C on packed arrays, without
#
# d and e need a firmware with that C in it (hand_apply.rb, ../p5.md).
#
# Then the same drawn in pieces beside a jog every 20 ms, as arm_pilot does
# while the hand is steered: how far apart the jogs come (nothing is sent).
#
# Results: /tmp/<name>.txt. arm3d_c then compares its triangles with those of
# arm3d_a's calculation, and of the C where that is. The app stays open until
# it is ended (its memory can be read then).
T0 = Machine.uptime_us
DIR = FmrbApp.app_dir
KIND = DIR[-1, 1]
require "#{DIR}/solids"
T1 = Machine.uptime_us
require "#{DIR}/picture"
require "#{DIR}/solids_plain" if KIND == "a"
require "#{DIR}/solids_hand" if KIND == "d" || KIND == "e"
T2 = Machine.uptime_us

class ProbePicture < ArmPicture
  attr_reader :calc, :count

  # The clock round what comes before the first drawing command.
  def start(fill, marks, live)
    @t = Machine.uptime_us
    super
  end

  def backdrop
    @calc = Machine.uptime_us - @t
    super
  end
end

class Arm3dProbe < FmrbApp
  FRAMES = 102
  SKIP = 2 # the first ones after a change of size
  KEYS = [[17.97, -15.19, -82.25, 7.44, 0.0, 17.97], [60.0, -40.0, -60.0, 10.0, 0.0, 60.0],
          [-50.0, -70.0, -20.0, 0.0, 10.0, -50.0], [-10.0, 10.0, -110.0, 10.0, 0.0, 0.0], [17.97, -15.19, -82.25, 7.44, 0.0, 17.97]]
  THINGS = [{ "shape" => "box", "size" => [0.025, 0.025, 0.025], "pos" => [0.2, 0.0, 0.0125], "quat" => [1.0, 0.0, 0.0, 0.0] },
            { "shape" => "cylinder", "size" => [0.06, 0.06, 0.09], "pos" => [0.1, 0.2, 0.045], "quat" => [1.0, 0.0, 0.0, 0.0] }]
  MARKS = { "A" => [0.2, 0.1, 0.08], "B" => [0.15, -0.15, 0.1] }

  def on_create
    @out = ["#{KIND}: solids.rb #{T1 - T0} us, the others #{T2 - T1} us"]
    @picture = ProbePicture.new(@gfx, solids_class)
    @stage = 0
    begin_stage
  end

  def solids_class
    case KIND
    when "a" then ArmSolidsPlain
    when "d" then ArmSolidsChecked
    when "e" then ArmSolidsPacked
    else ArmSolids
    end
  end

  def begin_stage
    @frame = 0
    @pose = []
    @paint = []
    @issue = []
    @all = []
    @inside = nil
    @period = []
    @last = nil
    clear_user_area
    if @user_area_width > 300
      @picture.place(3, 27, 393, 289)
    else
      @picture.place(3, 15, 97, 100)
    end
    @picture.things = THINGS
  end

  def on_resize(w, h)
    return unless @stage == 2 || @stage == 8
    begin_stage
    begin_steer
    @ready = true
  end

  def angles(i)
    k = i * (KEYS.size - 1) / FRAMES.to_f
    a = KEYS[k.to_i]
    b = KEYS[k.to_i + 1]
    k -= k.to_i
    v = []
    j = 0
    while j < 6
      v << a[j] + (b[j] - a[j]) * k
      j += 1
    end
    v
  end

  def on_update
    return 500 if @stage == 10
    return 50 if (@stage == 2 || @stage == 8) && !@ready
    return steer if @stage > 5
    t0 = Machine.uptime_us
    fill = @stage % 2 == 1
    a = angles(@frame)
    t1 = Machine.uptime_us
    @picture.pose(a, @frame % 100)
    t2 = Machine.uptime_us
    @picture.draw(fill, MARKS, true)
    @gfx.present
    t3 = Machine.uptime_us
    if @frame >= SKIP
      @pose << t2 - t1
      @paint << @picture.calc
      @issue << t3 - t2 - @picture.calc
      @all << t3 - t1
      @period << t0 - @last
      inside if fill && (KIND == "d" || KIND == "e")
    end
    @last = t0
    @frame += 1
    end_stage(fill) if @frame == FRAMES
    1
  end

  # What the C says of its own time: getting the arrays (d) or copying them in
  # (e), the calculation, copying out (e).
  def inside
    v = @picture.solids.times
    @inside ||= v.map { [] }
    v.each_with_index { |x, i| @inside[i] << x }
  end

  def tell_inside(name)
    @inside.each_with_index { |v, i| tell(name, "in the C, #{%w[in calculation out][i]}", v) }
  end

  # ArmPilotApp#on_update with STEER_MS, PIECE_MS and FRAME_MS, 5 s.
  def steer
    now = Machine.board_millis
    t = Machine.uptime_us
    @period << t - @last if @last
    @last = t
    if @half
      @half = !@picture.step(now + 10)
      shown unless @half
    elsif now >= @frame_at
      @frame_at = now + 40
      @picture.pose(angles(@frame % FRAMES), 50.0)
      @picture.start(@stage % 2 == 1, MARKS, true)
      @half = true
    end
    end_steer if now >= @until
    left = 20 - (Machine.board_millis - now)
    left < 1 ? 1 : left
  end

  def shown
    @gfx.present
    @frame += 1
  end

  def begin_steer
    @period = []
    @last = nil
    @half = false
    @frame = 0
    @frame_at = 0
    @until = Machine.board_millis + 5000
  end

  def end_steer
    name = "#{@stage < 8 ? 'full' : 'window'} #{@stage % 2 == 1 ? 'faces' : 'lines'}"
    tell(name, "from jog to jog", @period)
    @out << format("%s: %.1f pictures a second beside the jogs", name, @frame / 5.0)
    @stage += 1
    if @stage == 8
      @ready = false
      toggle_fullscreen
    elsif @stage == 10
      finish
    end
    begin_steer
  end

  def finish
    bare
    stands
    compare if KIND == "c"
    File.open("/tmp/arm3d_#{KIND}.txt", "w") { |f| f.write(@out.join("\n") + "\n") }
    Log.info("arm3d: done")
  end

  def end_stage(fill)
    name = "#{@stage < 2 ? 'window' : 'full'} #{fill ? 'faces' : 'lines'}"
    calc = []
    i = 0
    while i < @pose.size
      calc << @pose[i] + @paint[i]
      i += 1
    end
    [["calc", calc], ["draw", @issue], ["frame", @all], ["period", @period]].each { |n, v| tell(name, n, v) }
    tell_inside(name) if @inside
    @out << "#{name}: #{@picture.count} triangles in the last frame" if fill
    @stage += 1
    if @stage == 2
      toggle_fullscreen
    elsif @stage == 4
      @stage = 6
      begin_steer
    else
      begin_stage
    end
  end

  # mean, median, worst; ms
  def tell(name, what, v)
    sum = 0
    v.each { |x| sum += x }
    s = v.sort
    @out << format("%s %s: %.3f %.3f %.3f  over 50 ms: %d", name, what, sum / 1000.0 / v.size, s[s.size / 2] / 1000.0, s[-1] / 1000.0,
                   v.select { |x| x > 50_000 }.size)
  end

  # The marked methods alone, one call after the other with nothing drawn
  # between: "calc" above has the sines of pose in it, the first commands and
  # whatever else the board does meanwhile.
  def bare
    s = @picture.solids
    arm = []
    paint = []
    @inside = nil
    FRAMES.times do |i|
      grip = i % 100
      s.pose(angles(i), grip)
      unless KIND == "a"
        g = ArmSolids::CLOSED + ArmSolids::OPENING * grip / 100.0
        l = g + ArmSolids::LINK_LEAN
        gc = Math.cos(g)
        gs = Math.sin(g)
        lc = Math.cos(l)
        ls = Math.sin(l)
        t = Machine.uptime_us
        s.put_arm(gc, gs, lc, ls)
        arm << Machine.uptime_us - t
      end
      t = Machine.uptime_us
      s.paint
      paint << Machine.uptime_us - t
      inside if KIND == "d" || KIND == "e"
    end
    tell("alone", "put_arm", arm) unless KIND == "a"
    tell("alone", "paint", paint)
    tell_inside("alone") if @inside
  end

  # The part of the lines that is calculated in Ruby inside "draw".
  def stands
    t = Machine.uptime_us
    20.times { 14.times { |i| @picture.solids.stand(i) } }
    @out << format("stand, 14 parts: %.2f ms", (Machine.uptime_us - t) / 20_000.0)
  end

  def compare
    require "#{DIR}/solids_plain"
    compare_with("a", ArmSolidsPlain)
    begin
      require "#{DIR}/solids_hand"
    rescue NameError
      return @out << "no hand-written C in this firmware"
    end
    compare_with("d", ArmSolidsChecked)
    compare_with("e", ArmSolidsPacked)
  end

  def compare_with(kind, other_class)
    shades = (0...48).to_a
    a = other_class.new(shades)
    b = ArmSolids.new(shades)
    [a, b].each do |s|
      s.view(393, 289)
      s.look(-0.6, -0.45)
      s.put_things(THINGS, (48...56).to_a)
    end
    other = 0
    dots = 0
    off = 0
    most = 0
    hand = 0.0
    FRAMES.times do |i|
      [a, b].each { |s| s.pose(angles(i), i % 100) }
      a.tool.each_with_index { |v, j| d = (v - b.tool[j]).abs; hand = d if d > hand }
      n = a.paint
      if n != b.paint || a.tint[0, n] != b.tint[0, n]
        other += 1
        next
      end
      j = 0
      while j < 6 * n
        d = (a.tri[j] - b.tri[j]).abs
        dots += 1
        off += 1 if d > 0
        most = d if d > most
        j += 1
      end
    end
    @out << "against #{kind}: #{other} of #{FRAMES} frames with other faces or another order; in the rest #{off} of #{dots} " \
            "coordinates differ, by #{most} at most; the hand by #{format('%.5f', hand)} mm at most"
  end
end
