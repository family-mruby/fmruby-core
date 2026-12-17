# Scroll lab (doc/scroll_lab): measures how smoothly a scroll runs.
#
# A map of 16 px tiles moves left one pixel a frame. Three ways to draw it
# (the "type" of a run):
#
#   full  every frame redraws all of it with TileSheet#stamp, then presents
#   edge  two canvases a little wider than the screen sit side by side and
#         are moved with present(x, y); only the tile column about to come in
#         is stamped (into the canvas that has just left the screen)
#   ring  rd_engine's way: a TileRing on a canvas and set_viewport over it
#         (only where the viewport is drawn: Modern ESP32, the Linux program,
#         the browser; skipped on the simulator and Retro)
#
# The runs come from /home/scroll_lab.conf, one per line:
#
#   <type> <target_ms> <seconds>      e.g.  full 33 30
#
# (# starts a comment). Without the file: one run, full 33 30. Between two
# runs the screen stands still for PAUSE_MS, so a reader of the shown frames
# (tools/scroll_probe.rb) can tell the runs apart.
#
# Each frame asks for the wait that puts the next frame's start target_ms
# after this one's (rounded to the ms; S0 truncated, which made 33.5). At the
# end of a run two lines go to the log:
#
#   scroll_lab|<type>|1px|<w>x<h>|n=..|median=..|p95=..|max=..|over=..|target=..|max_at=..|late=..|late_p95=..|late_max=..
#   scroll_lab_work|<type>|1px|<w>x<h>|n=..|median=..|p95=..|max=..
#
# times in ms (one decimal). The intervals are between the starts of two
# frames, over = intervals longer than 1.5 x target, max_at = when the longest
# one ended (ms from the start of the run). late = how much later than asked
# a frame started (the interval less the work and the wait the previous frame
# asked for): what the machine added to the wait. work = the app's own part
# of a frame (from its start until present returned). The first WARMUP_MS
# are drawn but not counted. The lines are also appended to
# /tmp/scroll_lab.log (the browser build's log is out of reach). Enter or r
# runs the list again, Esc quits.
class ScrollLabApp < FmrbApp
  SRC = "/app/test/tile_ring_redraw.png"   # 4 tiles: grass, water, tree, sand
  DST = "/cache/app/scroll_lab/tiles.png"
  CONF = "/home/scroll_lab.conf"
  KEY = 0xE3
  TS = 16
  MAP_W = 128
  MAP_H = 32
  WARMUP_MS = 500
  PAUSE_MS = 2000
  MAX_SAMPLES = 4000
  HUD_W = 150
  HUD_H = 10
  RESULT_LOG = "/tmp/scroll_lab.log"

  def on_create
    Log.info("scroll_lab: window #{@window_width}x#{@window_height} area #{@user_area_width}x#{@user_area_height} fullscreen=#{fullscreen?}")
    clear_user_area(FmrbGfx::BLACK)
    @gfx.present
    @gfx.sync_file(SRC, dest: DST)
    @sheet = TileSheet.new(@gfx, DST, cols: 4, source: SRC, transparent_color: KEY)
    build_map
    @intervals = Array.new(MAX_SAMPLES, 0)
    @works = Array.new(MAX_SAMPLES, 0)
    @lates = Array.new(MAX_SAMPLES, 0)
    @at = Array.new(MAX_SAMPLES, 0)
    # The viewport is drawn where the core composes by itself (sig/fmrb_gfx.rbs).
    @viewport_ok = FmrbConst::HW_FAMILY == "modern" &&
                   (FmrbConst::BOARD != "linux" || FmrbConst::NATIVE)
    @runs = read_conf
    start_list
  end

  def on_event(ev)
    return unless ev[:type] == :key_down
    case ev[:scancode]
    when FmrbConst::KEY_ENTER, FmrbConst::KEY_KP_ENTER, FmrbConst::KEY_R
      start_list unless @running || @pause_until
    when FmrbConst::KEY_ESC
      stop
    end
  end

  def on_update
    if @pause_until
      return 50 if Machine.uptime_us < @pause_until
      @pause_until = nil
      start_run
    end
    return 500 unless @running
    t0 = Machine.uptime_us
    if @prev_us > 0
      if t0 - @run_us >= WARMUP_MS * 1000 && @n < MAX_SAMPLES
        @intervals[@n] = t0 - @prev_us
        @works[@n] = @last_work
        @lates[@n] = t0 - @asked_us
        @at[@n] = t0 - @run_us
        @n += 1
      end
    end
    @prev_us = t0
    draw_frame
    t1 = Machine.uptime_us
    @last_work = t1 - t0
    if t1 - @run_us >= @run_ms * 1000
      finish
      return 50
    end
    @x += 1
    wait = (t0 + @target * 1000 - t1 + 500) / 1000
    wait = 1 if wait < 1
    @asked_us = t1 + wait * 1000
    wait
  end

  private

  # Grass with patches of water and sand, so a one-pixel move is visible
  # everywhere. Tile 2 (a tree keyed on magenta) is left out: a full redraw
  # does not clear first, so every tile must be opaque.
  def build_map
    @map = Array.new(MAP_W * MAP_H, 0)
    r = 0
    while r < MAP_H
      c = 0
      while c < MAP_W
        v = (c * 7 + r * 13 + (c / 5) * (r / 3)) % 11
        @map[r * MAP_W + c] = v < 2 ? 1 : (v < 4 ? 3 : 0)
        c += 1
      end
      r += 1
    end
  end

  # [[type, target_ms, seconds], ...] from CONF, or the one default run.
  def read_conf
    runs = []
    if File.exist?(CONF)
      File.read(CONF).split("\n").each do |line|
        w = line.split("#")[0].to_s.split(" ")
        next if w.length < 3
        runs << [w[0], w[1].to_i, w[2].to_i]
      end
    end
    runs << ["full", 33, 30] if runs.empty?
    runs
  rescue => e
    Log.warn("scroll_lab: #{CONF}: #{e.message}")
    [["full", 33, 30]]
  end

  def start_list
    @run_i = 0
    start_run
  end

  def start_run
    run = @runs[@run_i]
    @type = run[0]
    @target = run[1]
    @run_ms = run[2] * 1000
    if @type == "ring" && !@viewport_ok
      Log.info("scroll_lab|ring|skipped|the viewport is not drawn here")
      next_run
      return
    end
    unless @type == "full" || @type == "edge" || @type == "ring"
      Log.warn("scroll_lab: unknown type #{@type}")
      next_run
      return
    end
    @x = 0
    @n = 0
    @prev_us = 0
    @last_work = 0
    @asked_us = 0
    setup_type
    @run_us = Machine.uptime_us
    @running = true
  end

  # After a run (or a skipped one): pause, then the next, or stop.
  def next_run
    @running = false
    @run_i += 1
    @pause_until = @run_i < @runs.length ? Machine.uptime_us + PAUSE_MS * 1000 : nil
  end

  def setup_type
    w = @user_area_width
    h = @user_area_height
    # Only this type's canvases are shown (they sit above the app's own).
    if @panels
      @panels[0].set_visible(@type == "edge")
      @panels[1].set_visible(@type == "edge")
    end
    @ring_gfx.set_visible(@type == "ring") if @ring_gfx
    if @type == "edge"
      # Each panel is at least a tile wider than the screen on both sides,
      # so the one being refilled is always off the screen.
      @pw = (w / TS + 2) * TS
      @panels ||= [create_canvas_gfx(width: @pw, height: h), create_canvas_gfx(width: @pw, height: h)]
      @psheets ||= [TileSheet.new(@panels[0], DST, cols: 4, source: SRC, transparent_color: KEY),
                    TileSheet.new(@panels[1], DST, cols: 4, source: SRC, transparent_color: KEY)]
      @filled = 0          # next tile column to stamp
      fill_columns((w + TS - 1) / TS)
    elsif @type == "ring"
      unless @ring
        @tmap = TileMap.from_bytes(packed_map)
        @rw = w / TS + 2
        @rh = h / TS + 2
        @ring_gfx = create_canvas_gfx(width: @rw * TS, height: @rh * TS)
        @rsheet = TileSheet.new(@ring_gfx, DST, cols: 4, source: SRC, transparent_color: KEY)
        @ring = TileRing.new(@tmap, @rsheet, tiles_w: @rw, tiles_h: @rh)
      end
      @ring.invalidate_all
    end
  end

  def draw_frame
    if @type == "full"
      draw_full
      hud
      @gfx.present
    elsif @type == "edge"
      draw_edge
    else
      draw_ring
    end
  end

  def draw_full
    w = @user_area_width
    h = @user_area_height
    off = @x % TS
    col0 = @x / TS
    cols = w / TS + 2
    rows = (h + TS - 1) / TS
    r = 0
    while r < rows
      base = (r % MAP_H) * MAP_W
      y = r * TS
      c = 0
      while c < cols
        @sheet.stamp(@map[base + (col0 + c) % MAP_W], dst_x: c * TS - off, dst_y: y)
        c += 1
      end
      r += 1
    end
  end

  # Stamp tile columns up to (not including) upto into their panels.
  def fill_columns(upto)
    rows = (@user_area_height + TS - 1) / TS
    while @filled < upto
      px = @filled * TS
      k = (px / @pw) % 2
      lx = px % @pw
      g = @psheets[k]
      r = 0
      while r < rows
        g.stamp(@map[(r % MAP_H) * MAP_W + @filled % MAP_W], dst_x: lx, dst_y: r * TS)
        r += 1
      end
      @filled += 1
    end
  end

  def draw_edge
    w = @user_area_width
    fill_columns((@x + w + TS - 1) / TS + 1)
    b = @x / @pw
    @panels[b % 2].present(b * @pw - @x, 0)
    @panels[(b + 1) % 2].present((b + 1) * @pw - @x, 0)
  end

  def draw_ring
    w = @user_area_width
    h = @user_area_height
    @ring_gfx.present(0, 0) if @ring.ensure_view(@x, 0, w, h)
    @ring_gfx.set_viewport(@x % (@rw * TS), 0, w, h)
    @gfx.present
  end

  # The map as a .map.bin (TileMap's packed form), for the ring.
  def packed_map
    path = "tiles.png"
    size = 20 + path.bytesize + MAP_W * MAP_H
    d = "\0" * size
    d.setbyte(0, 70) # "FMAP"
    d.setbyte(1, 77)
    d.setbyte(2, 65)
    d.setbyte(3, 80)
    d.setbyte(4, 1)
    d.setbyte(5, TS)
    d.setbyte(6, MAP_W)
    d.setbyte(8, MAP_H)
    d.setbyte(10, 1)
    d.setbyte(11, 4)
    d.setbyte(17, path.bytesize)
    off = 20
    i = 0
    while i < path.bytesize
      d.setbyte(off + i, path.getbyte(i))
      i += 1
    end
    off += path.bytesize
    i = 0
    while i < MAP_W * MAP_H
      d.setbyte(off + i, @map[i])
      i += 1
    end
    d
  end

  def hud
    @gfx.fill_rect(0, 0, HUD_W, HUD_H, FmrbGfx::BLACK)
    last = @n > 0 ? @intervals[@n - 1] : 0
    @gfx.draw_text(1, 1, "#{ms(last)}ms work #{ms(@last_work)} n=#{@n}", FmrbGfx::WHITE)
  end

  def finish
    w = @user_area_width
    h = @user_area_height
    iv = sorted(@intervals)
    wk = sorted(@works)
    lt = sorted(@lates)
    over = 0
    max = 0
    max_at = 0
    i = 0
    while i < @n
      v = @intervals[i]
      over += 1 if v * 2 > @target * 3000
      if v > max
        max = v
        max_at = @at[i]
      end
      i += 1
    end
    line = "scroll_lab|#{@type}|1px|#{w}x#{h}|n=#{@n}|median=#{ms(pick(iv, 50))}" \
           "|p95=#{ms(pick(iv, 95))}|max=#{ms(max)}|over=#{over}|target=#{@target}|max_at=#{max_at / 1000}" \
           "|late=#{ms(pick(lt, 50))}|late_p95=#{ms(pick(lt, 95))}|late_max=#{ms(pick(lt, 100))}"
    work = "scroll_lab_work|#{@type}|1px|#{w}x#{h}|n=#{@n}|median=#{ms(pick(wk, 50))}" \
           "|p95=#{ms(pick(wk, 95))}|max=#{ms(pick(wk, 100))}"
    Log.info(line)
    Log.info(work)
    keep(line, work)
    if @type == "full"
      @gfx.fill_rect(0, 0, w, 36, FmrbGfx::BLACK)
      @gfx.draw_text(1, 1, "#{@type} #{@target}ms n=#{@n} median=#{ms(pick(iv, 50))} p95=#{ms(pick(iv, 95))}", FmrbGfx::WHITE)
      @gfx.draw_text(1, 12, "max=#{ms(max)} at #{max_at / 1000}ms over=#{over}", FmrbGfx::WHITE)
      @gfx.draw_text(1, 23, "late p95=#{ms(pick(lt, 95))} work median=#{ms(pick(wk, 50))}", FmrbGfx::WHITE)
      @gfx.present
    end
    next_run
  end

  # The lines also go to RESULT_LOG, for where the log is out of reach (the
  # browser build: fmrb_web.rb cat /tmp/scroll_lab.log).
  def keep(line, work)
    f = File.open(RESULT_LOG, "a")
    f.write("#{line}\n#{work}\n")
    f.close
  rescue => e
    Log.warn("scroll_lab: could not write #{RESULT_LOG}: #{e.message}")
  end

  def sorted(a)
    s = Array.new(@n, 0)
    i = 0
    while i < @n
      s[i] = a[i]
      i += 1
    end
    s.sort
  end

  # The pct-th percentile (nearest rank) of a sorted array.
  def pick(s, pct)
    return 0 if s.length == 0
    k = (s.length * pct + 99) / 100 - 1
    k = 0 if k < 0
    s[k]
  end

  # Microseconds as milliseconds with one decimal (negative ones too).
  def ms(us)
    return "-#{ms(-us)}" if us < 0
    t = us / 100
    "#{t / 10}.#{t % 10}"
  end
end
