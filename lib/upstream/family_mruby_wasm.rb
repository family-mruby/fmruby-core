# libmruby for the WebAssembly target (doc/wasm/, P4a).
#
# family_mruby_linux.rb with the toolchain swapped to Emscripten and the
# pointer width put back to 32 bits. Runs on the HOST (emsdk is not in the
# build container), invoked by rake wasm:mruby -- see rakelib/wasm.rake.
#
# ABI: every layout-affecting MRB_* define here must match what
# wasm/CMakeLists.txt passes to the sources that include mruby headers
# (the same rule as mruby_abi_defines.cmake on the IDF side).
# Carries mruby-checkpoint (doc/checkpoint, report/web_public.md): an app
# moves into and out of the published browser build.

MRuby::CrossBuild.new('family-mruby-wasm') do |conf|
  conf.toolchain('clang')

  conf.cc.command = 'emcc'
  conf.linker.command = 'emcc'
  conf.archiver.command = 'emar'

  conf.cc.host_command = 'gcc'

  # Emscripten pthreads: everything that ends up in the final module must be
  # compiled with -pthread or the atomics/shared-memory ABI does not match.
  conf.cc.flags << '-pthread'

  conf.cc.defines << 'MRB_TICK_UNIT=5'
  conf.cc.defines << 'MRB_TIMESLICE_TICK_COUNT=10'
  # wasm32: ILP32 like the ESP32 targets, unlike the 64-bit linux sim.
  conf.cc.defines << 'MRB_32BIT'
  # With mruby-checkpoint (listed at the end): its hooks in the mruby core
  # (fields of mrb_state, so ABI-relevant: hosted/hosted.cmake has it too),
  # and the glue's define for the gems (picoruby-machine's board_millis
  # offset). Build-wide, before any gem copies the compiler.
  conf.cc.defines << 'MRB_VM_SAFEPOINT_HOOK'
  conf.cc.defines << 'FMRB_HAVE_CHECKPOINT'
  conf.cc.defines << 'MRB_INT64'
  conf.cc.defines << 'MRB_UTF8_STRING'
  conf.cc.defines << 'MRB_NO_BOXING'
  conf.cc.defines << 'MRB_BASELINE_PROFILE=1'
  conf.cc.defines << 'MRB_USE_DEBUG_HOOK'
  # The self-supplied timeslice (doc/wasm/ P2) is not optional here: on the
  # cooperative wasm FreeRTOS port a separate tick task never runs while a
  # CPU-bound Ruby program holds the CPU, so the VM must feed its own ticks.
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
  # Which build this is, for the gem ports. The gfx port asks it before
  # sending a video command: those are answered by the display task, which
  # this build has (wasm/backend/display_video_wasm.c), and refused on Retro.
  # It cannot ask FMRB_HW_MODERN -- that means P4 silicon -- nor
  # FMRB_HW_FAMILY_MODERN, which the Linux simulator also sets.
  conf.cc.defines << 'FMRB_PLATFORM_WASM=1'
  # One process, no ESP-IDF (shared with the native build, doc/linux_native/).
  conf.cc.defines << 'FMRB_PLATFORM_HOSTED=1'
  # Concurrent app ceiling: the mrbgem ports (picoruby-fmrb-app/kernel) size
  # per-app arrays by it, so it MUST match wasm/CMakeLists.txt.
  conf.cc.defines << 'FMRB_MAX_APPS=32'

  conf.picoruby

  # Common gems
  conf.gembox 'family_mruby'

  # Port selection, same reasoning as linux: the rake build compiles each
  # gem's ports/posix (Emscripten is POSIX enough for these), while the
  # FreeRTOS-dependent ports (machine tick, mruby-task case-D tick) are
  # compiled by wasm/CMakeLists.txt against the vendored wasm FreeRTOS port.
  conf.ports :posix
  conf.gem core: 'hal-task-freertos'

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

  # No networking gems: the browser has no BSD sockets to give them
  # (picoruby-socket / net-http / net-websocket are linux/esp32 only).
  # What those pull in on the other builds that is plain computation is here
  # all the same, so that an app has the same methods (and an app moved from
  # the native program finds them, doc/checkpoint F4): Array#pack and
  # String#unpack (mruby-pack, the gem net-websocket takes there) and Base64.
  # EOFError is the socket gem's and stays out with it; URI comes with the
  # compat gem below.
  conf.gem gemdir: "#{dir}/mruby-pack"
  conf.gem core: "picoruby-base64"

  # The Web apps (an .app.toml with rack =, doc/rack_server N11b): the same
  # server app as on the boards, its requests handed over by the page's
  # Service Worker instead of a TCPServer (picoruby-fmrb-rack's src/
  # page_server.c, wasm/web/sw.js), and the small Rack for when the real one
  # is not installed. Lazy (family_mruby.gembox).
  conf.gem core: "picoruby-fmrb-rack"
  conf.gem core: "picoruby-fmrb-rack-lite"
  # What the real rack and Sinatra need of the VM beyond its own, as on the
  # other builds (family_mruby_native.rb says what each is for; all lazy).
  # picoruby-digest is CRuby's Digest over picoruby-mbedtls, which this
  # build then has too: MbedTLS::Digest is what the gem installer checks
  # every file with, and what Asterism::Transfer and the chat's stamps use
  # where Digest is not set up, as on the boards. (Before N11b this build had
  # a Digest::SHA256 of its own, picoruby-fmrb-sha256, which cannot stand
  # beside picoruby-digest's class of the same name.) The threads gems are
  # left out, as before: compat's one-thread Mutex, Queue and Monitor stand in.
  conf.gem gemdir: "#{dir}/mruby-regexp"
  conf.gem gemdir: "#{dir}/mruby-symbol-ext"
  conf.gem gemdir: "#{dir}/mruby-class-ext"
  conf.gem gemdir: "#{dir}/mruby-range-ext"
  conf.gem gemdir: "#{dir}/mruby-encoding"
  conf.gem gemdir: "#{dir}/mruby-proc-ext"
  conf.gem gemdir: "#{dir}/mruby-method"
  conf.gem gemdir: "#{dir}/mruby-toplevel-ext"
  conf.gem gemdir: "#{dir}/mruby-enum-chain"
  conf.gem gemdir: "#{dir}/mruby-proc-binding"
  conf.gem gemdir: "#{dir}/mruby-strftime"
  conf.gem core: "picoruby-digest"
  # Thread.current, Mutex, Queue and Monitor in their one-thread forms (no
  # mruby-task-thread here), and the waits of IO.select (doc/rack_server
  # N14): lazy, with those names and with the compat gem below
  conf.gem core: "picoruby-fmrb-thread-io"
  conf.gem core: "picoruby-cruby-compat"

  # Zenoh and Asterism (doc/ruby_asterism, B1): the same two gems as the
  # Linux and P4 builds. A page cannot open TCP, so zenoh-pico is built for
  # its Emscripten platform with the WebSocket link only (ws/<host>:<port>,
  # zenohd's ws/ listener). The gem compiles the zenoh-pico core here; the
  # platform files (system layer and the WebSocket link, wasm/zenoh/) are
  # compiled by wasm/CMakeLists.txt, the way the P4 build compiles its
  # ESP-IDF ones. The gem reads the platform from ZENOH_PICO_PLATFORM; this
  # rake process (rake wasm:mruby) builds only this configuration, so setting
  # it here reaches nothing else.
  ENV['ZENOH_PICO_PLATFORM'] = 'ZENOH_EMSCRIPTEN'
  # zenoh-pico feature switches the gem's zenoh_generic_config.h leaves
  # overridable. The define list is the whole build's (the gems copy it), and
  # wasm/CMakeLists.txt passes the same values to the platform files.
  conf.cc.defines << 'Z_FEATURE_LINK_TCP=0'
  conf.cc.defines << 'Z_FEATURE_LINK_WS=1'
  # Peer mode needs a listening socket or a wait on several sockets, neither
  # of which a page has: client mode only.
  conf.cc.defines << 'Z_FEATURE_UNICAST_PEER=0'
  # zenoh-pico's platform types come from wasm/zenoh/zp_emscripten_platform.h
  # instead of its own Emscripten header (which lacks <stddef.h> in 1.10.1,
  # and whose WebSocket endpoint is an addrinfo for the socket emulation this
  # build does not use).
  conf.cc.defines << 'ZP_SYSTEM_PLATFORM_HEADER=\\"zp_emscripten_platform.h\\"'
  conf.cc.include_paths << File.expand_path('../../wasm/zenoh', __dir__)
  conf.gem core: "picoruby-asterism-zenoh"
  conf.gem core: "picoruby-asterism"
  # Family mruby's default node profile (kind family_mruby, host "browser"; V2.5)
  conf.gem core: "picoruby-fmrb-asterism"
  # mruby-checkpoint (doc/checkpoint), as on the native program
  # (family_mruby_native.rb says what the two defines are for).
  conf.gem core: "mruby-checkpoint"
end
