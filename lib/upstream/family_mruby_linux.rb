MRuby::CrossBuild.new('family-mruby-linux') do |conf|
  conf.toolchain('gcc')

  conf.cc.command = 'gcc'
  conf.linker.command = 'gcc'
  conf.archiver.command = 'ar'

  conf.cc.host_command = 'gcc'

  conf.cc.defines << 'MRB_TICK_UNIT=5'
  conf.cc.defines << 'MRB_TIMESLICE_TICK_COUNT=10'
  conf.cc.defines << 'MRB_INT64'
  # Set UTF-8 string support at the build_config level so it applies to the
  # mruby core (which defines mrb_utf8len_table / mrb_utf8len / mrb_utf8_strlen)
  # as well as the gems that reference them (mruby-string-ext). Setting it only
  # inside picoruby-mruby's mrbgem.rake ran after the core, leaving the table
  # undefined at link.
  conf.cc.defines << 'MRB_UTF8_STRING'
  # MRB_NO_BOXING and the profile must also be build-wide: they change
  # sizeof(mrb_state) / mrb_value. Setting them only in picoruby-mruby's
  # mrbgem.rake reaches the mruby core and dependency gems but NOT
  # picoruby-mruby's own sources (a gem's compiler is cloned before its
  # mrbgem.rake body runs), splitting the ABI inside libmruby itself.
  # Keep in sync with components/picoruby-esp32/mruby_abi_defines.cmake.
  conf.cc.defines << 'MRB_NO_BOXING'
  conf.cc.defines << 'MRB_BASELINE_PROFILE=1'
  # Enable the VM instruction fetch hook (code_fetch_hook) used by the remote
  # debugger (doc/vm_remote_debug_*). This adds two function pointers to
  # mrb_state, changing sizeof(mrb_state), so it MUST be mirrored in
  # components/picoruby-esp32/mruby_abi_defines.cmake (common part) or the
  # boot-time ABI guard aborts. Enabled on every target since Phase 3a.
  conf.cc.defines << 'MRB_USE_DEBUG_HOOK'
  # The safe point and GC root hooks of mruby-checkpoint (lib/upstream/patch, "fmrb:
  # checkpoint"; the gem is listed at the end). Fields of mrb_state, so
  # ABI-relevant: mirrored in components/picoruby-esp32/mruby_abi_defines.cmake.
  # Build-wide, so that it reaches the mruby core.
  conf.cc.defines << 'MRB_VM_SAFEPOINT_HOOK'
  # The builds that carry mruby-checkpoint have the glue that moves an app
  # (main/app/fmrb_app_checkpoint.c, doc/checkpoint F1). Not ABI-relevant (no
  # struct changes with it); the CMake side defines it too, for main/.
  # Here it reaches picoruby-machine (board_millis runs at the VM's offset).
  conf.cc.defines << 'FMRB_HAVE_CHECKPOINT'
  # Measurement build only (FMRB_GC_PROFILE=1 rake build:linux): GC pause
  # histograms in GC.stat. Also ABI-relevant (it grows mrb_gc), so the CMake
  # side reads the same environment variable -- see mruby_abi_defines.cmake and
  # doc/midi/report/p6.md.
  if ENV['FMRB_GC_PROFILE'] == '1'
    conf.cc.defines << 'MRB_GC_PROFILE'
    conf.cc.defines << 'MRB_GC_STATS'
  end
  # Self-supplied mruby timeslice (doc/wasm/, P2). Off by default. With
  # FMRB_TASK_SELF_TICK=1 the VM converts elapsed wall-clock time into ticks from
  # its own dispatch loop (vm.c, patched in lib/upstream/patch) instead of waiting for the
  # mruby_tick task, which a cooperative scheduler never gets to run while a
  # CPU-bound Ruby program holds the CPU. vm.c is compiled here and task_hal.c on
  # the CMake side, so both read this one variable -- see
  # components/picoruby-esp32/CMakeLists.txt.
  if ENV['FMRB_TASK_SELF_TICK'] == '1'
    conf.cc.defines << 'MRB_TASK_TICK_SELF_SUPPLY'
  end
  conf.cc.defines << 'PICORB_PLATFORM_POSIX'
  conf.cc.defines << 'PICORB_ALLOC_ESTALLOC'
  conf.cc.defines << 'PICORB_ALLOC_ALIGN=8'
  # The compiler (mruby-compiler 27a47f9, Prism 2). MRC_USE_THREAD_LOCAL makes
  # its process-wide state per thread (global_mrb and the parse's presym ids):
  # every app compiles on its own task, and two compiles at once would
  # otherwise read each other's symbol numbers. The Prism arena's block size
  # and the constant pool's first size are upstream's microcontroller values
  # (the r2p2 build configs): Prism's 8KB default blocks waste the VM's heap.
  conf.cc.defines << 'MRC_USE_THREAD_LOCAL'
  conf.cc.defines << 'PM_ARENA_INITIAL_SIZE=2048'
  conf.cc.defines << 'PM_CONSTANT_POOL_MIN_CAPACITY=128'
  conf.cc.defines << 'FMRB_NO_IO_CONSOLE'

  if ENV['PICORB_DEBUG']
    conf.cc.defines << 'ESTALLOC_DEBUG'
    conf.enable_debug
  end

  conf.picoruby

  # Common gems
  conf.gembox 'family_mruby'

  # HAL port selection. Upstream folded the standalone hal-*-task/-dir gems into
  # per-gem ports/<name>/ dirs, compiled by the rake build when conf.ports lists
  # a matching port (a CrossBuild compiles none unless set). The rake build has
  # no FreeRTOS headers, so FreeRTOS-dependent ports (the machine tick and the
  # mruby-task case-D tick) are compiled on the CMake/ESP-IDF side instead
  # (PICORUBY_SRCS, which PRIV_REQUIRES freertos). Here we only let the rake
  # build pick posix ports (socket, mruby-dir, and picoruby-machine's console).
  conf.ports :posix
  # ...but mruby-task's posix port is a SIGALRM+setitimer timer that collides
  # with the Linux FreeRTOS POSIX simulator's own signal scheduler (instruct
  # sec 3.5) and would race case-D. This name-only gem makes mruby-task drop its
  # port (resolve_external_hal!); its HAL comes from the CMake-built freertos
  # port (mrbgems/mruby-task/ports/freertos/task_hal.c).
  conf.gem core: 'hal-task-freertos'

  # mruby-dir is still an explicit dep (it is not pulled in transitively).
  # NOTE: hal-posix-io is NOT loaded (it depends on mruby-io which conflicts with fmrb-io)
  dir = "#{MRUBY_ROOT}/mrbgems/picoruby-mruby/lib/mruby/mrbgems"
  # Its posix port (lib/upstream/patch/.../mruby-dir/ports/posix/dir_hal.c)
  # resolves paths and keeps the working directory through the file HAL
  # (doc/api_fixes F7), so it reads the HAL's header.
  # This file is read from lib/upstream/ or from its copy in picoruby's
  # build_config/, so the repository is found by walking up.
  core = File.expand_path(__dir__)
  core = File.dirname(core) until File.directory?("#{core}/components/fmrb_hal") || core == "/"
  conf.gem gemdir: "#{dir}/mruby-dir" do |spec|
    spec.cc.include_paths << "#{core}/components/fmrb_hal"
    spec.cc.include_paths << "#{core}/components/fmrb_common/include"
  end

  # mruby extension gems
  conf.gem gemdir: "#{dir}/mruby-kernel-ext"
  conf.gem gemdir: "#{dir}/mruby-string-ext"
  conf.gem gemdir: "#{dir}/mruby-array-ext"
  conf.gem gemdir: "#{dir}/mruby-time"
  conf.gem gemdir: "#{dir}/mruby-objectspace"
  conf.gem gemdir: "#{dir}/mruby-metaprog"
  conf.gem gemdir: "#{dir}/mruby-error"
  conf.gem gemdir: "#{dir}/mruby-sprintf"
  conf.gem gemdir: "#{dir}/mruby-math"

  # Ruby networking client API (see doc/reference/ruby_network_api_design.md).
  # ports/posix sources are compiled automatically by the picoruby build.
  # SSL uses OpenSSL (libssl-dev in the build container); the system CA
  # store verifies HTTPS by default, matching the esp32p4 behavior.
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
  # polled from Ruby. Linux (sim) and P4 -- the esp32s3 / wasm build
  # configs do not list it. `rake setup` copies the gem with the pinned
  # zenoh-pico sources (lib/upstream/ZENOH_PICO_PIN) into the picoruby tree.
  conf.gem core: "picoruby-asterism-zenoh"
  # Asterism (doc/ruby_asterism, A1): proxies for objects on other machines,
  # pure Ruby on top of Asterism::Zenoh and MessagePack.
  conf.gem core: "picoruby-asterism"
  # Family mruby's default node profile (kind family_mruby, host "sim"; V2.5)
  conf.gem core: "picoruby-fmrb-asterism"

  # mruby-checkpoint (doc/checkpoint, F0): writes a running VM's state to an
  # image and resumes it elsewhere. The Linux simulation, the native program
  # and the devices (F6: the P4, and the S3 in report/f6_s3.md). Its hooks are
  # defined above (MRB_VM_SAFEPOINT_HOOK).
  conf.gem core: "mruby-checkpoint"
end
