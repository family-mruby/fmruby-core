# rakelib/build.rake
# Firmware builds (Linux sim / ESP32) and the build-artifact clean tasks.
# Part of the Rakefile split: shared constants, helper defs, and the
# docker command strings live in the top-level Rakefile, which Rake
# loads before every file in rakelib/.
#
# The two builds live side by side, so switching between them costs no
# rebuild:
#   build-linux/   the Linux sim (its sdkconfig is build-linux/sdkconfig; it
#                  uses no managed component, CMakeLists.txt)
#   build/         the ESP32 firmware (sdkconfig at the top, as idf.py expects;
#                  the generated /etc files of its storage image in
#                  build/fmrb_etc, not in flash/etc, which is the sim's)
# and so do their Spinel programs (main/ruby/spinel/gen/linux and gen/esp32,
# rakelib/spinel.rake).
# Each Linux build stamps the sources it was made from (tools/build_stamp.rb),
# and the starters refuse a stale one.
require_relative "../tools/build_stamp"
# The ESP32 build's options and their guard (doc/api_fixes F9).
require_relative "build_options"

LINUX_BUILD_DIR = 'build-linux'
LINUX_SDKCONFIG = "#{LINUX_BUILD_DIR}/sdkconfig"
# The ESP32 build's generated /etc (system_conf, services, secrets, wifi,
# associations): staged here by rake build:esp32 and laid over the copy of
# flash/ by the storage_staging target (CMakeLists.txt). flash/etc holds the
# sim's, which it reads live.
ESP32_ETC_DIR = 'build/fmrb_etc'
# The files of flash/ the ESP32 storage image is made from (one path per
# line, relative to flash/): the ones git tracks, and the ones rake setup
# generates there from tracked sources (STORAGE_GENERATED_DIRS). Written by
# build:esp32 on the host -- the build container has no git -- and read by
# the storage_staging target (cmake/storage_copy_list.cmake). Nothing else in
# flash/ reaches an image: the simulator's /home, the apps the store put in
# /app/usr, flash/cache and flash/data are this checkout's own
# (doc/headless_s3/report/ms3.md). flash_local/ and config/boards/<board>/
# storage/ are laid over it as before.
ESP32_STORAGE_LIST = 'build/fmrb_storage_files.txt'
# What rake setup writes into flash/ (gitignored, made from tracked sources:
# the editor's F1 help from sig/, Asterism's ROS 2 types and Transfer from the
# pinned asterism checkout). A clean checkout's image has always carried them.
STORAGE_GENERATED_DIRS = ['flash/help', ASTERISM_MSGS_DIR, ASTERISM_TRANSFER_DIR].freeze

def write_storage_file_list(path = ESP32_STORAGE_LIST)
  rm_f path
  out = IO.popen(%w[git ls-files -z -- flash], err: File::NULL, &:read)
  unless $?.success?
    warn "storage: git ls-files failed (not a git checkout?); the image takes the whole of flash/, " \
         "files outside git included"
    return
  end
  files = out.split("\0").select { |f| File.file?(f) }
  STORAGE_GENERATED_DIRS.each do |dir|
    files.concat(Dir.glob("#{dir}/**/*", File::FNM_DOTMATCH).select { |f| File.file?(f) })
  end
  files = files.map { |f| f.delete_prefix('flash/') }.uniq.sort
  File.write(path, files.join("\n") + "\n")
  puts "storage: #{files.size} files of flash/ for the image (#{path})"
end

# idf.py arguments that put the Linux build in its own place.
LINUX_IDF_ARGS = "-B #{LINUX_BUILD_DIR} -DSDKCONFIG=#{LINUX_SDKCONFIG} " \
                 "-DSDKCONFIG_DEFAULTS=config/boards/linux/sdkconfig.defaults"

# Developer's tts key (doc/user_extension/voice/report/secrets.md). A reflash
# rewrites the storage image and with it /home, which kept wiping a key the
# user had typed into /home -- so a dev build bakes the key into a GENERATED
# /etc/secrets.toml, read by tts.rb after the user's own /home/secrets.toml.
# It is a file of its own, not a line in /etc/services.toml, because the
# remote file services refuse to hand out secrets.toml (fmrb_secret_path.c)
# while the service list stays readable. The key lives outside the repo in
# ~/.openai_key, like config/wifi.toml; the generated file is gitignored and
# checked to be untracked before anything is written. Never on CI: that is
# where release firmware is built. The key's value is never printed.
DEV_SECRETS_TOML = 'flash/etc/secrets.toml'

def write_dev_secrets(path = DEV_SECRETS_TOML)
  # Refuse outright if git would pick the file up: a tracked or unignored
  # secrets file is exactly how a key ends up on GitHub.
  if system('git', 'ls-files', '--error-unmatch', path, out: File::NULL, err: File::NULL)
    abort "secrets: #{path} is tracked by git; remove it from the index (git rm --cached) before building"
  end
  unless system('git', 'check-ignore', '-q', path)
    abort "secrets: #{path} is not gitignored; add it to .gitignore before building"
  end
  # Always start from nothing, so a key removed from ~/.openai_key does not
  # linger in an old generated file.
  rm_f path
  return if ENV['CI']
  key_file = File.expand_path('~/.openai_key')
  return unless File.exist?(key_file)
  key = File.read(key_file).strip
  return if key.empty?
  if key =~ /["\\\s]/
    abort "secrets: ~/.openai_key holds a quote, backslash or space; it should be the key alone"
  end
  File.open(path, File::WRONLY | File::CREAT | File::TRUNC, 0o600) do |f|
    f.puts "# Written by rake from ~/.openai_key (dev build only, not in git)."
    f.puts "# Your own key goes in /home/secrets.toml on the board, same shape."
    f.puts "[openai]"
    f.puts "api_key = \"#{key}\""
  end
  puts "secrets: api_key from ~/.openai_key written to #{path} (gitignored)"
end

# tts.rb reads its key from secrets.toml only, so an api_key line in the
# service list does nothing but leak: the remote file services hand that file
# to anyone who asks. Stop the build if config/services.toml ever gets one.
def check_services_toml_has_no_key(path = 'flash/etc/services.toml')
  return unless File.exist?(path)
  if File.readlines(path).any? { |l| l =~ /^\s*api_key\s*=/ }
    abort "secrets: #{path} has an api_key line; keys belong in secrets.toml, not the service list"
  end
end

def stage_services(modern, etc = 'flash/etc')
  services = "#{etc}/services.toml"
  secrets = "#{etc}/secrets.toml"
  if modern
    cp 'config/services.toml', services, verbose: true
    check_services_toml_has_no_key(services)
    write_dev_secrets(secrets)
  else
    rm_f services
    rm_f secrets
  end
end

# libmruby is rebuilt only when its .a is missing (the custom command in
# components/picoruby-esp32/CMakeLists.txt), which is why lib/ edits want
# `rake clean`. Say so when the last stamp shows lib/ has moved since.
def warn_libmruby_left_behind(now)
  prev = FmrbBuildStamp.read(LINUX_BUILD_DIR)
  return unless prev
  lib_a = 'components/picoruby-esp32/picoruby/build/family-mruby-linux/lib/libmruby.a'
  return unless File.exist?(lib_a)
  res = FmrbBuildStamp.check(ROOT_DIR, :linux, LINUX_BUILD_DIR)
  libs = res[:files].select { |f| f.start_with?('lib/') }
  return if libs.empty?
  newer = libs.select { |f| File.exist?(f) && File.mtime(f) > File.mtime(lib_a) }
  return if newer.empty?
  warn "build:linux: lib/ changed since libmruby was built (#{newer.first(3).join(', ')}" \
       "#{newer.size > 3 ? ', ...' : ''}); it is not rebuilt by itself -- run `rake clean` first if those go into libmruby"
end

# The options this run asks of an ESP32 build (the Rakefile's ENV after .env
# and the board defaults), and the guard against a build/ made with others
# (rakelib/build_options.rb): build:esp32 and the flash tasks
# (rakelib/device.rake) run it before anything else. BUILD_OPTS_OK=1 goes on
# with a warning.
def esp32_build_options = FmrbBuildOptions.current(ENV, IMAGE)

def esp32_options_guard!(task, what: "build")
  msg = FmrbBuildOptions.refusal('build', esp32_build_options, what: what, task: task)
  return unless msg
  abort msg unless ENV[FmrbBuildOptions::OVERRIDE] == '1'
  warn "#{msg.lines.first.chomp}\n#{msg.lines[1..].take_while { |l| l.start_with?('  ') }.join}" \
       "#{task}: going on anyway (#{FmrbBuildOptions::OVERRIDE}=1)"
end

# libmruby is outside build/ (picoruby/build/esp32, esp32p4), so a build/
# removed by hand leaves the old one behind and the next build links it with
# an app made for other options. Its record of the options sits beside it;
# one that differs (or an unrecorded libmruby under a fresh build/) is removed
# here and made again by the build. The checkpoint table of the chip is made
# from the same gems and goes with it.
def esp32_libmruby_check!(hw_target)
  name = FmrbBuildOptions.libmruby_name(hw_target)
  lib_dir = File.join(PICORUBY_BUILD_DIR, name)
  now = esp32_build_options
  case FmrbBuildOptions.libmruby_action(lib_dir, now, FmrbBuildOptions.configured?('build'))
  when :remake
    puts "build:esp32: #{lib_dir} was made with other build options (or by a build/ that is gone); making it again"
    rm_rf lib_dir
    rm_rf File.join(PICORUBY_BUILD_DIR, "ckpt-table-#{name}")
  when :adopt
    File.write(File.join(lib_dir, FmrbBuildOptions::FILE), JSON.pretty_generate(now) + "\n")
  end
end

# Beside libmruby once the build has made it (esp32_libmruby_check! reads it).
def esp32_libmruby_record!(hw_target)
  lib_dir = File.join(PICORUBY_BUILD_DIR, FmrbBuildOptions.libmruby_name(hw_target))
  return unless Dir.exist?(lib_dir)
  File.write(File.join(lib_dir, FmrbBuildOptions::FILE), JSON.pretty_generate(esp32_build_options) + "\n")
end

namespace :build do
  desc "Linux target build (dev/test). FMRB_KERNEL_ENGINE=spinel swaps the kernel."
  task :linux => :setup do
    # Copy Linux-specific system config. A Modern (P4) HW target gets the
    # Modern-sized sim (426x240) so its UI can be checked here; Retro keeps
    # 320x240. Note that graphics-audio applies a changed framebuffer size on
    # the next boot, so the first sim run after switching targets still comes
    # up at the previous size.
    linux_conf = MODERN_HW_TARGETS.include?(HW_TARGET) ?
                   'config/boards/linux_p4/system_conf.toml' :
                   'config/boards/linux/system_conf.toml'
    cp linux_conf, 'flash/etc/system_conf.toml', verbose: true
    # Factory copy, never written at runtime: the kernel boots from this when
    # /etc/system_conf.toml is unreadable (e.g. power lost mid-save).
    cp linux_conf, 'flash/etc/system_conf.factory.toml', verbose: true

    # System service list (doc/user_extension/services). Same shape as
    # system_conf: config/ is the source, flash/etc/ is generated. Modern only,
    # and a stale copy is removed so a simulator switched back to Retro stands
    # in for a machine that has no services.
    stage_services(MODERN_HW_TARGETS.include?(HW_TARGET))

    # File associations (doc/user_extension/assoc). Both machines have this
    # one -- unlike services, opening a file is not Modern-only.
    cp 'config/associations.toml', 'flash/etc/associations.toml', verbose: true

    # Spinel engine(s): pre-generate the C on the host (the compiler is not
    # available inside the docker build) and forward the engine(s) into the build.
    # Always true, matching FMRB_ANY_SPINEL in main/CMakeLists.txt: the gems
    # that are Spinel-only (SpinelHello, raycast) name their generated C in
    # COMPONENT_SRCS unconditionally, so skipping generation here would fail
    # the cmake configure rather than build something smaller.
    any_spinel = FMRB_KERNEL_ENGINE == 'spinel' || FMRB_APP_ENGINE_DESKTOP == 'spinel' ||
                 FMRB_APP_ENGINE_EDITOR == 'spinel' || FMRB_FFT_SPINEL || true
    # Into main/ruby/spinel/gen/linux, the sim's own (the ESP32 build has
    # gen/esp32), so switching between the two generates nothing.
    spinel_gen!('linux') if any_spinel

    # The sources this build is made from, taken before it starts: a file
    # changed while it runs makes the build stale, as it should.
    stamp_state = FmrbBuildStamp.state(ROOT_DIR, :linux)
    warn_libmruby_left_behind(stamp_state)

    unless File.exist?("#{LINUX_BUILD_DIR}/CMakeCache.txt")
      Rake::Task['set_target:linux'].invoke
    end
    # Which machine the sim stands in for. Reaches the C as
    # FMRB_HW_FAMILY_MODERN (fmrb_hw_defines.cmake) and Ruby as
    # FmrbConst::HW_FAMILY, so a Modern sim has Modern's fonts and a Retro
    # sim has Retro's.
    hw_family = MODERN_HW_TARGETS.include?(HW_TARGET) ? 'modern' : 'retro'
    sh "#{DOCKER_CMD} bash -c 'export IDF_TARGET=linux && idf.py --preview #{LINUX_IDF_ARGS} -DFMRB_HW_FAMILY=#{hw_family} -DCMAKE_BUILD_TYPE=Debug build'"
    # The guard believes the ELF header, not this task's word: a Linux build
    # dir that somehow holds another ISA must not be stamped as good.
    elf = "#{LINUX_BUILD_DIR}/fmruby-core.elf"
    machine = File.exist?(elf) ? File.binread(elf, 20)[18, 2].unpack1('v') : nil
    abort "build:linux: #{elf} is not an x86-64 ELF (e_machine #{machine.inspect})" unless machine == 0x3E
    FmrbBuildStamp.write(ROOT_DIR, :linux, LINUX_BUILD_DIR, state: stamp_state,
                         options: { 'hw_family' => hw_family, 'hw_target' => HW_TARGET,
                                    'kernel' => FMRB_KERNEL_ENGINE, 'editor' => FMRB_APP_ENGINE_EDITOR,
                                    'desktop' => FMRB_APP_ENGINE_DESKTOP })
    puts "Linux build complete (#{hw_family}): #{elf}. Start it with the sim tools (sim_up, tools/dev_run_check.sh)."
  end

  # Before :setup, so a refused build starts nothing.
  task :esp32_options do
    esp32_options_guard!('build:esp32')
  end

  desc "ESP32(S3) build (stops when build/ was made with other build options: rake clean_all first)"
  task :esp32 => [:esp32_options, :setup] do
    hw_target = ENV['FMRB_HW_TARGET'] || ''
    esp32_libmruby_check!(hw_target)
    if ENV['PICORB_DEBUG']
      warn "build:esp32: PICORB_DEBUG is set, but the ESP32 build does not take it " \
           "(it is not passed into the build container; the firmware is the normal one)"
    end

    # Select sdkconfig.defaults based on HW target
    # All configs are under config/ directory
    hw_config = {
      'ATOM_DISPLAY' => { chip: 'n8r8', sdkconfig: 'config/boards/atom_display/sdkconfig.defaults',
                          system_conf: 'config/boards/atom_display/system_conf.toml' },
      # Family mruby Modern (ESP32-P4). TAB5 = M5Stack Tab5 (current dev
      # board); NARYAv4 = the dedicated P4 board being designed, brought up on
      # a Waveshare ESP32-P4-Nano + Olimex MIPI-HDMI. The two share the
      # partition table (both 16MB) but not the chip revision or the C6 wiring,
      # so they get their own sdkconfig/system_conf pair each.
      # cmake/check_storage_inputs.cmake mirrors this table -- change both.
      'TAB5'         => { chip: 'esp32p4', sdkconfig: 'config/boards/tab5/sdkconfig.defaults',
                          system_conf: 'config/boards/tab5/system_conf.toml' },
      'NARYAv4'      => { chip: 'esp32p4', sdkconfig: 'config/boards/naryav4/sdkconfig.defaults',
                          system_conf: 'config/boards/naryav4/system_conf.toml' },
      # M5Stack CoreP4X: the P4-Nano's chip revision and partitions, a 480x480
      # square touch panel (doc/corep4x/).
      'COREP4X'      => { chip: 'esp32p4', sdkconfig: 'config/boards/corep4x/sdkconfig.defaults',
                          system_conf: 'config/boards/corep4x/system_conf.toml' },
      # M5Stack AtomS3R (ESP32-S3, 8MB flash): draws on its own 128x128 LCD
      # and runs one app (doc/headless_s3/).
      'ATOMS3R'      => { chip: 'esp32s3', sdkconfig: 'config/boards/atoms3r/sdkconfig.defaults',
                          system_conf: 'config/boards/atoms3r/system_conf.toml' },
      # M5Stack StickS3 (ESP32-S3, 8MB flash): the AtomS3R's shape with a
      # 135x240 LCD. Same chip and partitions, so the same sdkconfig defaults
      # (which name config/boards/atoms3r/partitions.csv).
      'STICKS3'      => { chip: 'esp32s3', sdkconfig: 'config/boards/atoms3r/sdkconfig.defaults',
                          system_conf: 'config/boards/sticks3/system_conf.toml' },
      # M5Stack StopWatch (ESP32-S3, 16MB flash): the same shape with a round
      # 466x466 AMOLED (doc/stopwatch_timer/). Its own partitions.
      'STOPWATCH'    => { chip: 'esp32s3', sdkconfig: 'config/boards/stopwatch/sdkconfig.defaults',
                          system_conf: 'config/boards/stopwatch/system_conf.toml' },
      # M5Stack StackChan (K151, a CoreS3: ESP32-S3, 16MB flash, quad PSRAM):
      # the same shape with a 320x240 LCD (doc/stackchan/).
      'STACKCHAN'    => { chip: 'esp32s3', sdkconfig: 'config/boards/stackchan/sdkconfig.defaults',
                          system_conf: 'config/boards/stackchan/system_conf.toml' },
    }
    default_sdkconfig = 'config/boards/naryav3/sdkconfig.defaults'
    default_system_conf = 'config/boards/naryav3/system_conf.toml'

    sdkconfig_path = default_sdkconfig
    system_conf_path = default_system_conf
    if hw_config.key?(hw_target)
      cfg = hw_config[hw_target]
      sdkconfig_path = cfg[:sdkconfig]
      system_conf_path = cfg[:system_conf]
      # A P4-Nano whose C6 runs esp-hosted 2.12 (doc/wifi_latency): the
      # component line changes with it (the top-level CMakeLists.txt).
      if hw_target == 'NARYAv4' && ENV['FMRB_HOSTED2'] == '1'
        sdkconfig_path = 'config/boards/naryav4/sdkconfig.hosted2.defaults'
        system_conf_path = 'config/boards/naryav4/system_conf.hosted2.toml'
      end
      puts "HW target: #{hw_target} (#{cfg[:chip]})"
    end

    # Spinel engine(s): pre-generate the C on the host (compiler is not in the
    # docker build) with PLATFORM=esp32 so ESP32-only branches (RTC HW etc.) are
    # compiled. Mirrors build:linux; without this the esp32 build used a manually
    # gen'd (or stale linux) combined.
    # Always true, matching FMRB_ANY_SPINEL in main/CMakeLists.txt: the gems
    # that are Spinel-only (SpinelHello, raycast) name their generated C in
    # COMPONENT_SRCS unconditionally, so skipping generation here would fail
    # the cmake configure rather than build something smaller.
    any_spinel = FMRB_KERNEL_ENGINE == 'spinel' || FMRB_APP_ENGINE_DESKTOP == 'spinel' ||
                 FMRB_APP_ENGINE_EDITOR == 'spinel' || FMRB_FFT_SPINEL || true
    # Into main/ruby/spinel/gen/esp32, this build's own (the sim has gen/linux).
    spinel_gen!('esp32') if any_spinel

    # main/CMakeLists.txt selects the engine from $ENV{} INSIDE the container (a
    # -D value would be overwritten by set(... "$ENV{...}")), and it falls back to
    # mruby when the variable is absent. The host-side spinel:gen above still
    # writes the combined .c in that case, so the build log reads as a successful
    # Spinel build while cmake quietly leaves the generated .c out of
    # COMPONENT_SRCS. ENGINE_ENV_OPTS puts the selection on the container itself,
    # which covers this build and every other idf.py call (flash re-configures).

    # The devices carry mruby-checkpoint (doc/checkpoint F6; the S3 too,
    # report/f6_s3.md): the baseline's table is made here on the host from
    # the same gems (tmp/ckpt_table/<board>/) and main/CMakeLists.txt links
    # it. Made again only when the host libmruby or the gem ports changed.
    Rake::Task['checkpoint:table'].invoke

    # The P4's Japanese font image (doc/flash_layout F4): made here on the
    # host, before the configure that looks for it (the top-level
    # CMakeLists.txt). Written only when it changes.
    if cfg && cfg[:chip] == 'esp32p4' && FMRB_FONT_JA
      Rake::Task['font_ja:image'].invoke
    end

    # set-target must also receive SDKCONFIG_DEFAULTS so sdkconfig is generated
    # correctly (it runs the first cmake configure), and the board, which
    # decides the esp-hosted line and so the components (and Kconfig) that
    # configure sees (the top-level CMakeLists.txt).
    unless File.exist?('build/CMakeCache.txt')
      target_opt = hw_target.empty? ? '' : " -DFMRB_HW_TARGET=#{hw_target}"
      sh "#{DOCKER_CMD} idf.py -DSDKCONFIG_DEFAULTS=\"#{sdkconfig_path}\"#{target_opt} set-target #{ESP_CHIP}"
    end

    # The storage image's generated /etc, into the build (ESP32_ETC_DIR):
    # flash/etc holds the sim's, which it reads live, so a board build no
    # longer overwrites them and the sim build stays usable beside it.
    # Started from nothing every time, so a file a board does not get (the
    # service list on Retro, wifi.toml when config/ has none) is not left
    # over from another board.
    etc = ESP32_ETC_DIR
    rm_rf etc
    mkdir_p etc
    # The HW-specific system_conf.toml, plus the factory copy the kernel
    # falls back to when the live file is unreadable.
    cp system_conf_path, "#{etc}/system_conf.toml", verbose: true
    cp system_conf_path, "#{etc}/system_conf.factory.toml", verbose: true

    # System service list (doc/user_extension/services), generated the same
    # way as system_conf above. Modern only; the storage image drops the rest
    # of the service files for Retro (top-level CMakeLists).
    stage_services(MODERN_HW_TARGETS.include?(hw_target), etc)

    # File associations (doc/user_extension/assoc), both machines.
    cp 'config/associations.toml', "#{etc}/associations.toml", verbose: true

    # WiFi credentials (P4 via the C6, S3 native): config/wifi.toml is kept
    # out of git (see config/wifi.toml.example). Copied into the flash image
    # only when present. wifi_p4.toml is the pre-rename fallback.
    if File.exist?('config/wifi.toml')
      cp 'config/wifi.toml', "#{etc}/wifi.toml", verbose: true
    elsif File.exist?('config/wifi_p4.toml')
      warn 'config/wifi_p4.toml is deprecated; rename it to config/wifi.toml'
      cp 'config/wifi_p4.toml', "#{etc}/wifi.toml", verbose: true
    end

    # The files of flash/ that go into the storage image (git's and rake
    # setup's, ESP32_STORAGE_LIST above).
    write_storage_file_list

    # Link transport: default is UART. To use SPI instead:
    #   CMAKE_OPTS="-DFMRB_LINK_TRANSPORT=SPI" rake build:esp32
    cmake_opts = "-DSDKCONFIG_DEFAULTS=\"#{sdkconfig_path}\""
    cmake_opts += " -DFMRB_HW_TARGET=#{hw_target}" unless hw_target.empty?
    # No image carries the test apps (flash/app/test) any more, release or
    # not (config/storage_exclude_common.txt, doc/flash_layout F1). What the
    # release workflow's FMRB_RELEASE=1 changes is the remote control: a
    # release build has it behind the guard (doc/remote_guard). Always passed,
    # because CMake keeps an option in its cache: a release build followed by a
    # plain one would otherwise stay a release build. CMAKE_OPTS comes after
    # and wins.
    release = ENV["FMRB_RELEASE"] == "1"
    cmake_opts += " -DFMRB_DEV_REMOTE_CTL=#{release ? 'OFF' : 'ON'}"
    cmake_opts += " #{ENV['CMAKE_OPTS']}" if ENV['CMAKE_OPTS']
    # The options this build is made with (the guard above compares the next
    # run's with them). Written once the configure is certain to use them.
    FmrbBuildOptions.write('build', esp32_build_options)
    # FMRB_FIRMWARE_ONLY=1: the app and the partition table only, no storage
    # image (nor bootloader). For measuring the firmware (rake regress:size
    # FIRMWARE_ONLY=1) where the storage image cannot be made here: files
    # outside git (flash/app/usr, flash_local/) overflow the small boards'
    # storage partition. Nothing to flash comes out of it.
    targets = ENV['FMRB_FIRMWARE_ONLY'] == '1' ? 'app partition-table' : 'build'
    sh "#{DOCKER_CMD} idf.py #{cmake_opts.strip} #{targets}"
    esp32_libmruby_record!(hw_target)
  end
end

# The libmruby builds under components/picoruby-esp32/picoruby/build that
# belong to the ESP32 firmware (one per ISA, and the checkpoint tables).
ESP32_MRUBY_BUILDS = %w[esp32 esp32p4 ckpt-table-*].freeze
PICORUBY_BUILD_DIR = 'components/picoruby-esp32/picoruby/build'

desc "Clean the ESP32 build (build/, sdkconfig, its libmruby and Spinel programs); the sim, native and browser builds stay"
task :clean_all do
  sh "rm -f sdkconfig"
  sh "rm -rf build"
  sh "rm -rf #{spinel_gen_dir('esp32')}"
  ESP32_MRUBY_BUILDS.each { |b| sh "rm -rf #{PICORUBY_BUILD_DIR}/#{b}" }
end

desc "Clean picoruby build artifacts (every libmruby: after a lib/ edit)"
task :clean do
  sh "rm -rf #{PICORUBY_BUILD_DIR}/*"
  sh "rm -f build/esp-idf/picoruby-esp32/libpicoruby-esp32.a"
  sh "rm -f #{LINUX_BUILD_DIR}/esp-idf/picoruby-esp32/libpicoruby-esp32.a"
end

namespace :clean do
  desc "Clean the Linux sim build (build-linux/, its sdkconfig, libmruby and Spinel programs)"
  task :linux do
    sh "rm -rf #{LINUX_BUILD_DIR}"
    sh "rm -rf #{PICORUBY_BUILD_DIR}/family-mruby-linux"
    sh "rm -rf #{spinel_gen_dir('linux')}"
  end

  desc "Clean the browser build (wasm/build and the wasm libmruby)"
  task :web => "wasm:clean" do
    sh "rm -rf #{PICORUBY_BUILD_DIR}/#{WASM_MRUBY_BUILD}"
  end
end
