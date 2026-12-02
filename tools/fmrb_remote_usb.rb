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
# The host comes from USB_HOST (environment, then fmruby-core/.env.local, then
# .env): an ssh alias or an address. ssh runs uhubctl there; usbip talks to the
# address ssh resolves the alias to (ssh -G). VIDPID picks the board when more
# than one is lent. One-time setup of both sides: tools/remote_usb/README.md.

require "socket"
require "timeout"
require "fileutils"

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
    return ENV[key] if ENV[key] && !ENV[key].strip.empty?
    [".env.local", ".env"].each do |name|
      path = File.join(CORE_DIR, name)
      next unless File.exist?(path)
      File.foreach(path) do |line|
        line = line.strip
        next if line.empty? || line.start_with?("#")
        k, v = line.split("=", 2)
        next unless k&.strip == key && v
        v = v.split("#", 2).first.strip
        return v unless v.empty?
      end
    end
    nil
  end

  def host_alias
    setting("USB_HOST") or
      raise Error, "USB_HOST is not set. Put USB_HOST=<ssh alias or address> in " \
                   "fmruby-core/.env.local (not tracked by git) or the environment."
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
    candidates = (here.map(&:busid) + lent.map(&:busid)).uniq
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

  def list
    lent = exported
    here = imported_here
    puts "USB host: #{host_alias} (#{host_address})"
    puts "lent and free:"
    puts(lent.empty? ? "  (none)" : lent.map { |b| "  #{b.busid}  #{b.vidpid}  #{b.name}" })
    puts "attached here:"
    puts(here.empty? ? "  (none)" : here.map { |i| "  #{i.busid}  #{i.vidpid}  port #{i.port}" })
    puts "serial devices: #{ttys.empty? ? '(none)' : ttys.join(' ')}"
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

  def main(argv)
    wait = 3
    if (i = argv.index("--wait"))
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
    else
      puts File.read(__FILE__)[/^#   ruby.*?(?=\n#\n)/m].gsub(/^# ?/, "")
      exit(argv.empty? || %w[-h --help help].include?(argv[0]) ? 0 : 2)
    end
  rescue Error => e
    warn "fmrb_remote_usb: #{e.message}"
    exit 1
  end
end

FmrbRemoteUsb.main(ARGV.dup) if $PROGRAM_NAME == __FILE__
