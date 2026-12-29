MRuby::CrossBuild.new("esp32") do |conf|
  conf.toolchain("gcc")

  conf.cc.command = "xtensa-esp32-elf-gcc"
  conf.linker.command = "xtensa-esp32-elf-gcc"
  conf.archiver.command = "xtensa-esp32-elf-ar"

  conf.cc.host_command = "gcc"
  conf.cc.flags << "-Wall"
  conf.cc.flags << "-Wno-format"
  conf.cc.flags << "-Wno-unused-function"
  conf.cc.flags << "-Wno-maybe-uninitialized"
  conf.cc.flags << "-mlongcalls"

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
  # mrb_ro_data_p from the firmware's .flash.rodata
  # (lib/upstream/mruby-ro-data-esp32/ro_data.c): an irep linked into the
  # firmware -- the gems' mrblib, a built-in app -- is used where it is
  # instead of being copied into the VM's pool at every load. Without it the
  # shell's pool on the S3 was full before its first command (doc/
  # doc/archive/launcher_curation/report/sh3.md). MRB_LINK_TIME_RO_DATA_P too, as
  # picoruby's r2p2 configurations have it: without it mruby/value.h follows
  # the declaration with `#define mrb_ro_data_p(p) FALSE`. Mirrored in
  # mruby_abi_defines.cmake.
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
  # mruby-checkpoint (doc/checkpoint F6, S3: report/f6_s3.md; the gem is
  # listed at the end): its safe point and GC root hooks, fields of
  # mrb_state (in the VM's pool, so PSRAM, not internal RAM). ABI-relevant:
  # mirrored in components/picoruby-esp32/mruby_abi_defines.cmake.
  # FMRB_HAVE_CHECKPOINT is the glue's (main/app/fmrb_app_checkpoint.c) and
  # reaches picoruby-machine (board_millis runs at the VM's offset).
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

  if ENV['PICORB_DEBUG']
    conf.cc.defines << "ESTALLOC_DEBUG"
    conf.enable_debug
  end

  conf.picoruby

  # HAL port selection: on esp32 the rake build compiles NO ports at all
  # (CrossBuild default when conf.ports is unset). Every needed port
  # (machine/env/rng/io-console/uart/require esp32, mruby-task freertos
  # task_hal, mbedtls common, dir_hal, socket) requires ESP-IDF headers and
  # is compiled by the picoruby-esp32 CMake component (PICORUBY_SRCS).
  # Setting conf.ports here makes rake pick up gem ports it cannot compile
  # (missing IDF headers) or duplicate the CMake-built ones at link time.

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
  # Regexp, as on the P4: lazy (family_mruby.gembox), set up in an app's VM
  # when the app first names it or uses a literal.
  conf.gem gemdir: "#{dir}/mruby-regexp"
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

  # RTC driver (pure Ruby, depends on picoruby-i2c)
  conf.gem core: "picoruby-rx8900"

  # StackChan (doc/stackchan): the app's side of the robot's HTTP API, in that
  # board's firmware alone. FMRB_HAS_STACKCHAN is for lazy_mrblib.c
  # (picoruby-fmrb-app), which sets the gem up when an app names it.
  if ENV['FMRB_HW_TARGET'] == 'STACKCHAN'
    conf.gem core: "picoruby-fmrb-stackchan"
    conf.cc.defines << "FMRB_HAS_STACKCHAN"
  end

  # Six-axis sensor driver (pure Ruby, depends on picoruby-i2c). Only with
  # FMRB_IMU=1 (the StickS3's default; see the Rakefile): Retro and the
  # AtomS3R build leave it out.
  conf.gem core: "picoruby-bmi270" if ENV['FMRB_IMU'] == '1'

  # Ruby networking client API (see doc/reference/ruby_network_api_design.md). Narya
  # only: ATOM shares this build config but keeps WiFi disabled in its
  # sdkconfig, and picoruby-socket would pull mbedTLS into an image that can
  # never use it. picoruby-socket pulls picoruby-mbedtls; the ESP-IDF port
  # sources are compiled by components/picoruby-esp32/CMakeLists.txt.
  unless ENV['FMRB_HW_TARGET'].to_s == 'ATOM_DISPLAY'
    conf.gem core: "picoruby-socket"
    conf.gem core: "picoruby-net-http"
    conf.gem core: "picoruby-net-websocket"
  end
  # Asterism (doc/ruby_asterism): the Zenoh binding over zenoh-pico (built
  # single-threaded, polled from Ruby, allocating from PSRAM only) and the
  # pure Ruby layers on top. Only with FMRB_ASTERISM=1 (the default of
  # NARYAv3, the AtomS3R and the StickS3; see the Rakefile). The gem selects zenoh-pico's ESP-IDF
  # platform from the build name; its ports/esp32 sources are compiled by
  # components/picoruby-esp32/CMakeLists.txt under the same variable.
  if ENV['FMRB_ASTERISM'] == '1'
    conf.gem core: "picoruby-asterism-zenoh" do |spec|
      # The StackChan's face app polls the network between two pictures of the
      # face and answers HTTP (within 2 s) in the same loop, so what Zenoh waits
      # for in one step is short there, and a lost session is closed instead of
      # opened again inside a poll: the app connects again itself
      # (doc/stackchan/report/s8a.md). The gem's documented build options; the
      # same values in components/picoruby-esp32/CMakeLists.txt.
      if ENV['FMRB_HW_TARGET'] == 'STACKCHAN'
        spec.cc.defines << "Z_FEATURE_AUTO_RECONNECT=0"
        spec.cc.defines << "Z_TRANSPORT_CONNECT_TIMEOUT=1000"
        spec.cc.defines << "PICORUBY_ZENOH_CONNECT_TIMEOUT_MS=1000"
        spec.cc.defines << "PICORUBY_ZENOH_SEND_TIMEOUT_MS=1000"
        spec.cc.defines << "PICORUBY_ZENOH_TLS_HANDSHAKE_TIMEOUT_MS=1500"
      end
    end
    conf.gem core: "picoruby-asterism"
    # Family mruby's default node profile (kind, host; V2.5)
    conf.gem core: "picoruby-fmrb-asterism"
  end
  # mruby-checkpoint (doc/checkpoint F6): writes a declared app's VM to an
  # image and resumes it elsewhere. The baseline's table is made on the host
  # (rake checkpoint:table) and linked into main as constant data (flash).
  conf.gem core: "mruby-checkpoint"
  # conf.gem gemdir: "#{hw}/picoruby-adc"
  # conf.gem gemdir: "#{hw}/picoruby-pwm"
  # conf.gem gemdir: "#{hw}/picoruby-spi"
  # conf.gem gemdir: "#{hw}/picoruby-uart"
  # conf.gem gemdir: "#{hw}/picoruby-watchdog"
end
