# What one draw_line costs, and what on_update's wait really is
# (doc/line_batch_3d, P0). Not a game: a measurement that writes its numbers
# to the log (serial) and ends by itself.
#
# Phases, each a run of frames:
# - lines n: every frame clears the canvas with fill_rect, draws n lines from
#   a fixed table and presents. Times the clear, the n calls and the present
#   in Ruby, and the frame period.
# - ruby n: the same loop calling a Ruby method of five arguments instead of
#   draw_line, and the same loop with nothing in it, to price the loop and a
#   Ruby call against the C call.
# - wait w/b: on_update busy-waits b ms (no drawing) and returns w. The time
#   between on_update's return and the next on_update is split into: until
#   _spin_wait starts, _spin_wait itself (against w), and after it.
# - mixed: 150 lines with the clear and a wait of 23 ms, the shape of the game
#   that asked (a wireframe shooter).
# A build with the line_batch_3d probes (not in the tree) also logs the C side
# through present(-12345, phase); a build without them shows nothing there.

class LineBatchProbeApp < FmrbApp
  FRAMES = 40
  LINES = [0, 50, 150, 300]
  WAITS = [[1, 0], [10, 0], [23, 0], [33, 0], [23, 10], [5, 10]]
  TABLE = 300
  TAG_FILE = "/app/test/line_batch_probe.tag"

  def on_create
    @w = user_area_width
    @h = user_area_height
    @x0 = []
    @y0 = []
    @x1 = []
    @y1 = []
    i = 0
    while i < TABLE
      # Lines of 60-160 px in every direction, inside the canvas
      cx = 40 + (i * 37) % (@w - 80)
      cy = 40 + (i * 53) % (@h - 80)
      len = 30 + (i * 7) % 50
      dx = ((i * 13) % 3 - 1) * len
      dy = ((i * 29) % 3 - 1) * len
      dx = len if dx == 0 && dy == 0
      @x0 << cx - dx
      @y0 << cy - dy
      @x1 << cx + dx
      @y1 << cy + dy
      i += 1
    end
    @plan = []
    LINES.each { |n| @plan << [:lines, n, 1] }
    @plan << [:ruby, 300, 1]
    WAITS.each { |wb| @plan << [:wait, wb[0], wb[1]] }
    @plan << [:mixed, 150, 23]
    @plan << [:bench, 0, 0]
    @step = 0
    @frame = 0
    @sum = {}
    @t_ret = 0
    @sw_in = 0
    @sw_out = 0
    @t_prev = 0
    # A tag for the build under test (any short text in TAG_FILE), shown in
    # the label so whoever watches the screen can say what was on it.
    @tag = ""
    @tag = File.read(TAG_FILE).to_s.strip if File.exist?(TAG_FILE)
    Log.info("lb3d: start #{@w}x#{@h} tag=#{@tag}")
  end

  # Times the wait the framework does between two on_update calls.
  def _spin_wait(timeout_ms)
    @sw_in = FmrbApp.uptime_us
    super(timeout_ms)
    @sw_out = FmrbApp.uptime_us
  end

  def nop5(a, b, c, d, e)
    nil
  end

  def add(key, v)
    @sum[key] = (@sum[key] || 0) + v
  end

  def lines(n)
    x0 = @x0
    y0 = @y0
    x1 = @x1
    y1 = @y1
    g = @gfx
    i = 0
    while i < n
      g.draw_line(x0[i], y0[i], x1[i], y1[i], 0xFF)
      i += 1
    end
  end

  def ruby_calls(n)
    x0 = @x0
    y0 = @y0
    x1 = @x1
    y1 = @y1
    i = 0
    while i < n
      nop5(x0[i], y0[i], x1[i], y1[i], 0xFF)
      i += 1
    end
  end

  def empty_loop(n)
    x0 = @x0
    y0 = @y0
    x1 = @x1
    y1 = @y1
    i = 0
    while i < n
      a = x0[i]
      b = y0[i]
      c = x1[i]
      d = y1[i]
      i += 1
    end
  end

  # Large text in the top left corner: the scene, its line count, the canvas
  # size and the build tag.
  def label(text)
    @gfx.set_text_size(2)
    @gfx.draw_text(4, 4, text, 0xFC)
    @gfx.set_text_size(1)
  end

  def busy(ms)
    t = FmrbApp.uptime_us + ms * 1000
    while FmrbApp.uptime_us < t
    end
  end

  def finish_phase(kind, a, b)
    n = FRAMES - 1
    s = @sum
    per = ->(k) { s[k] ? s[k] / n : 0 }
    case kind
    when :lines, :mixed
      lines_us = per.call(:lines)
      each = a > 0 ? (s[:lines] || 0) * 10 / n / a : 0
      Log.info("lb3d: #{kind} n=#{a} us/frame: clear=#{per.call(:clear)} lines=#{lines_us} (#{each / 10}.#{each % 10}/line) present=#{per.call(:present)} after_present=#{per.call(:tail)} period=#{per.call(:period)} ret_to_spin=#{per.call(:pre)} spin=#{per.call(:spin)} spin_to_next=#{per.call(:post)} wait=#{kind == :mixed ? b : 30}")
    when :ruby
      r = (s[:ruby] || 0) * 10 / n / a
      e = (s[:empty] || 0) * 10 / n / a
      Log.info("lb3d: ruby n=#{a} us/call: nop5=#{r / 10}.#{r % 10} empty_loop=#{e / 10}.#{e % 10}")
    when :wait
      Log.info("lb3d: wait w=#{a} busy=#{b} us/frame: period=#{per.call(:period)} work=#{per.call(:work)} ret_to_spin=#{per.call(:pre)} spin=#{per.call(:spin)} spin_to_next=#{per.call(:post)} max_period=#{s[:max] || 0}")
    end
    # The C side of the same frames (instrumented builds only)
    @gfx.present(-12345, @step)
    @sum = {}
  end

  def on_update
    t_start = FmrbApp.uptime_us
    if @step >= @plan.size
      Log.info("lb3d: done")
      stop
      return 100
    end
    kind, a, b = @plan[@step]
    if @frame > 0
      period = t_start - @t_prev
      add(:period, period)
      add(:pre, @sw_in - @t_ret)
      add(:spin, @sw_out - @sw_in)
      add(:post, t_start - @sw_out)
      @sum[:max] = period if (@sum[:max] || 0) < period
    end
    @t_prev = t_start
    wait = 1
    case kind
    when :lines, :mixed
      t0 = FmrbApp.uptime_us
      @gfx.fill_rect(0, 0, @w, @h, 0)
      t1 = FmrbApp.uptime_us
      lines(a)
      t2 = FmrbApp.uptime_us
      label("#{kind} #{a} #{@w}x#{@h} #{@tag}")
      # The label is not part of the measured lines or present
      t2b = FmrbApp.uptime_us
      @gfx.present
      t3 = FmrbApp.uptime_us
      @t3 = t3
      if @frame > 0
        add(:clear, t1 - t0)
        add(:lines, t2 - t1)
        add(:present, t3 - t2b)
      end
      wait = kind == :mixed ? b : 30
    when :ruby
      t0 = FmrbApp.uptime_us
      ruby_calls(a)
      t1 = FmrbApp.uptime_us
      empty_loop(a)
      t2 = FmrbApp.uptime_us
      if @frame > 0
        add(:ruby, t1 - t0)
        add(:empty, t2 - t1)
      end
      wait = 5
    when :wait
      t0 = FmrbApp.uptime_us
      busy(b) if b > 0
      add(:work, FmrbApp.uptime_us - t0) if @frame > 0
      wait = a
    when :bench
      @gfx.present(-12346, 0)
      @step += 1
      @frame = 0
      return 100
    end
    @frame += 1
    if @frame >= FRAMES
      finish_phase(kind, a, b)
      @step += 1
      @frame = 0
    end
    @t_ret = FmrbApp.uptime_us
    add(:tail, @t_ret - @t3) if @t3 && @frame > 1
    @t3 = nil
    wait
  end
end
