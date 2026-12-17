#!/usr/bin/env ruby
# frozen_string_literal: true
#
# scroll_probe - count the frames the Linux simulation actually showed while
# a horizontal scroll ran (doc/scroll_lab).
#
# graphics-audio composes the screen into the shared memory
# /dev/shm/fmrb_display (components/fmrb_wire/include/shm_display.h) and flips
# write_index once per composed frame. This tool watches write_index (every
# millisecond), and for each frame compares four rows with the previous
# frame's to find how many pixels the picture moved left. scroll_lab moves its
# map one pixel per app frame, so on a smooth screen every shown frame moved
# 1 pixel; a frame that moved 0 is a still (the same picture shown twice) and
# one that moved 2 or more is a skip (an app frame never shown).
#
# Usage:
#   ruby tools/scroll_probe.rb [--duration 70] [--pair] [--raw FILE]
#
# Start it, then launch /app/test/scroll_lab.app.rb (sim_app). Runs are told
# apart by the app's pause between them (no motion for a second or more).
# One line per run:
#
#   scroll_probe|run=1|shown=..|still=..|skip=..|torn=..|dx=0:..,1:..,2:..
#     |shown_median=..|shown_p95=..|shown_max=..|spans=..|span_max_ms=..
#
# torn = frames where no shift matched every compared row exactly (part of the
# picture moved and part did not). spans = clusters of stills/skips (frames
# not moving 1 pixel, closer than 10 frames to each other), span_max_ms = the
# longest one. With --pair the app's own scroll_lab| lines that appeared in
# the core's log meanwhile are printed under the run they belong to (in
# order). --raw keeps the per-frame list (ms since the previous frame, dx,
# rows matched).
#
# The sampling loop runs in python3 inside the graphics-audio container (its
# image has no ruby, and on WSL2 the host may not see the container's
# /dev/shm), the way tools/fmrb_audio_probe.rb does.

require "optparse"
require "time"

module ScrollProbe
  SHM_PATH = "/dev/shm/fmrb_display"
  GA = "fmruby_graphics_audio"
  CORE = "fmruby_core"
  ROWS = [60, 100, 140, 180].freeze
  MAX_DX = 8
  PAUSE_MS = 1000     # no motion this long ends a run
  SPAN_GAP = 10       # frames of 1 px that separate two spans

  READER = <<~PYTHON
    import mmap, os, struct, sys, time
    dur = float(sys.argv[1]); path = sys.argv[2]
    ROWS = [#{ROWS.join(", ")}]; MAXDX = #{MAX_DX}; M = 20
    size = os.path.getsize(path)
    # From the end of the mapping: audio ring (2048 stereo int16) and its two
    # positions, then write_index / read_index, then the two frame buffers
    # (640x360 each), then frame_width[2] / frame_height[2].
    RING_OFF = size - 8 - 4096 * 2
    WIDX = RING_OFF - 8
    FB = WIDX - 2 * 640 * 360
    FW = FB - 8
    f = open(path, "rb"); mm = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)
    def widx(): return struct.unpack_from("<I", mm, WIDX)[0]
    def rows(buf):
        w = struct.unpack_from("<H", mm, FW + 2 * buf)[0]
        base = FB + buf * 640 * 360
        return w, [bytes(mm[base + y * w: base + (y + 1) * w]) for y in ROWS]
    frames = []
    last = widx(); end = time.monotonic() + dur
    while time.monotonic() < end:
        i = widx()
        if i != last:
            t = time.monotonic(); last = i
            w, r = rows(1 - i)
            frames.append((t, w, r))
        time.sleep(0.001)
    def shift(prev, cur, w):
        best = (0, -1, 0)
        for dx in range(0, MAXDX + 1):
            ok = 0
            for p, c in zip(prev, cur):
                if c[M:w - M - MAXDX] == p[M + dx:w - M - MAXDX + dx]: ok += 1
            if ok > best[1]: best = (dx, ok, 0)
        if best[1] == len(prev): return best
        # No shift matched every row: the one with the fewest differing pixels.
        best = None
        for dx in range(0, MAXDX + 1):
            bad = 0
            for p, c in zip(prev, cur):
                a = c[M:w - M - MAXDX]; b = p[M + dx:w - M - MAXDX + dx]
                bad += sum(1 for x, y in zip(a, b) if x != y)
            if best is None or bad < best[2]: best = (dx, -1, bad)
        return best
    for k in range(1, len(frames)):
        t0, w0, p = frames[k - 1]; t1, w1, c = frames[k]
        if w0 != w1:
            print("%.1f -1 0 0" % ((t1 - t0) * 1000)); continue
        dx, ok, bad = shift(p, c, w1)
        print("%.1f %d %d %d" % ((t1 - t0) * 1000, dx, ok, bad))
  PYTHON

  Frame = Struct.new(:iv, :dx, :ok, :bad)

  module_function

  def sample(duration)
    args = [duration.to_s, SHM_PATH]
    cmd = File.exist?(SHM_PATH) ? ["python3", "-", *args] : ["docker", "exec", "-i", GA, "python3", "-", *args]
    out = IO.popen(cmd, "r+") do |io|
      io.write(READER)
      io.close_write
      io.read
    end
    abort "scroll_probe: the reader failed (is the sim up?)" unless $?.success?
    out.lines.map do |l|
      a = l.split
      Frame.new(a[0].to_f, a[1].to_i, a[2].to_i, a[3].to_i)
    end
  end

  # Runs: stretches of moving frames, split where nothing moved for PAUSE_MS.
  def runs(frames)
    out = []
    cur = nil
    still_ms = 0.0
    pending = []
    frames.each do |f|
      if f.dx > 0
        if cur && still_ms < PAUSE_MS
          cur.concat(pending)
        elsif cur
          out << cur
          cur = nil
        end
        cur ||= []
        cur << f
        pending = []
        still_ms = 0.0
      elsif cur
        pending << f
        still_ms += f.iv
      end
    end
    out << cur if cur
    out
  end

  def pct(sorted, p)
    return 0.0 if sorted.empty?
    k = ((sorted.length * p + 99) / 100) - 1
    sorted[k.clamp(0, sorted.length - 1)]
  end

  def summarize(i, run)
    hist = Hash.new(0)
    run.each { |f| hist[f.dx] += 1 }
    still = hist[0]
    skip = run.count { |f| f.dx >= 2 }
    torn = run.count { |f| f.ok < 0 }
    iv = run.map(&:iv).sort
    # Spans of frames that did not move exactly one pixel.
    spans = []
    last_bad = nil
    run.each_with_index do |f, k|
      next if f.dx == 1 && f.ok >= 0
      if last_bad && k - last_bad <= SPAN_GAP
        spans[-1][1] = k
      else
        spans << [k, k]
      end
      last_bad = k
    end
    span_ms = spans.map { |a, b| run[a..b].sum(&:iv) }
    dx = hist.keys.sort.map { |k| "#{k}:#{hist[k]}" }.join(",")
    format("scroll_probe|run=%d|shown=%d|still=%d|skip=%d|torn=%d|dx=%s|shown_median=%.1f|shown_p95=%.1f|" \
           "shown_max=%.1f|spans=%d|span_max_ms=%d",
           i, run.length, still, skip, torn, dx, pct(iv, 50), pct(iv, 95), iv.last || 0,
           spans.length, (span_ms.max || 0).round)
  end

  def app_lines(since)
    out = IO.popen(["docker", "logs", "--since", since, CORE], err: [:child, :out], &:read)
    out.lines.map { |l| l[/scroll_lab(_work)?\|.*/] }.compact.map(&:strip)
  end

  def run(argv)
    duration = 70.0
    pair = false
    raw = nil
    OptionParser.new do |o|
      o.banner = "Usage: scroll_probe.rb [--duration S] [--pair] [--raw FILE]"
      o.on("--duration S", Float, "how long to watch (default 70)") { |v| duration = v }
      o.on("--pair", "print the app's scroll_lab lines under each run") { pair = true }
      o.on("--raw FILE", "keep the per-frame list") { |v| raw = v }
    end.parse!(argv)
    since = Time.now.utc.iso8601
    frames = sample(duration)
    File.write(raw, frames.map { |f| "#{f.iv} #{f.dx} #{f.ok} #{f.bad}\n" }.join) if raw
    rs = runs(frames)
    puts "scroll_probe: #{frames.length} frames in #{duration}s, #{rs.length} runs"
    lines = pair ? app_lines(since).reject { |l| l.include?("skipped") } : []
    rs.each_with_index do |r, i|
      puts summarize(i + 1, r)
      next unless pair
      app = lines.shift
      work = lines.first&.start_with?("scroll_lab_work") ? lines.shift : nil
      puts "  #{app}" if app
      puts "  #{work}" if work
    end
    lines.each { |l| puts "  (unpaired) #{l}" }
  end
end

ScrollProbe.run(ARGV) if $PROGRAM_NAME == __FILE__
