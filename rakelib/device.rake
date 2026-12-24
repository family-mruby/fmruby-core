# rakelib/device.rake
# Device I/O: usbip attach/detach, port detect, flash, check, monitor.
# Part of the Rakefile split: shared constants, helper defs, and the
# docker command strings live in the top-level Rakefile, which Rake
# loads before every file in rakelib/.

# AUTO=1: usbipd attaches again by itself whenever the device comes back
# (usbipd attach --auto-attach). A board whose USB is the chip's own (the
# Tab5's USB Serial/JTAG, 303a:1001) drops off the bus each time the chip
# restarts -- a crash, or a serial port opened with the reset lines -- and
# comes back as a new device that a plain attach does not follow, so the log
# after a crash would be lost. --auto-attach stays running until it is
# stopped, so it is started as a hidden Windows process; rake detach stops it.
def usbipd_attach_cmd(busid)
  if ENV["AUTO"] == "1"
    "powershell.exe -Command \"Start-Process -WindowStyle Hidden usbipd " \
      "-ArgumentList 'attach','--wsl','--busid','#{busid}','--auto-attach'\""
  else
    "powershell.exe -Command \"usbipd attach --wsl --busid #{busid}\""
  end
end

# Stops the hidden auto-attach processes for busid (all of them when nil).
# The command goes as -EncodedCommand (UTF-16LE, base64) so that neither the
# shell nor PowerShell's own quoting touches its $_ and quotes.
def usbipd_stop_auto_attach(busid = nil)
  filter = "$_.CommandLine -match '--auto-attach'"
  filter += " -and $_.CommandLine -match '--busid #{busid}'" if busid
  ps = "$ProgressPreference = 'SilentlyContinue'; " \
       "Get-CimInstance Win32_Process -Filter \"Name='usbipd.exe'\" | " \
       "Where-Object { #{filter} } | ForEach-Object { Stop-Process -Id $_.ProcessId -Force; $_.ProcessId }"
  enc = [ps.encode("UTF-16LE")].pack("m0")
  # PowerShell answers in the console's code page (Japanese on this PC).
  out = `powershell.exe -NoProfile -EncodedCommand #{enc} 2>&1`.force_encoding("UTF-8").scrub.strip
  pids = out.split.grep(/\A\d+\z/)
  if pids.any?
    puts "stopped auto-attach (usbipd pid #{pids.join(', ')})"
  elsif !out.empty?
    warn "could not look for auto-attach processes: #{out.lines.first.to_s.strip}"
  end
end

desc "Attach USB serial devices to WSL2 via usbipd, selected by VID:PID " \
     "(default 1a86:7523 = CH340 and 1a86:55d3 = CH343 (P4-Nano); " \
     "VIDPID=xxxx:yyyy[,xxxx:yyyy] to override, " \
     "BUSID=x-y to force one bus id; AUTO=1 attaches again after each " \
     "restart of the board, until rake detach). Attaches every matching device. " \
     "With USB_HOST set (.env), borrows from that PC instead (rake remote:attach)."
task :attach do
  if ENV["USB_HOST"]
    Rake::Task["remote:attach"].invoke
    next
  end
  if ENV["BUSID"]
    sh usbipd_attach_cmd(ENV["BUSID"])
    next
  end

  vidpids = (ENV["VIDPID"] || DEFAULT_VIDPIDS).downcase.split(",").map(&:strip)
  list = `powershell.exe -Command "usbipd list" 2>&1`
  connected = list.split(/^Persisted:/).first || ""

  targets = connected.lines.filter_map do |line|
    m = line.match(/^(\d+-\d+)\s+(\h{4}:\h{4})\s+(.+?)\s+(Not shared|Shared.*|Attached.*)\s*$/i)
    next nil unless m
    busid, vidpid, device, state = m.captures
    [busid, vidpid.downcase, device.strip, state.strip] if vidpids.include?(vidpid.downcase)
  end
  abort "No connected USB device matches VID:PID #{vidpids.join(', ')} (usbipd list)" if targets.empty?

  targets.each do |busid, vidpid, device, state|
    if state.start_with?("Attached") && ENV["AUTO"] != "1"
      puts "#{busid} #{vidpid} (#{device}): already attached, skipping"
    elsif state == "Not shared"
      puts "#{busid} #{vidpid} (#{device}): NOT SHARED - run once as admin: usbipd bind --busid #{busid}"
    else
      puts "#{busid} #{vidpid} (#{device}): attaching#{ENV['AUTO'] == '1' ? ' (auto-attach, until rake detach)' : ''}..."
      sh usbipd_attach_cmd(busid)
    end
  end
end

desc "Detach USB serial devices from WSL2 back to Windows (e.g. for the web " \
     "installer's WebSerial). Same selection as attach: VID:PID default " \
     "CH340 + CH343; VIDPID=... to override, BUSID=x-y to force one. " \
     "With USB_HOST set, gives back the boards borrowed from that PC."
task :detach do
  if ENV["USB_HOST"]
    Rake::Task["remote:detach"].invoke
    next
  end
  if ENV["BUSID"]
    usbipd_stop_auto_attach(ENV["BUSID"])
    sh "powershell.exe -Command \"usbipd detach --busid #{ENV['BUSID']}\""
    next
  end
  # An auto-attach left running (rake attach AUTO=1) would take the device
  # back right after the detach.
  usbipd_stop_auto_attach

  vidpids = (ENV["VIDPID"] || DEFAULT_VIDPIDS).downcase.split(",").map(&:strip)
  list = `powershell.exe -Command "usbipd list" 2>&1`
  connected = list.split(/^Persisted:/).first || ""

  targets = connected.lines.filter_map do |line|
    m = line.match(/^(\d+-\d+)\s+(\h{4}:\h{4})\s+(.+?)\s+(Not shared|Shared.*|Attached.*)\s*$/i)
    next nil unless m
    busid, vidpid, device, state = m.captures
    [busid, vidpid.downcase, device.strip, state.strip] if vidpids.include?(vidpid.downcase)
  end
  abort "No connected USB device matches VID:PID #{vidpids.join(', ')} (usbipd list)" if targets.empty?

  targets.each do |busid, vidpid, device, state|
    if state.start_with?("Attached")
      puts "#{busid} #{vidpid} (#{device}): detaching..."
      sh "powershell.exe -Command \"usbipd detach --busid #{busid}\""
    else
      puts "#{busid} #{vidpid} (#{device}): not attached, skipping"
    end
  end
end

desc "Detect and cache the correct serial port for #{EXPECTED_CHIP}"
task :"check-port" do
  ports = PROBE_PORTS.select { |p| File.exist?(p) }
  abort "No serial devices found in #{PROBE_PORTS}" if ports.empty?

  puts "Scanning ports for #{EXPECTED_CHIP}..."
  detected = nil

  ports.each do |port|
    print "  Probing #{port}... "
    docker_cmd = [
      "docker run --rm --privileged",
      "--device=#{port}",
      "-v /dev/bus/usb:/dev/bus/usb",
      IMAGE
    ].join(" ")

    output = `#{docker_cmd} esptool.py --port #{port} chip_id 2>&1`
    chip_match = output.match(/Detecting chip type\.\.\.\s*(\S+)/)
    if chip_match
      chip = chip_match[1]
      puts chip
      if chip == EXPECTED_CHIP
        detected = port
        break
      end
    else
      puts "no response"
    end
  end

  if detected
    File.write(PORT_CACHE_FILE, detected)
    puts "#{EXPECTED_CHIP} found on #{detected} (cached to #{PORT_CACHE_FILE})"
  else
    abort "ERROR: #{EXPECTED_CHIP} not found on any port"
  end
end

# The write speed. FLASH_BAUD wins; otherwise a CH34x bridge (CH340 on
# NARYAv3, CH343 on the P4-Nano) gets 115200 from the start -- at the rake
# default of 460800 a long write fails now and then on those, and 115200 has
# not (2026-11-15) -- and anything else idf.py's default (460800). The bridge
# is read from sysfs (USB vendor 1a86); when that cannot be read, the target
# decides (NARYAv3, NARYAv4).
def flash_baud(port)
  baud = ENV['FLASH_BAUD']
  return baud if baud && !baud.empty?
  ch34x_port?(port) ? "115200" : nil
end

def flash_baud_opt(port)
  baud = flash_baud(port)
  baud ? "-b #{baud}" : ''
end

def ch34x_port?(port)
  dev = File.basename(File.realpath(port)) rescue File.basename(port.to_s)
  ["device/../idVendor", "device/../../idVendor"].each do |rel|
    f = "/sys/class/tty/#{dev}/#{rel}"
    return File.read(f).strip.downcase == "1a86" if File.exist?(f)
  end
  %w[NARYAv3 NARYAv4].include?(ENV['FMRB_HW_TARGET'])
end

# Every flash task first checks that build/ was made with the options (the
# board among them) this run asks for (rakelib/build_options.rb): idf.py flash
# builds again with them first, and the other tasks write what build/ holds,
# so a build/ made for another board or with other options stops here,
# before the port is touched. Once per rake run (keep_home and app_sync go
# through flash and flash:app).
task :flash_options do
  esp32_options_guard!('flash', what: "flash")
end

# A board kept on the USB host PC (USB_HOST in .env, the board in local mode
# there: tools/remote_usb/README.md) is flashed there, at the host's own USB
# speed: the files the flash needs are copied over and esptool runs on the
# host (921600, then 460800 and 115200 if that fails; REMOTE_FLASH_BAUD= to
# start lower). The board is picked by BUSID= or by the chip of build/; a
# capture running there is paused and resumed. PORT= always means this PC.
# Like the other flash tasks it writes what build/ holds, without building.
def remote_flash_busid
  return nil if ENV["USB_HOST"].to_s.empty? || !ENV["PORT"].to_s.empty?
  require_relative "../tools/fmrb_remote_usb"
  FmrbRemoteUsb.target(chip: FmrbRemoteUsb.image_chip("build"), sel: ENV["BUSID"])
rescue FmrbRemoteUsb::Error => e
  warn "USB host: #{e.message}; flashing through this PC's port instead"
  nil
end

def remote_flash(busid, app_only:)
  baud = ENV["REMOTE_FLASH_BAUD"].to_s.empty? ? [] : ["--baud", ENV["REMOTE_FLASH_BAUD"]]
  sh "ruby", REMOTE_USB_TOOL, "flash", busid, "--build", "build", *(["--app-only"] if app_only), *baud
end

desc "Flash to ESP32 (FLASH_BAUD= overrides the speed; CH34x boards 115200, others 460800; " \
     "a board kept on the USB host PC is flashed there, BUSID= picks it)"
task :flash => :flash_options do
  if (busid = remote_flash_busid)
    remote_flash(busid, app_only: false)
    next
  end
  port = get_serial_port
  sh "#{DOCKER_CMD_PRIVILEGED} idf.py -p #{port} #{flash_baud_opt(port)} flash".gsub(/\s+/, ' ')
end

namespace :flash do
  # The storage image (and with it the device's /home) is not written, so this
  # is the loop for iterating on firmware code. It silently leaves the storage
  # partition stale: if flash/ or config/ changed, use the full `rake flash`.
  # PORT=/dev/ttyACMx flashes that port instead of the cached one (rake
  # regress:boot finds its board by VID:PID and passes it here).
  desc "Flash only the app partition (keeps storage incl. the device's /home; PORT= overrides .serial_port; a board kept on the USB host PC is flashed there)"
  task :app => :flash_options do
    if (busid = remote_flash_busid)
      remote_flash(busid, app_only: true)
      next
    end
    port = ENV['PORT'] && !ENV['PORT'].empty? ? ENV['PORT'] : get_serial_port
    sh "#{DOCKER_CMD_PRIVILEGED} idf.py -p #{port} #{flash_baud_opt(port)} app-flash".gsub(/\s+/, ' ')
  end

  # Flashing without losing the board's /home (doc/dev_remote_ctl/plan.md,
  # "the development build"; doc/remote_guard G0). The WiFi halves are
  # ../tools/fmrb_flash_keep.rb, shared with the MCP flash tool; they need a
  # development build on the board (FMRB_DEV_REMOTE_CTL) both before and after.
  # Build first (rake build:esp32): the storage tree sent or written is
  # build/storage_root as the last build left it.

  desc "Full flash that keeps the board's /home: back it up over WiFi (keys too, into ~/asterism_keys), flash, write it back, reboot (HOST=ip|fmruby-xxxxxx.local, BACKUP_DIR=)"
  task :keep_home => :flash_options do
    host = flash_keep_host
    flash_keep_need_storage_root
    dir = ENV['BACKUP_DIR'] && !ENV['BACKUP_DIR'].empty? ? ["--dir", File.expand_path(ENV['BACKUP_DIR'])] : []
    t0 = Time.now
    out = flash_keep_tool("prepare", host, "--storage-root", FLASH_KEEP_ROOT, *dir)
    backup = out[/^backup=(.+)$/, 1] or abort "the backup did not say where it went"
    name = out[/^name=(.+)$/, 1]
    t1 = Time.now
    Rake::Task[:flash].invoke
    t2 = Time.now
    flash_keep_tool("finish", host, "--dir", backup, *(name ? ["--name", name] : []))
    puts format("keep_home: backup %ds, flash %ds, write-back and reboot %ds; /home is saved in %s",
                t1 - t0, t2 - t1, Time.now - t2, backup)
  end

  # An app-only flash writes neither the partition table nor the P4's font
  # partition (doc/flash_layout F4), so first the board's are compared with
  # the build's; when they differ this stops and says to use keep_home.
  desc "App-only flash, then send what differs between build/storage_root and the board over WiFi; /home untouched; stops when the board's partition table or font image is not the build's; lists the system's files the build no longer has (HOST=, CONF=1 sends /etc/system_conf.toml too, PRUNE=1 deletes those files)"
  task :app_sync => :flash_options do
    host = flash_keep_host
    flash_keep_need_storage_root
    flash_keep_tool("layout", host, "--build", File.expand_path("build"))
    t0 = Time.now
    name = flash_keep_tool("name", host, fail_ok: true)[/^name=(.+)$/, 1]
    Rake::Task["flash:app"].invoke
    t1 = Time.now
    conf = ENV['CONF'] == "1" ? ["--conf"] : []
    # Files of the system's part (/usr, /help, /lib, /boot, /bin,
    # the /app folders the image has) that the new image does not
    # have are listed at the end; PRUNE=1 deletes them. /home, /app/usr,
    # /app/test, /mnt, /tmp, /var, /cache, /etc and what config/storage_exclude_common.txt and config/boards/<target>/storage_exclude.txt (the build's board)
    # leaves out are never touched (../tools/fmrb_rd_fs.rb).
    prune = ENV['PRUNE'] == "1" ? ["--prune"] : []
    flash_keep_tool("sync", host, "--storage-root", FLASH_KEEP_ROOT,
                    *(name ? ["--name", name] : []), *conf, *prune)
    puts format("app_sync: flash %ds, sync %ds", t1 - t0, Time.now - t1)
  end

  # The serial way, for a board WiFi does not bring back with an empty /home
  # (no /etc/wifi.toml in the image). The firmware answers files over its
  # console line (doc/archive/serial_fs): /home -- the WiFi password and the keys
  # included, serial being the owner's line -- and the installed apps in
  # /app/usr are copied off with tools/fmrb_serial_fs.rb, the board is fully
  # flashed, and once it boots /home and the apps are written back (an app
  # the new image has too stays the image's unless the board's was newer:
  # FmrbAppUsr there) and the board restarted so it reads its settings
  # again. BACKUP=dir writes that backup (a serial or a WiFi one) back instead
  # of copying off first.
  #
  # Firmware from before files over serial (3.2.0) cannot answer: READ_FLASH=1
  # takes the old way, the whole storage partition read with esptool, its
  # /home and /app/usr put into the new image with littlefs-python (in the
  # build's container; the apps by the same FmrbAppUsr rule) and that image
  # written. The first time, an app-only flash of
  # the new firmware (rake flash:app, storage untouched) is quicker: then
  # this task without READ_FLASH.
  desc "Full flash keeping /home and /app/usr over the serial line: copy them off (files over serial), flash, write them back, restart " \
       "(BACKUP=dir writes that backup back instead; BACKUP_DIR= where the copy goes; STORAGE_ONLY=1 writes only storage; " \
       "SERIAL_BAUD=auto|115200; PORT=; a board kept on the USB host PC goes there (BUSID=); READ_FLASH=1 the old way for firmware before 3.2.0, with DEVICE=<machine>-<mac>, READ_BAUD=)"
  task :keep_home_serial => :flash_options do
    if ENV['READ_FLASH'] == "1"
      flash_keep_serial_read_flash
      next
    end
    require "json"
    flash_keep_need_storage_root
    if (busid = remote_flash_busid)
      flash_keep_serial_on_host(busid)
      next
    end
    port = ENV['PORT'].to_s.empty? ? get_serial_port : ENV['PORT']
    serial = [RbConfig.ruby, FLASH_SERIAL_TOOL, "-p", port, "--baud", ENV['SERIAL_BAUD'].to_s.empty? ? "auto" : ENV['SERIAL_BAUD']]
    t0 = Time.now
    if ENV['BACKUP'].to_s.empty?
      dir = ENV['BACKUP_DIR'].to_s.empty? ? [] : [File.expand_path(ENV['BACKUP_DIR'])]
      # --image: an app the image has at the same version is not copied
      # (the write-back keeps the image's anyway, FmrbAppUsr.same_as_image?).
      out = flash_serial_run(*serial, "--wait", "60", "backup", "--image", File.expand_path(FLASH_KEEP_ROOT), *dir)
      backup = out[/^backup=(.+)$/, 1] or abort "the backup did not say where it went"
    else
      backup = File.expand_path(ENV['BACKUP'])
      abort "#{backup}/home is not a directory" unless File.directory?(File.join(backup, "home"))
    end
    t1 = Time.now
    if ENV['STORAGE_ONLY'] == "1"
      fa = JSON.parse(File.read("build/flasher_args.json"))
      offset = fa.dig("storage", "offset") or abort "build/flasher_args.json names no storage partition"
      sh "#{DOCKER_CMD_PRIVILEGED} esptool.py --chip #{fa.dig('extra_esptool_args', 'chip')} -p #{port} " \
         "-b #{flash_baud(port) || '460800'} --before default_reset --after hard_reset " \
         "write_flash #{offset} /project/build/storage.bin"
    else
      sh "#{DOCKER_CMD_PRIVILEGED} idf.py -p #{port} #{flash_baud_opt(port)} flash".gsub(/\s+/, ' ')
    end
    t2 = Time.now
    # The board boots with an empty /home: wait for it to answer, write the
    # backup back, then restart it so the WiFi settings and keys are read.
    flash_serial_run(*serial, "--wait", "90", "restore", backup)  # restarts the board when done
    puts format("keep_home_serial: backup %ds, flash %ds, write-back and restart %ds; /home and /app/usr are saved in %s",
                t1 - t0, t2 - t1, Time.now - t2, backup)
  end
end

FLASH_SERIAL_TOOL = File.expand_path("tools/fmrb_serial_fs.rb", PWD_)

# The arguments of a serial step's second try: the same step with the boot
# given at least 30 s to settle. The step may name its own --settle already
# (the write-back does); the longer of the two is passed once, as the tool
# refuses a repeated option (before 2026-12-08 it got both and stopped at
# its usage line).
def flash_keep_serial_retry_args(args)
  rest = args.dup
  settle = 30.0
  if (i = rest.index("--settle"))
    settle = [settle, rest[i + 1].to_f].max
    rest.slice!(i, 2)
  end
  ["--settle", format("%g", settle), *rest]
end

# keep_home_serial for a board kept on the USB host PC (local mode there,
# ../tools/fmrb_remote_usb.rb): the serial file tool runs on the host against
# its port, at the host's own USB speed. The backup is brought back into
# ~/asterism_keys/devices/<machine>-<mac>/ (or BACKUP_DIR=) and deleted on
# the host; for the write-back it goes over again and is deleted once more,
# whatever happens, so no keys stay there.
def flash_keep_serial_on_host(busid)
  require FLASH_SERIAL_TOOL
  abort "STORAGE_ONLY=1 is not done on the USB host PC; leave it out (a full flash)" if ENV['STORAGE_ONLY'] == "1"
  baud = ENV['SERIAL_BAUD'].to_s.empty? ? "auto" : ENV['SERIAL_BAUD']
  tool = File.basename(FLASH_SERIAL_TOOL)
  run_tool = lambda do |push, speed, *args|
    system("ruby", REMOTE_USB_TOOL, "run", busid, "--push", FLASH_SERIAL_TOOL, *push.flat_map { |p| ["--push", p] },
           "--", "ruby", tool, "-p", "{port}", "--baud", speed, *args)
  end
  power_cycle = lambda do
    return true if system("ruby", REMOTE_USB_TOOL, "power", "cycle", busid)

    warn "keep_home_serial: the USB power cycle of #{busid} failed; going on without it"
    false
  end
  # A serial step that fails is tried once more after a USB power cycle, at
  # 115200 and once the boot has settled: a line that went bad (the CH340
  # after an RTS reset, drops at 921600 while the board boots) stayed bad
  # until the port's power was cycled (2026-12-02).
  on_host = lambda do |push, *args|
    next if run_tool.call(push, baud, *args)

    warn "keep_home_serial: #{args.find { |a| %w[backup restore reboot].include?(a) }} failed; power-cycling #{busid} and trying once more at 115200"
    power_cycle.call
    run_tool.call(push, "115200", *flash_keep_serial_retry_args(args)) or
      abort "keep_home_serial: #{args.find { |a| %w[backup restore reboot].include?(a) }} failed twice on #{busid}"
  end
  host_rm = ->(rel) { sh "ruby", REMOTE_USB_TOOL, "work-rm", rel }
  t0 = Time.now
  if ENV['BACKUP'].to_s.empty?
    name = "home_backup_serial_#{Time.now.strftime('%Y%m%d-%H%M%S')}"
    keys = File.expand_path("~/asterism_keys/devices")
    FmrbSerialHome.private_mkdir(keys)
    incoming = File.join(keys, ".incoming-#{name}")
    # The host has no build: the image's apps go there as a list, so an app
    # the image has at the same version is not copied (FmrbAppUsr.same_as_image?).
    require "tmpdir"
    records_dir = Dir.mktmpdir("fmrb_image_apps")
    records = FmrbAppUsr.write_image_records(FLASH_KEEP_ROOT, File.join(records_dir, "image_apps.json"))
    begin
      on_host.call([records], "--wait", "60", "backup", "--image", File.basename(records), name)
      FmrbSerialHome.private_mkdir(incoming)
      sh "ruby", REMOTE_USB_TOOL, "pull", name, incoming
    ensure
      host_rm.call(name)
      host_rm.call(File.basename(records))
      FileUtils.rm_rf(records_dir)
    end
    got = File.join(incoming, name)
    manifest = JSON.parse(File.read(File.join(got, "manifest.json")))
    abort "the backup in #{got} is not complete" unless manifest["complete"]
    backup = if ENV['BACKUP_DIR'].to_s.empty?
               begin
                 File.join(File.dirname(FmrbSerialHome.default_dir(manifest, log: ->(s) { puts s })), name)
               rescue ArgumentError => e
                 abort "#{e.message}. Nothing was flashed; the backup is in #{got}: move it to " \
                       "~/asterism_keys/devices/<machine>-<mac>/ and run again with BACKUP=<where it went>"
               end
             else
               File.expand_path(ENV['BACKUP_DIR'])
             end
    FmrbSerialHome.private_mkdir(File.dirname(backup))
    abort "#{backup} already exists; the copy is left in #{got}" if File.exist?(backup)
    File.rename(got, backup)
    Dir.rmdir(incoming)
    system("chmod", "-R", "go-rwx", backup)
    puts "backup=#{backup}"
  else
    backup = File.expand_path(ENV['BACKUP'].chomp("/"))
    abort "#{backup}/home is not a directory" unless File.directory?(File.join(backup, "home"))
  end
  t1 = Time.now
  remote_flash(busid, app_only: false)
  # The flash ends with esptool's RTS reset, which restarts the S3 but not
  # the USB-serial bridge; on the NARYA v3 (CH340) the board then got what
  # the PC sent a couple of lines late and never answered the write-back,
  # until its USB port was power-cycled (2026-12-02). So the port is
  # power-cycled here (uhubctl on the host), and the write-back waits for
  # the first boot (fresh storage: a long, busy one) to settle.
  power_cycle.call
  t2 = Time.now
  name = File.basename(backup)
  begin
    # restore restarts the board when it has written /home back.
    on_host.call([backup], "--wait", "90", "--settle", "40", "restore", name)
  ensure
    host_rm.call(name)
  end
  puts format("keep_home_serial (USB host PC, board %s): backup %ds, flash %ds, write-back and restart %ds; " \
              "/home and /app/usr are saved in %s", busid, t1 - t0, t2 - t1, Time.now - t2, backup)
end

# Run the serial file tool, its output shown as it comes and returned.
def flash_serial_run(*cmd)
  out = +""
  IO.popen(cmd, err: [:child, :out]) do |io|
    io.each_line { |l| print l; out << l }
  end
  return out if $?.success?
  abort "fmrb_serial_fs.rb #{cmd[cmd.index('--wait') + 2]} failed (exit #{$?.exitstatus}" \
        "#{$?.exitstatus == 3 ? ': no answer; firmware before 3.2.0 needs READ_FLASH=1' : ''})"
end

# keep_home_serial for firmware without files over serial (before 3.2.0): the
# storage partition read with esptool (or the /home of a backup, BACKUP=),
# opened with littlefs-python, its /home put into the new storage tree and its
# installed apps (/app/usr, kept in the backup's app_usr) put in by
# FmrbAppUsr's rule (an app the new image has too stays the image's unless the
# board's was newer), and that image written in place of build/storage.bin. Everything in the
# container the build uses, with the build's own littlefs venv. Slow (8 MB at
# the ROM's speed) and fragile over usbip.
def flash_keep_serial_read_flash
  require "json"
  require "fileutils"
  require FLASH_SERIAL_TOOL # FmrbAppUsr: which apps are kept and which copy wins
  flash_keep_need_storage_root
  fa = JSON.parse(File.read("build/flasher_args.json"))
  offset = fa.dig("storage", "offset") or abort "build/flasher_args.json names no storage partition"
  chip = fa.dig("extra_esptool_args", "chip")
  size = File.size("build/storage.bin")
  name_max = File.read("sdkconfig")[/^CONFIG_LITTLEFS_OBJ_NAME_LEN=(\d+)/, 1] || "64"
  port = ENV['PORT'] && !ENV['PORT'].empty? ? ENV['PORT'] : get_serial_port
  old_umask = File.umask(0o077)
  if ENV['BACKUP'] && !ENV['BACKUP'].empty?
    dir = File.expand_path(ENV['BACKUP'])
    home_rel = "home"
    abort "#{dir}/home is not a directory" unless File.directory?(File.join(dir, home_rel))
  else
    dir = flash_keep_serial_dir
    FileUtils.mkdir_p(dir, mode: 0o700)
    read_baud = ENV['READ_BAUD'] && !ENV['READ_BAUD'].empty? ? ENV['READ_BAUD'] : "460800"
    # The storage partition is read where the board's own partition table
    # puts it, not where the build's does: the two differ when the table
    # changed (the P4's in doc/archive/launcher_curation L5b moved storage from
    # 0x800000 to 0x900000 and shrank it).
    sh "#{flash_keep_docker_priv(dir)} esptool.py --chip #{chip} -p #{port} -b #{read_baud} " \
       "read_flash 0x8000 0xc00 /backup/partition-table.bin"
    read_offset, read_size = flash_keep_board_storage(File.join(dir, "partition-table.bin"))
    puts "keep_home_serial: the board's storage is at 0x#{read_offset.to_s(16)}, 0x#{read_size.to_s(16)} bytes"
    sh "#{flash_keep_docker_priv(dir)} esptool.py --chip #{chip} -p #{port} -b #{read_baud} " \
       "read_flash 0x#{read_offset.to_s(16)} 0x#{read_size.to_s(16)} /backup/storage.bin"
    sh "#{flash_keep_docker_lfs(dir)} extract --block-size=4096 --name-max=#{name_max} " \
       "/backup/storage.bin /backup/extract"
    home_rel = "extract/home"
    FileUtils.mkdir_p(File.join(dir, home_rel))
    flash_keep_extract_apps(File.join(dir, "extract"), File.join(dir, FmrbAppUsr::LOCAL),
                            FmrbAppUsr.image_records(FLASH_KEEP_ROOT))
  end
  merged = File.join(dir, "merged_root")
  FileUtils.rm_rf(merged)
  FileUtils.cp_r(FLASH_KEEP_ROOT, merged)
  FileUtils.rm_rf(File.join(merged, "home"))
  FileUtils.cp_r(File.join(dir, home_rel), File.join(merged, "home"))
  r = FmrbAppUsr.merge_tree(File.join(dir, FmrbAppUsr::LOCAL), merged)
  puts "keep_home_serial: /app/usr put in the new image: #{r[:app_restored].join(', ')}" unless r[:app_restored].empty?
  puts "keep_home_serial: kept the new image's copy (the board's was not newer): #{r[:app_kept_image].join(', ')}" unless r[:app_kept_image].empty?
  sh "#{flash_keep_docker_lfs(dir)} create /backup/merged_root /backup/storage_keep_home.bin " \
     "--fs-size=#{size} --name-max=#{name_max} --block-size=4096"
  baud = flash_baud(port) || "460800"
  if ENV['STORAGE_ONLY'] == "1"
    sh "#{flash_keep_docker_priv(dir)} esptool.py --chip #{chip} -p #{port} -b #{baud} " \
       "--before default_reset --after hard_reset write_flash #{offset} /backup/storage_keep_home.bin"
  else
    args = File.read("build/flash_args").lines.map do |l|
      l.split.first == offset ? "#{offset} /backup/storage_keep_home.bin\n" : l
    end
    File.write(File.join(dir, "flash_args_keep_home"), args.join)
    sh "#{flash_keep_docker_priv(dir, workdir: '/project/build')} esptool.py --chip #{chip} -p #{port} " \
       "-b #{baud} --before default_reset --after hard_reset write_flash @/backup/flash_args_keep_home"
  end
  system("chmod", "-R", "go-rwx", dir)
  puts "keep_home_serial: done; the storage image read, the merged tree and the image written are in #{dir}"
ensure
  File.umask(old_umask) if old_umask
end

# The installed apps of a storage image extracted with littlefs-python
# (extract/app/usr) into the backup's app_usr, the layout of the serial and
# WiFi backups; the hidden names (an install cut short, .keep) left out, and
# so are the apps the new image has at the same app_id and version (image:
# FmrbAppUsr.image_records; the merge would keep the image's anyway).
def flash_keep_extract_apps(extract, apps, image = nil)
  FileUtils.mkdir_p(apps, mode: 0o700)
  src = File.join(extract, FmrbAppUsr::ROOT.delete_prefix("/"))
  return unless File.directory?(src)
  Dir.children(src).select { |n| FmrbAppUsr.kept_name?(n) }.sort.each do |n|
    FileUtils.rm_rf(File.join(apps, n))
    from = File.join(src, n)
    if image && File.directory?(from)
      rec = FmrbAppUsr.record_of(n, Dir.children(from), ->(f) { File.read(File.join(from, f)) })
      next if FmrbAppUsr.same_as_image?(n, rec, image)
    end
    FileUtils.cp_r(from, File.join(apps, n))
  end
end

# The storage partition's [offset, size] in a partition table read off a
# board: ESP-IDF's binary table, 32-byte entries (magic 0xAA50, type,
# subtype, offset, size, label[16], flags) ended by the MD5 entry or erased
# flash (tools/fmrb_flash_keep.rb reads the build's the same way).
def flash_keep_board_storage(path)
  File.binread(path).scan(/.{32}/mn).each do |e|
    magic, _type, _sub, off, size, label = e.unpack("vCCVVZ16")
    break unless magic == 0x50AA
    return [off, size] if label == "storage"
  end
  abort "the board's partition table (#{path}) has no storage partition"
end

FLASH_KEEP_ROOT = "build/storage_root"
FLASH_KEEP_TOOL = File.expand_path("../tools/fmrb_flash_keep.rb", PWD_)

def flash_keep_host
  host = ENV['HOST'] || ENV['IP']
  abort "say which board: HOST=<ip> or HOST=fmruby-xxxxxx.local (its WiFi address)" if host.nil? || host.empty?
  host
end

def flash_keep_need_storage_root
  return if File.directory?(FLASH_KEEP_ROOT) && File.exist?("build/flasher_args.json")
  abort "no ESP32 build here (#{FLASH_KEEP_ROOT}, build/flasher_args.json): rake build:esp32 first"
end

# Run the WiFi tool, its output shown as it comes and returned. Exit 3 is
# "the board did not come back on WiFi"; the tool has said what to do.
def flash_keep_tool(cmd, *args, fail_ok: false)
  out = +""
  IO.popen([RbConfig.ruby, FLASH_KEEP_TOOL, cmd, *args], err: [:child, :out]) do |io|
    io.each_line { |l| print l; out << l }
  end
  return out if $?.success? || fail_ok
  abort "fmrb_flash_keep.rb #{cmd} failed (exit #{$?.exitstatus})"
end

# Where the serial way keeps what it read: next to the WiFi backups.
def flash_keep_serial_dir
  return File.expand_path(ENV['BACKUP_DIR']) if ENV['BACKUP_DIR'] && !ENV['BACKUP_DIR'].empty?
  device = ENV['DEVICE']
  if (device.nil? || device.empty?) && ENV['HOST'] && !ENV['HOST'].empty?
    out = flash_keep_tool("name", ENV['HOST'], fail_ok: true)
    mac = out[/^name=\S*-(\h{6})$/, 1]
    machine = { "NARYAv4" => "p4nano", "NARYAv3" => "naryav3" }.fetch(ENV['FMRB_HW_TARGET'], ENV['FMRB_HW_TARGET'].to_s.downcase)
    device = "#{machine}-#{mac}" if mac
  end
  abort "say where the image goes: BACKUP_DIR=<dir>, or DEVICE=<machine>-<MAC last 3> " \
        "(e.g. p4nano-xxxxxx) for ~/asterism_keys/devices/<DEVICE>/" if device.nil? || device.empty?
  File.expand_path("~/asterism_keys/devices/#{device}/home_backup_serial_#{Time.now.strftime('%Y%m%d-%H%M%S')}")
end

def flash_keep_docker_priv(dir, workdir: nil)
  w = workdir ? "-w #{workdir}" : ""
  DOCKER_CMD_PRIVILEGED.sub(/ #{Regexp.escape(IMAGE)}\z/, " -v #{dir}:/backup #{w} #{IMAGE}")
end

def flash_keep_docker_lfs(dir)
  ["docker run --rm", USER_OPT, "-e HOME=/tmp", "-v #{PWD_}:/project", "-v #{dir}:/backup",
   "--entrypoint /project/build/littlefs_py_venv/bin/littlefs-python", IMAGE].join(" ")
end

desc "Check ESP32 HW"
task :check do
  sh "#{DOCKER_CMD_PRIVILEGED} esptool.py -p #{get_serial_port} flash_id"
end

desc "Open menuconfig"
task :menuconfig do
  term = ENV['TERM'] || 'xterm-256color'
  docker_cmd_interactive = [
    "docker run --rm -it",
    USER_OPT,
    "-e HOME=/tmp",
    "-e TERM=#{term}",
    "-v #{PWD_}:/project",
    IMAGE
  ].join(" ")
  sh "#{docker_cmd_interactive} idf.py menuconfig"
end


desc "Serial monitor"
task :monitor do
  sh "#{DOCKER_CMD_INTERACTIVE} idf.py -p #{get_serial_port} monitor"
end
