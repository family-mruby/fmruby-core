#!/usr/bin/env ruby
# frozen_string_literal: true
#
# underrun.rb - counts the panel's scan-out underruns on a connected Modern
# board while the line probe draws (rake regress:underrun BOARD=naryav4,
# doc/regression/usage.md chapter 8, doc/line_batch_3d/report/d1.md).
#
# When the PSRAM is too busy for the panel's scan-out DMA, esp_lcd logs
# "can't fetch data from external memory fast enough, underrun happens" and
# the screen shows it (on the P4-Nano the HDMI bridge paints the rest of the
# frame blue). How busy it gets depends on the board (panel, bridge, PSRAM,
# clocks) and on what the display does with its engines, so a change to the
# display's DMA work is checked with this on each board it touches.
#
# Opt-in like regress:boot: only a connected board that may be used. It does
# not flash: it runs on the firmware the board has. What it needs:
#   - the development remote control (the default build): apps are put,
#     launched and listed over HTTP. BOARD_IP= gives the address, else it is
#     taken from the log ("Connected, ip=")
#   - the board's log: a board kept on the USB host PC in local mode (no port
#     here with its VID:PID, USB_HOST set; BUSID= names one) is followed over
#     ssh (board_link.rb); otherwise the fmrb MCP server's serial capture
#     (serial_start) is read from its file (~/.fmrb_mcp/current.log,
#     BOARD_LOG= another). The port is never opened here
#
# One run: IDLE seconds of the desktop (default 60), then the probe
# (flash/app/test/line_batch_probe.app.rb) RUNS times (default 2) at the
# board's plain fullscreen size and RUNS times as a fullscreen_hires app (a
# copy with that line). Each underrun is put on the probe scene it came in
# (a scene logs its line as it ends), the rest on "outside" (idle, the app
# opening and closing). The probe draws a label with TAG= (any short text:
# the build under test) so whoever watches the screen can say what was on
# it. The files it puts in /app/test are deleted again.
#
# Writes tmp/regress/underrun/<board>.json and .log. Exit status 1 when the
# count is above MAX= (default 0: the boards had none before doc/line_batch_3d
# D1, and the panel shows each one).
require "fileutils"
require "json"
require "net/http"
require "optparse"
require "uri"
require_relative "targets"
require_relative "board_link"

module Regress
  module Underrun
    CORE = File.expand_path("../..", __dir__)
    OUT = File.join(CORE, "tmp", "regress", "underrun")
    PROBE = File.join(CORE, "flash", "app", "test", "line_batch_probe")
    DEV_DIR = "/app/test"
    TAG_FILE = "#{DEV_DIR}/line_batch_probe.tag"
    MCP_LOG = File.expand_path(File.join(ENV["FMRB_MCP_STATE_DIR"] || "~/.fmrb_mcp", "current.log"))
    UNDERRUN = "underrun happens"
    PROBE_TIMEOUT = 120

    class Failure < RuntimeError; end

    module_function

    def now = Process.clock_gettime(Process::CLOCK_MONOTONIC)

    def main(argv)
      opts = { board: ENV["BOARD"], runs: (ENV["RUNS"] || 2).to_i, idle: (ENV["IDLE"] || 60).to_i,
               tag: ENV["TAG"].to_s, max: (ENV["MAX"] || 0).to_i }
      OptionParser.new do |o|
        o.on("--board NAME") { |v| opts[:board] = v }
        o.on("--runs N", Integer) { |v| opts[:runs] = v }
        o.on("--idle SECS", Integer) { |v| opts[:idle] = v }
        o.on("--tag TEXT") { |v| opts[:tag] = v }
        o.on("--max N", Integer) { |v| opts[:max] = v }
      end.parse!(argv)
      run(opts)
    rescue Failure => e
      warn "regress:underrun: #{e.message}"
      1
    end

    def run(opts)
      @board = TARGETS.find { |t| t.firmware && t.family == "modern" && t.name.casecmp?(opts[:board].to_s) } or
        raise Failure, "say which Modern board: BOARD=<name> (#{TARGETS.select { |t| t.firmware && t.family == 'modern' }.map(&:name).join(', ')})"
      FileUtils.mkdir_p(OUT)
      log_start
      begin
        @ip = ENV["BOARD_IP"].to_s.empty? ? ip_from_log : ENV["BOARD_IP"]
        raise Failure, "no 'Connected, ip=' in the board's log; give BOARD_IP=" unless @ip
        settle
        put = put_files(opts[:tag])
        begin
          result = measure(opts)
        ensure
          put.each { |p| http(:delete, "/fs/del", { path: p }) rescue nil } # rubocop:disable Style/RescueModifier
        end
      ensure
        log_stop
      end
      File.write(File.join(OUT, "#{@board.name}.json"), JSON.pretty_generate(result))
      show(result)
      total = result["total"]
      if total > opts[:max]
        puts "regress:underrun: #{@board.name}: #{total} underrun(s), more than #{opts[:max]}"
        1
      else
        puts "regress:underrun: #{@board.name}: ok (#{total} underrun(s), at most #{opts[:max]})"
        0
      end
    end

    # ---- the board's log ----

    def log_start
      @busid = (BoardLink.locate(@board, required: false)&.busid if ENV["BOARD_LOG"].to_s.empty? && @board.serial)
      @log = if !ENV["BOARD_LOG"].to_s.empty? then ENV["BOARD_LOG"]
             elsif @busid then File.join(OUT, "#{@board.name}.live.log")
             else MCP_LOG
             end
      if @busid && ENV["BOARD_LOG"].to_s.empty?
        @follow = BoardLink::Follow.new(@busid, @log, [File.join(OUT, "follow.err"), "w"])
        at_exit { log_stop }
      elsif !File.exist?(@log)
        raise Failure, "no serial capture log (#{@log}); start one (serial_start) or give BOARD_LOG="
      end
    end

    def log_stop
      @follow&.stop
      @follow = nil
    end

    def lines
      File.binread(@log).force_encoding("UTF-8").scrub.lines(chomp: true).map { |l| l.delete("\r") }
    end

    def ip_from_log
      if @busid
        l = BoardLink.host_last_line(@busid, 'Connected, ip=\d+\.\d+\.\d+\.\d+')
        return l[/Connected, ip=(\d+\.\d+\.\d+\.\d+)/, 1] if l
      end
      lines.reverse_each { |l| return Regexp.last_match(1) if l =~ /Connected, ip=(\d+\.\d+\.\d+\.\d+)/ }
      nil
    end

    # ---- the board's remote control ----

    def http(method, path, query = {}, body: nil, timeout: 15)
      uri = URI("http://#{@ip}#{path}")
      uri.query = URI.encode_www_form(query) unless query.empty?
      req = { get: Net::HTTP::Get, post: Net::HTTP::Post, put: Net::HTTP::Put, delete: Net::HTTP::Delete }.fetch(method).new(uri)
      req.body = body if body
      res = Net::HTTP.start(uri.host, uri.port, open_timeout: 5, read_timeout: timeout) { |h| h.request(req) }
      raise Failure, "#{path} answered #{res.code} #{res.body.to_s[0, 120]}" unless res.code.to_i == 200
      res.body.to_s
    rescue Failure
      raise
    rescue StandardError => e
      raise Failure, "#{path} did not answer (#{e.class.name.split('::').last}); is the board up on #{@ip}?"
    end

    # Opening the capture (a run that started it) may reset the board (a
    # CDC-ACM bridge raises DTR and RTS): wait until it answers again.
    def settle
      t0 = now
      until answers?
        raise Failure, "the board does not answer on #{@ip}" if now - t0 > 90
        sleep 1
        ip = ENV["BOARD_IP"].to_s.empty? ? ip_from_log : nil
        @ip = ip if ip
      end
    end

    def answers?
      http(:get, "/app/list", timeout: 3)
      true
    rescue Failure
      false
    end

    # The probe, its fullscreen_hires copy and the tag; returns the paths it
    # put (deleted after the run).
    def put_files(tag)
      rb = File.binread("#{PROBE}.app.rb")
      toml = File.read("#{PROBE}.app.toml")
      hr = toml.sub(/^app_handle_name = "line_batch_probe"/, 'app_handle_name = "line_batch_probe_hr"')
               .sub(/^(default_window_mode.*)$/) { "#{Regexp.last_match(1)}\nfullscreen_hires = true" }
      files = {
        "#{DEV_DIR}/line_batch_probe.app.rb" => rb, "#{DEV_DIR}/line_batch_probe.app.toml" => toml,
        "#{DEV_DIR}/line_batch_probe_hr.app.rb" => rb, "#{DEV_DIR}/line_batch_probe_hr.app.toml" => hr,
        TAG_FILE => "#{tag}\n"
      }
      http(:post, "/fs/mkdir", { path: DEV_DIR }) rescue nil # rubocop:disable Style/RescueModifier
      files.each { |p, data| http(:put, "/fs/put", { path: p }, body: data) }
      files.keys
    end

    # ---- the run ----

    def measure(opts)
      mark0 = lines.size
      sleep opts[:idle]
      runs = []
      %w[line_batch_probe line_batch_probe_hr].each do |name|
        opts[:runs].times do
          from = lines.size
          t0 = now
          http(:post, "/app/launch", { path: "#{DEV_DIR}/#{name}.app.rb" })
          loop do
            break if lines[from..].to_a.any? { |l| l.include?("lb3d: done") }
            raise Failure, "#{name} did not end within #{PROBE_TIMEOUT}s" if now - t0 > PROBE_TIMEOUT
            sleep 1
          end
          sleep 3 # the app closing
          runs << { "app" => name, "secs" => (now - t0).round(1) }
        end
      end
      text = lines[mark0..].to_a
      File.write(File.join(OUT, "#{@board.name}.log"), text.join("\n") + "\n")
      per_scene(text, runs, opts)
    end

    # Every underrun goes to the scene whose result line comes next, or to
    # "outside" when no probe scene is open.
    def per_scene(text, runs, opts)
      scenes = Hash.new { |h, k| h[k] = { "underruns" => 0, "runs" => 0 } }
      outside = 0
      pending = 0
      size = nil
      text.each do |l|
        pending += l.scan(UNDERRUN).size
        if (m = l[/lb3d: start (\d+x\d+)/, 1])
          outside += pending
          pending = 0
          size = m
        elsif size && (m = l[/lb3d: (lines n=\d+|mixed n=\d+|ruby n=\d+|wait w=\d+ busy=\d+|done)/, 1])
          s = scenes["#{size} #{m}"]
          s["underruns"] += pending
          s["runs"] += 1
          pending = 0
          size = nil if m == "done"
        end
      end
      outside += pending
      { "board" => @board.name, "tag" => opts[:tag], "idle_secs" => opts[:idle], "runs" => runs,
        "scenes" => scenes, "outside" => outside, "total" => outside + scenes.values.sum { |s| s["underruns"] } }
    end

    def show(r)
      puts "#{r['board']} #{r['tag']}: underruns per probe scene (#{r['runs'].size} runs, idle #{r['idle_secs']} s)"
      r["scenes"].sort.each do |k, s|
        next if s["underruns"].zero? && k !~ /lines|mixed/
        printf("  %-28s %4d  (%d runs)\n", k, s["underruns"], s["runs"])
      end
      printf("  %-28s %4d\n", "outside (idle, open/close)", r["outside"])
    end
  end
end

exit Regress::Underrun.main(ARGV) if $PROGRAM_NAME == __FILE__
