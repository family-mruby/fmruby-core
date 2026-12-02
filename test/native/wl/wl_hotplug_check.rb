#!/usr/bin/env ruby
# frozen_string_literal: true
#
# wl_hotplug_check.rb - an HDMI monitor unplugged and plugged back while the
# compositor runs (doc/linux_native/, the HDMI item), in the Ubuntu 26.04
# image with the program built by rake native:wl, headless, --machine
# linux_pc_wl, no autostart.
#
#   ruby test/native/wl/wl_hotplug_check.rb [--engine standard|mruby]
#                                           [--renderer pixman|auto] [--keep]
#
# Two headless outputs at the start (WLR_HEADLESS_OUTPUTS=2), 1280x720
# each; display.output = HEADLESS-2 (the monitor), display.rotate = 90 (the
# PC's panel, HEADLESS-1, mounted sideways). The control socket's "comp
# output add NAME WxH" and "comp output remove NAME" stand for plugging and
# unplugging (wlr_headless_add_output, wlr_output_destroy).
#
#   1. the start: HEADLESS-2 the main output (unturned, 1280x720, the
#      screen 640x360 at 2x), HEADLESS-1 mirrors it (turned: 720x1280)
#   2. HEADLESS-2 unplugged: the session goes on, HEADLESS-1 the main output
#      (720x1280, the same 640x360 screen at 1x, black around), the picture
#      still drawn on it (grim -o HEADLESS-1), the log's one line
#   3. HEADLESS-2 plugged back: the main output again (1280x720, 2x),
#      HEADLESS-1 mirrors it again, both drawn, the log's one line
#   4. another output plugged in (HEADLESS-9): not used, said on one line
#   5. the mirror unplugged, then the main one: no output left, the session
#      ends (exit 0)
#
# Shots, logs and a summary go to tmp/wl_check/hotplug-<engine>-<renderer>/.

require "digest"
require "fileutils"
require "json"
require "open3"
require "optparse"
require "socket"
require_relative "../../../tools/regress/screens/image"

CORE = File.expand_path("../../..", __dir__)
# the root tools: family-mruby, or FMRB_ROOT= from a worktree (tools/regress/tree.rb)
require_relative "../../../tools/regress/tree"
Regress::Tree.need_root!
TOOLS = Regress::Tree::TOOLS
# The all-mruby configuration's checks publish theirs 100 above, so that
# rake regress:wl can run the two configurations side by side.
DEBUG_PORT = Regress::Tree.free_port(15_566 + (ARGV.each_cons(2).include?(["--engine", "mruby"]) ? 100 : 0),
                                     :wl_hotplug_check_debug)

opts = { engine: "standard", renderer: "pixman", keep: false }
OptionParser.new do |o|
  o.on("--engine E") { |v| opts[:engine] = v }
  o.on("--renderer R") { |v| opts[:renderer] = v }
  o.on("--keep") { opts[:keep] = true }
end.parse!
abort "--engine standard|mruby" unless %w[standard mruby].include?(opts[:engine])
ENGINE = opts[:engine]
BIN = "native/build-wl/#{ENGINE == 'mruby' ? 'cmake-mruby' : 'cmake'}/fmruby-native"

def image_name
  file = File.join(CORE, "native/docker/Dockerfile.ubuntu")
  from = File.read(file)[/^FROM\s+ubuntu:(\S+)/, 1]
  "fmrb-native-build:#{from}-#{Digest::SHA256.file(file).hexdigest[0, 8]}"
end

IMAGE = image_name
abort "#{BIN} not found; rake native:wl" unless File.exist?(File.join(CORE, BIN))
abort "image #{IMAGE} not found; rake native:wl builds it" unless system("docker image inspect #{IMAGE} > /dev/null 2>&1")

def now = Process.clock_gettime(Process::CLOCK_MONOTONIC)

def sh!(*cmd, ok: true)
  out, st = Open3.capture2e(*cmd)
  raise "#{cmd.join(' ')}:\n#{out.lines.last(15).join}" if ok && !st.success?
  [out, st]
end

class HotplugRun
  attr_reader :results

  def initialize(renderer, keep)
    @renderer = renderer
    @keep = keep
    @name = "fmrb-wl-hotplug-#{ENGINE}-#{renderer}"
    @run = "/tmp/fmrb-wl-hotplug-#{ENGINE}-#{renderer}-#{Process.uid}"
    @out = File.join(CORE, "tmp/wl_check", "hotplug-#{ENGINE}-#{renderer}")
    @results = []
  end

  def result(name, pass, detail)
    @results << { name: "hotplug #{ENGINE}/#{@renderer} #{name}", pass: pass, detail: detail }
    puts "#{pass ? 'ok  ' : 'FAIL'} hotplug #{ENGINE}/#{@renderer} #{name}: #{detail}"
  end

  def start
    sh!("docker", "rm", "-f", @name, ok: false)
    FileUtils.rm_rf(@run)
    FileUtils.mkdir_p(@run)
    a = ["docker", "run", "--rm", "--init", "--name", @name, "-d", "-p", "127.0.0.1:#{DEBUG_PORT}:5565",
         "-u", "#{Process.uid}:#{Process.gid}", "-v", "#{CORE}:/src", "-w", "/src", "-v", "#{@run}:/run/fmrb",
         "-e", "XDG_RUNTIME_DIR=/run/fmrb/xdg", "-e", "HOME=/tmp/home", "-e", "LANG=C.UTF-8",
         "-e", "XDG_DATA_HOME=/run/fmrb/data", "-e", "FMRB_NATIVE_RUN_DIR=/run/fmrb",
         "-e", "WLR_BACKENDS=headless", "-e", "WLR_HEADLESS_OUTPUTS=2", "-e", "SDL_AUDIODRIVER=dummy"]
    a += ["-e", "WLR_RENDERER=#{@renderer}"] if @renderer != "auto"
    prog = "#{BIN} --machine linux_pc_wl --set display.output=HEADLESS-2 --set display.rotate=90"
    inner = "mkdir -p -m 700 /run/fmrb/xdg /tmp/home && #{prog} > /run/fmrb/core.log 2>&1; " \
            "echo \"exit=$?\" >> /run/fmrb/core.log"
    sh!(*a, IMAGE, "bash", "-c", inner)
  end

  def ctl(request, timeout: 30)
    sock = UNIXSocket.new(File.join(@run, "ctl"))
    sock.write("#{request}\n")
    data = +""
    deadline = now + timeout
    loop do
      raise "control socket: no answer to #{request.inspect} in #{timeout}s" if now > deadline
      next unless IO.select([sock], nil, nil, 0.5)
      chunk = sock.read_nonblock(65_536, exception: false)
      break if chunk.nil?
      next if chunk == :wait_readable
      data << chunk
    end
    sock.close
    data
  end

  def comp(*words)
    r = ctl("comp #{words.join(' ')}")
    raise "comp #{words.join(' ')}: #{r}" unless r.start_with?("OK")
    r
  end

  def kv(reply) = reply.split.drop(1).to_h { |x| x.split("=", 2) }
  def info = kv(comp("info"))
  def outputs = kv(comp("outputs"))
  def stats = kv(comp("stats"))

  def wait_for(what, timeout)
    deadline = now + timeout
    loop do
      v = yield
      return v if v
      raise "#{what}: not within #{timeout}s" if now > deadline
      sleep 0.3
    end
  end

  def log_text = File.exist?(File.join(@run, "core.log")) ? File.read(File.join(@run, "core.log")).scrub : ""

  # One output as it is shown (wlr-screencopy), and how much of it is
  # black, how many colours.
  def grim(output, label)
    sh!("docker", "exec", "-e", "XDG_RUNTIME_DIR=/run/fmrb/xdg", "-e", "WAYLAND_DISPLAY=#{@socket}", @name,
        "grim", "-o", output, "/run/fmrb/#{label}.png")
    path = File.join(@out, "#{label}.png")
    FileUtils.cp(File.join(@run, "#{label}.png"), path)
    img = Regress::Screens::Image.load(path)
    colours, black = img.colour_stats
    { w: img.w, h: img.h, colours: colours, black: black }
  end

  def drawn?(g, max_black) = g[:colours] >= 3 && g[:black] <= max_black

  def desc(g) = "#{g[:w]}x#{g[:h]}, #{g[:colours]} colours, #{(g[:black] * 100).round}% black"

  # The picture keeps coming: more commits a moment later.
  def commits_go_on?
    c0 = stats["commits"].to_i
    sleep 1.5
    stats["commits"].to_i > c0
  end

  def go
    FileUtils.rm_rf(@out)
    FileUtils.mkdir_p(@out)
    start
    wait_for("Boot complete", 120) { log_text.include?("Boot complete") || log_text.include?("refused") }
    raise "refused: #{log_text[/native: refused.*/]}" if log_text.include?("native: refused")
    sleep 1.5
    @socket = info["socket"]

    # 1. the start
    o = outputs
    inf = info
    m = grim("HEADLESS-2", "1_start_main")
    r = grim("HEADLESS-1", "1_start_mirror")
    result("the start", o["main"] == "HEADLESS-2:1280x720" && o["mirror"] == "HEADLESS-1:720x1280" &&
                        inf["out"] == "1280x720" && inf["frame"] == "640x360" && inf["scale"] == "2" &&
                        drawn?(m, 0.2) && drawn?(r, 0.9),
           "main #{o['main']}, mirror #{o['mirror']}, out #{inf['out']} frame #{inf['frame']} at #{inf['scale']}x; " \
           "HEADLESS-2 #{desc(m)}, HEADLESS-1 #{desc(r)}")

    # 2. the monitor unplugged
    comp("output", "remove", "HEADLESS-2")
    o = wait_for("HEADLESS-1 the main output", 10) { (x = outputs)["main"] == "HEADLESS-1:720x1280" && x }
    inf = info
    sleep 1.0
    p = grim("HEADLESS-1", "2_unplugged_panel")
    line = log_text[/native: compositor: output HEADLESS-2 gone: .*/].to_s
    going = commits_go_on?
    result("unplugged", o["mirror"] == "-" && inf["out"] == "720x1280" && inf["frame"] == "640x360" &&
                        inf["scale"] == "1" && drawn?(p, 0.85) && going && !log_text.include?("exit=") &&
                        line.include?("HEADLESS-1 is the main output now"),
           "main #{o['main']}, mirror #{o['mirror']}, out #{inf['out']} frame #{inf['frame']} at #{inf['scale']}x; " \
           "HEADLESS-1 #{desc(p)}; frames go on #{going}; log: #{line.strip}")

    # 3. plugged back
    comp("output", "add", "HEADLESS-2", "1280x720")
    o = wait_for("HEADLESS-2 the main output again", 10) { (x = outputs)["main"] == "HEADLESS-2:1280x720" && x }
    inf = info
    sleep 1.0
    m = grim("HEADLESS-2", "3_back_main")
    r = grim("HEADLESS-1", "3_back_mirror")
    line = log_text[/native: compositor: output HEADLESS-2 back: .*/].to_s
    going = commits_go_on?
    result("plugged back", o["mirror"] == "HEADLESS-1:720x1280" && inf["out"] == "1280x720" &&
                           inf["scale"] == "2" && drawn?(m, 0.2) && drawn?(r, 0.9) && going &&
                           line.include?("HEADLESS-1 mirrors it"),
           "main #{o['main']}, mirror #{o['mirror']}, out #{inf['out']} at #{inf['scale']}x; " \
           "HEADLESS-2 #{desc(m)}, HEADLESS-1 #{desc(r)}; frames go on #{going}; log: #{line.strip}")

    # 4. another output
    comp("output", "add", "HEADLESS-9", "800x600")
    sleep 0.5
    o = outputs
    line = log_text[/native: compositor: output HEADLESS-9 not used.*/].to_s
    result("another output", o["main"] == "HEADLESS-2:1280x720" && o["mirror"] == "HEADLESS-1:720x1280" &&
                             !line.empty?, "main #{o['main']}, mirror #{o['mirror']}; log: #{line.strip}")

    # 5. nothing left
    comp("output", "remove", "HEADLESS-1")
    sleep 0.5
    o = outputs
    comp("output", "remove", "HEADLESS-2")
    ended = begin
      wait_for("the session's end", 30) { log_text.include?("exit=") }
    rescue StandardError
      false
    end
    result("nothing left", o["main"] == "HEADLESS-2:1280x720" && o["mirror"] == "-" && ended &&
                           log_text.include?("exit=0") && log_text.include?("output HEADLESS-2 gone and no other"),
           "after the mirror went: main #{o['main']}, mirror #{o['mirror']}; then #{log_text[/exit=\d+/]}")
  rescue StandardError => e
    result("run", false, e.message.lines.first(3).join.strip)
  ensure
    FileUtils.cp(File.join(@run, "core.log"), File.join(@out, "core.log")) if File.exist?(File.join(@run, "core.log"))
    sh!("docker", "rm", "-f", @name, ok: false) unless @keep
    FileUtils.rm_rf(@run) unless @keep
  end
end

run = HotplugRun.new(opts[:renderer], opts[:keep])
run.go
all = run.results
FileUtils.mkdir_p(File.join(CORE, "tmp/wl_check"))
File.write(File.join(CORE, "tmp/wl_check", "summary-hotplug-#{ENGINE}-#{opts[:renderer]}.json"),
           JSON.pretty_generate(all))
passed = all.count { |r| r[:pass] }
puts "wl_hotplug_check #{ENGINE} #{opts[:renderer]}: #{passed}/#{all.size} passed (tmp/wl_check/)"
exit(passed == all.size && !all.empty? ? 0 : 1)
