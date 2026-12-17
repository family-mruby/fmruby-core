# Scroll lab (doc/scroll_lab): measures how smoothly a scroll runs.
#
# S0's one case: a map of 16 px tiles moves left one pixel a frame for
# RUN_MS, and every frame redraws all of it with TileSheet#stamp (the call
# rd_engine's TileRing makes), then presents. The time between the starts of
# two frames is recorded; at the end one line goes to the log:
#
#   scroll_lab|tilemap|full|1px|<w>x<h>|n=..|median=..|p95=..|max=..|over=..|target=..|max_at=..
#
# times in ms (one decimal), over = intervals longer than 1.5 x target,
# max_at = when the longest one ended, in ms from the start of the run. A
# second line, scroll_lab_work|..., gives the app's own part of a frame
# (from its start until present returned). The first WARMUP_MS are drawn but
# not counted. Both lines are also appended to /tmp/scroll_lab.log. The
# current values show in the top-left corner; after the run
# the result stays on the screen. Enter or r runs it again, Esc quits.
class ScrollLabApp < FmrbApp
  SRC = "/app/test/tile_ring_redraw.png"   # 4 tiles: grass, water, tree, sand
  DST = "/cache/app/scroll_lab/tiles.png"
  KEY = 0xE3
  TS = 16
  MAP_W = 64
  MAP_H = 32
  TARGET_MS = 33
  RUN_MS = 10_000
  WARMUP_MS = 500
  MAX_SAMPLES = 3000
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
    start_run
  end

  def on_event(ev)
    return unless ev[:type] == :key_down
    case ev[:scancode]
    when FmrbConst::KEY_ENTER, FmrbConst::KEY_KP_ENTER, FmrbConst::KEY_R
      start_run unless @running
    when FmrbConst::KEY_ESC
      stop
    end
  end

  def on_update
    return 500 unless @running
    t0 = Machine.uptime_us
    if @prev_us > 0 && t0 - @run_us >= WARMUP_MS * 1000 && @n < MAX_SAMPLES
      @intervals[@n] = t0 - @prev_us
      @works[@n] = @last_work
      @at[@n] = t0 - @run_us if @n < @at.length
      @n += 1
    end
    @prev_us = t0
    draw_frame
    @gfx.present
    t1 = Machine.uptime_us
    @last_work = t1 - t0
    if t1 - @run_us >= RUN_MS * 1000
      finish
      return 500
    end
    @x += 1
    wait = TARGET_MS - (t1 - t0) / 1000
    wait < 1 ? 1 : wait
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

  def start_run
    @x = 0
    @n = 0
    @at = Array.new(MAX_SAMPLES, 0)
    @prev_us = 0
    @last_work = 0
    @run_us = Machine.uptime_us
    @running = true
  end

  def draw_frame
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
    hud
  end

  def hud
    @gfx.fill_rect(0, 0, HUD_W, HUD_H, FmrbGfx::BLACK)
    last = @n > 0 ? @intervals[@n - 1] : 0
    @gfx.draw_text(1, 1, "#{ms(last)}ms work #{ms(@last_work)} n=#{@n}", FmrbGfx::WHITE)
  end

  def finish
    @running = false
    w = @user_area_width
    h = @user_area_height
    iv = sorted(@intervals)
    wk = sorted(@works)
    over = 0
    max = 0
    max_at = 0
    i = 0
    while i < @n
      v = @intervals[i]
      over += 1 if v * 2 > TARGET_MS * 3000
      if v > max
        max = v
        max_at = @at[i]
      end
      i += 1
    end
    line = "scroll_lab|tilemap|full|1px|#{w}x#{h}|n=#{@n}|median=#{ms(pick(iv, 50))}" \
           "|p95=#{ms(pick(iv, 95))}|max=#{ms(max)}|over=#{over}|target=#{TARGET_MS}|max_at=#{max_at / 1000}"
    work = "scroll_lab_work|tilemap|full|1px|#{w}x#{h}|n=#{@n}|median=#{ms(pick(wk, 50))}" \
           "|p95=#{ms(pick(wk, 95))}|max=#{ms(pick(wk, 100))}"
    Log.info(line)
    Log.info(work)
    keep(line, work)
    @gfx.fill_rect(0, 0, w, 36, FmrbGfx::BLACK)
    @gfx.draw_text(1, 1, "n=#{@n} median=#{ms(pick(iv, 50))} p95=#{ms(pick(iv, 95))}", FmrbGfx::WHITE)
    @gfx.draw_text(1, 12, "max=#{ms(max)} at #{max_at / 1000}ms over=#{over}", FmrbGfx::WHITE)
    @gfx.draw_text(1, 23, "work median=#{ms(pick(wk, 50))} max=#{ms(pick(wk, 100))}", FmrbGfx::WHITE)
    @gfx.present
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

  # Microseconds as milliseconds with one decimal.
  def ms(us)
    t = us / 100
    "#{t / 10}.#{t % 10}"
  end
end
