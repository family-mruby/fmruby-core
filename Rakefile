# Rakefile — Family mruby ESP-IDF build wrapper (Docker)
require "rake"

# EXPECTED_CHIP is derived from the HW target after the settings are loaded (see below).
PORT_CACHE_FILE = ".serial_port"
PROBE_PORTS = ["/dev/ttyUSB0", "/dev/ttyUSB1", "/dev/ttyACM0", "/dev/ttyACM1"]
# USB-UART bridges rake attach/detach picks up by default:
# CH340 (NARYA boards) and CH343 (Waveshare ESP32-P4-Nano).
DEFAULT_VIDPIDS = "1a86:7523,1a86:55d3"

def get_serial_port
  if File.exist?(PORT_CACHE_FILE)
    cached = File.read(PORT_CACHE_FILE).strip
    if File.exist?(cached)
      return cached
    else
      abort "Cached port #{cached} no longer exists. Run 'rake check-port'"
    end
  end
  abort "Serial port not configured. Run 'rake check-port' first."
end

# Load the build settings: the shell/command line wins over .env (this
# machine, not tracked), which wins over config/build.env (the tracked
# defaults); tools/build_env.rb. Without the shell winning a command-line
# override (e.g. FMRB_HW_TARGET=TAB5) would be silently clobbered and the
# wrong chip built. DOTENV_KEYS remembers which variables came from the files
# (rather than from the shell), for the board defaults below.
require_relative "tools/build_env"
DOTENV_KEYS = FmrbBuildEnv.load!(__dir__)

# Build options a board needs by default, for the board as a whole rather than
# for one developer's machine. They sit between the two sources above: they
# win over the settings files (a developer's everyday choice, usually made for
# another board) and lose to the shell, so
#   FMRB_HW_TARGET=ATOMS3R rake build:esp32
# builds what fits the AtomS3R and
#   FMRB_HW_TARGET=ATOMS3R FMRB_FONT_JA=1 rake build:esp32
# still overrides one of them.
#   ATOMS3R: its factory partition is 5.5M (doc/headless_s3/), so the editor is
#   the mruby one, the Spinel FFT is left out and so are the Japanese fonts.
#   It is a node of an Asterism network, so Asterism is in. It runs one app
#   and has no keyboard, so the editor and its type engine are out
#   (FMRB_EDITOR=0, doc/api_fixes/report/f8.md).
#   STICKS3: the same chip, partitions and role as the AtomS3R, so the same
#   defaults, plus its six-axis sensor (the BMI270 driver, FMRB_IMU).
#   STOPWATCH: the StickS3's defaults (it has a BMI270 too); its 16 MB flash
#   has room, but the board runs one app and needs nothing more.
#   STACKCHAN: a CoreS3 in a robot (doc/stackchan). It shows Japanese text, so
#   the Japanese fonts are in; its 8 MB app partition has room for them.
#   The four (the Mini boards) run Ruby apps only: Lua, BASIC, MicroPython
#   and the wasm apps are left out (FMRB_OTHER_LANGS=0, 2026-12-21,
#   doc/headless_s3/report/ms2.md). Nor do they carry the desktop or the
#   App Store (FMRB_DESKTOP=0, FMRB_APPSTORE=0, 2026-12-22,
#   doc/headless_s3/report/ms3.md): they boot one app, and apps reach them
#   from a PC or with the flash.
#   NARYAv3: Asterism is in, so a Retro board can send and receive a movable
#   app (doc/checkpoint/report/f6_s3.md). It costs about 259 KB of flash.
#   Its TLS path links mbedTLS's PSA core (692 B of .bss), which
#   main/mbedtls_psram.lf puts in PSRAM along with the cipher-suite list, so
#   static internal RAM ends 240 B below a build without Asterism
#   (doc/checkpoint/report/s3_next.md). Its desktop is the Spinel one
#   (2026-12-02): the mruby desktop sat at 86-92% of its 800 KB VM pool and
#   died walking /app on the first boot after a full flash, the Spinel one
#   boots at 325-367 KB. The other S3 boards are headless and have no desktop.
#   TAB5, NARYAv4, COREP4X (Modern): the Spinel desktop too (2026-12-10,
#   doc/archive/launcher_curation/report/l5.md and l5b.md). The mruby desktop's code
#   sat in the VM pool and grew it with every feature; the Spinel one is in
#   flash, compiled -Os (main/CMakeLists.txt) in an app partition 1 MB larger
#   (config/boards/partitions_p4_common.csv), and its pool is 1,024 KB rather than
#   1,536 KB (fmrb_mem_config.h). The native program and the browser build
#   keep the mruby desktop (their own settings, rakelib/native.rake and
#   hosted/hosted.cmake). They make machine code of apps' marked methods too
#   (FMRB_PICO_AOT=1, 2026-12-24, doc/pico_aot): 107 KB of flash, no internal RAM.
MINI_BUILD_DEFAULTS = {
  "FMRB_APP_ENGINE_EDITOR" => "mruby",
  "FMRB_FFT_SPINEL" => "0",
  "FMRB_FONT_JA" => "0",
  "FMRB_ASTERISM" => "1",
  "FMRB_EDITOR" => "0",
  "FMRB_OTHER_LANGS" => "0",
  "FMRB_DESKTOP" => "0",
  "FMRB_APPSTORE" => "0",
}.freeze
MODERN_BUILD_DEFAULTS = { "FMRB_APP_ENGINE_DESKTOP" => "spinel", "FMRB_PICO_AOT" => "1" }.freeze
BOARD_BUILD_DEFAULTS = {
  "ATOMS3R" => MINI_BUILD_DEFAULTS,
  "STICKS3" => MINI_BUILD_DEFAULTS.merge("FMRB_IMU" => "1").freeze,
  "STOPWATCH" => MINI_BUILD_DEFAULTS.merge("FMRB_IMU" => "1").freeze,
  "STACKCHAN" => MINI_BUILD_DEFAULTS.merge("FMRB_FONT_JA" => "1").freeze,
  "NARYAv3" => { "FMRB_ASTERISM" => "1", "FMRB_APP_ENGINE_DESKTOP" => "spinel" }.freeze,
  "TAB5" => MODERN_BUILD_DEFAULTS,
  "NARYAv4" => MODERN_BUILD_DEFAULTS,
  "COREP4X" => MODERN_BUILD_DEFAULTS,
}
(BOARD_BUILD_DEFAULTS[ENV.fetch("FMRB_HW_TARGET", "").strip] || {}).each do |key, value|
  next if ENV.key?(key) && !DOTENV_KEYS.include?(key)
  ENV[key] = value
end

UID  = `id -u`.strip
GID  = `id -g`.strip
PWD_ = Dir.pwd
# Project root. rakelib/*.rake cannot use __dir__ (it would resolve to the
# rakelib/ directory), so tasks moved there reference this instead.
ROOT_DIR = __dir__

# Spinel AOT (Phase 1). The fork's compiler binary lives outside the project
# (not mounted into the IDF docker build), so PreBuild Ruby is compiled to C on
# the HOST before the build (see `rake spinel:gen`).
#
# Compiler checkout resolution (managed_components-style pinning):
#   1. SPINEL_DIR env override (developer working checkout)
#   2. vendor/spinel -- version-pinned clone managed by `rake spinel:setup`
#      (pin lives in components/fmrb_spinel_rt/SPINEL_PIN; a plain
#      `git clone` of fmruby-core + `rake spinel:setup` is enough to build
#      the spinel engine, no external checkout required)
#   3. ../tmp/spinel -- legacy dev location (family-mruby workspace)
SPINEL_PIN_FILE = File.expand_path("components/fmrb_spinel_rt/SPINEL_PIN", __dir__)
SPINEL_VENDOR_DIR = File.expand_path("vendor/spinel", __dir__)
SPINEL_DIR =
  if ENV["SPINEL_DIR"] && !ENV["SPINEL_DIR"].empty?
    File.expand_path(ENV["SPINEL_DIR"])
  elsif Dir.exist?(SPINEL_VENDOR_DIR)
    SPINEL_VENDOR_DIR
  else
    File.expand_path("../tmp/spinel", __dir__)
  end
SPINEL_SRC_DIR = "main/ruby/spinel"
# The generated Spinel programs, one directory per build that compiles them
# (rake spinel:gen, rakelib/spinel.rake), so no build overwrites another's:
#   gen/esp32   the ESP32 firmware (build/), FmrbConst::PLATFORM "esp32"
#   gen/linux   the Linux sim (build-linux/), PLATFORM "linux"
#   gen/hosted  the native program and the browser build (hosted/hosted.cmake),
#               PLATFORM "linux"
SPINEL_GEN_ROOT = "#{SPINEL_SRC_DIR}/gen"
SPINEL_GEN_TARGETS = { "esp32" => "esp32", "linux" => "linux", "hosted" => "linux" }.freeze
def spinel_gen_dir(target) = "#{SPINEL_GEN_ROOT}/#{target}"

# picoruby-ti: the on-device type inference engine behind the editor's
# completion/hover/diagnostics (doc/editor_ti/plan.md). Pinned exactly like
# Spinel above -- a fork commit in a PIN file, cloned into vendor/ by
# `rake ti:setup` -- instead of a submodule: the gem is delivered by copying
# it into the picoruby submodule anyway, and picoruby-ti carries a lib/prism
# submodule we deliberately do not use.
#
# Checkout resolution (same order as Spinel):
#   1. PICORUBY_TI_DIR env override (developer working checkout)
#   2. vendor/picoruby-ti -- version-pinned clone from `rake ti:setup`
#   3. ../tmp/picoruby-ti -- dev location in the family-mruby workspace
PICORUBY_TI_PIN_FILE = File.expand_path("lib/upstream/PICORUBY_TI_PIN", __dir__)
PICORUBY_TI_VENDOR_DIR = File.expand_path("vendor/picoruby-ti", __dir__)
PICORUBY_TI_DIR =
  if ENV["PICORUBY_TI_DIR"] && !ENV["PICORUBY_TI_DIR"].empty?
    File.expand_path(ENV["PICORUBY_TI_DIR"])
  elsif Dir.exist?(PICORUBY_TI_VENDOR_DIR)
    PICORUBY_TI_VENDOR_DIR
  else
    File.expand_path("../tmp/picoruby-ti", __dir__)
  end
# Where the gem is delivered inside the picoruby submodule (rake setup copies
# it there, and the generated database is written into that copy only -- the
# vendor checkout and sig/ stay untouched).
PICORUBY_TI_GEM_DIR = "components/picoruby-esp32/picoruby/mrbgems/picoruby-ti"
# The RBS signatures the type database is generated from. They live here (not
# in the engine checkout) because they describe the FMRB API: this directory
# is the source of truth for what the editor knows about our own classes.
PICORUBY_TI_SIG_DIR = File.expand_path("sig", __dir__)

# Asterism (doc/ruby_asterism): its two mrbgems live in their own repositories
# of the ruby-asterism organization, pinned like picoruby-ti above (a commit
# in a PIN file, cloned into vendor/ by `rake asterism:setup`):
#   - asterism (lib/upstream/ASTERISM_PIN): the pure Ruby layers (mrbgem
#     picoruby-asterism) and the bundled ROS 2 message types (data/msgs)
#   - picoruby-asterism-zenoh (lib/upstream/PICORUBY_ASTERISM_ZENOH_PIN): the
#     Zenoh binding over zenoh-pico; it carries the zenoh-pico pin itself
#     (ZENOH_PICO_PIN in that repository)
# `rake setup` copies the mrbgems into the picoruby submodule and the types
# into flash/usr/share/asterism/msgs (generated, gitignored). The repositories
# are public; the clone goes over https.
#
# Checkout resolution (each):
#   1. ASTERISM_DIR / PICORUBY_ASTERISM_ZENOH_DIR env override (a working
#      checkout, e.g. ../asterism next to fmruby-core; used as it is)
#   2. vendor/asterism, vendor/picoruby-asterism-zenoh -- the pinned clones
ASTERISM_PIN_FILE = File.expand_path("lib/upstream/ASTERISM_PIN", __dir__)
ASTERISM_VENDOR_DIR = File.expand_path("vendor/asterism", __dir__)
ASTERISM_DIR =
  if ENV["ASTERISM_DIR"] && !ENV["ASTERISM_DIR"].empty?
    File.expand_path(ENV["ASTERISM_DIR"])
  else
    ASTERISM_VENDOR_DIR
  end
PICORUBY_ASTERISM_ZENOH_PIN_FILE = File.expand_path("lib/upstream/PICORUBY_ASTERISM_ZENOH_PIN", __dir__)
PICORUBY_ASTERISM_ZENOH_VENDOR_DIR = File.expand_path("vendor/picoruby-asterism-zenoh", __dir__)
PICORUBY_ASTERISM_ZENOH_DIR =
  if ENV["PICORUBY_ASTERISM_ZENOH_DIR"] && !ENV["PICORUBY_ASTERISM_ZENOH_DIR"].empty?
    File.expand_path(ENV["PICORUBY_ASTERISM_ZENOH_DIR"])
  else
    PICORUBY_ASTERISM_ZENOH_VENDOR_DIR
  end
# mruby-checkpoint (doc/checkpoint): writes a running mruby VM's state to an
# image and resumes it in another VM. Its mrbgem lives in its own repository
# (family-mruby/mruby-checkpoint), pinned like Asterism above (a commit in
# lib/upstream/MRUBY_CHECKPOINT_PIN, cloned into vendor/ by `rake checkpoint:setup`);
# `rake setup` copies the gem (mrbgem.rake, include/, src/) into the picoruby
# submodule. Only the Linux simulation and the native program link it
# (lib/upstream/family_mruby_linux.rb, family_mruby_native.rb); the gem needs the
# VM changes marked "fmrb: checkpoint" in lib/upstream/patch/picoruby-mruby, which every
# build has.
#
# Checkout resolution:
#   1. MRUBY_CHECKPOINT_DIR env override (a working checkout; used as it is)
#   2. vendor/mruby-checkpoint -- the pinned clone
MRUBY_CHECKPOINT_PIN_FILE = File.expand_path("lib/upstream/MRUBY_CHECKPOINT_PIN", __dir__)
MRUBY_CHECKPOINT_VENDOR_DIR = File.expand_path("vendor/mruby-checkpoint", __dir__)
MRUBY_CHECKPOINT_DIR =
  if ENV["MRUBY_CHECKPOINT_DIR"] && !ENV["MRUBY_CHECKPOINT_DIR"].empty?
    File.expand_path(ENV["MRUBY_CHECKPOINT_DIR"])
  else
    MRUBY_CHECKPOINT_VENDOR_DIR
  end
# Pinned WAMR (doc/wasm_apps): the wasm interpreter of components/fmrb_wamr,
# cloned into vendor/wamr by `rake wamr:setup` (run by `rake setup`). It has
# to be inside the tree: the ESP-IDF container mounts only this directory.
WAMR_PIN_FILE = File.expand_path("lib/upstream/WAMR_PIN", __dir__)
WAMR_VENDOR_DIR = File.expand_path("vendor/wamr", __dir__)
# Where the bundled message types go: the storage tree (the sim reads flash/
# directly, the device image is staged from it). Generated by rake setup from
# the asterism checkout, never tracked here.
ASTERISM_MSGS_DIR = "flash/usr/share/asterism/msgs"
# Asterism::Transfer (doc/asterism_file_transfer): files carried in pieces
# with resending, plain Ruby that the transfer app loads at run time (not
# compiled into the mrbgem, so the other VMs do not carry it). Copied by rake
# setup from the same checkout (its data/transfer), gitignored like the types.
ASTERISM_TRANSFER_DIR = "flash/usr/share/asterism/transfer"

# zenoh-pico: the Zenoh C client under the picoruby-asterism-zenoh gem
# (doc/ruby_asterism/plan.md). Pinned to an upstream release tag by the gem's
# own ZENOH_PICO_PIN and cloned into vendor/ by `rake zenoh:setup`. `rake
# setup` copies its src/ and include/ into the gem's copy inside the picoruby
# submodule (the gem links into the Linux and P4 builds: it is listed in
# lib/upstream/family_mruby_linux.rb and family_mruby_esp32p4.rb).
#
# Checkout resolution:
#   1. ZENOH_PICO_DIR env override (developer working checkout)
#   2. vendor/zenoh-pico -- version-pinned clone from `rake zenoh:setup`
ZENOH_PICO_VENDOR_DIR = File.expand_path("vendor/zenoh-pico", __dir__)
ZENOH_PICO_DIR =
  if ENV["ZENOH_PICO_DIR"] && !ENV["ZENOH_PICO_DIR"].empty?
    File.expand_path(ENV["ZENOH_PICO_DIR"])
  else
    ZENOH_PICO_VENDOR_DIR
  end

# Pin files are plain `key: value` lines with # comments (see SPINEL_PIN).
def read_pin_file(path)
  pin = {}
  File.readlines(path).each do |line|
    next if line.strip.empty? || line.start_with?("#")
    k, v = line.split(":", 2)
    pin[k.strip] = v.strip if v
  end
  abort "broken pin file #{path}" unless pin["repo"] && pin["commit"]
  pin
end

def spinel_pin
  read_pin_file(SPINEL_PIN_FILE)
end

def picoruby_ti_pin
  read_pin_file(PICORUBY_TI_PIN_FILE)
end

def asterism_pin
  read_pin_file(ASTERISM_PIN_FILE)
end

def picoruby_asterism_zenoh_pin
  read_pin_file(PICORUBY_ASTERISM_ZENOH_PIN_FILE)
end

def mruby_checkpoint_pin
  read_pin_file(MRUBY_CHECKPOINT_PIN_FILE)
end

def wamr_pin
  read_pin_file(WAMR_PIN_FILE)
end

# Clones pin["repo"] into dir and checks out pin["commit"] (detached), or
# moves an existing clone there. Shallow: the commit is fetched by its hash
# when the branch tip has moved past the clone depth.
def fetch_pinned_checkout(name, pin, dir)
  if Dir.exist?(File.join(dir, ".git"))
    head = `git -C #{dir} rev-parse HEAD 2>/dev/null`.strip
    unless head == pin["commit"]
      sh "git -C #{dir} fetch --depth 100 origin #{pin["commit"]}"
      sh "git -C #{dir} checkout -q --detach #{pin["commit"]}"
    end
  else
    mkdir_p File.dirname(dir)
    sh "git clone -q --branch #{pin["branch"] || "main"} --depth 100 #{pin["repo"]} #{dir}"
    unless system("git -C #{dir} cat-file -e #{pin["commit"]}^{commit} 2>/dev/null")
      sh "git -C #{dir} fetch --depth 100 origin #{pin["commit"]}"
    end
    sh "git -C #{dir} checkout -q --detach #{pin["commit"]}"
  end
  head = `git -C #{dir} rev-parse HEAD`.strip
  abort "#{name} is at #{head}, expected #{pin["commit"]}" unless head == pin["commit"]
  puts "#{name} ready: #{dir} (#{head[0, 12]})"
end

# A working checkout given by an env override is used as it is; say how it
# differs from the pin, so a build from it is not mistaken for the pinned one.
def note_override_checkout(name, dir, pin)
  @noted_checkouts ||= {}
  return if @noted_checkouts[name]
  @noted_checkouts[name] = true
  abort "#{name}: #{dir} does not exist" unless Dir.exist?(dir)
  head = `git -C #{dir} rev-parse HEAD 2>/dev/null`.strip
  dirty = !`git -C #{dir} status --porcelain 2>/dev/null`.strip.empty?
  if head == pin["commit"] && !dirty
    puts "#{name}: #{dir} (the pinned commit)"
  else
    warn "#{name}: using #{dir} (HEAD #{head.empty? ? "unknown" : head[0, 12]}" \
         "#{dirty ? ", uncommitted changes" : ""}), not the pinned #{pin["commit"][0, 12]}"
  end
end

def asterism_dir!
  if ASTERISM_DIR == ASTERISM_VENDOR_DIR
    Rake::Task['asterism:setup'].invoke
  else
    note_override_checkout("asterism", ASTERISM_DIR, asterism_pin)
  end
  ASTERISM_DIR
end

def picoruby_asterism_zenoh_dir!
  if PICORUBY_ASTERISM_ZENOH_DIR == PICORUBY_ASTERISM_ZENOH_VENDOR_DIR
    Rake::Task['asterism:setup'].invoke
  else
    note_override_checkout("picoruby-asterism-zenoh", PICORUBY_ASTERISM_ZENOH_DIR, picoruby_asterism_zenoh_pin)
  end
  PICORUBY_ASTERISM_ZENOH_DIR
end

def mruby_checkpoint_dir!
  if MRUBY_CHECKPOINT_DIR == MRUBY_CHECKPOINT_VENDOR_DIR
    Rake::Task['checkpoint:setup'].invoke
  else
    note_override_checkout("mruby-checkpoint", MRUBY_CHECKPOINT_DIR, mruby_checkpoint_pin)
  end
  MRUBY_CHECKPOINT_DIR
end

# The zenoh-pico pin belongs to the gem that compiles it.
def zenoh_pico_pin
  read_pin_file(File.join(picoruby_asterism_zenoh_dir!, "ZENOH_PICO_PIN"))
end

# Resolve the zenoh-pico checkout, cloning the pinned copy into vendor/ when
# this is a fresh tree (or the pin moved). Returns the directory to use.
def zenoh_pico_dir!
  return ZENOH_PICO_DIR if ZENOH_PICO_DIR != ZENOH_PICO_VENDOR_DIR
  Rake::Task['zenoh:setup'].invoke
  ZENOH_PICO_VENDOR_DIR
end

FMRB_KERNEL_ENGINE = ENV["FMRB_KERNEL_ENGINE"] || "mruby"
FMRB_APP_ENGINE_DESKTOP = ENV["FMRB_APP_ENGINE_DESKTOP"] || "mruby"
FMRB_APP_ENGINE_EDITOR = ENV["FMRB_APP_ENGINE_EDITOR"] || "mruby"
# The Spinel FFT backend (doc/mic_spectrum): a Spinel-compiled library rather
# than a VM, so it is on by default and independent of the engine choices
# above. FMRB_FFT_SPINEL=0 builds without it (main/CMakeLists.txt reads the
# same variable inside the container).
FMRB_FFT_SPINEL = (ENV["FMRB_FFT_SPINEL"] || "1") != "0"
# The Japanese fonts (efontJA 16 / 12 / 12 bold, about 1MB of flash on a
# board that draws on its own screen). FMRB_FONT_JA=0 builds without them:
# set_font(:ja, ...) then selects misaki 8 and says so. Default 1; the
# AtomS3R defaults to 0 (BOARD_BUILD_DEFAULTS above).
FMRB_FONT_JA = (ENV["FMRB_FONT_JA"] || "1") != "0"
# Asterism (doc/ruby_asterism) on an S3 board: the Zenoh binding
# (picoruby-asterism-zenoh, zenoh-pico) and the pure Ruby layers
# (picoruby-asterism). The Modern (P4) build always has them; on the S3 they
# are in only with FMRB_ASTERISM=1. NARYAv3, the AtomS3R and the StickS3
# default to 1 (BOARD_BUILD_DEFAULTS above); an S3 configuration that names no
# board (and ATOM_DISPLAY) stays at 0. Read
# inside the container by lib/upstream/family_mruby_esp32.rb (the gems) and
# components/picoruby-esp32/CMakeLists.txt (their ESP-IDF port sources), so
# the two cannot disagree. Changing it means `rake clean` (libmruby).
FMRB_ASTERISM = ENV["FMRB_ASTERISM"] == "1"
# The BMI270 six-axis sensor driver (picoruby-bmi270, pure Ruby) on an S3
# board that has the sensor. The Modern (P4) build always has it; on the S3
# it is in only with FMRB_IMU=1 (the StickS3's default, BOARD_BUILD_DEFAULTS
# above), so the other S3 boards' flash and RAM stay as they are. Read inside
# the container by lib/upstream/family_mruby_esp32.rb. Changing it means
# `rake clean` (libmruby).
FMRB_IMU = ENV["FMRB_IMU"] == "1"
# The editor (default/editor, default/editor_fs) and what only it uses: its
# document model in C (picoruby-fmrb-editor-core), the type inference engine
# and its database (picoruby-ti, generated from sig/) and the on-device
# debugger API (picoruby-fmrb-debug, FMRB::Debug). Default 1; the AtomS3R and
# the StickS3 default to 0 (BOARD_BUILD_DEFAULTS above), and asking such a
# build for the editor is refused with FMRB_ERR_NOT_SUPPORTED. The ESP32
# firmware only (the Linux simulation, the native program and the browser
# build always have the editor), read on both sides of the rake/CMake
# boundary from this one variable: lib/upstream/family_mruby.gembox (the
# gems), components/picoruby-esp32/CMakeLists.txt (their ports),
# main/CMakeLists.txt (the editor's bytecode, FMRB_NO_EDITOR) and the
# checkpoint table maker (tools/ckpt_table/CMakeLists.txt). CMake reads it
# when it configures, which a change to it does not cause, so build:esp32
# refuses to build a build/ configured with the other value: `rake
# clean_all` first. The same goes for every option here that changes the
# firmware (rakelib/build_options.rb).
FMRB_EDITOR = (ENV["FMRB_EDITOR"] || "1") != "0"

# The other languages' runtimes (Lua, BASIC, MicroPython, WAMR for the wasm
# apps). FMRB_OTHER_LANGS=0 leaves them out of the ESP32 firmware (the Mini
# boards' default, MINI_BUILD_DEFAULTS): their components compile nothing,
# main/CMakeLists.txt defines FMRB_NO_OTHER_LANGS and the spawner refuses
# their apps. The Linux simulation, the native program and the browser build
# always have them. Read by CMake when it configures, like FMRB_EDITOR.
FMRB_OTHER_LANGS = (ENV["FMRB_OTHER_LANGS"] || "1") != "0"

# The desktop (system_desktop) and the App Store (default/appstore).
# FMRB_DESKTOP=0 / FMRB_APPSTORE=0 leave their bytecode out of the ESP32
# firmware (the Mini boards' defaults, MINI_BUILD_DEFAULTS): the spawner
# refuses the names, and without the desktop the kernel boots startup_app
# alone whatever boot_mode says (main/CMakeLists.txt, fmrb_kernel.c). The
# Linux simulation, the native program and the browser build always have
# them. Read by CMake when it configures, like FMRB_EDITOR.
FMRB_DESKTOP = (ENV["FMRB_DESKTOP"] || "1") != "0"
FMRB_APPSTORE = (ENV["FMRB_APPSTORE"] || "1") != "0"

# Machine code for an app's marked methods, made on the board when the app
# starts (doc/pico_aot). On by default on the Modern boards
# (MODERN_BUILD_DEFAULTS), off elsewhere; the ESP32-S3 has it with
# FMRB_PICO_AOT=1. ESP32 boards only. FMRB_PICO_AOT=2 is for working on it: <name>.paot beside the app,
# made on the PC, is then used where there is one, which runs code from outside
# the firmware. Read by CMake when it configures (main/CMakeLists.txt,
# components/picoruby-esp32/CMakeLists.txt).
FMRB_PICO_AOT = %w[1 2].include?(ENV["FMRB_PICO_AOT"]) ? ENV["FMRB_PICO_AOT"] : "0"

ESP_IDF_VERSION = ENV.fetch("ESP_IDF_VERSION", "v5.5.4")
# Pin the build container to the IDF version tag above -- never :latest. Two
# machines building this same commit ended up with different images (v5.5.1 with
# riscv toolchain esp-14.2.0_20241119 vs v5.5.4 with esp-14.2.0_20260121), and
# the newer IDF defaults ESP32-P4 to chip revision >= v3.1, so its bootloader was
# rejected by esptool on a v1.0 Tab5. To move: bump ESP_IDF_VERSION.
# DOCKER_IMAGE still overrides for a one-off.
IMAGE           = ENV.fetch("DOCKER_IMAGE",
                            "ghcr.io/family-mruby/fmruby-esp32-build:#{ESP_IDF_VERSION}")
DEVICE_ARGS     = ENV["DEVICE_ARGS"].to_s

# All targets (Retro esp32s3, Modern esp32p4, Linux) build in the single IDF
# v5.5.4 container above. The HW target only selects the ESP32 chip:
#   Modern (TAB5 = M5Stack Tab5, NARYAv4 = future board,
#           COREP4X = M5Stack CoreP4X)                  -> esp32p4
#   everything else (Retro)                              -> esp32s3
MODERN_HW_TARGETS = %w[TAB5 NARYAv4 COREP4X]
HW_TARGET = ENV.fetch("FMRB_HW_TARGET", "").strip
ESP_CHIP  = MODERN_HW_TARGETS.include?(HW_TARGET) ? "esp32p4" : "esp32s3"
# Chip name as reported by esptool (used by check-port to match the device).
EXPECTED_CHIP = (ESP_CHIP == "esp32p4") ? "ESP32-P4" : "ESP32-S3"

# Always use current user's UID:GID to avoid permission issues
USER_OPT = "--user #{UID}:#{GID}"

# The engine selection has to reach EVERY idf.py invocation, not just the build
# task. main/CMakeLists.txt reads these from the environment and falls back to
# mruby when they are absent, and ninja re-runs CMake whenever it feels like it
# -- `rake flash` alone was enough: it re-configured without them, silently
# rebuilt the whole app as mruby, and flashed that instead of the Spinel image
# that had just been built. Put them on the container itself so no call site can
# forget them.
ENGINE_ENV_OPTS = [
  # The board, for what lib/upstream/family_mruby_esp32.rb decides by it
  # inside the container (the networking gems are left out for ATOM_DISPLAY).
  # CMake gets it as -DFMRB_HW_TARGET; libmruby's rake did not get it at all.
  "-e FMRB_HW_TARGET=#{ENV['FMRB_HW_TARGET']}",
  "-e FMRB_KERNEL_ENGINE=#{FMRB_KERNEL_ENGINE}",
  "-e FMRB_APP_ENGINE_DESKTOP=#{FMRB_APP_ENGINE_DESKTOP}",
  "-e FMRB_APP_ENGINE_EDITOR=#{FMRB_APP_ENGINE_EDITOR}",
  "-e FMRB_FFT_SPINEL=#{FMRB_FFT_SPINEL ? 1 : 0}",
  "-e FMRB_FONT_JA=#{FMRB_FONT_JA ? 1 : 0}",
  "-e FMRB_ASTERISM=#{FMRB_ASTERISM ? 1 : 0}",
  "-e FMRB_IMU=#{FMRB_IMU ? 1 : 0}",
  "-e FMRB_EDITOR=#{FMRB_EDITOR ? 1 : 0}",
  "-e FMRB_OTHER_LANGS=#{FMRB_OTHER_LANGS ? 1 : 0}",
  "-e FMRB_DESKTOP=#{FMRB_DESKTOP ? 1 : 0}",
  "-e FMRB_APPSTORE=#{FMRB_APPSTORE ? 1 : 0}",
  "-e FMRB_PICO_AOT=#{FMRB_PICO_AOT}",
  # NARYAv4 only: 1 builds for a C6 that runs esp-hosted 2.12 (the top-level
  # CMakeLists.txt, rakelib/build.rake; doc/wifi_latency).
  "-e FMRB_HOSTED2=#{ENV['FMRB_HOSTED2']}",
  # P4 only: 1 puts in the C6 firmware update started over HTTP
  # (main/drivers/wifi/c6_update.c; doc/wifi_latency).
  "-e FMRB_C6_UPDATE=#{ENV['FMRB_C6_UPDATE']}",
  # P4 only, for trials: 1 puts in the long sleep of the edge target
  # (lib/upstream/family_mruby_esp32p4.rb; doc/cloudflare/instruction_s2.md).
  "-e FMRB_LONG_SLEEP=#{ENV['FMRB_LONG_SLEEP']}",
  # NARYAv4 only, for trials: 1 or 2 picks another HDMI mode
  # (board/naryav4/naryav4_hdmi_mode.h; doc/naryav4/plan.md, P8).
  "-e FMRB_HDMI_MODE=#{ENV['FMRB_HDMI_MODE']}",
  # 2: the check of the partial present (doc/reference/partial_present.md)
  # goes in; anything else is the normal build (main/CMakeLists.txt).
  "-e FMRB_PARTIAL_PRESENT=#{ENV['FMRB_PARTIAL_PRESENT']}",
  # Measurement build: MRB_GC_PROFILE adds the GC pause histograms to GC.stat
  # (doc/midi/report/p6.md). It grows mrb_gc, hence mrb_state, so the rake side
  # (lib/upstream/family_mruby_*.rb) and the CMake side
  # (components/picoruby-esp32/mruby_abi_defines.cmake) must agree or the
  # boot-time ABI guard aborts. Both read this one variable inside the
  # container, so they cannot disagree. Off by default; build with
  # FMRB_GC_PROFILE=1 rake build:linux to measure.
  "-e FMRB_GC_PROFILE=#{ENV['FMRB_GC_PROFILE']}",
  # Self-supplied mruby timeslice (doc/wasm/, P2). The VM ticks itself from its
  # own dispatch loop instead of relying on the mruby_tick task. Needed by the
  # cooperative wasm port; off by default everywhere else. Read on both sides of
  # the rake/CMake boundary (lib/upstream/family_mruby_*.rb and
  # components/picoruby-esp32/CMakeLists.txt), so they cannot disagree.
  # Touching vm.c means `rake clean` before rebuilding.
  "-e FMRB_TASK_SELF_TICK=#{ENV['FMRB_TASK_SELF_TICK']}",
  # Display output backend for Modern (doc/wasm/, P3): unset/ppa is the PPA
  # hardware path, `cpu` the software compositor (main/CMakeLists.txt reads it
  # and defines FMRB_DISPLAY_BACKEND_CPU). Changing only this env var does not
  # make ninja reconfigure, so build:esp32 stops on a switch
  # (rakelib/build_options.rb): touch main/CMakeLists.txt and go on with
  # BUILD_OPTS_OK=1, and check the boot log ("CPU display backend" vs "PPA
  # Blend initialized").
  "-e FMRB_DISPLAY_BACKEND=#{ENV['FMRB_DISPLAY_BACKEND']}"
].join(" ")

DOCKER_CMD = [
  "docker run --rm",
  USER_OPT,
  "-e HOME=/tmp",
  ENGINE_ENV_OPTS,
  "-v #{PWD_}:/project",
  IMAGE
].join(" ")

DOCKER_CMD_PRIVILEGED = [
  "docker run --rm",
  "--group-add=dialout --group-add=plugdev --privileged",
  DEVICE_ARGS,
  USER_OPT,
  "-e HOME=/tmp",
  ENGINE_ENV_OPTS,
  "-v #{PWD_}:/project",
  "-v /dev/bus/usb:/dev/bus/usb",
  IMAGE
].join(" ")

DOCKER_CMD_INTERACTIVE = [
  "docker run --rm -it",
  "--group-add=dialout --group-add=plugdev --privileged",
  DEVICE_ARGS,
  USER_OPT,
  "-e HOME=/tmp",
  ENGINE_ENV_OPTS,
  "-v #{PWD_}:/project",
  "-v /dev/bus/usb:/dev/bus/usb",
  IMAGE
].join(" ")

# ---- picoruby-ti host helpers -----------------------------------------------
# These stay in the top-level Rakefile (not rakelib/ti.rake) because they use
# __dir__ to resolve project paths, and are called from more than one place
# (the top-level `setup` task copies the gem and generates its database, while
# rakelib/ti.rake exposes the standalone ti:* tasks).
# Resolve the engine checkout, cloning the pinned copy into vendor/ when this
# is a fresh tree. Returns the directory to use.
def picoruby_ti_dir!
  return PICORUBY_TI_DIR if Dir.exist?(File.join(PICORUBY_TI_DIR, "tidbgen"))
  Rake::Task['ti:setup'].invoke
  PICORUBY_TI_VENDOR_DIR
end

# The signatures of the firmware being built: sig/*.rbs, and what only this
# board has (sig/<board>/, e.g. sig/tab5: the camera). The editor offers what
# the machine it runs on has, and the other boards' databases stay as they are.
def picoruby_ti_board_sig_dir!
  own = HW_TARGET.empty? ? [] : Dir["#{PICORUBY_TI_SIG_DIR}/#{HW_TARGET.downcase}/*.rbs"]
  return PICORUBY_TI_SIG_DIR if own.empty?
  work = File.expand_path("tmp/ti_board_sig", __dir__)
  rm_rf work
  mkdir_p work
  FileUtils.cp(Dir["#{PICORUBY_TI_SIG_DIR}/*.rbs"] + own, work)
  work
end

# Generate the type database C sources from sig/*.rbs. This runs with the HOST
# ruby, like spinel:gen and for the same reason: the IDF build container has no
# ruby set up for it. tidbgen parses the signatures with the `rbs` gem, so that
# gem is a host build dependency (`gem install rbs`).
# sig_dir defaults to the firmware API signatures (PICORUBY_TI_SIG_DIR). The
# host tests pass a composed directory instead so their GPIO fixture never
# reaches the firmware database (see the :test task).
def picoruby_ti_gen_db(engine_dir, out_dir, sig_dir: PICORUBY_TI_SIG_DIR)
  main = File.join(engine_dir, "tidbgen/main.rb")
  abort "tidbgen not found at #{main}. Run `rake ti:setup`." unless File.exist?(main)
  unless Dir.exist?(sig_dir)
    abort "signature directory #{sig_dir} is missing"
  end
  unless system(RbConfig.ruby, "-e", "require 'rbs'", out: File::NULL, err: File::NULL)
    abort "the rbs gem is required to generate the picoruby-ti type database" \
          " (gem install rbs)"
  end
  # Made in a scratch directory and laid over out_dir file by file, written
  # only where it changed: the database is ~1 MB of C that the firmware
  # would otherwise recompile on every build (tools/tree_sync.rb).
  require_relative "tools/tree_sync"
  tmp = File.expand_path("tmp/ti_gen_db", __dir__)
  rm_rf tmp
  mkdir_p tmp
  sh "#{RbConfig.ruby} #{main} --sig-dir #{sig_dir} --out #{tmp}"
  FmrbTreeSync.overlay(tmp, out_dir)
  rm_rf tmp
end

# The signature directory the host tests generate from: the firmware API sig
# plus the test-only fixtures in tools/ti/test_sig (GPIO, which is not an FMRB
# API). Composed into a scratch dir so neither source is mutated.
PICORUBY_TI_TEST_SIG_OVERLAY = File.expand_path("tools/ti/test_sig", __dir__)
def picoruby_ti_test_sig_dir!
  work = File.expand_path("vendor/ti_test_sig", __dir__)
  rm_rf work
  mkdir_p work
  FileUtils.cp(Dir["#{PICORUBY_TI_SIG_DIR}/*.rbs"], work)
  FileUtils.cp(Dir["#{PICORUBY_TI_TEST_SIG_OVERLAY}/*.rbs"], work)
  work
end

# Build libprism from OUR prism (the one the firmware parses with) into a
# scratch copy, so host-side users of the engine link the same parser. The copy
# exists because the picoruby submodule must stay clean -- we never make in it.
# It is made again when the submodule's prism moves to another commit. The
# browser build compiles the copy's sources with no PRISM_XALLOCATOR defined, so
# prism/defines.h falls back to malloc and no part of mruby is dragged in (see
# instruction_p7.md).
def picoruby_ti_prism_work!
  prism_src = File.expand_path(
    "components/picoruby-esp32/picoruby/mrbgems/mruby-compiler/lib/prism", __dir__)
  abort "prism not found at #{prism_src}" unless Dir.exist?(prism_src)
  prism_work = File.expand_path("vendor/ti_prism", __dir__)
  commit = `git -C #{prism_src} rev-parse HEAD`.strip
  stamp = File.join(prism_work, "build/fmrb_commit")
  unless File.exist?(File.join(prism_work, "build/libprism.a")) &&
         File.exist?(stamp) && File.read(stamp).strip == commit
    rm_rf prism_work
    mkdir_p File.dirname(prism_work)
    sh "cp -r #{prism_src} #{prism_work}"
    # prism's ast.h / diagnostic.h / src/*.c are generated and gitignored in the
    # source tree, so a fresh checkout (CI especially) copies a prism without
    # them and the compile fails on a missing prism/ast.h. Generate them
    # the same way the firmware build does (mruby-compiler's mrbgem.rake):
    # template.rb is plain Ruby (erb/fileutils/yaml), no bundler needed.
    unless File.exist?(File.join(prism_work, "include/prism/ast.h"))
      Dir.chdir(prism_work) { sh "#{RbConfig.ruby} templates/template.rb" }
    end
    sh "make -C #{prism_work} static"
    File.write(stamp, "#{commit}\n")
  end
  prism_work
end

# The editor's F1 help: the long half of the doc comments in sig/, written out
# as files the editor opens. Host side and before the docker build, like the
# database -- the storage image is staged from flash/ inside the container.
def picoruby_ti_gen_help
  unless Dir.exist?(PICORUBY_TI_SIG_DIR)
    abort "signature directory #{PICORUBY_TI_SIG_DIR} is missing"
  end
  # Through a scratch directory, so an unchanged page keeps its time and the
  # storage image is not taken for changed (tools/tree_sync.rb).
  require_relative "tools/tree_sync"
  tmp = File.expand_path("tmp/ti_gen_help", __dir__)
  rm_rf tmp
  sh "#{RbConfig.ruby} tools/ti/gen_help.rb --sig-dir #{picoruby_ti_board_sig_dir!} --out #{tmp}"
  FmrbTreeSync.mirror("flash/help", { "" => tmp })
  rm_rf tmp
end

# Where the WebConsole's browser build lands (doc/editor_ti/instruction_p7.md).
# The wrapper and the export list live here in git; ti.js / ti.wasm / help.json
# are generated, so they are gitignored -- the source is sig/ plus the engine,
# exactly as it is for the firmware.
PICORUBY_TI_WASM_DIR = File.expand_path("tools/web/wasm", __dir__)

# -I flags for the engine: it includes its headers by bare name.
def picoruby_ti_include_flags(engine_dir)
  %w[include src src/base src/builtin src/context src/diagnostic
     src/eval src/eval/method_evaluator src/generated src/hover
     src/suggest].map { |d| "-I#{engine_dir}/#{d}" }
end

# ---- Task files --------------------------------------------------------------
# The actual tasks live in rakelib/*.rake (Rake auto-loads every file there
# after this one). Grouped by concern: setup, build, device, spinel, ti, basic,
# micropython, test. This file is only shared foundation: the settings loading, the
# path/pin constants, the docker command strings, and the helpers above.
