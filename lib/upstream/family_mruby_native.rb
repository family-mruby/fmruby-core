# libmruby for the native Linux program (doc/linux_native/, L1).
#
# The browser build's configuration (family_mruby_wasm.rb) with the host gcc
# instead of emcc, and 64-bit pointers like the Linux simulation. Runs on the
# HOST (rake native:mruby), not in the build container -- see
# rakelib/native.rake.
#
# ABI: every layout-affecting MRB_* define here must match what
# hosted/hosted.cmake passes to the sources that include mruby headers (the
# same rule as mruby_abi_defines.cmake on the IDF side). The boot-time guard
# in fmrb_app_init compares sizeof(mrb_state) across the boundary.
#
# Architectures (L3a): the packages are built by rake native:cross inside
# native/docker's image with FMRB_NATIVE_ARCH set. arm64 cross-compiles with
# Debian's aarch64-linux-gnu toolchain; amd64 (or unset, the developer's own
# build on the host) is the plain gcc. Only the target's compiler changes:
# the host tools (mrbc) stay x86_64, and every define below is the same for
# every architecture -- the Ruby bytecode and the Spinel output are shared.
FMRB_NATIVE_TOOL_PREFIX =
  case ENV['FMRB_NATIVE_ARCH'].to_s
  when '', 'amd64' then ''
  when 'arm64' then 'aarch64-linux-gnu-'
  else raise "FMRB_NATIVE_ARCH must be arm64 or amd64 (got #{ENV['FMRB_NATIVE_ARCH']})"
  end

MRuby::CrossBuild.new('family-mruby-native') do |conf|
  conf.toolchain('gcc')

  conf.cc.command = ENV['FMRB_NATIVE_CC'] || "#{FMRB_NATIVE_TOOL_PREFIX}gcc"
  conf.linker.command = ENV['FMRB_NATIVE_CC'] || "#{FMRB_NATIVE_TOOL_PREFIX}gcc"
  conf.archiver.command = ENV['FMRB_NATIVE_AR'] || "#{FMRB_NATIVE_TOOL_PREFIX}ar"

  conf.cc.host_command = 'gcc'

  # The FreeRTOS port runs every task on a pthread.
  conf.cc.flags << '-pthread'

  conf.cc.defines << 'MRB_TICK_UNIT=5'
  conf.cc.defines << 'MRB_TIMESLICE_TICK_COUNT=10'
  conf.cc.defines << 'MRB_INT64'
  conf.cc.defines << 'MRB_UTF8_STRING'
  conf.cc.defines << 'MRB_NO_BOXING'
  conf.cc.defines << 'MRB_BASELINE_PROFILE=1'
  conf.cc.defines << 'MRB_USE_DEBUG_HOOK'
  # The safe point and GC root hooks of mruby-checkpoint (lib/upstream/patch, "fmrb:
  # checkpoint"; the gem is listed at the end). Fields of mrb_state, so
  # ABI-relevant: mirrored in hosted/hosted.cmake. Build-wide, so that it
  # reaches the mruby core.
  conf.cc.defines << 'MRB_VM_SAFEPOINT_HOOK'
  # The builds that carry mruby-checkpoint have the glue that moves an app
  # (main/app/fmrb_app_checkpoint.c, doc/checkpoint F1). Not ABI-relevant (no
  # struct changes with it); the CMake side defines it too, for main/.
  # Here it reaches picoruby-machine (board_millis runs at the VM's offset).
  conf.cc.defines << 'FMRB_HAVE_CHECKPOINT'
  # The self-supplied timeslice (doc/wasm/ P2) is not optional here: the
  # native build runs on the same cooperative FreeRTOS port as the browser,
  # where a separate tick task never runs while a CPU-bound Ruby program holds
  # the CPU, so the VM must feed its own ticks.
  conf.cc.defines << 'MRB_TASK_TICK_SELF_SUPPLY'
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
  # Which build this is, for the gem ports (same names as the CMake side).
  conf.cc.defines << 'FMRB_PLATFORM_HOSTED=1'
  conf.cc.defines << 'FMRB_PLATFORM_NATIVE=1'
  # Concurrent app ceiling: the mrbgem ports (picoruby-fmrb-app/kernel) size
  # per-app arrays by it, so it MUST match hosted/hosted.cmake.
  conf.cc.defines << 'FMRB_MAX_APPS=32'

  conf.picoruby

  # Common gems
  conf.gembox 'family_mruby'

  # Port selection, as on linux and wasm: the rake build compiles each gem's
  # ports/posix, while the FreeRTOS-dependent ports (machine tick, mruby-task
  # case-D tick) are compiled by native/CMakeLists.txt against the hosted
  # FreeRTOS port.
  conf.ports :posix
  conf.gem core: 'hal-task-freertos'
  # mruby-dir's posix port roots every path in one flat flash/ directory; the
  # native namespace is spread over several host roots, so the directory HAL
  # is the file-HAL-backed one (lib/upstream/hal-esp32-dir/dir_hal.c, compiled by
  # native/CMakeLists.txt) and this name-only gem drops the posix port.
  conf.gem core: 'hal-dir-fmrb'

  dir = "#{MRUBY_ROOT}/mrbgems/picoruby-mruby/lib/mruby/mrbgems"
  # The presym scan still preprocesses the dropped posix port, which reads
  # the file HAL's header (doc/api_fixes F7).
  conf.gem gemdir: "#{dir}/mruby-dir" do |spec|
    spec.cc.include_paths << File.expand_path('../../components/fmrb_hal', __dir__)
    spec.cc.include_paths << File.expand_path('../../components/fmrb_common/include', __dir__)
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

  # Networking (doc/linux_native/report/l2n.md): the Linux simulation's set.
  # The gems are unchanged; their posix ports wait in recv, connect,
  # getaddrinfo and OpenSSL, which on the cooperative scheduler would stop
  # every task with them, so the native link routes those calls through the
  # blocking-call gate (native/net/net_wrap.c, hosted/gate/): a helper thread
  # outside FreeRTOS makes the call while the task sleeps. SSL is OpenSSL
  # (linked by native/CMakeLists.txt), verified against the system CA store
  # as on the simulation.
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

  # Zenoh and Asterism, as on the simulation: zenoh-pico built single-threaded
  # for its unix platform (ZENOH_LINUX, the gem's default for this build name)
  # and polled from Ruby, its TCP link the gem's own (src/zp_tcp_posix.c).
  # The router is the machine's zenoh_router setting
  # (config/boards/native/system_conf.toml: tcp/127.0.0.1:7447).
  #
  # TLS links (tls/<host>:<port>, mutual TLS with the console's credentials
  # in /home/asterism, as on ESP32: doc/linux_native/report/l19.md) on the
  # Mbed TLS picoruby-mbedtls already compiles into this libmruby (it comes
  # with picoruby-socket), so the package gains no library. The gem's stream
  # (ports/posix/zp_tls_posix.c) reads that Mbed TLS's headers and
  # configuration; native/net/mbedtls_tls13.h adds TLS 1.3 and PSA to the
  # configuration (zenohd takes TLS 1.3 only with mutual TLS) for every
  # object of this build, so the library and its users agree on the layout.
  # Its select() waits go through the blocking-call gate like the TCP
  # link's (native/net/net_wrap.c).
  mbedtls_dir = "#{MRUBY_ROOT}/mrbgems/picoruby-mbedtls"
  conf.cc.defines << %Q(MBEDTLS_USER_CONFIG_FILE='"#{File.expand_path('../../native/net/mbedtls_tls13.h', __dir__)}"')
  conf.gem core: "picoruby-asterism-zenoh" do |spec|
    spec.cc.defines << 'Z_FEATURE_LINK_TLS=1'
    spec.cc.defines << %Q(MBEDTLS_CONFIG_FILE='"#{mbedtls_dir}/include/mbedtls_config.h"')
    spec.cc.include_paths << "#{mbedtls_dir}/lib/mbedtls/include"
  end
  conf.gem core: "picoruby-asterism"
  conf.gem core: "picoruby-fmrb-asterism"

  # mruby-checkpoint (doc/checkpoint, F0): writes a running VM's state to an
  # image and resumes it elsewhere. The Linux simulation, the native program
  # and the devices (F6: the P4, and the S3 in report/f6_s3.md). Its hooks are
  # defined above (MRB_VM_SAFEPOINT_HOOK).
  conf.gem core: "mruby-checkpoint"

  # Only when asked for, not in the packages: Kernel#sleep as on the edge
  # target, where a sleep of ten seconds and more lasts until a time of day, so
  # that an app moved in the middle of one wakes when it would have here
  # (doc/cloudflare/instruction_s2.md).
  if ENV['FMRB_NATIVE_LONG_SLEEP'] == '1'
    conf.gem gemdir: File.expand_path('../../edge/gems/mruby-edge-long-sleep', __dir__)
  end
end
