# Family mruby Modern (ESP32-P4) PicoRuby cross-build config.
# Same as family_mruby_esp32.rb but targets the RISC-V toolchain so libmruby.a
# is link-compatible with the esp32p4 firmware build (Retro/esp32s3 is Xtensa).
# -mabi=ilp32f (hard-float single) must match IDF's esp32p4 ABI for linking.
# (IDF v5.5.x uses newlib by default, so no picolibc spec is needed here.)
MRuby::CrossBuild.new("esp32p4") do |conf|
  conf.toolchain("gcc")

  conf.cc.command = "riscv32-esp-elf-gcc"
  conf.linker.command = "riscv32-esp-elf-gcc"
  conf.archiver.command = "riscv32-esp-elf-ar"

  conf.cc.host_command = "gcc"
  conf.cc.flags << "-Wall"
  conf.cc.flags << "-Wno-format"
  conf.cc.flags << "-Wno-unused-function"
  conf.cc.flags << "-Wno-maybe-uninitialized"
  # ESP32-P4 ISA/ABI. ilp32f (hard-float) is required for link compatibility
  # with the IDF esp32p4 objects. If the firmware link reports an ABI/ISA
  # mismatch, align this -march with build/toolchain/cflags of the IDF build.
  conf.cc.flags << "-march=rv32imafc_zicsr_zifencei"
  conf.cc.flags << "-mabi=ilp32f"

  conf.cc.defines << "MRB_TICK_UNIT=5"
  conf.cc.defines << "MRB_TIMESLICE_TICK_COUNT=10"
  conf.cc.defines << "MRBC_CONVERT_CRLF=1"
  conf.cc.defines << "MRB_INT64"
  conf.cc.defines << "MRB_32BIT"
  # Build-wide ABI defines: these change sizeof(mrb_state) / mrb_value, and
  # setting them only in picoruby-mruby's mrbgem.rake does not reach that gem's
  # own sources (its compiler is cloned before the mrbgem.rake body runs).
  # Keep in sync with components/picoruby-esp32/mruby_abi_defines.cmake.
  conf.cc.defines << "MRB_NO_BOXING"
  conf.cc.defines << "MRB_UTF8_STRING"
  # The profile as upstream's picoruby-mruby gives a microcontroller build
  # (2026-11, bcce62cb): the baseline profile with the constrained profile's
  # hash size and a 64-entry method cache (20 bytes an entry in every
  # mrb_state, so in the VM's pool). The constrained profile has no method
  # cache, and the new mruby is slower than the old one without it
  # (doc/picoruby_sync/report/y4a.md 5.2, y4d.md).
  conf.cc.defines << "MRB_BASELINE_PROFILE=1"
  conf.cc.defines << "KHASH_INITIAL_SIZE=16"
  conf.cc.defines << "MRB_METHOD_CACHE_SIZE=64"
  conf.cc.defines << "PICORB_ALLOC_ESTALLOC"
  # mrb_ro_data_p from the firmware's .flash.rodata, as on the S3
  # (family_mruby_esp32.rb, lib/upstream/mruby-ro-data-esp32/ro_data.c): the
  # ireps linked into the firmware are used in place, not copied into every
  # VM's pool. On the P4 the range is the app image's rodata only; the
  # memory-mapped partitions (storage, font_ja) are mapped outside it and
  # the external RAM is at its own addresses (doc/archive/launcher_curation/report/
  # ro1.md). Mirrored in mruby_abi_defines.cmake.
  conf.cc.defines << "MRB_USE_CUSTOM_RO_DATA_P"
  conf.cc.defines << "MRB_LINK_TIME_RO_DATA_P"
  conf.cc.defines << "PICORB_ALLOC_ALIGN=8"
  # The compiler (mruby-compiler 27a47f9, Prism 2). MRC_USE_THREAD_LOCAL makes
  # its process-wide state per thread (global_mrb and the parse's presym ids):
  # every app compiles on its own task, and two compiles at once would
  # otherwise read each other's symbol numbers. The Prism arena's block size
  # and the constant pool's first size are upstream's microcontroller values
  # (the r2p2 build configs): Prism's 8KB default blocks waste the VM's heap.
  conf.cc.defines << "MRC_USE_THREAD_LOCAL"
  conf.cc.defines << "PM_ARENA_INITIAL_SIZE=2048"
  conf.cc.defines << "PM_CONSTANT_POOL_MIN_CAPACITY=128"
  conf.cc.defines << "USE_FAT_FLASH_DISK"
  conf.cc.defines << "NDEBUG"
  conf.cc.defines << "ESP32_PLATFORM"
  # picoruby-ti keeps a 16KB working arena. Point the engine at the header
  # that puts it in external RAM: internal RAM is the scarce one here, and the
  # arena is CPU-only scratch (see lib/upstream/ti_arena_esp32.h). Not defined for
  # the Linux build, where the section does not exist.
  conf.cc.defines << 'TI_ARENA_INCLUDE=\"ti_arena_esp32.h\"'
  conf.cc.defines << "FMRB_NO_IO_CONSOLE"
  # Remote debugger VM hook (doc/vm_remote_debug_*). ABI-relevant: adds two
  # function pointers to mrb_state.
  conf.cc.defines << "MRB_USE_DEBUG_HOOK"
  # mruby-checkpoint (doc/checkpoint F6; the gem is listed at the end): its
  # safe point and GC root hooks, fields of mrb_state (in the VM's pool, so
  # PSRAM, not internal RAM). ABI-relevant: mirrored in
  # components/picoruby-esp32/mruby_abi_defines.cmake. FMRB_HAVE_CHECKPOINT
  # is the glue's (main/app/fmrb_app_checkpoint.c) and reaches
  # picoruby-machine (board_millis runs at the VM's offset).
  conf.cc.defines << "MRB_VM_SAFEPOINT_HOOK"
  conf.cc.defines << "FMRB_HAVE_CHECKPOINT"
  # Measurement build only (FMRB_GC_PROFILE=1 rake build:esp32): GC pause
  # histograms in GC.stat. ABI-relevant (grows mrb_gc), so the CMake side reads
  # the same environment variable -- see mruby_abi_defines.cmake.
  if ENV['FMRB_GC_PROFILE'] == '1'
    conf.cc.defines << "MRB_GC_PROFILE"
    conf.cc.defines << "MRB_GC_STATS"
  end
  # Self-supplied mruby timeslice (doc/wasm/, P2). Off by default. With
  # FMRB_TASK_SELF_TICK=1 the VM converts elapsed wall-clock time into ticks from
  # its own dispatch loop (vm.c, patched in lib/upstream/patch) instead of waiting for the
  # mruby_tick task, which a cooperative scheduler never gets to run while a
  # CPU-bound Ruby program holds the CPU. vm.c is compiled here and task_hal.c on
  # the CMake side, so both read this one variable -- see
  # components/picoruby-esp32/CMakeLists.txt.
  if ENV['FMRB_TASK_SELF_TICK'] == '1'
    conf.cc.defines << "MRB_TASK_TICK_SELF_SUPPLY"
  end
  # Select the Modern (Tab5) section of fmrb_pin_assign.h for any rake-built
  # source that includes it. NOTE: gem port sources that use ESP-IDF headers
  # (e.g. picoruby-fmrb-const ports/esp32/const.c, which exposes
  # FmrbHw::PIN_*) are compiled by the picoruby-esp32 IDF component instead;
  # that CMakeLists.txt defines FMRB_HW_MODERN for esp32p4 as well.
  conf.cc.defines << "FMRB_HW_MODERN"

  if ENV['PICORB_DEBUG']
    conf.cc.defines << "ESTALLOC_DEBUG"
    conf.enable_debug
  end

  conf.picoruby

  # HAL port selection: on esp32 the rake build compiles NO ports at all
  # (CrossBuild default when conf.ports is unset). Every needed port requires
  # ESP-IDF headers and is compiled by the picoruby-esp32 CMake component
  # (PICORUBY_SRCS); see family_mruby_esp32.rb for details.

  # Common gems
  conf.gembox "family_mruby"

  # mruby extension gems
  dir = "#{MRUBY_ROOT}/mrbgems/picoruby-mruby/lib/mruby/mrbgems"
  conf.gem gemdir: "#{dir}/mruby-kernel-ext"
  conf.gem gemdir: "#{dir}/mruby-string-ext"
  conf.gem gemdir: "#{dir}/mruby-array-ext"
  conf.gem gemdir: "#{dir}/mruby-time"
  conf.gem gemdir: "#{dir}/mruby-objectspace"
  conf.gem gemdir: "#{dir}/mruby-metaprog"
  conf.gem gemdir: "#{dir}/mruby-error"
  conf.gem gemdir: "#{dir}/mruby-sprintf"
  conf.gem gemdir: "#{dir}/mruby-math"
  # mruby-dir's include/dir_hal.h reads dir_hal_features.h, which a port
  # exports (mruby 7a7311170); this build compiles no port, and its dir HAL
  # is lib/upstream/hal-esp32-dir/dir_hal.c (CMake), whose header it is.
  # This file is read from lib/upstream/ or from its copy in picoruby's
  # build_config/, so the repository is found by walking up.
  core = File.expand_path(__dir__)
  core = File.dirname(core) until File.directory?("#{core}/lib/upstream/hal-esp32-dir") || core == "/"
  conf.gem gemdir: "#{dir}/mruby-dir" do |spec|
    spec.cc.include_paths << "#{core}/lib/upstream/hal-esp32-dir/include"
  end

  # Hardware peripheral gems
  hw = "#{MRUBY_ROOT}/mrbgems"
  conf.gem gemdir: "#{hw}/picoruby-gpio"
  conf.gem gemdir: "#{hw}/picoruby-rmt"
  conf.gem gemdir: "#{hw}/picoruby-i2c"

  # RTC drivers (pure Ruby, depend on picoruby-i2c).
  # Tab5 carries an RX8130; RX8900 stays in for code shared with Retro.
  conf.gem core: "picoruby-rx8900"
  conf.gem core: "picoruby-rx8130"

  # Six-axis IMU driver (pure Ruby, depends on picoruby-i2c). Tab5 only:
  # Retro has no IMU, so this is not in the esp32s3 build config.
  conf.gem core: "picoruby-bmi270"

  # Camera (doc/camera): the class is in the firmware of a board that has one,
  # the same boards as fmrb_hw_camera_driver() in components/fmrb_common/
  # fmrb_hw_defines.cmake. FMRB_HAS_CAMERA here is for lazy_mrblib.c
  # (picoruby-fmrb-app), which sets the gem up when an app names Camera.
  if ENV['FMRB_HW_TARGET'] == 'TAB5'
    conf.gem core: "picoruby-fmrb-camera"
    conf.cc.defines << "FMRB_HAS_CAMERA"
  end

  # Ruby networking client API (Modern/P4 only, see doc/reference/ruby_network_api_design.md).
  # picoruby-socket pulls picoruby-mbedtls; ESP-IDF port sources are compiled by
  # components/picoruby-esp32/CMakeLists.txt (PICORUBY_SRCS), lib/upstream/patch applies
  # the esp32p4 build fixes to both mrbgem.rake files.
  conf.gem core: "picoruby-socket"
  conf.gem core: "picoruby-net-http"
  conf.gem core: "picoruby-net-websocket"
  # The server of the Web apps (an .app.toml with rack =, doc/rack_server), on
  # picoruby-socket's TCPServer, and the small Rack it runs when the real one
  # is not on the board. Initialized in an app's VM only when it names
  # FmrbRack or Rack (lazy, family_mruby.gembox).
  conf.gem core: "picoruby-fmrb-rack"
  conf.gem core: "picoruby-fmrb-rack-lite"
  # What the real rack and Sinatra need of the VM beyond its own (doc/rack_server
  # N3; their Ruby is put on the SD card or in storage, lib/ruby/gems): Regexp, the
  # extension gems, Encoding, pack, Method, Time#strftime, Base64 and Digest that fmruby-web's VM
  # has, and picoruby-cruby-compat (Set,
  # StringIO, StringScanner, Monitor ... the same gem fmruby-web builds). All
  # lazy (family_mruby.gembox): Regexp sets up when an app names it, the rest
  # before the first file of those gems loads (picoruby-fmrb-const).
  conf.gem gemdir: "#{dir}/mruby-regexp"
  conf.gem gemdir: "#{dir}/mruby-symbol-ext"
  conf.gem gemdir: "#{dir}/mruby-class-ext"
  conf.gem gemdir: "#{dir}/mruby-range-ext"
  conf.gem gemdir: "#{dir}/mruby-encoding"
  conf.gem gemdir: "#{dir}/mruby-pack"
  conf.gem core: "picoruby-base64"
  conf.gem gemdir: "#{dir}/mruby-proc-ext"
  conf.gem gemdir: "#{dir}/mruby-method"
  conf.gem gemdir: "#{dir}/mruby-toplevel-ext"
  conf.gem gemdir: "#{dir}/mruby-enum-chain"
  conf.gem gemdir: "#{dir}/mruby-proc-binding"
  conf.gem gemdir: "#{dir}/mruby-strftime"
  conf.gem core: "picoruby-digest"
  conf.gem core: "picoruby-cruby-compat"
  # CRuby's Thread, Mutex, ConditionVariable, Queue and Monitor over
  # mruby-task (doc/rack_server N10): a thread is a Task of the app's VM, so a
  # library that reads its socket from a thread of its own (mqtt) runs as it
  # is. Lazy: set up when an app names Thread and the rest.
  conf.gem gemdir: "#{dir}/mruby-task-thread"
  conf.gem gemdir: "#{dir}/mruby-task-monitor"
  # The one-thread forms where those are missing, and the waits (IO.select,
  # a socket's reads) that let the threads run (doc/rack_server N14). Lazy:
  # with Thread and the rest, and with the compat gem, which depends on it.
  conf.gem core: "picoruby-fmrb-thread-io"

  # Zenoh client (Asterism::Zenoh, doc/ruby_asterism): zenoh-pico built single-threaded and
  # polled from Ruby. Modern only (the esp32s3 and wasm configs do not list
  # it). The gem selects zenoh-pico's ESP-IDF platform from the build name;
  # its ports/esp32 sources (system with a PSRAM allocator, the TCP link) are
  # compiled by components/picoruby-esp32/CMakeLists.txt.
  conf.gem core: "picoruby-asterism-zenoh"
  # Asterism (doc/ruby_asterism, A1): proxies for objects on other machines,
  # pure Ruby on top of Asterism::Zenoh and MessagePack.
  conf.gem core: "picoruby-asterism"
  # Family mruby's default node profile (kind, host; V2.5)
  conf.gem core: "picoruby-fmrb-asterism"

  # mruby-checkpoint (doc/checkpoint F6): writes a declared app's VM to an
  # image and resumes it elsewhere. The baseline's table is made on the host
  # (rake checkpoint:table) and linked into main as constant data (flash).
  conf.gem core: "mruby-checkpoint"

  # Only when asked for, never in a release: Kernel#sleep as on the edge
  # target, where a sleep of ten seconds and more lasts until a time of day, so
  # that an app moved in the middle of one wakes when it would have here
  # (doc/cloudflare/instruction_s2.md).
  if ENV['FMRB_LONG_SLEEP'] == '1'
    conf.gem gemdir: File.expand_path('../../edge/gems/mruby-edge-long-sleep', __dir__)
  end
  # conf.gem gemdir: "#{hw}/picoruby-adc"
  # conf.gem gemdir: "#{hw}/picoruby-pwm"
  # conf.gem gemdir: "#{hw}/picoruby-spi"
  # conf.gem gemdir: "#{hw}/picoruby-uart"
  # conf.gem gemdir: "#{hw}/picoruby-watchdog"
end
