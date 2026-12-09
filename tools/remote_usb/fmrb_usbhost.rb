#!/usr/bin/env ruby
# frozen_string_literal: true

# The USB host PC's half of tools/fmrb_remote_usb.rb: runs ON the USB host PC
# (copied there by that tool into ~/.cache/fmrb-usbhost/bin, run over ssh), so
# that flashing and the serial log of a board work on the host's own USB --
# through usbip the CH340 is slow and corrupts long transfers.
#
# Each board is in one of two modes, chosen per board by its bus id:
#   lent   bound to usbip-host, borrowed by the development PC (as before)
#   local  a /dev/ttyUSB* / ttyACM* of the host; flash and capture run here
# The local ones are listed in ~/.config/fmrb-usbhost/local ("busid chip" per
# line); the udev rule of setup_host.sh does not lend those when they come back.
#
#   fmrb_usbhost.rb list                         JSON: the boards, their mode, tty, chip, capture
#   fmrb_usbhost.rb local BUSID [--no-probe]     keep the board here (unbind from usbip-host)
#   fmrb_usbhost.rb lend BUSID                   lend it again (bind to usbip-host)
#   fmrb_usbhost.rb ensure-local BUSID           after a power cycle: unbind again if udev lent it
#   fmrb_usbhost.rb flash BUSID DIR [--app-only] [--baud B]
#   fmrb_usbhost.rb capture-start BUSID [--reset] [--baud B]
#   fmrb_usbhost.rb capture-stop BUSID
#   fmrb_usbhost.rb capture-status BUSID         JSON
#   fmrb_usbhost.rb log BUSID [--tail N]
#   fmrb_usbhost.rb run BUSID [--cwd DIR] -- CMD...   {port} {python} {esptool} in CMD are replaced
#   fmrb_usbhost.rb stream BUSID [--reset] [--baud B] [--secs N]   a capture of its own to stdout
#   fmrb_usbhost.rb follow BUSID                 the standing capture's log to stdout as it grows
#   fmrb_usbhost.rb last-line BUSID PATTERN      the last line of the logs matching PATTERN
#
# DIR of flash holds flasher_args.json and the files it names (a copy of an
# ESP-IDF build/). The board's capture is stopped for flash and run and
# started again afterwards without a reset. Ruby stdlib only; esptool and
# pyserial come from the venv ~/.cache/fmrb-usbhost/venv.

require "json"
require "fileutils"
require "time"

module FmrbUsbHost
  BASE = File.join(Dir.home, ".cache", "fmrb-usbhost")
  VENV_PY = File.join(BASE, "venv", "bin", "python")
  CAPTURE_PY = File.join(BASE, "bin", "fmrb_serial_capture.py")
  STATE = File.join(Dir.home, ".config", "fmrb-usbhost", "local")
  BOARD_VIDPIDS = %w[1a86:55d3 1a86:7523 303a:1001].freeze
  SYS = "/sys/bus/usb/devices"
  BAUDS = [921_600, 460_800, 115_200].freeze
  CAPTURE_SECS = 86_400
  ARCHIVE_MAX = 64 * 1024 * 1024

  class Error < StandardError; end

  module_function

  # --- boards ----------------------------------------------------------------

  def read(path)
    File.read(path).strip
  rescue SystemCallError
    nil
  end

  def local_table
    return {} unless File.exist?(STATE)
    File.readlines(STATE).each_with_object({}) do |l, h|
      busid, chip = l.split
      h[busid] = chip unless busid.nil? || busid.start_with?("#")
    end
  end

  def save_local_table(table)
    FileUtils.mkdir_p(File.dirname(STATE))
    File.write(STATE, table.map { |b, c| "#{b} #{c}".strip + "\n" }.join)
  end

  def tty_of(busid)
    d = File.join(SYS, busid)
    (Dir.glob("#{d}/#{busid}:*/ttyUSB*") + Dir.glob("#{d}/#{busid}:*/tty/tty*"))
      .map { |p| "/dev/#{File.basename(p)}" }.min
  end

  def boards
    table = local_table
    Dir.children(SYS).sort.filter_map do |busid|
      next if busid.include?(":") || busid.start_with?("usb")
      d = File.join(SYS, busid)
      vidpid = "#{read("#{d}/idVendor")}:#{read("#{d}/idProduct")}".downcase
      next unless BOARD_VIDPIDS.include?(vidpid)
      driver = File.basename(File.readlink("#{d}/driver")) rescue nil
      lent = driver == "usbip-host"
      { "busid" => busid, "vidpid" => vidpid, "product" => read("#{d}/product"),
        "mode" => lent ? "lent" : "local", "kept_local" => table.key?(busid),
        "attached_remotely" => lent && read("#{d}/usbip_status") == "2",
        "tty" => lent ? nil : tty_of(busid), "chip" => table[busid],
        "capture" => capture_pid(busid) ? true : false }
    end
  end

  def board!(busid)
    boards.find { |b| b["busid"] == busid } or
      raise Error, "no board #{busid} on this PC (unplugged or powered off? uhubctl / usbip list -l)"
  end

  def tty!(busid)
    b = board!(busid)
    raise Error, "#{busid} is lent over usbip, not local: fmrb_remote_usb.rb local #{busid}" if b["mode"] == "lent"
    b["tty"] or raise Error, "#{busid} has no serial device yet"
  end

  def usbip(*args)
    out = `sudo -n usbip #{args.join(' ')} 2>&1`
    [out, $?.success?]
  end

  def unbind(busid)
    b = board!(busid)
    return false unless b["mode"] == "lent"
    if b["attached_remotely"]
      raise Error, "#{busid} is attached to another PC over usbip; detach it there first"
    end
    out, ok = usbip("unbind", "-b", busid)
    raise Error, "usbip unbind #{busid} failed (sudo -n usbip must be allowed: setup_host.sh):\n#{out.strip}" unless ok
    true
  end

  def wait_tty(busid, timeout = 15)
    deadline = Time.now + timeout
    loop do
      t = (tty_of(busid) if File.exist?(File.join(SYS, busid)))
      return t if t && File.exist?(t)
      raise Error, "#{busid}: no serial device within #{timeout} s" if Time.now > deadline
      sleep 0.3
    end
  end

  def chip_key(name)
    case name
    when /ESP32-S3/i then "esp32s3"
    when /ESP32-P4/i then "esp32p4"
    when /ESP32-(S2|C\d+|H\d+)/i then "esp32#{Regexp.last_match(1).downcase}"
    else "esp32"
    end
  end

  def chip_in(output)
    m = output.match(/Chip (?:is|type:)\s+(ESP32[-\w]*)/) and chip_key(m[1])
  end

  def probe_chip(busid)
    tty = tty!(busid)
    out = `#{VENV_PY} -m esptool -p #{tty} chip_id 2>&1`
    chip_in(out) or raise Error, "esptool chip_id on #{tty} found no chip:\n#{out.lines.last(5).join}"
  end

  def local(busid, probe: true)
    table = local_table
    table[busid] ||= nil
    save_local_table(table)
    puts "#{busid}: unbound from usbip-host" if unbind(busid)
    tty = wait_tty(busid)
    if probe
      with_capture_paused(busid) { table[busid] = probe_chip(busid) }
      save_local_table(table)
    end
    puts "#{busid}: local on #{tty}#{table[busid] ? " (#{table[busid]})" : ''}"
  end

  def ensure_local(busid, timeout = 20)
    return unless local_table.key?(busid)
    deadline = Time.now + timeout
    sleep 0.5 until File.exist?(File.join(SYS, busid)) || Time.now > deadline
    sleep 1.5 # the old udev rule binds after a second
    puts "#{busid}: lent again by udev, unbound" if unbind(busid)
    puts "#{busid}: local on #{wait_tty(busid)}"
  end

  def lend(busid)
    capture_stop(busid, quiet: true)
    table = local_table
    table.delete(busid)
    save_local_table(table)
    b = board!(busid)
    if b["mode"] == "lent"
      puts "#{busid}: already lent"
      return
    end
    out, ok = usbip("bind", "-b", busid)
    raise Error, "usbip bind #{busid} failed:\n#{out.strip}" unless ok
    puts "#{busid}: lent (bound to usbip-host)"
  end

  # --- capture ---------------------------------------------------------------

  def bdir(busid)
    File.join(BASE, "boards", busid).tap { |d| FileUtils.mkdir_p(d) }
  end

  def capture_pid(busid)
    f = File.join(BASE, "boards", busid, "capture.pid")
    pid = File.exist?(f) ? File.read(f).to_i : 0
    return nil unless pid > 0
    cmd = File.binread("/proc/#{pid}/cmdline") rescue nil
    cmd&.include?("fmrb_serial_capture.py") ? pid : nil
  end

  def meta(busid)
    JSON.parse(File.read(File.join(bdir(busid), "capture.json")))
  rescue StandardError
    {}
  end

  # The segment the running capture writes is truncated at each start; the
  # earlier ones are appended to capture.log (as the MCP server does).
  def archive(busid)
    d = bdir(busid)
    cur = File.join(d, "current.log")
    return unless File.exist?(cur)
    arc = File.join(d, "capture.log")
    File.rename(arc, "#{arc}.1") if File.exist?(arc) && File.size(arc) > ARCHIVE_MAX
    data = File.binread(cur)
    File.open(arc, "ab") { |f| f.write(data) } unless data.empty?
    File.unlink(cur)
  end

  def capture_start(busid, reset: false, baud: 115_200, quiet: false)
    if (pid = capture_pid(busid))
      puts "#{busid}: capture already running (pid #{pid})" unless quiet
      return pid
    end
    tty = tty!(busid)
    d = bdir(busid)
    archive(busid)
    cmd = ["setsid", VENV_PY, CAPTURE_PY, "-p", tty, "-b", baud.to_s, "-t", CAPTURE_SECS.to_s]
    cmd << "--no-reset" unless reset
    cmd << File.join(d, "current.log")
    pid = Process.spawn(*cmd, in: File::NULL, out: File.join(d, "capture.stderr.log"), err: [:child, :out])
    Process.detach(pid)
    sleep 1.0
    unless capture_pid_alive?(pid)
      raise Error, "capture failed to start on #{tty}:\n#{File.read(File.join(d, 'capture.stderr.log')).strip}"
    end
    File.write(File.join(d, "capture.pid"), pid.to_s)
    File.write(File.join(d, "capture.json"),
               JSON.generate("tty" => tty, "baud" => baud, "reset" => reset, "pid" => pid,
                             "started_at" => Time.now.iso8601))
    puts "#{busid}: capture started on #{tty} (pid #{pid}, #{reset ? 'reset' : 'no reset'})" unless quiet
    pid
  end

  def capture_pid_alive?(pid)
    Process.kill(0, pid)
    true
  rescue Errno::ESRCH
    false
  end

  def capture_stop(busid, quiet: false)
    pid = capture_pid(busid)
    unless pid
      puts "#{busid}: no capture running" unless quiet
      return false
    end
    Process.kill("TERM", pid) rescue nil
    30.times { break unless capture_pid_alive?(pid); sleep 0.1 }
    Process.kill("KILL", pid) rescue nil if capture_pid_alive?(pid)
    File.unlink(File.join(bdir(busid), "capture.pid")) rescue nil
    archive(busid)
    puts "#{busid}: capture stopped" unless quiet
    true
  end

  def capture_status(busid)
    d = bdir(busid)
    files = %w[current.log capture.log].to_h { |f| p = File.join(d, f); [f, File.exist?(p) ? File.size(p) : nil] }
    { "busid" => busid, "running" => !capture_pid(busid).nil?, "pid" => capture_pid(busid),
      "dir" => d, "sizes" => files }.merge(meta(busid).slice("tty", "baud", "reset", "started_at"))
  end

  # Stops the capture around the block and starts it again without a reset.
  def with_capture_paused(busid)
    was = capture_pid(busid)
    if was
      m = meta(busid)
      capture_stop(busid, quiet: true)
      puts "#{busid}: capture paused"
    end
    yield
  ensure
    if was
      sleep 0.3
      capture_start(busid, reset: false, baud: (m && m["baud"]) || 115_200, quiet: true)
      puts "#{busid}: capture resumed (no reset)"
    end
  end

  def log(busid, tail: 100)
    d = bdir(busid)
    text = %w[capture.log current.log].map { |f| p = File.join(d, f); File.exist?(p) ? File.binread(p) : "" }.join
    puts text.lines.last(tail).join.scrub
  end

  # --- flash -----------------------------------------------------------------

  def flash(busid, dir, app_only: false, baud: nil)
    fa = JSON.parse(File.read(File.join(dir, "flasher_args.json")))
    chip = fa.dig("extra_esptool_args", "chip") or raise Error, "flasher_args.json names no chip"
    known = local_table[busid]
    if known && known != chip
      raise Error, "#{busid} is an #{known} and the image is for #{chip}: refusing (wrong board? BUSID=)"
    end
    files = app_only ? { fa.dig("app", "offset") => fa.dig("app", "file") } : fa["flash_files"]
    files.each_value { |f| raise Error, "#{dir}/#{f} is missing" unless File.exist?(File.join(dir, f)) }
    bauds = baud ? [baud.to_i] + BAUDS.select { |b| b < baud.to_i } : BAUDS
    with_capture_paused(busid) do
      tty = tty!(busid)
      bauds.each_with_index do |b, i|
        cmd = [VENV_PY, "-m", "esptool", "--chip", chip, "-p", tty, "-b", b.to_s,
               "--before", "default_reset", "--after", "hard_reset", "write_flash",
               *fa["write_flash_args"], *files.flat_map { |off, f| [off, f] }]
        puts "#{busid}: esptool write_flash #{app_only ? 'app only' : 'full'} at #{b} on #{tty}"
        t0 = Time.now
        out = +""
        IO.popen(cmd, chdir: dir, err: [:child, :out]) do |io|
          io.each_line { |l| print l; $stdout.flush; out << l }
        end
        if $?.success?
          if (c = chip_in(out)) && local_table.key?(busid)
            table = local_table
            table[busid] = c
            save_local_table(table)
          end
          puts format("flashed in %.1f s at %d", Time.now - t0, b)
          return
        end
        if out.match?(/Wrong --chip|This chip is .* not /i)
          raise Error, "#{busid} is not an #{chip}: #{out[/This chip is[^\n]*/] || 'wrong chip'}"
        end
        raise Error, "esptool failed at every speed (#{bauds.join(', ')})" if i == bauds.size - 1
        puts "failed at #{b}; again at #{bauds[i + 1]}"
      end
    end
  end

  # --- run -------------------------------------------------------------------

  def run(busid, cmd, cwd: nil)
    tty = tty!(busid)
    esptool = "#{VENV_PY} -m esptool"
    cmd = cmd.map { |a| a.gsub("{port}", tty).gsub("{python}", VENV_PY).gsub("{esptool}", esptool) }
    ok = nil
    with_capture_paused(busid) do
      env = { "FMRB_PORT" => tty, "FMRB_PYTHON" => VENV_PY }
      dir = cwd ? File.expand_path(cwd, Dir.home).tap { |d| FileUtils.mkdir_p(d) } : bdir(busid)
      ok = system(env, *(cmd.size == 1 ? ["sh", "-c", cmd.first] : cmd), chdir: dir)
    end
    exit(ok ? 0 : 1)
  end

  # --- streams for the regression tools ------------------------------------
  #
  # rake regress:boot and regress:checkpoint BOARD= (fmruby-core
  # tools/regress/board_link.rb) read a local board's serial line here over
  # ssh: the bytes go to stdout as they come, the notes to stderr, and the
  # stream ends when the other end closes our stdin (or ssh goes away).

  # True once stdin is at its end (the development PC closed the stream).
  def stdin_closed?
    return false unless IO.select([$stdin], nil, nil, 0)
    $stdin.read_nonblock(4096)
    false
  rescue IO::WaitReadable
    false
  rescue EOFError, IOError, Errno::EPIPE
    true
  end

  # Processes other than ours with the tty open (a monitor on this PC).
  def tty_holders(tty)
    Dir["/proc/[0-9]*"].filter_map do |d|
      next if File.basename(d).to_i == Process.pid
      hit = (Dir["#{d}/fd/*"] rescue []).any? { |fd| (File.readlink(fd) rescue nil) == tty }
      next unless hit
      "pid #{File.basename(d)} (#{(File.read("#{d}/cmdline").tr("\0", ' ').strip[0, 80] rescue '?')})"
    end
  end

  # A capture of its own, from a reset (--reset: RTS; without it only opened,
  # which reboots a USB-Serial-JTAG board by itself), to stdout until stdin
  # closes or secs pass. The standing capture is paused around it and goes on
  # afterwards without a reset, so its log misses the stretch in between.
  def stream(busid, reset: false, baud: 115_200, secs: 90)
    $stdout = $stderr # the notes; the bytes go to STDOUT
    STDOUT.binmode
    STDOUT.sync = true
    with_capture_paused(busid) do
      tty = tty!(busid)
      holders = tty_holders(tty)
      raise Error, "#{tty} is open in another process here: #{holders.join('; ')}" unless holders.empty?
      d = bdir(busid)
      out = File.join(d, "stream.log")
      File.write(out, "")
      cmd = [VENV_PY, CAPTURE_PY, "-p", tty, "-b", baud.to_s, "-t", secs.to_s]
      cmd << "--no-reset" unless reset
      cmd << out
      pid = Process.spawn(*cmd, in: File::NULL, out: $stderr, err: $stderr)
      pos = 0
      begin
        loop do
          done = !Process.waitpid(pid, Process::WNOHANG).nil?
          pos = copy_new(out, pos)
          break if done || stdin_closed?
          sleep 0.05
        end
      ensure
        if (Process.kill(0, pid) rescue false)
          Process.kill("TERM", pid) rescue nil
          Process.wait(pid) rescue nil
        end
        copy_new(out, pos) rescue nil
        File.unlink(out) rescue nil
      end
    end
  end

  # Writes what the file has past pos to stdout; returns the new end. A file
  # that got shorter (a capture started again) is read from its start.
  def copy_new(path, pos)
    size = File.size?(path).to_i
    pos = 0 if size < pos
    return pos if size == pos
    data = File.open(path, "rb") { |f| f.seek(pos); f.read(size - pos) }
    STDOUT.write(data)
    pos + data.bytesize
  end

  # The standing capture's log as it grows, from its end now, to stdout until
  # stdin closes. Its start again (a flash, a run) begins a new current.log:
  # that is read from its start.
  def follow(busid)
    $stdout = $stderr
    STDOUT.binmode
    STDOUT.sync = true
    cur = File.join(bdir(busid), "current.log")
    pos = File.size?(cur).to_i
    ino = (File.stat(cur).ino rescue nil)
    loop do
      now_ino = (File.stat(cur).ino rescue nil)
      if now_ino != ino
        ino = now_ino
        pos = 0
      end
      pos = copy_new(cur, pos) if now_ino
      break if stdin_closed?
      sleep 0.1
    end
  end

  # The last line of the board's logs (capture.log, then current.log) that
  # matches pattern (a Ruby regexp), or nothing.
  def last_line(busid, pattern)
    re = Regexp.new(pattern)
    d = bdir(busid)
    hit = nil
    %w[capture.log current.log].each do |f|
      p = File.join(d, f)
      next unless File.exist?(p)
      File.foreach(p, mode: "rb") { |l| l = l.scrub.chomp.delete("\r"); hit = l if re.match?(l) }
    end
    puts hit if hit
  end

  # --- main ------------------------------------------------------------------

  def opt(argv, name, default = nil)
    i = argv.index(name) or return default
    v = argv[i + 1]
    argv.slice!(i, 2)
    v
  end

  def flag(argv, name)
    !argv.delete(name).nil?
  end

  def main(argv)
    cmd = argv.shift
    rest = []
    if (i = argv.index("--"))
      rest = argv[(i + 1)..]
      argv = argv[0...i]
    end
    case cmd
    when "list" then puts JSON.generate(boards)
    when "local" then local(argv[0] || raise(Error, "local BUSID"), probe: !flag(argv, "--no-probe"))
    when "lend" then lend(argv[0] || raise(Error, "lend BUSID"))
    when "ensure-local" then ensure_local(argv[0])
    when "flash"
      app_only = flag(argv, "--app-only")
      baud = opt(argv, "--baud")
      flash(argv[0], argv[1] || raise(Error, "flash BUSID DIR"), app_only: app_only, baud: baud)
    when "capture-start"
      reset = flag(argv, "--reset")
      baud = (opt(argv, "--baud") || 115_200).to_i
      capture_start(argv[0], reset: reset, baud: baud)
    when "capture-stop" then capture_stop(argv[0])
    when "capture-status" then puts JSON.generate(capture_status(argv[0]))
    when "log" then log(argv[0], tail: (opt(argv, "--tail") || 100).to_i)
    when "stream"
      reset = flag(argv, "--reset")
      baud = (opt(argv, "--baud") || 115_200).to_i
      secs = (opt(argv, "--secs") || 90).to_i
      stream(argv[0] || raise(Error, "stream BUSID"), reset: reset, baud: baud, secs: secs)
    when "follow" then follow(argv[0] || raise(Error, "follow BUSID"))
    when "last-line"
      last_line(argv[0] || raise(Error, "last-line BUSID PATTERN"), argv[1] || raise(Error, "last-line BUSID PATTERN"))
    when "run"
      cwd = opt(argv, "--cwd")
      raise Error, "run BUSID [--cwd DIR] -- CMD..." if rest.empty?
      run(argv[0], rest, cwd: cwd)
    else
      puts File.read(__FILE__)[/^#   fmrb_usbhost.*?(?=\n#\n)/m].gsub(/^# ?/, "")
      exit(cmd.nil? || %w[-h --help help].include?(cmd) ? 0 : 2)
    end
  rescue Error => e
    warn "fmrb_usbhost: #{e.message}"
    exit 1
  end
end

FmrbUsbHost.main(ARGV.dup) if $PROGRAM_NAME == __FILE__
