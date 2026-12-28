# What the three ways of arm_pilot to work out its faces cost (../p6.md):
# p4_probe's measurement, the filled picture only, for the firmware's C, for
# faces.rb as machine code and for the same file as Ruby. No arm and no network:
# a fixed motion of 100 frames in a window of arm_pilot's size and in the full
# screen, drawn by arm_pilot's own files, which push.rb puts beside this one.
#
# Then the same drawn in pieces beside a jog every 20 ms, as arm_pilot does
# while the hand is steered: how far apart the jogs come (nothing is sent).
#
# Results: /tmp/arm6.txt. The app stays open until it is ended.
T0 = Machine.uptime_us
DIR = FmrbApp.app_dir
require "#{DIR}/solids"
require "#{DIR}/shapes"
require "#{DIR}/picture"
T1 = Machine.uptime_us

class ProbePicture < ArmPicture
  def on_image
    @images[@next].set_target
    yield
  ensure
    @images[@next].reset_target
  end

  # The faces alone, all in one go, us: sent to the drawer, or to paper.
  def work_out(paper)
    on_image { faces_alone(paper) }
  end

  def faces_alone(paper)
    t = Machine.uptime_us
    if @faces
      @data.look(@cam, @w, @h, @light)
      @data.put_places(@parts)
      @faces.start
      @faces.step(paper || @gfx, nil)
    else
      @gfx.fill_meshes(@parts, @cam, light: @light)
    end
    Machine.uptime_us - t
  end

  def sent = @faces.sent
end

# Takes the triangles in place of the drawer, to keep or to forget them.
class Paper
  attr_reader :list

  def initialize(keep)
    @list = keep ? [] : nil
  end

  def fill_triangles(xy, colors)
    @list << [xy.dup, colors.dup] if @list
  end
end

class Arm6Probe < FmrbApp
  FRAMES = 102
  SKIP = 2 # the first ones after a change
  KEYS = [[17.97, -15.19, -82.25, 7.44, 0.0, 17.97], [60.0, -40.0, -60.0, 10.0, 0.0, 60.0],
          [-50.0, -70.0, -20.0, 0.0, 10.0, -50.0], [-10.0, 10.0, -110.0, 10.0, 0.0, 0.0], [17.97, -15.19, -82.25, 7.44, 0.0, 17.97]]
  THINGS = [{ "shape" => "box", "size" => [0.025, 0.025, 0.025], "pos" => [0.2, 0.0, 0.0125], "quat" => [1.0, 0.0, 0.0, 0.0] },
            { "shape" => "cylinder", "size" => [0.06, 0.06, 0.09], "pos" => [0.1, 0.2, 0.045], "quat" => [1.0, 0.0, 0.0, 0.0] }]
  MARKS = { "A" => [0.2, 0.1, 0.08], "B" => [0.15, -0.15, 0.1] }

  def on_create
    @out = ["solids.rb, shapes.rb, picture.rb: #{T1 - T0} us"]
    pool("before the picture")
    t = Machine.uptime_us
    @picture = ProbePicture.new(@gfx)
    @out << "ArmPicture.new #{Machine.uptime_us - t} us"
    pool("the picture made")
    place
    [:aot, :ruby].each do |way|
      t = Machine.uptime_us
      ok = @picture.read_way(DIR, way)
      @out << "#{way} read (#{ok}): #{Machine.uptime_us - t} us"
      pool("#{way} read")
      GC.start
      pool("#{way} read, after a GC")
    end
    @plan = []
    @full = false
    fill_plan
    next_stage
  end

  def pool(what)
    @out << "pool, #{what}: #{(FmrbApp.pool_used + 512) / 1024} KB"
  end

  def fill_plan
    [:whole, :alone, :pieces].each { |kind| [:c, :aot, :ruby].each { |way| @plan << [kind, way] } }
  end

  def place
    clear_user_area
    if @user_area_width > 300
      @picture.place(3, 27, 393, 289)
    else
      @picture.place(3, 15, 97, 100)
    end
    @picture.things = THINGS
  end

  def on_resize(w, h)
    return if @full || w < 300
    @full = true
    place
    fill_plan
    next_stage
  end

  def next_stage
    @kind, @way = @plan.shift
    @frame = 0
    @rows = Hash.new { |h, k| h[k] = [] }
    @last = nil
    @half = false
    @frame_at = 0
    @until = Machine.board_millis + 5000
    return if @kind
    @full ? finish : toggle_fullscreen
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
    return 100 if @kind.nil?
    @picture.way = @way if @frame == 0 && @picture.way != @way
    return pieces if @kind == :pieces
    a = angles(@frame)
    t = Machine.uptime_us
    @picture.pose(a, @frame % 100)
    if @kind == :whole
      p = Machine.uptime_us - t
      @picture.start(true, MARKS, true)
      # a limit never reached: without one it would be the firmware's
      @picture.step(1 << 30)
      @gfx.present
      all = Machine.uptime_us - t
      if @frame >= SKIP
        @rows["angles to places"] << p
        @rows["one picture"] << all
        @rows["from picture to picture"] << t - @last
      end
      @last = t
    else
      # nothing is shown, so that the drawing side leaves this alone
      us = @picture.work_out(@way == :c ? nil : Paper.new(false))
      if @frame >= SKIP
        @rows[@way == :c ? "faces, worked out and sent" : "faces, worked out"] << us
        if @way == :c
          # the same triangles, only sent: the rest is the C's work
          @picture.way = :aot
          paper = Paper.new(true)
          @picture.work_out(paper)
          @rows["the same triangles, only sent"] << send_only(paper)
          @picture.way = :c
        end
      end
    end
    @frame += 1
    end_stage if @frame == FRAMES
    1
  end

  def send_only(paper)
    xy = []
    colors = []
    paper.list.each do |a, b|
      xy.concat(a)
      colors.concat(b)
    end
    @picture.on_image { t = Machine.uptime_us; @gfx.fill_triangles(xy, colors); Machine.uptime_us - t }
  end

  # ArmPilotApp#on_update with STEER_MS, PIECE_MS and FRAME_MS, 5 s.
  def pieces
    now = Machine.board_millis
    t = Machine.uptime_us
    @rows["from jog to jog"] << t - @last if @last
    @last = t
    if @half
      @half = !@picture.step(now + 10)
      unless @half
        @gfx.present
        @frame += 1
      end
    elsif now >= @frame_at
      @frame_at = now + 40
      @picture.pose(angles(@frame % FRAMES), 50.0)
      @picture.start(true, MARKS, true)
      @half = true
    end
    end_stage if now >= @until
    left = 20 - (Machine.board_millis - now)
    left < 1 ? 1 : left
  end

  def end_stage
    name = "#{@full ? 'full' : 'window'} #{@way}"
    @rows.each { |what, v| tell(name, what, v) }
    @out << format("%s: %.1f pictures a second beside the jogs", name, @frame / 5.0) if @kind == :pieces
    @out << "#{name}: #{@picture.sent} triangles in the last frame" if @kind == :alone && @way != :c
    next_stage
  end

  def finish
    File.open("/tmp/arm6.txt", "w") { |f| f.write(@out.join("\n") + "\n") }
    Log.info("arm6: done")
  end

  # mean, median, worst; ms
  def tell(name, what, v)
    sum = 0
    v.each { |x| sum += x }
    s = v.sort
    @out << format("%s, %s: %.2f / %.2f / %.2f  over 50 ms: %d of %d", name, what, sum / 1000.0 / v.size, s[s.size / 2] / 1000.0,
                   s[-1] / 1000.0, v.select { |x| x > 50_000 }.size, v.size)
  end
end
