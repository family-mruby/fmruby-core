#!/usr/bin/env ruby
# frozen_string_literal: true

# Boards plugged into another Linux PC on the LAN (the "USB host"), used from
# this WSL over usbip, with the power of each hub port switched by uhubctl.
#
#   ruby tools/fmrb_remote_usb.rb list               exported boards + what is attached here
#   ruby tools/fmrb_remote_usb.rb status             the same, plus the host and the port power
#   ruby tools/fmrb_remote_usb.rb attach [busid|vid:pid]
#   ruby tools/fmrb_remote_usb.rb detach [busid|vid:pid]
#   ruby tools/fmrb_remote_usb.rb power off|on|cycle [busid] [--wait SEC]
#
# Boards kept on the host ("local" mode: flash and the serial log run there,
# at the host's own USB speed; tools/remote_usb/fmrb_usbhost.rb does the work):
#   ruby tools/fmrb_remote_usb.rb setup               copy the host half there, make its esptool venv
#   ruby tools/fmrb_remote_usb.rb local BUSID         keep the board on the host (no longer lent)
#   ruby tools/fmrb_remote_usb.rb lend BUSID          lend it over usbip again
#   ruby tools/fmrb_remote_usb.rb target [--build DIR] [BUSID|vid:pid]   the local board for DIR's chip
#   ruby tools/fmrb_remote_usb.rb flash [BUSID] [--build DIR] [--app-only|--full] [--baud B]
#   ruby tools/fmrb_remote_usb.rb capture start|stop|status [BUSID] [--reset] [--baud B]
#   ruby tools/fmrb_remote_usb.rb log [BUSID] [--tail N]
#   ruby tools/fmrb_remote_usb.rb run BUSID [--push FILE|DIR]... -- CMD...   ({port} {python} {esptool})
#   ruby tools/fmrb_remote_usb.rb pull REL LOCAL_DIR   what a run left in the host's work directory
#   ruby tools/fmrb_remote_usb.rb work-rm REL          delete it there
#
# The host comes from USB_HOST (environment, then fmruby-core/.env, which is
# not tracked: tools/build_env.rb): an ssh alias or an address. ssh runs uhubctl there; usbip talks to the
# address ssh resolves the alias to (ssh -G). VIDPID picks the board when more
# than one is lent. One-time setup of both sides: tools/remote_usb/README.md.

require "socket"
require "timeout"
require "fileutils"
require "json"
require "shellwords"
require_relative "build_env"

module FmrbRemoteUsb
  CORE_DIR = File.expand_path("..", __dir__)
  USBIP = "/usr/local/sbin/usbip-client"
  USBIP_PORT = 3240
  TTY_GLOB = ["/dev/ttyACM*", "/dev/ttyUSB*"].freeze
  STATE_FILE = File.join(Dir.home, ".cache", "fmrb_remote_usb", "last_busid")
  REEXPORT_TIMEOUT = 15
  TTY_TIMEOUT = 10

  class Error < StandardError; end

  Board = Struct.new(:busid, :vidpid, :name, keyword_init: true)
  Imported = Struct.new(:port, :busid, :vidpid, :host, keyword_init: true)

  module_function

  # --- configuration ---------------------------------------------------------

  def setting(key)
    FmrbBuildEnv.value(key, CORE_DIR)
  end

  def host_alias
    setting("USB_HOST") or
      raise Error, "USB_HOST is not set. Put USB_HOST=<ssh alias or address> in " \
                   "fmruby-core/.env (not tracked by git) or the environment."
  end

  def vidpids
    (setting("VIDPID") || "").downcase.split(",").map(&:strip).reject(&:empty?)
  end

  # The address usbip connects to: what ssh would connect to for the alias.
  def host_address
    @host_address ||= begin
      name = `ssh -G #{host_alias} 2>/dev/null`[/^hostname (\S+)/, 1] || host_alias
      Addrinfo.getaddrinfo(name, nil, :INET, :STREAM).first&.ip_address or raise SocketError
    rescue SocketError
      raise Error, "cannot resolve the USB host #{host_alias.inspect} (ssh -G gives #{name.inspect}). " \
                   "Is the PC on and on the LAN?"
    end
  end

  # --- the host side ---------------------------------------------------------

  def check_usbipd!
    Socket.tcp(host_address, USBIP_PORT, connect_timeout: 4).close
  rescue Errno::ECONNREFUSED
    raise Error, "#{host_alias} (#{host_address}) refused TCP #{USBIP_PORT}: usbipd is not running " \
                 "there (systemctl status usbipd), or the firewall rejects it"
  rescue Errno::ETIMEDOUT, Errno::EHOSTUNREACH, Errno::ENETUNREACH, IOError
    raise Error, "no answer from #{host_alias} (#{host_address}) on TCP #{USBIP_PORT}: the PC is off, " \
                 "or its firewall drops usbip (allow #{USBIP_PORT}/tcp from the LAN; " \
                 "tools/remote_usb/setup_host.sh does it for firewalld and ufw)"
  end

  def ssh(cmd)
    out = `ssh -T -o BatchMode=yes -o ConnectTimeout=5 #{host_alias} #{cmd} 2>&1`
    ok = $?.success?
    out = out.lines.reject { |l| l.start_with?("Pseudo-terminal") }.join
    raise Error, "ssh #{host_alias} #{cmd} failed:\n#{out.strip}" unless ok
    out
  end

  # Boards the host lends now. One that is attached somewhere is not listed.
  def exported
    raise Error, "#{USBIP} is missing: run tools/remote_usb/setup_wsl.sh once" unless File.exist?(USBIP)
    check_usbipd!
    out = `#{USBIP} list -r #{host_address} 2>&1`
    out.lines.filter_map do |line|
      m = line.match(/^\s+(\d+-[\d.]+): (.*) \((\h{4}:\h{4})\)\s*$/) or next
      Board.new(busid: m[1], vidpid: m[3].downcase, name: m[2].strip)
    end
  end

  # --- this side -------------------------------------------------------------

  def sudo_usbip(*args)
    out = `sudo -n #{USBIP} #{args.join(' ')} 2>&1`
    if out.include?("a password is required") || out.include?("sudo:")
      raise Error, "sudo -n #{USBIP} #{args.first} is not allowed without a password: " \
                   "run tools/remote_usb/setup_wsl.sh once (sudo)\n#{out.strip}"
    end
    [out, $?.success?]
  end

  def imported
    return [] unless File.exist?(USBIP)
    out, = sudo_usbip("port")
    out.split(/^Port /).drop(1).filter_map do |block|
      url = block.match(%r{usbip://([^:/\s]+):\d+/(\S+)}) or next
      Imported.new(port: block[/\A(\d+)/, 1].to_i, busid: url[2], host: url[1],
                   vidpid: block[/\((\h{4}:\h{4})\)/, 1]&.downcase)
    end
  end

  def imported_here
    addr = host_address
    imported.select { |i| i.host == addr || i.host == host_alias }
  end

  def ttys = TTY_GLOB.flat_map { |g| Dir.glob(g) }.sort

  def ensure_vhci!
    return if Dir.exist?("/sys/devices/platform/vhci_hcd.0")
    system("sudo -n /sbin/modprobe vhci-hcd") or
      raise Error, "vhci-hcd is not loaded and sudo -n modprobe failed: run tools/remote_usb/setup_wsl.sh once"
  end

  def remember(busid)
    FileUtils.mkdir_p(File.dirname(STATE_FILE))
    File.write(STATE_FILE, busid)
  rescue SystemCallError
    nil
  end

  def remembered
    File.exist?(STATE_FILE) ? File.read(STATE_FILE).strip : nil
  end

  def matches?(item, sel)
    sel.nil? || item.busid == sel || item.vidpid == sel.downcase
  end

  # --- commands --------------------------------------------------------------

  # The boards to attach: the one named, else the only one lent, else those
  # matching VIDPID.
  def pick(boards, sel)
    return boards.select { |b| matches?(b, sel) } if sel
    return boards if boards.size <= 1
    want = vidpids
    chosen = boards.select { |b| want.include?(b.vidpid) }
    return chosen unless chosen.empty?
    raise Error, "#{boards.size} boards are lent and none matches VIDPID=#{want.join(',')}; " \
                 "name one: #{boards.map(&:busid).join(', ')}"
  end

  def attach(sel = nil, quiet_if_attached: false)
    ensure_vhci!
    here = imported_here
    if sel && (done = here.find { |i| matches?(i, sel) })
      puts "#{done.busid} (#{done.vidpid}): already attached (port #{done.port})"
      return []
    end
    boards = pick(exported, sel)
    if boards.empty?
      return [] if quiet_if_attached && here.any?
      if here.any?
        puts "already attached: #{here.map { |i| "#{i.busid} (#{i.vidpid})" }.join(', ')}"
        return []
      end
      raise Error, "#{host_alias} lends no board#{sel ? " matching #{sel}" : ''}. Is it plugged in " \
                   "(and powered: power on)? On the host: usbip list -l"
    end
    before = ttys
    boards.each do |b|
      out, ok = sudo_usbip("attach", "-r", host_address, "-b", b.busid)
      raise Error, "attach #{b.busid} failed:\n#{out.strip}" unless ok
      remember(b.busid)
      puts "#{b.busid} (#{b.vidpid} #{b.name}): attached"
    end
    news = wait_for_tty(before)
    puts(news.empty? ? "no new /dev/ttyACM*/ttyUSB* yet (now: #{ttys.join(' ')})" : "serial: #{news.join(' ')}")
    boards
  end

  def wait_for_tty(before, timeout = TTY_TIMEOUT)
    deadline = Time.now + timeout
    loop do
      news = ttys - before
      return news if news.any? || Time.now > deadline
      sleep 0.3
    end
  end

  def detach(sel = nil)
    targets = imported_here.select { |i| matches?(i, sel) }
    if targets.empty?
      puts "nothing from #{host_alias} is attached#{sel ? " matching #{sel}" : ''}"
      return []
    end
    targets.each do |i|
      out, ok = sudo_usbip("detach", "-p", i.port)
      raise Error, "detach port #{i.port} failed:\n#{out.strip}" unless ok
      remember(i.busid)
      puts "#{i.busid} (#{i.vidpid}): detached (port #{i.port})"
    end
    targets
  end

  # busid 1-1.2.3 -> hub 1-1.2, port 3 (a root port 1-2 -> hub 1, port 2).
  def hub_port(busid)
    raise Error, "not a bus id: #{busid}" unless busid.match?(/\A\d+-\d+(\.\d+)*\z/)
    hub, _, port = busid.include?(".") ? busid.rpartition(".") : busid.rpartition("-")
    [hub, port]
  end

  def power_target(sel)
    return sel if sel&.match?(/\A\d+-[\d.]+\z/)
    here = imported_here.select { |i| matches?(i, sel) }
    return here.first.busid if here.size == 1
    lent = exported.select { |b| matches?(b, sel) }
    lent = pick(lent, nil) if lent.size > 1
    kept = (host_boards.select { |b| b["kept_local"] && matches?(Board.new(busid: b["busid"], vidpid: b["vidpid"]), sel) }
                       .map { |b| b["busid"] } rescue [])
    candidates = (here.map(&:busid) + lent.map(&:busid) + kept).uniq
    return candidates.first if candidates.size == 1
    raise Error, "which board? #{candidates.join(', ')}" if candidates.size > 1
    remembered or raise Error, "no board found on #{host_alias}; name its bus id (e.g. 1-1.2.3)"
  end

  def uhubctl(busid, action)
    hub, port = hub_port(busid)
    out = ssh("uhubctl -l #{hub} -p #{port} -a #{action}")
    if out.include?("No compatible devices")
      raise Error, "uhubctl on #{host_alias} could not switch hub #{hub} port #{port}:\n#{out.strip}"
    end
    puts "#{host_alias}: hub #{hub} port #{port} power #{action}"
  end

  def power(action, sel = nil, wait: 3)
    busid = power_target(sel)
    remember(busid)
    return power_local(action, busid, wait) if local_on_host?(busid)
    case action
    when "off"
      detach(busid)
      uhubctl(busid, "off")
    when "on"
      uhubctl(busid, "on")
      if imported_here.any? { |i| i.busid == busid }
        puts "#{busid}: already attached (the port was on)"
      else
        reattach(busid)
      end
    when "cycle"
      detach(busid)
      uhubctl(busid, "off")
      sleep wait
      uhubctl(busid, "on")
      reattach(busid)
    else
      raise Error, "power off|on|cycle"
    end
  end

  # A board kept on the host: its capture there is stopped first (the device
  # goes away under it) and not started again; after power on it is made
  # local again if the host's udev lent it.
  def power_local(action, busid, wait)
    raise Error, "power off|on|cycle" unless %w[off on cycle].include?(action)
    hx("capture-stop", busid) unless action == "on"
    uhubctl(busid, "off") unless action == "on"
    sleep wait if action == "cycle"
    return if action == "off"
    uhubctl(busid, "on")
    hx!("ensure-local", busid)
  end

  # After power on the board enumerates again (2-5 s) and udev lends it again;
  # attach as soon as the host lists it. The host's list right after power on
  # may still hold the old entry, so a failed attach is retried too.
  def reattach(busid)
    deadline = Time.now + REEXPORT_TIMEOUT
    sleep 1
    before = ttys
    loop do
      if exported.any? { |b| b.busid == busid }
        out, ok = sudo_usbip("attach", "-r", host_address, "-b", busid)
        if ok
          puts "#{busid}: attached again"
          news = wait_for_tty(before)
          puts(news.empty? ? "no new serial device yet (now: #{ttys.join(' ')})" : "serial: #{news.join(' ')}")
          return
        end
        last = out.strip
      end
      if Time.now > deadline
        raise Error, "#{busid} was not lent again within #{REEXPORT_TIMEOUT} s#{last ? " (last attach: #{last})" : ''}. " \
                     "On the host: usbip list -l, journalctl -u usbipd"
      end
      sleep 1
    end
  end

  # --- boards kept on the host (local mode) -----------------------------------

  HOST_DIR = ".cache/fmrb-usbhost"            # under the host user's home
  HOST_TOOL = "#{HOST_DIR}/bin/fmrb_usbhost.rb"
  HOST_HALF = File.join(__dir__, "remote_usb", "fmrb_usbhost.rb")
  # The root repository's tools/ (FMRB_ROOT= from a worktree of fmruby-core,
  # which has none above it: doc/regression/usage.md chapter 13).
  CAPTURE_SCRIPT = File.join(ENV["FMRB_ROOT"].to_s.empty? ? File.expand_path("../..", __dir__) : File.expand_path(ENV["FMRB_ROOT"]),
                             "tools", "fmrb_serial_capture.py")
  # The same esptool line as the ESP-IDF image the build uses (v5.5.4: 4.x).
  ESPTOOL_REQ = "esptool>=4.8,<5"

  def ssh_base = ["ssh", "-T", "-o", "BatchMode=yes", "-o", "ConnectTimeout=5", host_alias]

  # Copies the host half (and the capture script it runs) there; rsync skips
  # it when nothing changed. Once per process.
  def ship!
    return if @shipped
    raise Error, "#{CAPTURE_SCRIPT} is missing (the root repository's tools/)" unless File.exist?(CAPTURE_SCRIPT)
    out = IO.popen(["rsync", "-c", "--chmod=F755", "--rsync-path=mkdir -p #{HOST_DIR}/bin && rsync",
                    HOST_HALF, CAPTURE_SCRIPT, "#{host_alias}:#{HOST_DIR}/bin/"], err: [:child, :out], &:read)
    raise Error, "cannot copy the host half to #{host_alias}:\n#{out.strip}" unless $?.success?
    @shipped = true
  end

  # Runs the host half: its output returned (stream: false) or shown as it
  # comes (stream: true, returns true/false).
  def hx(*args, stream: false)
    ship!
    cmd = ssh_base + [Shellwords.join(["ruby", HOST_TOOL, *args.map(&:to_s)])]
    if stream
      system(*cmd)
    else
      out = IO.popen(cmd, err: [:child, :out], &:read)
      raise Error, out.strip.sub(/\Afmrb_usbhost: /, "") unless $?.success?
      out
    end
  end

  # Runs the host half with its stdout as a pipe to read and its stdin as one
  # to close: the "stream" and "follow" commands end when it is closed
  # (close_write). err: where its notes go (a path or an IO).
  def hx_pipe(*args, err:)
    ship!
    IO.popen(ssh_base + [Shellwords.join(["ruby", HOST_TOOL, *args.map(&:to_s)])], "r+", binmode: true, err: err)
  end

  def hx!(*args)
    hx(*args, stream: true) or raise Error, "#{args.first} on #{host_alias} failed (see above)"
  end

  def host_boards = JSON.parse(hx("list"))

  def setup
    ship!
    venv = "#{HOST_DIR}/venv"
    script = "test -x #{venv}/bin/python || python3 -m venv #{venv}; " \
             "#{venv}/bin/pip install -q --upgrade #{Shellwords.escape(ESPTOOL_REQ)} && " \
             "#{venv}/bin/python -m esptool version | tail -1"
    system(*ssh_base, script) or raise Error, "making the esptool venv on #{host_alias} failed " \
                                              "(python3-venv installed there?)"
    puts "#{host_alias}: #{HOST_TOOL} and the venv #{venv} are ready"
  end

  def local(busid)
    raise Error, "local BUSID (ruby #{$PROGRAM_NAME} list shows them)" unless busid
    detach(busid) if imported_here.any? { |i| i.busid == busid }
    hx!("local", busid)
  end

  def lend(busid)
    raise Error, "lend BUSID" unless busid
    hx!("lend", busid)
  end

  def image_chip(build)
    f = File.join(build, "flasher_args.json")
    File.exist?(f) ? JSON.parse(File.read(f)).dig("extra_esptool_args", "chip") : nil
  end

  # The board on the host in local mode that sel (bus id or vid:pid) names,
  # else the one whose chip is chip; nil when there is none (then the board,
  # if any, is lent and used through usbip as before).
  def target(chip: nil, sel: nil)
    boards = host_boards.select { |b| b["mode"] == "local" }
    boards = boards.select { |b| b["busid"] == sel || b["vidpid"] == sel.downcase } if sel
    boards = boards.select { |b| b["chip"].nil? || b["chip"] == chip } if chip
    return nil if boards.empty?
    return boards.first["busid"] if boards.size == 1
    raise Error, "#{boards.size} boards on #{host_alias} are local and fit#{chip ? " #{chip}" : ''}: " \
                 "#{boards.map { |b| "#{b['busid']} (#{b['chip'] || b['vidpid']})" }.join(', ')}; name one (BUSID=)"
  end

  def target!(build, sel)
    chip = image_chip(build)
    target(chip: chip, sel: sel) or
      raise Error, "no board on #{host_alias} is in local mode#{sel ? " as #{sel}" : ''}#{chip ? " for #{chip}" : ''} " \
                   "(ruby #{$PROGRAM_NAME} local BUSID)"
  end

  # Copies what the flash needs (flasher_args.json and the files it names)
  # into a directory per board on the host, then flashes there.
  def flash(sel, build:, app_only: false, baud: nil)
    build = File.expand_path(build)
    fa_path = File.join(build, "flasher_args.json")
    raise Error, "no #{fa_path}: build first" unless File.exist?(fa_path)
    busid = sel&.match?(/\A\d+-[\d.]+\z/) ? sel : target!(build, sel)
    fa = JSON.parse(File.read(fa_path))
    files = app_only ? [fa.dig("app", "file")] : fa["flash_files"].values
    dest = "#{HOST_DIR}/boards/#{busid}/image"
    t0 = Time.now
    ship!
    out = IO.popen(["rsync", "-aR", "--rsync-path=mkdir -p #{dest} && rsync", "flasher_args.json", *files,
                    "#{host_alias}:#{dest}/"], chdir: build, err: [:child, :out], &:read)
    raise Error, "copying the image to #{host_alias} failed:\n#{out.strip}" unless $?.success?
    puts format("%s: image copied in %.1f s (%s)", host_alias, Time.now - t0, app_only ? "app only" : "full")
    hx!("flash", busid, dest, *("--app-only" if app_only), *(["--baud", baud] if baud))
    puts format("total %.1f s", Time.now - t0)
    busid
  end

  def capture(action, sel, reset: false, baud: nil)
    busid = sel&.match?(/\A\d+-[\d.]+\z/) ? sel : target(sel: sel) || raise(Error, "no local board on #{host_alias}")
    case action
    when "start" then hx!("capture-start", busid, *("--reset" if reset), *(["--baud", baud] if baud))
    when "stop" then hx!("capture-stop", busid)
    when "status" then puts hx("capture-status", busid)
    else raise Error, "capture start|stop|status"
    end
  end

  def remote_log(sel, tail: 100)
    busid = sel&.match?(/\A\d+-[\d.]+\z/) ? sel : target(sel: sel) || raise(Error, "no local board on #{host_alias}")
    hx!("log", busid, "--tail", tail)
  end

  # Copies the log files of a board's capture into dir (rsync, so only what
  # is new travels). Returns the paths of capture.log and current.log there.
  def fetch_log(busid, dir)
    FileUtils.mkdir_p(dir)
    src = "#{HOST_DIR}/boards/#{busid}"
    out = IO.popen(["rsync", "-a", "--inplace", "--delete", "--include=capture.log", "--include=current.log",
                    "--exclude=*", "#{host_alias}:#{src}/", "#{dir}/"], err: [:child, :out], &:read)
    raise Error, "reading the log from #{host_alias} failed:\n#{out.strip}" unless $?.success?
    [File.join(dir, "capture.log"), File.join(dir, "current.log")]
  end

  # A command on the host with the board's port: the files pushed go into
  # a work directory there (its working directory), the capture is paused.
  def run(busid, cmd, push: [])
    raise Error, "run BUSID [--push FILE]... -- CMD..." if busid.nil? || cmd.empty?
    work = "#{HOST_DIR}/work"
    unless push.empty?
      out = IO.popen(["rsync", "-a", "--rsync-path=mkdir -p #{work} && rsync", *push, "#{host_alias}:#{work}/"],
                     err: [:child, :out], &:read)
      raise Error, "pushing #{push.join(' ')} failed:\n#{out.strip}" unless $?.success?
    end
    hx("run", busid, "--cwd", work, "--", *cmd, stream: true)
  end

  # Brings back what a run left in the work directory on the host.
  def pull(rel, local_dir)
    raise Error, "pull REL LOCAL_DIR" if rel.nil? || local_dir.nil?
    FileUtils.mkdir_p(local_dir)
    out = IO.popen(["rsync", "-a", "#{host_alias}:#{HOST_DIR}/work/#{rel}", "#{local_dir}/"],
                   err: [:child, :out], &:read)
    raise Error, "pulling #{rel} failed:\n#{out.strip}" unless $?.success?
    puts "#{rel} -> #{local_dir}"
  end

  # Deletes what a run left in the work directory on the host (a /home
  # backup holds keys: do not leave it there).
  def work_rm(rel)
    raise Error, "work-rm REL (a path under the host's work directory)" if rel.nil? || rel.empty? ||
                                                                         rel.start_with?("/") || rel.split("/").include?("..")
    system(*ssh_base, Shellwords.join(["rm", "-rf", "--", "#{HOST_DIR}/work/#{rel}"])) or
      raise Error, "rm #{rel} on #{host_alias} failed"
    puts "#{rel} removed from #{host_alias}"
  end

  def local_on_host?(busid)
    host_boards.any? { |b| b["busid"] == busid && b["kept_local"] }
  rescue Error
    false
  end

  def list
    lent = exported
    here = imported_here
    puts "USB host: #{host_alias} (#{host_address})"
    puts "lent and free:"
    puts(lent.empty? ? "  (none)" : lent.map { |b| "  #{b.busid}  #{b.vidpid}  #{b.name}" })
    puts "attached here:"
    puts(here.empty? ? "  (none)" : here.map { |i| "  #{i.busid}  #{i.vidpid}  port #{i.port}" })
    puts "serial devices: #{ttys.empty? ? '(none)' : ttys.join(' ')}"
    kept = host_boards.select { |b| b["mode"] == "local" }
    puts "local on the host (flash and capture run there):"
    puts(kept.empty? ? "  (none)" : kept.map { |b|
      "  #{b['busid']}  #{b['vidpid']}  #{b['tty']}  #{b['chip'] || 'chip ?'}#{b['capture'] ? '  capture running' : ''}" \
      "#{b['kept_local'] ? '' : '  (not kept: lent again when replugged)'}"
    })
    [lent, here]
  end

  def status
    lent, here = list
    (here.map(&:busid) + lent.map(&:busid)).uniq.each do |busid|
      hub, port = hub_port(busid)
      # uhubctl also prints the hub's USB3 twin; take the line under this hub.
      section = ssh("uhubctl -l #{hub} -p #{port}").split(/^(?=Current status)/)
                                                    .find { |t| t.start_with?("Current status for hub #{hub} ") }
      line = section&.lines&.find { |l| l =~ /^\s+Port #{port}:/ }
      puts "power #{busid}: #{line ? line.strip : '(uhubctl did not list it)'}"
    rescue Error => e
      puts "power #{busid}: #{e.message.lines.first.strip}"
    end
  end

  def opt!(argv, name)
    i = argv.index(name) or return nil
    v = argv[i + 1]
    argv.slice!(i, 2)
    v
  end

  def main(argv)
    wait = 3
    # Only before "--": what follows is run's command, which may have its own --wait.
    if (i = argv.index("--wait")) && (argv.index("--").nil? || i < argv.index("--"))
      wait = Float(argv[i + 1])
      argv.slice!(i, 2)
    end
    case argv[0]
    when "list" then list
    when "status" then status
    when "attach" then attach(argv[1])
    when "detach" then detach(argv[1])
    when "power" then power(argv[1], argv[2], wait: wait)
    when "host" then puts "#{host_alias} #{host_address}"
    when "setup" then setup
    when "local" then local(argv[1])
    when "lend" then lend(argv[1])
    when "target"
      build = opt!(argv, "--build")
      busid = target(chip: build ? image_chip(build) : opt!(argv, "--chip"), sel: argv[1])
      puts busid if busid
    when "flash"
      build = opt!(argv, "--build") || File.join(CORE_DIR, "build")
      baud = opt!(argv, "--baud")
      app_only = !argv.delete("--app-only").nil?
      argv.delete("--full")
      flash(argv[1], build: build, app_only: app_only, baud: baud)
    when "capture"
      baud = opt!(argv, "--baud")
      reset = !argv.delete("--reset").nil?
      capture(argv[1], argv[2], reset: reset, baud: baud)
    when "log"
      tail = (opt!(argv, "--tail") || 100).to_i
      remote_log(argv[1], tail: tail)
    when "pull" then pull(argv[1], argv[2])
    when "work-rm" then work_rm(argv[1])
    when "fetch-log"
      puts fetch_log(argv[1] || raise(Error, "fetch-log BUSID DIR"), argv[2] || raise(Error, "fetch-log BUSID DIR"))
    when "run"
      i = argv.index("--") or raise Error, "run BUSID [--push FILE]... -- CMD..."
      cmd = argv[(i + 1)..]
      head = argv[0...i]
      push = []
      while (j = head.index("--push"))
        push << head[j + 1]
        head.slice!(j, 2)
      end
      exit(run(head[1], cmd, push: push) ? 0 : 1)
    else
      puts File.read(__FILE__)[/^#   ruby.*?(?=\n#\n# The host)/m].gsub(/^# ?/, "")
      exit(argv.empty? || %w[-h --help help].include?(argv[0]) ? 0 : 2)
    end
  rescue Error => e
    warn "fmrb_remote_usb: #{e.message}"
    exit 1
  end
end

FmrbRemoteUsb.main(ARGV.dup) if $PROGRAM_NAME == __FILE__
