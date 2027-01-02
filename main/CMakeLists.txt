set(COMPONENTS main)
# Development build: the remote control (/app/launch, /app/list, /fs/*) is free
# -- no pairing, every file. OFF is a release build: the same endpoints behind
# the guard (doc/remote_guard). See the longer note beside the
# target_compile_definitions below.
option(FMRB_DEV_REMOTE_CTL "Development build: the remote control needs no pairing and reaches every file" ON)

set(COMPONENT_SRCS
    "main.c"
    "boot/boot.c"
    "app/fmrb_app.c"
    "app/fmrb_app_pool.c"
    # A running app's VM pool grows by a page (doc/vm_mem_pages).
    "app/fmrb_app_grow.c"
    "app/fmrb_app_task.c"
    "app/fmrb_app_error.c"
    "app/fmrb_app_window.c"
    # Maximize, half screen and back, and the maximize button (doc/window_maximize).
    "app/fmrb_app_layout.c"
    "app/fmrb_layout_geom.c"
    "app/fmrb_app_pack.c"
    "app/fmrb_app_spawner.c"
    # The app shell (doc/app_boundary W3): window, frame and life in C for an
    # app that only exports functions (Lua today).
    "app/fmrb_app_shell.c"
    "app/fmrb_boundary_gfx.c"
    # draw_mesh / draw_lines3d / project3d (doc/line_batch_3d)
    "app/fmrb_boundary_gfx3d.c"
    "app/fmrb_boundary_audio.c"
    "app/fmrb_boundary_app.c"
    "app/fmrb_boundary_file.c"
    "app/fmrb_boundary_log.c"
    "app/fmrb_boundary_uart.c"
    "app/fmrb_app_checkpoint.c"
    "app/fmrb_app_transfer.c"
    "kernel/fmrb_kernel.c"
    # Which files the BLE console (and a restricted devctl) may read and write (the WiFi
    # password, the Asterism keys), and the setup mode's decision the kernel
    # makes on every target. Pure C, tested on the host (rake secret:test).
    "kernel/fmrb_secret_path.c"
    # Who may use a release build's WiFi remote control: the switch in
    # Config, the pairing number, the PCs' tokens, where they may write
    # (doc/remote_guard G1-G2). Pure C, tested on the host (rake
    # remote_guard:test); every target has it so FmrbSystem answers the same.
    "kernel/fmrb_remote_guard.c"
    # The sim's stand-in for it (system_conf sim_remote_guard), so Config's
    # remote control row can be checked there; empty on every other build.
    "kernel/fmrb_remote_guard_sim.c"
    # Battery-backed clock. Target independent on purpose: the whole file is a
    # no-op off ESP32, and keeping it in one list means the kernel Ruby never
    # has to know which engine or platform it is running on.
    "kernel/fmrb_rtc.c"
    # The OS services the desktop asks (network, battery, volume, power):
    # the default table, what every target answered before L6
    # (doc/linux_native). The native program installs a Linux one.
    "kernel/fmrb_platform_sys.c"
    # The machine's clipboard (L12a), one text every app shares.
    "kernel/fmrb_clipboard.c"
    "kernel/host/host_task.c"
    # Kanji conversion (doc/kanji_input): the reading and the line at the
    # bottom of the screen (host task), and the dictionary's own task.
    "kernel/host/host_kanji.c"
    "kernel/host/kanji_lookup.c"
    "drivers/usb/fmrb_keymap.c"
    "drivers/usb/fmrb_kana.c"
    "drivers/led_status/status_led.c"
    # Remote debugger core (target independent). Transports are per-target.
    "drivers/debug/fmrb_debug_proto.c"
    "drivers/debug/fmrb_debug_ctx.c"
    "drivers/debug/fmrb_debugd.c"
    # Filesystem cost measurement (target independent on purpose: the Linux
    # build is the fast-storage control for the ESP32 numbers).
    "conn_check/fs_bench.c"
    # The FFT every engine is compared against, and the shim that lets an mruby
    # task call the Spinel-compiled one (doc/mic_spectrum). Both target
    # independent: the Linux build is where correctness is settled, the device
    # is where the numbers are taken. The shim compiles to stubs unless
    # FMRB_FFT_SPINEL is defined below.
    # gem-local firmware C (picoruby-fmrb-fft/native): kept with the rest of the
    # gem, compiled into main by path. NOT under src/ or ports/ of the gem, so
    # the mrbgem build does not also compile it (no duplicate symbols).
    "${CMAKE_CURRENT_LIST_DIR}/../lib/gems/picoruby-fmrb-fft/native/fmrb_fft_bench.c"
    "${CMAKE_CURRENT_LIST_DIR}/../lib/gems/picoruby-fmrb-fft/native/fmrb_fft_spinel.c"
    # SpinelHello sample gem (minimal "Spinel as a gem"): always built.
    "${CMAKE_CURRENT_LIST_DIR}/../lib/gems/picoruby-fmrb-spinel-hello/native/spinel_hello_native.c"
    # Raycast gem (doc/raycast_spinel): the receiver that lets the raycaster app
    # run its ray loop on either engine. Always built, like SpinelHello.
    "${CMAKE_CURRENT_LIST_DIR}/../lib/gems/picoruby-fmrb-raycast/native/raycast_native.c"
)
set(COMPONENT_LINUX_SRCS
    "drivers/usb/usb_task_linux.c"
    "drivers/debug/fmrb_debug_transport_tcp.c"
)
set(COMPONENT_ESP32_SRCS
    "drivers/usb/usb_task.c"
    "drivers/usb/hid_report_parser.c"
    "drivers/usb/hid_device_config.c"
    "drivers/usb/hid_gamepad.c"
    "drivers/ble/ble_framing.c"
    "drivers/debug/fmrb_debug_transport_ble.c"
    "drivers/hw_proxy/hw_proxy.c"
    "drivers/hw_proxy/hw_proxy_file.c"
    "drivers/hw_proxy/hw_proxy_gpio.c"
    "drivers/hw_proxy/hw_proxy_i2c.c"
    "drivers/hw_proxy/hw_proxy_rmt.c"
    "conn_check/spi_conn_check.c"
    "conn_check/usb_hid_conn_check.c"
    "conn_check/i2c_conn_check.c"
    "conn_check/sd_conn_check.c"
    # Files over the serial console (doc/archive/serial_fs): the line protocol and
    # the console UART's side. In every ESP32 build, release included.
    "drivers/serial_fs/serial_fs_proto.c"
    "drivers/serial_fs/serial_fs_esp32.c"
)

# Include Ruby to bytecode compilation script
include(${CMAKE_CURRENT_LIST_DIR}/ruby/compile_ruby_to_bytecode.cmake)

# Find all Ruby files in ruby/kernel/
file(GLOB KERNEL_RUBY_FILES ${CMAKE_CURRENT_LIST_DIR}/ruby/kernel/*.rb)

# Find all Ruby files in ruby/default_app/
file(GLOB DEFAULT_APP_RUBY_FILES ${CMAKE_CURRENT_LIST_DIR}/ruby/default_app/*.rb)

# The service host is Modern-only (doc/user_extension/services/plan.md): Retro
# is the machine with 6% of its flash left and no internal RAM to spare, so its
# firmware does not carry the host at all -- not the bytecode here, not the
# entry in the spawner table (FMRB_HW_FAMILY_MODERN), and not the sample
# services in the storage image (the top-level CMakeLists). The kernel's boot
# gate is what stops the simulator from starting it.
include(${CMAKE_CURRENT_LIST_DIR}/../components/fmrb_common/fmrb_hw_defines.cmake)
fmrb_hw_family_is_modern(FMRB_BUILD_IS_MODERN)
if(NOT FMRB_BUILD_IS_MODERN)
    list(REMOVE_ITEM DEFAULT_APP_RUBY_FILES
         ${CMAKE_CURRENT_LIST_DIR}/ruby/default_app/services.app.rb)
endif()

# The remote shell's mark on the menu bar is for Modern (and the browser
# build, which builds its own bytecode): doc/remote_shell. A Retro desktop
# (S3 and the Retro sim) takes the stand-in that draws nothing, so its VM
# pool does not carry the mark's code. generate_ruby_bytecode_commands reads
# FMRB_MIXIN_EXCLUDE_<app> / FMRB_MIXIN_EXTRA_<app> for an app's subdirectory.
# The same for what the desktop says about the C6's version (doc/wifi_latency),
# which only a P4 board has; the Spinel desktop gets that stand-in from
# tools/spinel/gen_app_combined.rb.
if(NOT FMRB_BUILD_IS_MODERN)
    set(FMRB_MIXIN_EXCLUDE_system_desktop
        ${CMAKE_CURRENT_LIST_DIR}/ruby/kernel/system_desktop/rshell_mark.rb
        ${CMAKE_CURRENT_LIST_DIR}/ruby/kernel/system_desktop/c6_notice.rb)
    set(FMRB_MIXIN_EXTRA_system_desktop
        ${CMAKE_CURRENT_LIST_DIR}/ruby/kernel/system_desktop_retro/rshell_mark.rb
        ${CMAKE_CURRENT_LIST_DIR}/ruby/kernel/system_desktop_retro/c6_notice.rb)
endif()
# The update of the C6's firmware from the desktop (doc/c6_update) is for the
# firmware that speaks esp-hosted 2.x; every other takes the stand-in.
if(NOT (FMRB_BUILD_IS_MODERN AND "$ENV{FMRB_ESP_HOSTED_LINE}" STREQUAL "2"))
    list(APPEND FMRB_MIXIN_EXCLUDE_system_desktop
         ${CMAKE_CURRENT_LIST_DIR}/ruby/kernel/system_desktop/c6_update.rb)
    list(APPEND FMRB_MIXIN_EXTRA_system_desktop
         ${CMAKE_CURRENT_LIST_DIR}/ruby/kernel/system_desktop_retro/c6_update.rb)
endif()

# The editor (default/editor, default/editor_fs) is not in an ESP32 firmware
# built with FMRB_EDITOR=0 (the AtomS3R's and StickS3's default; the
# Rakefile): no bytecode here, no Spinel editor below, and FMRB_NO_EDITOR
# takes its entries out of the spawner's table, which then refuses the two
# names (fmrb_app_spawner.c). Its gems and their ports go by the same
# variable (lib/upstream/family_mruby.gembox, components/picoruby-esp32). The
# Linux simulation always has the editor.
set(FMRB_NO_EDITOR OFF)
if(NOT IDF_TARGET STREQUAL "linux" AND "$ENV{FMRB_EDITOR}" STREQUAL "0")
    set(FMRB_NO_EDITOR ON)
    list(REMOVE_ITEM DEFAULT_APP_RUBY_FILES
         ${CMAKE_CURRENT_LIST_DIR}/ruby/default_app/editor.app.rb)
endif()

# The desktop (system_desktop) and the App Store (default/appstore) are not
# in an ESP32 firmware built with FMRB_DESKTOP=0 / FMRB_APPSTORE=0 (the Mini
# boards' defaults, the Rakefile's MINI_BUILD_DEFAULTS;
# doc/headless_s3/report/ms3.md): no bytecode here (nor the Spinel desktop
# below), and FMRB_NO_DESKTOP / FMRB_NO_APPSTORE take their entries out of
# the spawner's table, which then refuses the names (fmrb_app_spawner.c).
# Without the desktop the kernel boots startup_app alone whatever boot_mode
# says (fmrb_kernel.c). The Linux simulation always has both.
set(FMRB_NO_DESKTOP OFF)
if(NOT IDF_TARGET STREQUAL "linux" AND "$ENV{FMRB_DESKTOP}" STREQUAL "0")
    set(FMRB_NO_DESKTOP ON)
    list(REMOVE_ITEM KERNEL_RUBY_FILES
         ${CMAKE_CURRENT_LIST_DIR}/ruby/kernel/system_desktop.app.rb)
    message(STATUS "FMRB_DESKTOP=0: no desktop in this build (boot_mode is always \"app\")")
endif()
set(FMRB_NO_APPSTORE OFF)
if(NOT IDF_TARGET STREQUAL "linux" AND "$ENV{FMRB_APPSTORE}" STREQUAL "0")
    set(FMRB_NO_APPSTORE ON)
    list(REMOVE_ITEM DEFAULT_APP_RUBY_FILES
         ${CMAKE_CURRENT_LIST_DIR}/ruby/default_app/appstore.app.rb)
    message(STATUS "FMRB_APPSTORE=0: no App Store in this build")
endif()

# The transfer app (default/transfer, doc/release_3_1 R3) talks over
# Asterism, which an ESP32-S3 has only when built with FMRB_ASTERISM=1 (the
# S3 boards' default; the Rakefile): elsewhere on the S3 it is left out --
# no bytecode, and FMRB_NO_TRANSFER_APP takes its entry out of the
# spawner's table. The P4 and the Linux simulation always have Asterism.
set(FMRB_NO_TRANSFER_APP OFF)
if(IDF_TARGET STREQUAL "esp32s3" AND NOT "$ENV{FMRB_ASTERISM}" STREQUAL "1")
    set(FMRB_NO_TRANSFER_APP ON)
    list(REMOVE_ITEM DEFAULT_APP_RUBY_FILES
         ${CMAKE_CURRENT_LIST_DIR}/ruby/default_app/transfer.app.rb)
endif()

# The keyboard-only desktop (doc/linux_native, L4) runs on the native
# program only, which builds its bytecode itself (rakelib/hosted.rake): no
# device or simulation firmware carries it.
list(REMOVE_ITEM KERNEL_RUBY_FILES
     ${CMAKE_CURRENT_LIST_DIR}/ruby/kernel/system_desktop_keys.app.rb)
# Likewise the stand-in for a Linux window (doc/linux_native, L9a): only the
# native program as a compositor starts it.
list(REMOVE_ITEM KERNEL_RUBY_FILES
     ${CMAKE_CURRENT_LIST_DIR}/ruby/kernel/linux_window.app.rb)

# The bytecode goes into this build's own directory (build/ruby_mrb for the
# ESP32 firmware, build-linux/ruby_mrb for the sim), so the two builds no
# longer write the same files and switching between them compiles nothing
# again. main/ruby/*/mrb is the native program's and the browser build's
# (rake native:mrb / wasm:mrb, rakelib/hosted.rake). The remote debugger's
# combinedMaps globs name these directories (tools/debug/fmrb_dap_adapter.py).
set(FMRB_RUBY_MRB_DIR ${CMAKE_BINARY_DIR}/ruby_mrb)

# Step 1: Prepare Ruby bytecode sources (add C files to COMPONENT_SRCS)
prepare_ruby_bytecode_sources(KERNEL_RUBY_FILES ${FMRB_RUBY_MRB_DIR}/kernel COMPONENT_SRCS)
prepare_ruby_bytecode_sources(DEFAULT_APP_RUBY_FILES ${FMRB_RUBY_MRB_DIR}/default_app COMPONENT_SRCS)

# Kernel engine selection (Phase 1 T1-6, Phase 2 T2-5). Default mruby; `spinel`
# swaps the kernel task for the Spinel-compiled combined kernel VM.
set(FMRB_KERNEL_ENGINE "$ENV{FMRB_KERNEL_ENGINE}")
if(NOT FMRB_KERNEL_ENGINE)
    set(FMRB_KERNEL_ENGINE "mruby")
endif()
# Desktop app engine (Phase 4 T4-3). Default mruby; `spinel` swaps system_desktop
# for the Spinel-compiled combined desktop VM (spawned NATIVE, see
# fmrb_app_spawner.c). Independent of the kernel engine so mixed configs
# (mruby kernel + Spinel desktop) are buildable.
set(FMRB_APP_ENGINE_DESKTOP "$ENV{FMRB_APP_ENGINE_DESKTOP}")
if(NOT FMRB_APP_ENGINE_DESKTOP)
    set(FMRB_APP_ENGINE_DESKTOP "mruby")
endif()
set(FMRB_APP_ENGINE_EDITOR "$ENV{FMRB_APP_ENGINE_EDITOR}")
if(NOT FMRB_APP_ENGINE_EDITOR)
    set(FMRB_APP_ENGINE_EDITOR "mruby")
endif()
if(FMRB_NO_DESKTOP)
    set(FMRB_APP_ENGINE_DESKTOP "none")
endif()
if(FMRB_NO_EDITOR)
    if(FMRB_APP_ENGINE_EDITOR STREQUAL "spinel")
        message(STATUS "FMRB_EDITOR=0: no editor in this build, FMRB_APP_ENGINE_EDITOR=spinel has nothing to compile")
    endif()
    set(FMRB_APP_ENGINE_EDITOR "none")
    message(STATUS "FMRB_EDITOR=0: the editor and its type engine are not in this build")
endif()
# The host-generated Spinel programs (rake spinel:gen): one directory per
# build, so the sim (build-linux/) and the ESP32 firmware (build/) never
# compile each other's (rakelib/spinel.rake).
if(IDF_TARGET STREQUAL "linux")
    set(FMRB_SPINEL_GEN_TARGET linux)
else()
    set(FMRB_SPINEL_GEN_TARGET esp32)
endif()
set(FMRB_SPINEL_GEN_DIR ${CMAKE_CURRENT_LIST_DIR}/ruby/spinel/gen/${FMRB_SPINEL_GEN_TARGET})

# The Spinel FFT backend (doc/mic_spectrum): a Spinel program that is not a VM
# for anything -- an mruby task calls it as a library. On by default; set
# FMRB_FFT_SPINEL=0 in the environment to build without it (the backend then
# reports itself unavailable and the other three still run).
set(FMRB_FFT_SPINEL "$ENV{FMRB_FFT_SPINEL}")
if(NOT DEFINED ENV{FMRB_FFT_SPINEL})
    set(FMRB_FFT_SPINEL "1")
endif()

# Compile the Spinel machinery whenever ANY VM is Spinel -- or when the FFT
# backend above needs the runtime.
# Always TRUE: the SpinelHello sample gem (picoruby-fmrb-spinel-hello) is always
# built and always calls a Spinel library, so the runtime is always compiled.
# Individual VMs (kernel/desktop/editor) and the FFT backend can still be mruby.
set(FMRB_ANY_SPINEL TRUE)
include(${CMAKE_CURRENT_LIST_DIR}/ruby/compile_ruby_to_spinel.cmake)
# Shared FFI helpers (millis, logging) -- referenced by whichever shim(s) below
# compile. Built here (not in a per-engine shim) so a mixed
# mruby-kernel + Spinel-desktop build still resolves them.
# Ruby compiles on a shared stack from the system pool (app/fmrb_compile_stack.c);
# the sim's tasks have big stacks and keep the compiler's weak default.
if(NOT IDF_TARGET STREQUAL "linux")
    list(APPEND COMPONENT_SRCS "app/fmrb_compile_stack.c")
endif()
list(APPEND COMPONENT_SRCS "kernel/fmrb_spx_common.c")

if(FMRB_KERNEL_ENGINE STREQUAL "spinel")
    prepare_ruby_spinel_source(fmrb_kernel_combined ${FMRB_SPINEL_GEN_DIR} COMPONENT_SRCS)
    # The kernel FFI shim (fmrb_msg / transport / status_led) is only needed by
    # the Spinel kernel VM.
    list(APPEND COMPONENT_SRCS "kernel/fmrb_spx_kernel.c")
    message(STATUS "FMRB_KERNEL_ENGINE=spinel: kernel VM replaced by Spinel combined kernel")
endif()

if(FMRB_APP_ENGINE_DESKTOP STREQUAL "spinel")
    prepare_ruby_spinel_source(system_desktop_combined ${FMRB_SPINEL_GEN_DIR} COMPONENT_SRCS)
    # Phase 4 T4-1: FmrbApp / FmrbGfx FFI shims used by the Spinel desktop VM.
    # Plain mrb-free C over the same host_task GFX queue / fmrb_* primitives as
    # the mruby bindings.
    list(APPEND COMPONENT_SRCS "app/fmrb_spx_gfx.c")
    list(APPEND COMPONENT_SRCS "app/fmrb_spx_app.c")
    message(STATUS "FMRB_APP_ENGINE_DESKTOP=spinel: system_desktop replaced by Spinel combined desktop")
endif()

if(FMRB_FFT_SPINEL STREQUAL "1")
    # Not a VM: a Spinel ext program with typed entries, called from an mruby
    # task through picoruby-fmrb-fft/native/fmrb_fft_spinel.c (in
    # COMPONENT_SRCS unconditionally, compiles to stubs without this define).
    prepare_ruby_spinel_source(fft_kernel ${FMRB_SPINEL_GEN_DIR} COMPONENT_SRCS)
    message(STATUS "FMRB_FFT_SPINEL=1: the Spinel FFT backend is in this build")
endif()

# SpinelHello sample gem: a Spinel ext program, always built (no opt-out flag,
# unlike FFT). Its receiver is in lib/gems/picoruby-fmrb-spinel-hello/native/.
prepare_ruby_spinel_source(spinel_hello_kernel ${FMRB_SPINEL_GEN_DIR} COMPONENT_SRCS)

# Raycast gem: same shape, receiver in lib/gems/picoruby-fmrb-raycast/native/.
prepare_ruby_spinel_source(raycast_kernel ${FMRB_SPINEL_GEN_DIR} COMPONENT_SRCS)

if(FMRB_APP_ENGINE_EDITOR STREQUAL "spinel")
    prepare_ruby_spinel_source(editor_combined ${FMRB_SPINEL_GEN_DIR} COMPONENT_SRCS)
    # The editor needs the same FmrbApp / FmrbGfx shims as the desktop, plus the
    # EditorCore FFI. Guarded so a build with both Spinel apps does not add the
    # shared two twice.
    if(NOT FMRB_APP_ENGINE_DESKTOP STREQUAL "spinel")
        list(APPEND COMPONENT_SRCS "app/fmrb_spx_gfx.c")
        list(APPEND COMPONENT_SRCS "app/fmrb_spx_app.c")
    endif()
    list(APPEND COMPONENT_SRCS "app/fmrb_spx_editor.c")
    message(STATUS "FMRB_APP_ENGINE_EDITOR=spinel: default/editor replaced by Spinel combined editor")
endif()

# Set up component dependencies based on target
set(COMPONENT_REQUIRES fmrb_hal fmrb_log fmrb_msg fmrb_transport fmrb_toml fmrb_mem
    fmrb_gfx fmrb_audio fmrb_camera fmrb_kanji fmrb_nlib lua basic micropython
    picoruby-esp32 mem_allocator log tar_lib
    # Remote debugger wire protocol (all targets since Phase 3a).
    msgpack-esp32)

# Spinel engine: link the Spinel runtime (propagates SP_GC_STACK_MAX + include
# dir INTERFACE).
# Any Spinel VM (kernel and/or desktop) needs fmrb_spinel_rt for the runtime
# archive + its INTERFACE include dir (spinel_rt.h for the generated C,
# fmrb_spinel_host.h for the NATIVE spawn wrappers).
if(FMRB_ANY_SPINEL)
    list(APPEND COMPONENT_REQUIRES fmrb_spinel_rt)
endif()

# The other languages (doc/headless_s3/report/ms2.md): a Mini board's
# firmware is built with FMRB_OTHER_LANGS=0 (the Rakefile's
# MINI_BUILD_DEFAULTS) and runs Ruby only. Lua, BASIC and MicroPython then
# compile nothing but keep their headers (their own CMakeLists.txt),
# FMRB_NO_OTHER_LANGS leaves their calls out of this component and the
# spawner refuses a .lua, .bas or .py, and WAMR is not required at all (no
# FMRB_HAVE_WASM: a .wasm is refused the same way). The Linux simulation
# always has them.
set(FMRB_NO_OTHER_LANGS OFF)
if(NOT IDF_TARGET STREQUAL "linux" AND "$ENV{FMRB_OTHER_LANGS}" STREQUAL "0")
    set(FMRB_NO_OTHER_LANGS ON)
    message(STATUS "FMRB_OTHER_LANGS=0: no Lua, BASIC, MicroPython or wasm apps in this build")
endif()

# wasm apps (doc/wasm_apps W1b, W1d): WAMR on the P4, the S3 and the Linux
# simulation.
if((IDF_TARGET STREQUAL "esp32p4" OR IDF_TARGET STREQUAL "esp32s3" OR IDF_TARGET STREQUAL "linux")
   AND NOT FMRB_NO_OTHER_LANGS)
    list(APPEND COMPONENT_REQUIRES fmrb_wamr)
endif()

# Add ESP32-specific components
if(NOT IDF_TARGET STREQUAL "linux")
    list(APPEND COMPONENT_REQUIRES esp_littlefs esp_psram nvs_flash)
    # Measurement probe for the blue flash-write flicker
    # (doc/flash_write_flicker/report/f1.md). Off by default; turn it on with
    #   CMAKE_OPTS="-DFMRB_FLASH_PROBE=ON" rake build:esp32
    # and read the "flash_probe:" lines next to the 5 s render statistics.
    option(FMRB_FLASH_PROBE "Count flash cache-off windows and DSI scan-out gaps" OFF)
    if(IDF_TARGET STREQUAL "esp32p4" AND FMRB_FLASH_PROBE)
        list(APPEND COMPONENT_SRCS "drivers/display_local/flash_flicker_probe.c")
    endif()
    # Per-task CPU usage sampler (doc/reference/cpu_usage.md). Always compiled;
    # it is an empty function unless the sdkconfig has
    # CONFIG_FREERTOS_GENERATE_RUN_TIME_STATS=y (a trial build only).
    list(APPEND COMPONENT_SRCS "drivers/led_status/cpu_stats.c")
    # ESP32-P4 (Modern/Tab5) has no built-in radio; BLE runs as host-only
    # NimBLE with the controller on the ESP32-C6 coprocessor via esp_hosted
    # (SDIO + vHCI), so ble_task.c builds here too. Also add the local Tab5
    # display task (MIPI-DSI via LovyanGFX) + Tab5 Keyboard + local audio.
    # Modern keeps USB host (added in the else branch below).
    if(IDF_TARGET STREQUAL "esp32p4")
        list(APPEND COMPONENT_SRCS
            "drivers/display_local/display_local_task.cpp"
            "drivers/display_local/display_backend.cpp"
            "drivers/display_local/display_backend_ppa.cpp"
            "drivers/display_local/display_backend_cpu.cpp"
            "drivers/display_local/display_blend_cpu.c"
            "drivers/display_local/display_local_vm.cpp"
            "drivers/display_local/display_local_sprite.cpp"
            "drivers/audio_p4/audio_p4_hw.c"
            "drivers/audio_p4/audio_p4_handler.c"
            "drivers/audio_p4/audio_p4_task.c"
            "drivers/display_local/display_local_video.cpp"
            "drivers/display_local/fonts/misaki/lgfx_misaki.c"
            "drivers/display_local/fonts/misaki/lgfx_misaki.cpp"
            # efontJA from the font partition (doc/flash_layout F4)
            "drivers/display_local/fonts/font_ja/font_ja_partition.cpp"
            "drivers/display_local/fonts/font_ja/font_ja_image.c"
            "kernel/host/host_file_local.c"
            "drivers/wifi/wifi_task.c"
            "drivers/wifi/wifi_conf.c"
            "drivers/wifi/c6_link.c"
            "drivers/wifi/c6_judge.c"
            "drivers/wifi/net_guard.c"
            "drivers/remote_desktop/rd_task.c"
            "drivers/remote_desktop/rd_http.c"
            "drivers/remote_desktop/rd_encoder_jpeg.c"
            "drivers/remote_desktop/rd_encoder_h264.c"
            "drivers/remote_desktop/rd_stream.c"
            "drivers/remote_desktop/rd_input.c"
        )
        # The endpoints moved out of rd_http.c so Retro can have them too;
        # the viewer's server registers them from here. Every build: a
        # release build has them behind the guard (doc/remote_guard G2).
        list(APPEND COMPONENT_SRCS "drivers/devctl/devctl_http.c" "drivers/devctl/devctl_info.c")
        # Touch panel and the Tab5 Keyboard accessory are Tab5 hardware.
        # NARYA v4 has neither -- its input comes over USB -- and leaving them
        # in would do more than log failures: tab5_keyboard claims I2C_NUM_0,
        # which on that board is the display's bus. The CoreP4X has a touch
        # panel (same entry, display_local_get_touch) but no keyboard
        # accessory.
        if(NOT FMRB_HW_TARGET STREQUAL "NARYAv4")
            list(APPEND COMPONENT_SRCS "drivers/touch/touch_task.c")
        endif()
        if(NOT FMRB_HW_TARGET STREQUAL "NARYAv4" AND NOT FMRB_HW_TARGET STREQUAL "COREP4X")
            list(APPEND COMPONENT_SRCS "drivers/tab5_keyboard/tab5_keyboard.c")
        endif()
        # Local audio: APU emulator + ES8388 codec (esp_codec_dev) over I2S
        # esp_app_format: esp_app_get_description() for the boot screen
        # esp_partition: the font partition is mapped (font_ja_partition.cpp)
        list(APPEND COMPONENT_REQUIRES m5gfx esp_driver_ppa apu_emu
             esp_codec_dev esp_driver_i2s esp_driver_i2c esp_app_format
             esp_partition)
        # BLE: NimBLE host on P4, controller on the C6 via esp_hosted (bt
        # itself is required below, with the choice of BLE sources).
        list(APPEND COMPONENT_REQUIRES esp_hosted)
        # Remote desktop: WiFi STA over esp_hosted (esp_wifi_remote) +
        # HTTP/WS server + JPEG (MJPEG) / H.264 hardware encoders
        list(APPEND COMPONENT_REQUIRES esp_wifi esp_netif esp_event
             esp_http_server esp_driver_jpeg esp_h264 mbedtls)
    else()
        if(FMRB_HW_TARGET IN_LIST FMRB_HW_MINI_TARGETS)
            # AtomS3R, StickS3: the S3 draws on its own SPI panel with the
            # Modern display task and the software compositor (the wasm
            # drawing path; doc/headless_s3/report/h0.md 5.1). No PPA and no
            # JPEG engine on this chip (display_nojpeg.c), no sound output
            # (audio_none.c) but the StopWatch's beep (audio_stopwatch.cpp).
            list(APPEND COMPONENT_SRCS
                "drivers/display_local/display_local_task.cpp"
                "drivers/display_local/display_backend.cpp"
                "drivers/display_local/display_backend_cpu.cpp"
                "drivers/display_local/display_blend_cpu.c"
                "drivers/display_local/display_local_vm.cpp"
                "drivers/display_local/display_local_sprite.cpp"
                "drivers/display_local/display_nojpeg.c"
                "drivers/display_local/fonts/misaki/lgfx_misaki.c"
                "drivers/display_local/fonts/misaki/lgfx_misaki.cpp"
                "drivers/display_local/fonts/font_ja/font_ja_builtin.cpp"
                "kernel/host/host_file_local.c"
            )
            if(FMRB_HW_TARGET STREQUAL "STOPWATCH")
                list(APPEND COMPONENT_SRCS "drivers/display_local/board/stopwatch/audio_stopwatch.cpp")
            else()
                list(APPEND COMPONENT_SRCS "drivers/audio_p4/audio_none.c")
            endif()
        endif()
        # The display's components for the mini boards, required on every S3
        # board: IDF's requirement scan runs this file without the -D values,
        # so FMRB_HW_TARGET cannot decide a requirement. On the others nothing
        # references them and the linker leaves them out.
        # esp_driver_i2s: the StopWatch's beep, the StackChan's speaker and
        # microphones; esp_driver_cam: the StackChan's camera.
        list(APPEND COMPONENT_REQUIRES m5gfx esp_driver_i2c esp_driver_i2s esp_driver_cam esp_app_format)
        if(NOT FMRB_HW_TARGET STREQUAL "ATOM_DISPLAY")
            # Narya v3: native WiFi STA + mDNS (no remote desktop -- the S3
            # has no hardware video encoder). Mutually exclusive with BLE at
            # runtime; see wifi_task.c.
            list(APPEND COMPONENT_SRCS "drivers/wifi/wifi_task.c" "drivers/wifi/wifi_conf.c"
                                       "drivers/wifi/net_guard.c")
            list(APPEND COMPONENT_REQUIRES esp_wifi esp_netif esp_event)
            # Remote control: no viewer here to hang it off, so it brings its
            # own small server. esp_http_server comes with it, and only on a
            # board that has WiFi at all. Every build: a release build has it
            # behind the guard (doc/remote_guard G2).
            list(APPEND COMPONENT_SRCS "drivers/devctl/devctl_http.c" "drivers/devctl/devctl_info.c"
                                       "drivers/devctl/devctl_task.c")
            # mbedtls: the guard keeps SHA-256 of the tokens (already linked
            # for WiFi; this only adds its headers).
            list(APPEND COMPONENT_REQUIRES esp_http_server mbedtls)
        endif()
        if(FMRB_HW_TARGET STREQUAL "STACKCHAN")
            # The robot's HTTP API on that server (doc/stackchan/plan.md 4.3)
            list(APPEND COMPONENT_SRCS "drivers/stackchan/stackchan_api.c" "drivers/stackchan/stackchan_rules.c"
                                       "drivers/stackchan/stackchan_watch.c" "drivers/stackchan/stackchan_head.c"
                                       "drivers/stackchan/stackchan_motion.c" "drivers/stackchan/stackchan_led.c"
                                       "drivers/stackchan/stackchan_picture.c" "drivers/stackchan/stackchan_decode.cpp"
                                       "drivers/stackchan/stackchan_pngle.c" "drivers/stackchan/stackchan_sound.c"
                                       "drivers/stackchan/stackchan_voice.c" "drivers/stackchan/stackchan_take.c"
                                       "drivers/stackchan/stackchan_camera.c" "drivers/stackchan/stackchan_jpeg.c"
                                       "drivers/stackchan/stackchan_mic.c" "drivers/stackchan/stackchan_ear.c"
                                       "drivers/stackchan/stackchan_touch.c" "drivers/stackchan/stackchan_events.c")
        endif()
    endif()
    if(FMRB_HW_TARGET STREQUAL "ATOM_DISPLAY" OR FMRB_HW_TARGET IN_LIST FMRB_HW_MINI_TARGETS)
        # No USB host (FMRB_HAS_USB_HOST): ATOM_DISPLAY's USB is the Atom's
        # own, and a mini board's only USB port is its console.
        list(REMOVE_ITEM COMPONENT_ESP32_SRCS
            "drivers/usb/usb_task.c"
            "drivers/usb/hid_report_parser.c"
            "drivers/usb/hid_device_config.c"
            "drivers/usb/hid_gamepad.c"
            "conn_check/usb_hid_conn_check.c"
        )
        list(APPEND COMPONENT_ESP32_SRCS "drivers/usb/usb_none.c")
    else()
        list(APPEND COMPONENT_REQUIRES usb_host_hid)
    endif()
    if(FMRB_HW_TARGET STREQUAL "ATOM_DISPLAY")
        # ATOM_DISPLAY: M5GFX receiver
        list(APPEND COMPONENT_SRCS
            "drivers/m5gfx/m5gfx_task.cpp"
            "drivers/i2c_keyboard/i2c_keyboard.c"
        )
    endif()
    # Bluetooth is a build choice of the sdkconfig, open to any board: with
    # CONFIG_BT_ENABLED off the BLE API is answered by ble_none.c (nothing to
    # start, never connected), and the NimBLE stack stays out of the image.
    # bt is required either way: the requirement scan runs before the
    # sdkconfig values are settled, and the component is empty when disabled.
    list(APPEND COMPONENT_REQUIRES bt)
    if(CONFIG_BT_ENABLED)
        list(APPEND COMPONENT_ESP32_SRCS "drivers/ble/ble_task.c")
    else()
        list(APPEND COMPONENT_ESP32_SRCS "drivers/ble/ble_none.c")
    endif()
    list(APPEND COMPONENT_SRCS ${COMPONENT_ESP32_SRCS})
else()
    list(APPEND COMPONENT_SRCS ${COMPONENT_LINUX_SRCS})
    # Simulator-only guard for the log locks (see boot/sim_log_guard.c): the
    # lock-holding regions of the IDF log path are wrapped in the port's
    # critical section so the tick signal cannot park a holder. The wrap has
    # to happen at link time to cover IDF-internal callers too.
    list(APPEND COMPONENT_SRCS "boot/sim_log_guard.c")
endif()

# Machine code for an app's marked methods (doc/pico_aot), made here when the
# app starts; only when asked for. The gem (a submodule: it is a repository of
# its own) is compiled here and not into libmruby, so that a build without it is the same as before. FMRB_PICO_AOT=2,
# for working on it, also takes <name>.paot files, which is code from outside
# the firmware, and on the S3 tmp/pico_aot/flash_unit.c too where there is one:
# the same methods in flash, to compare (tools/pico_aot_s3).
set(FMRB_PICO_AOT 0)
if(IDF_TARGET MATCHES "^esp32(p4|s3)$" AND "$ENV{FMRB_PICO_AOT}" MATCHES "^[12]$")
    set(FMRB_PICO_AOT $ENV{FMRB_PICO_AOT})
    set(PAOT_DIR ${CMAKE_CURRENT_LIST_DIR}/../lib/gems/mruby-pico-aot)
    if(IDF_TARGET STREQUAL "esp32p4")
        set(PAOT_CPU rv32)
    else()
        set(PAOT_CPU xtensa)
    endif()
    set(PAOT_PORT esp32)     # its source is in components/fmrb_nlib
    include(${PAOT_DIR}/paot_sources.cmake)
    set(PAOT_SMALL_SRCS ${PAOT_CONST_SRCS} ${PAOT_MAKE_SRCS})
    if(IDF_TARGET STREQUAL "esp32s3" AND FMRB_PICO_AOT EQUAL 2 AND EXISTS ${CMAKE_CURRENT_LIST_DIR}/../tmp/pico_aot/flash_unit.c)
        set(PAOT_FLASH_UNIT ${CMAKE_CURRENT_LIST_DIR}/../tmp/pico_aot/flash_unit.c)
        message(STATUS "FMRB_PICO_AOT: tmp/pico_aot/flash_unit.c goes into the firmware")
        list(APPEND COMPONENT_SRCS ${PAOT_FLASH_UNIT})
    endif()
    list(APPEND COMPONENT_SRCS
        "app/fmrb_app_native.c"
        ${PAOT_BIND_SRCS}
        ${PAOT_SMALL_SRCS})
    if(FMRB_PICO_AOT EQUAL 2)
        list(APPEND COMPONENT_SRCS ${PAOT_BLOB_SRCS})
    endif()
    message(STATUS "FMRB_PICO_AOT=${FMRB_PICO_AOT}: marked methods of apps become machine code")
endif()

# Composite and scale only what changed (doc/reference/partial_present.md), on
# the P4 boards whose panel the code can write a part of, and on the StackChan;
# the CoreP4X (turned 180 degrees) and the other software compositors draw
# whole frames.
# FMRB_PARTIAL_PRESENT=2 in the environment builds in the check too
# (drivers/display_local/display_partial_check.h). Read when CMake configures.
set(FMRB_PARTIAL_PRESENT 0)
if(IDF_TARGET STREQUAL "esp32s3" AND FMRB_HW_TARGET STREQUAL "STACKCHAN")
    # Its SPI panel takes a rectangle at a time (display_backend_cpu.cpp). No
    # check here: the check reads the panel's frame buffer, which is in the
    # panel's own controller.
    set(FMRB_PARTIAL_PRESENT 1)
elseif(IDF_TARGET STREQUAL "esp32p4" AND FMRB_HW_TARGET MATCHES "^(NARYAv4|TAB5)$")
    set(FMRB_PARTIAL_PRESENT 1)
    list(APPEND COMPONENT_SRCS "drivers/display_local/display_partial_ppa.cpp")
    if("$ENV{FMRB_PARTIAL_PRESENT}" STREQUAL "2")
        set(FMRB_PARTIAL_PRESENT 2)
        list(APPEND COMPONENT_SRCS "drivers/display_local/display_partial_check.cpp")
        message(STATUS "FMRB_PARTIAL_PRESENT=2: the check of the partial present goes in")
    endif()
endif()

# The board half of the local display: one implementation of the board
# display interface (drivers/display_local/board/board_display.h), chosen by
# the board. Its directory also carries board_display_conf.h.
fmrb_hw_board_display(FMRB_BOARD_DISPLAY)
set(BOARD_DISPLAY_INCLUDE_DIRS "")
if(FMRB_BOARD_DISPLAY)
    list(APPEND COMPONENT_SRCS
        "drivers/display_local/board/${FMRB_BOARD_DISPLAY}/board_display_${FMRB_BOARD_DISPLAY}.cpp")
    set(BOARD_DISPLAY_INCLUDE_DIRS
        "drivers/display_local/board" "drivers/display_local/board/${FMRB_BOARD_DISPLAY}")
endif()

# Remote desktop viewer page (Modern only): embedded into the binary and
# served by the on-device HTTP server. Sources live in tools/web/remote/.
set(RD_EMBED_FILES "")
if(IDF_TARGET STREQUAL "esp32p4")
    set(RD_EMBED_FILES
        "${CMAKE_CURRENT_LIST_DIR}/../tools/web/remote/index.html"
        "${CMAKE_CURRENT_LIST_DIR}/../tools/web/remote/remote.js"
        "${CMAKE_CURRENT_LIST_DIR}/../tools/web/remote/keymap.js")
endif()

# mbedTLS's PSA state and cipher-suite list to PSRAM (main/mbedtls_psram.lf)
# whenever .bss may live there. Not tied to TLS 1.3: zenoh-pico's TLS path
# links the PSA core on a board without it too (NARYAv3 with Asterism,
# doc/checkpoint/report/s3_next.md).
set(FMRB_LDFRAGMENTS "")
if(CONFIG_SPIRAM_ALLOW_BSS_SEG_EXTERNAL_MEMORY)
    list(APPEND FMRB_LDFRAGMENTS "mbedtls_psram.lf")
endif()

idf_component_register(
    SRCS ${COMPONENT_SRCS}
    INCLUDE_DIRS "boot" "kernel" "kernel/include" "kernel/host" "../lib/gems/picoruby-fmrb-fft/native" "../lib/gems/picoruby-fmrb-spinel-hello/native" "../lib/gems/picoruby-fmrb-raycast/native" "drivers/led_status" "drivers/usb" "drivers/ble" "drivers/m5gfx" "drivers/i2c_keyboard" "drivers/display_local" ${BOARD_DISPLAY_INCLUDE_DIRS} "drivers/touch" "drivers/tab5_keyboard" "drivers/audio_p4" "drivers/wifi" "drivers/remote_desktop" "drivers/devctl" "drivers/stackchan" "drivers/serial_fs" "drivers/debug" "conn_check"
    REQUIRES ${COMPONENT_REQUIRES}
    EMBED_FILES ${RD_EMBED_FILES}
    LDFRAGMENTS ${FMRB_LDFRAGMENTS}
)

# mruby ABI defines: main/ calls mruby APIs (fmrb_app.c etc.), so it must use
# the exact same layout-affecting MRB_* macros as the rake-built libmruby.
# Must come after idf_component_register: IDF's early requirement scan runs
# this file in script mode (stopping at the register call), where project
# commands like add_compile_definitions do not exist.
include(${CMAKE_CURRENT_LIST_DIR}/../components/picoruby-esp32/mruby_abi_defines.cmake)
fmrb_add_mruby_abi_defines()

# Each build reads its own gen/<build> directory, so the programs there are
# for this platform by construction; this cheap check (run on every build,
# idf.py flash included) keeps it so if a directory is ever filled by hand
# (cmake/check_spinel_gen_platform.cmake).
add_custom_target(fmrb_spinel_gen_platform
    COMMAND ${CMAKE_COMMAND}
            -DGEN_DIR=${FMRB_SPINEL_GEN_DIR}
            -DIDF_TARGET=${IDF_TARGET}
            -P ${CMAKE_CURRENT_LIST_DIR}/../cmake/check_spinel_gen_platform.cmake
    COMMENT "Checking the Spinel programs were generated for ${IDF_TARGET}"
    VERBATIM)
add_dependencies(${COMPONENT_LIB} fmrb_spinel_gen_platform)

# mruby-checkpoint's header, for the glue that moves an app (Linux, the P4 and
# the S3, where libmruby carries the gem; app/fmrb_app_checkpoint.c is empty
# elsewhere).
if(IDF_TARGET STREQUAL "linux" OR IDF_TARGET STREQUAL "esp32p4" OR IDF_TARGET STREQUAL "esp32s3")
    target_include_directories(${COMPONENT_LIB} PRIVATE
        ${CMAKE_CURRENT_LIST_DIR}/../components/picoruby-esp32/picoruby/mrbgems/mruby-checkpoint/include)
endif()
if(IDF_TARGET STREQUAL "linux")
    # The checkpoint table of this build (doc/checkpoint/flash_table.md, Ff):
    # made from the same libmruby and gem ports, linked in as constant data.
    include(${CMAKE_CURRENT_LIST_DIR}/../tools/ckpt_table/ckpt_table.cmake)
    fmrb_ckpt_table_idf(${COMPONENT_LIB})
elseif(IDF_TARGET STREQUAL "esp32p4")
    # The P4's table is made on the host before the firmware is built
    # (rake checkpoint:table, which rake build:esp32 runs first):
    # a host build of the same gems, tmp/ckpt_table/<board>/. Constant data,
    # so the linker puts it in flash (rodata). main is an archive: -u keeps
    # the table's member, which only a weak reference names
    # (app/fmrb_app_checkpoint.c).
    # The first configure (idf.py set-target) is given no board (the default
    # stands in for it); the build's own configure is (-DFMRB_HW_TARGET), and
    # there the table must be.
    if(FMRB_HW_TARGET STREQUAL "TAB5" OR FMRB_HW_TARGET STREQUAL "NARYAv4" OR
       FMRB_HW_TARGET STREQUAL "COREP4X")
        set(FMRB_CKPT_TABLE_SRC
            ${CMAKE_CURRENT_LIST_DIR}/../tmp/ckpt_table/${FMRB_HW_TARGET}/fmrb_checkpoint_table.c)
        if(NOT EXISTS ${FMRB_CKPT_TABLE_SRC})
            message(FATAL_ERROR "No checkpoint table for ${FMRB_HW_TARGET} (${FMRB_CKPT_TABLE_SRC}): "
                                "run `FMRB_HW_TARGET=${FMRB_HW_TARGET} rake checkpoint:table` "
                                "(rake build:esp32 does it for a P4 board)")
        endif()
        target_sources(${COMPONENT_LIB} PRIVATE ${FMRB_CKPT_TABLE_SRC})
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${FMRB_CKPT_TABLE_SRC})
        target_link_options(${COMPONENT_LIB} INTERFACE "-Wl,-u,fmrb_checkpoint_table")
    endif()
elseif(IDF_TARGET STREQUAL "esp32s3")
    # The S3's table, the same way (F6, report/f6_s3.md). A board left out
    # of FMRB_HW_TARGET (the cache's default, WROVER: components/fmrb_hal)
    # is the default S3 board, NARYAv3 (rake checkpoint:table names its
    # directory so). The first configure (idf.py set-target) is given no
    # board even for another one: there a missing table is passed over, and
    # the build's own configure, which names the board, finds it.
    set(ckpt_named TRUE)
    if(FMRB_HW_TARGET STREQUAL "" OR FMRB_HW_TARGET STREQUAL "WROVER")
        set(ckpt_board NARYAv3)
        set(ckpt_named FALSE)
    else()
        set(ckpt_board ${FMRB_HW_TARGET})
    endif()
    set(FMRB_CKPT_TABLE_SRC
        ${CMAKE_CURRENT_LIST_DIR}/../tmp/ckpt_table/${ckpt_board}/fmrb_checkpoint_table.c)
    if(EXISTS ${FMRB_CKPT_TABLE_SRC})
        target_sources(${COMPONENT_LIB} PRIVATE ${FMRB_CKPT_TABLE_SRC})
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${FMRB_CKPT_TABLE_SRC})
        target_link_options(${COMPONENT_LIB} INTERFACE "-Wl,-u,fmrb_checkpoint_table")
    elseif(ckpt_named)
        message(FATAL_ERROR "No checkpoint table for ${FMRB_HW_TARGET} (${FMRB_CKPT_TABLE_SRC}): "
                            "run `FMRB_HW_TARGET=${FMRB_HW_TARGET} rake checkpoint:table` "
                            "(rake build:esp32 does it)")
    endif()
endif()

# Linux sim: route every caller of the log locks through the guards above.
if(IDF_TARGET STREQUAL "linux")
    target_link_options(${COMPONENT_LIB} INTERFACE
        "-Wl,--wrap=esp_log_impl_lock"
        "-Wl,--wrap=esp_log_impl_lock_timeout"
        "-Wl,--wrap=esp_log_impl_unlock"
        "-Wl,--wrap=esp_log_system_timestamp")
endif()

# FMRB_HDMI_MODE=1 or 2 in the environment builds the NARYA v4 with a trial
# HDMI mode (board/naryav4/naryav4_hdmi_mode.h). Read when CMake configures.
if(FMRB_HW_TARGET STREQUAL "NARYAv4" AND "$ENV{FMRB_HDMI_MODE}" MATCHES "^[12]$")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE FMRB_HDMI_MODE=$ENV{FMRB_HDMI_MODE})
    message(STATUS "FMRB_HDMI_MODE=$ENV{FMRB_HDMI_MODE}: a trial HDMI mode")
endif()

if(FMRB_PARTIAL_PRESENT)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE FMRB_PARTIAL_PRESENT=${FMRB_PARTIAL_PRESENT})
    if(IDF_TARGET STREQUAL "esp32p4")
        # esp_async_fbcpy.h, private to esp_lcd.
        idf_component_get_property(ESP_LCD_DIR esp_lcd COMPONENT_DIR)
        target_include_directories(${COMPONENT_LIB} PRIVATE ${ESP_LCD_DIR}/priv_include)
    endif()
endif()

if(FMRB_PICO_AOT)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE FMRB_PICO_AOT=${FMRB_PICO_AOT})
    if(PAOT_FLASH_UNIT)
        target_compile_definitions(${COMPONENT_LIB} PRIVATE FMRB_PICO_AOT_FLASH_UNIT=1)
    endif()
    target_include_directories(${COMPONENT_LIB} PRIVATE ${PAOT_INCLUDE_DIRS})
    # Small rather than fast, and Prism's headers (its generated ones come with
    # picoruby-esp32's public include directories)
    set_source_files_properties(${PAOT_SMALL_SRCS} PROPERTIES COMPILE_OPTIONS "-Os")
    if(PAOT_FLASH_UNIT)
        # as tools/paotblob compiles it
        set_source_files_properties(${PAOT_FLASH_UNIT} PROPERTIES
            COMPILE_OPTIONS "-O2;-ffp-contract=off;-fno-math-errno;-fno-jump-tables")
    endif()
endif()

# Sockets and name lookups before WiFi has started lwIP fail instead of
# crashing: drivers/wifi/net_guard.c, on every board that has WiFi.
if("drivers/wifi/net_guard.c" IN_LIST COMPONENT_SRCS)
    target_link_options(${COMPONENT_LIB} INTERFACE
        "-Wl,--wrap=lwip_socket"
        "-Wl,--wrap=lwip_getaddrinfo")
endif()

# A C6 that is missing does not restart the board on esp-hosted 1.4.0
# (drivers/wifi/c6_link.c; the line is set by the top-level CMakeLists.txt).
if(IDF_TARGET STREQUAL "esp32p4" AND "$ENV{FMRB_ESP_HOSTED_LINE}" STREQUAL "1")
    target_link_options(${COMPONENT_LIB} INTERFACE
        "-Wl,--wrap=hosted_sdio_card_init"
        "-Wl,--wrap=sdmmc_host_deinit")
endif()

# The P4's USB host port stays at full speed (drivers/usb/usb_task.c says why).
if(IDF_TARGET STREQUAL "esp32p4")
    target_link_options(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=hcd_port_command")
endif()

# Flash-write flicker probe: hook the flash cache-off window, the flash
# operations, the DPI scan-out DMA re-arm and the DSI bridge interrupt.
if(IDF_TARGET STREQUAL "esp32p4" AND FMRB_FLASH_PROBE)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE FMRB_FLASH_PROBE)
    target_link_options(${COMPONENT_LIB} INTERFACE
        "-Wl,--wrap=spi_flash_disable_interrupts_caches_and_other_cpu"
        "-Wl,--wrap=spi_flash_enable_interrupts_caches_and_other_cpu"
        "-Wl,--wrap=esp_flash_erase_region"
        "-Wl,--wrap=esp_flash_write"
        "-Wl,--wrap=dw_gdma_channel_enable_ctrl"
        "-Wl,--wrap=esp_intr_alloc")
    message(STATUS "FMRB_FLASH_PROBE=ON: flash/scan-out probe linked in")
endif()

# Test mode flags
option(ENABLE_SPI_TEST "Enable SPI connection test" OFF)
option(ENABLE_USB_HID_TEST "Enable USB HID connection test" OFF)
option(ENABLE_I2C_TEST "Enable I2C connection test" OFF)
option(ENABLE_SD_TEST "Enable SD card connection test" OFF)

if(ENABLE_SPI_TEST)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE ENABLE_SPI_TEST)
    message(STATUS "SPI connection test enabled")
endif()

if(ENABLE_USB_HID_TEST)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE ENABLE_USB_HID_TEST)
    message(STATUS "USB HID connection test enabled")
endif()

if(ENABLE_I2C_TEST)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE ENABLE_I2C_TEST)
    message(STATUS "I2C connection test enabled")
endif()

if(ENABLE_SD_TEST)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE ENABLE_SD_TEST)
    message(STATUS "SD card connection test enabled")
endif()

# The remote control (/app/*, /fs/*, /audio/*, /sys/*, and on Modern the
# remote desktop): ON by default, the development build, where it is open to
# the LAN with no pairing and reaches every file, keys included -- the loop the
# firmware is developed with (doc/dev_remote_ctl/plan.md). OFF is a release
# build: the same endpoints closed until the owner turns on Config > Remote
# control and pairs a PC with the number shown there; files written only under
# /home and /app, keys never read (doc/remote_guard/plan.md). rake build:esp32
# turns it off when FMRB_RELEASE=1 (the release workflow); by hand:
#   CMAKE_OPTS="-DFMRB_DEV_REMOTE_CTL=OFF" rake build:esp32
# Files over the serial console (doc/archive/serial_fs): app_main listens for a PC.
if(NOT IDF_TARGET STREQUAL "linux")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE FMRB_SERIAL_FS)
endif()

if(FMRB_DEV_REMOTE_CTL)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE FMRB_DEV_REMOTE_CTL)
    message(STATUS "FMRB_DEV_REMOTE_CTL=ON: development build, the remote control needs no pairing")
else()
    message(STATUS "FMRB_DEV_REMOTE_CTL=OFF: release build, the remote control is behind the guard (doc/remote_guard)")
endif()

# The update of the C6's firmware (drivers/wifi/c6_update.c, doc/c6_update):
# in the firmware that speaks esp-hosted 2.x, whose desktop offers it.
# FMRB_C6_UPDATE=1 in the environment adds POST /c6/update, by hand over HTTP,
# to any P4 build; off by default. Read when CMake configures.
if(IDF_TARGET STREQUAL "esp32p4" AND
   ("$ENV{FMRB_ESP_HOSTED_LINE}" STREQUAL "2" OR "$ENV{FMRB_C6_UPDATE}" STREQUAL "1"))
    target_sources(${COMPONENT_LIB} PRIVATE
        "drivers/wifi/c6_update.c" "drivers/wifi/c6_image.c" "drivers/wifi/c6_file.c"
        "drivers/wifi/c6_switch.c")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE FMRB_C6_UPDATER)
    if("$ENV{FMRB_C6_UPDATE}" STREQUAL "1")
        target_compile_definitions(${COMPONENT_LIB} PRIVATE FMRB_C6_UPDATE)
        message(STATUS "FMRB_C6_UPDATE=1: POST /c6/update rewrites the C6's firmware")
    endif()
endif()

# FMRB_HW_* board / chip-generation macros (FMRB_HW_MODERN + FMRB_HW_TAB5 /
# FMRB_HW_NARYAV4 / FMRB_HW_COREP4X / FMRB_HW_ATOM_DISPLAY). Defined via the shared helper so
# every fmrb_pin_assign.h consumer (main, fmrb_hal, picoruby-esp32) selects
# the same board section.
include(${CMAKE_CURRENT_LIST_DIR}/../components/fmrb_common/fmrb_hw_defines.cmake)
fmrb_add_hw_defines()
if(IDF_TARGET STREQUAL "esp32p4")
    if(FMRB_HW_TARGET STREQUAL "NARYAv4")
        message(STATUS "HW target: NARYAv4 (Modern, ESP32-P4 / HDMI, brought up on ESP32-P4-Nano)")
    elseif(FMRB_HW_TARGET STREQUAL "COREP4X")
        message(STATUS "HW target: COREP4X (Modern, ESP32-P4 / M5Stack CoreP4X, 480x480)")
    else()
        message(STATUS "HW target: TAB5 (Modern, ESP32-P4 / M5Stack Tab5)")
    endif()
elseif(FMRB_HW_TARGET STREQUAL "ATOM_DISPLAY")
    message(STATUS "HW target: ATOM_DISPLAY")
endif()

# Suppress warnings-as-errors in M5Unified (upstream code we cannot modify)
# Applied unconditionally because managed_components are always compiled
if(TARGET __idf_m5stack__m5unified)
    idf_component_get_property(m5unified_lib m5stack__m5unified COMPONENT_LIB)
    target_compile_options(${m5unified_lib} PRIVATE -Wno-error=maybe-uninitialized)
endif()

# Optimize main component (-O2) while keeping full debug info (-g3) so
# panic backtraces still resolve. Switch to -O0 locally if a particular
# crash needs step debugging.
target_compile_options(${COMPONENT_LIB} PRIVATE
    $<$<COMPILE_LANGUAGE:C>:-O2 -g3>
)

# Step 2: Generate Ruby bytecode compilation commands (must be after idf_component_register)
generate_ruby_bytecode_commands(KERNEL_RUBY_FILES ${FMRB_RUBY_MRB_DIR}/kernel)
generate_ruby_bytecode_commands(DEFAULT_APP_RUBY_FILES ${FMRB_RUBY_MRB_DIR}/default_app)

# Spinel engine: define the switch macro (fmrb_kernel.c) and, when a host
# SPINEL_BIN is available, wire the .rb -> .c regeneration. The docker linux
# build relies on the host-pre-generated .c (rake spinel:gen).
# SP_NO_MMAN on MMU-less targets: the generated Spinel C includes spinel_rt.h,
# which must not pull <sys/mman.h> on ESP32/newlib (mirrors fmrb_spinel_rt's
# SPINEL_PORT_FLAGS). Held as a literal gate here rather than read from that
# component's cache var, because IDF component processing order is not
# guaranteed -- the same reason the MC flags below are duplicated, not
# referenced. Empty on Linux (CONFIG_IDF_TARGET_LINUX), so 64-bit is unchanged.
# SP_STACK_SCRATCH_MAX caps every scratch buffer the runtime puts on the stack.
# Our mruby/Spinel tasks run on 12-16KB FreeRTOS stacks and a single generated
# Ruby method frame already costs 2-4KB there, so the hosted-sized buffers do not
# fit: sp_sprintf's 4KB temp overflowed the system_desktop stack inside vsnprintf
# on the first draw. Below the budget the runtime also drops the stdin/ARGF/File
# line readers and the POSIX path helpers (expand_path/glob/realpath/pwd), so a
# Ruby program that uses one fails to build instead of dying on the device.
set(SPINEL_GEN_PORT_FLAGS "")
if(NOT CONFIG_IDF_TARGET_LINUX)
    set(SPINEL_GEN_PORT_FLAGS ";-DSP_NO_MMAN;-DSP_STACK_SCRATCH_MAX=512")
endif()

# The Spinel codegen emits layout-compatible pointer kind-punning (an IntArray*
# stored in a PolyArray* slot; SymPolyHash*/StrPolyHash* variants; a boxed
# exception temp). gcc <14 warned; gcc 14 promotes -Wincompatible-pointer-types
# and -Wint-conversion to hard errors by default, which the Xtensa toolchain
# (esp-14.x) hits. The generated C is already -w and proven at runtime on Linux,
# so demote these back to warnings for it on every target (harmless where the
# compiler never errored). A future codegen pass emitting explicit casts would
# let this be dropped.
set(SPINEL_GEN_RELAX_FLAGS ";-Wno-error=incompatible-pointer-types;-Wno-error=int-conversion")

# The compile options every generated Spinel program gets. One variable rather
# than the same long string repeated at each program below: they have to agree
# (SP_MULTI_CTX is a both-sides ABI flag) and the -include list has grown, so
# six copies is six chances to leave one behind.
#
# fmrb_sp_tu_bss.h comes first, putting the program's exception and catch
# stacks in PSRAM; it must precede sp_types.h's empty default, which -include
# guarantees. components/fmrb_spinel_rt/CMakeLists.txt passes the same header
# to the runtime -- keep the two in step
# (doc/spinel_aot/per_tu_psram_plan.md).
set(SPINEL_GEN_TU_FLAGS
    "-w;-DSP_MULTI_CTX;-include;${CMAKE_CURRENT_LIST_DIR}/../components/fmrb_spinel_rt/fmrb_sp_tu_bss.h;-include;${CMAKE_CURRENT_LIST_DIR}/../components/fmrb_spinel_rt/spinel_rt/sp_mem_override.h${SPINEL_GEN_RELAX_FLAGS}${SPINEL_GEN_PORT_FLAGS}")

# Display output backend for Modern (doc/wasm/, P3). Default is the PPA
# hardware path; FMRB_DISPLAY_BACKEND=cpu selects the software compositor in
# display_backend.cpp instead (the wasm drawing path's on-device rehearsal).
# Both backends are always compiled; only the selection changes.
set(FMRB_DISPLAY_BACKEND "$ENV{FMRB_DISPLAY_BACKEND}")
if(FMRB_DISPLAY_BACKEND STREQUAL "cpu")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE FMRB_DISPLAY_BACKEND_CPU)
    message(STATUS "FMRB_DISPLAY_BACKEND=cpu: software display compositor selected")
endif()

if(FMRB_KERNEL_ENGINE STREQUAL "spinel")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE FMRB_KERNEL_ENGINE_SPINEL)
    # The combined .rb is itself host-generated (gen_kernel_combined.rb) into the
    # gen/ dir by `rake spinel:gen`; this custom command only re-runs when a host
    # SPINEL_BIN is available (native builds). The docker linux build relies on
    # the host-pre-generated .c.
    generate_ruby_spinel_command(
        ${FMRB_SPINEL_GEN_DIR}/fmrb_kernel_combined.rb
        Init_fmrb_kernel ${FMRB_SPINEL_GEN_DIR})
    # The Spinel-generated C pulls in spinel_rt.h, which defines many static
    # helpers a given program leaves unused; suppress warnings (it is generated,
    # not hand-written) so the project's -Werror does not reject it.
    #
    # Multi-instance: this generated program TU -- and ONLY it, among the main
    # component's sources -- is compiled with SP_MULTI_CTX + the allocation
    # override, matching the fmrb_spinel_rt runtime (both-sides flag; a mismatch
    # is a silent ABI break). NOT applied component-wide: host_task.c / fmrb_app.c
    # / the fmrb_spx shims use libc / fmrb_mem and must not be rerouted through an
    # instance pool. Keep the two flags in sync with fmrb_spinel_rt SPINEL_MC_FLAGS.
    set_source_files_properties(${FMRB_SPINEL_GEN_DIR}/fmrb_kernel_combined.c
        PROPERTIES COMPILE_OPTIONS
        "${SPINEL_GEN_TU_FLAGS}")
endif()

# The Spinel gems: each is a generated program plus a native/ receiver that
# includes the program's generated header (Init_<name>, the typed entries and
# the spinel_rt.h types behind them). The receiver is therefore compiled with
# the generated program's flags -- SP_MULTI_CTX is an ABI flag both sides must
# share -- plus the gen/ dir for the header. The kernel .rb is the staged copy
# in ruby/spinel/ (rake spinel:gen copies it there with the core
# it requires); GEM makes the generation read its init and entries from the
# file's own `# spinel-ext-init:` / `# spinel-ext-entry:` lines.
set(SPINEL_GEM_RECEIVER_FLAGS "${SPINEL_GEN_TU_FLAGS};-I${FMRB_SPINEL_GEN_DIR}")

if(FMRB_FFT_SPINEL STREQUAL "1")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE FMRB_FFT_SPINEL)
    generate_ruby_spinel_command(
        ${CMAKE_CURRENT_LIST_DIR}/ruby/spinel/fft_kernel.rb
        GEM ${FMRB_SPINEL_GEN_DIR})
    set_source_files_properties(${FMRB_SPINEL_GEN_DIR}/fft_kernel.c
        PROPERTIES COMPILE_OPTIONS
        "${SPINEL_GEN_TU_FLAGS}")
    # Only when the backend is in: without FMRB_FFT_SPINEL the receiver is
    # stubs and does not include the generated header.
    set_source_files_properties(
        ${CMAKE_CURRENT_LIST_DIR}/../lib/gems/picoruby-fmrb-fft/native/fmrb_fft_spinel.c
        PROPERTIES COMPILE_OPTIONS
        "${SPINEL_GEM_RECEIVER_FLAGS}")
endif()

# SpinelHello sample gem (always built).
generate_ruby_spinel_command(
    ${CMAKE_CURRENT_LIST_DIR}/ruby/spinel/spinel_hello_kernel.rb
    GEM ${FMRB_SPINEL_GEN_DIR})
set_source_files_properties(${FMRB_SPINEL_GEN_DIR}/spinel_hello_kernel.c
    PROPERTIES COMPILE_OPTIONS
    "${SPINEL_GEN_TU_FLAGS}")
set_source_files_properties(
    ${CMAKE_CURRENT_LIST_DIR}/../lib/gems/picoruby-fmrb-spinel-hello/native/spinel_hello_native.c
    PROPERTIES COMPILE_OPTIONS
    "${SPINEL_GEM_RECEIVER_FLAGS}")

# Raycast gem (always built).
generate_ruby_spinel_command(
    ${CMAKE_CURRENT_LIST_DIR}/ruby/spinel/raycast_kernel.rb
    GEM ${FMRB_SPINEL_GEN_DIR})
set_source_files_properties(${FMRB_SPINEL_GEN_DIR}/raycast_kernel.c
    PROPERTIES COMPILE_OPTIONS
    "${SPINEL_GEN_TU_FLAGS}")
set_source_files_properties(
    ${CMAKE_CURRENT_LIST_DIR}/../lib/gems/picoruby-fmrb-raycast/native/raycast_native.c
    PROPERTIES COMPILE_OPTIONS
    "${SPINEL_GEM_RECEIVER_FLAGS}")

# Desktop app engine: same wiring for the Spinel-compiled system_desktop program
# (spawned NATIVE via fmrb_app_spawner.c). Independent of the kernel engine.
if(FMRB_APP_ENGINE_DESKTOP STREQUAL "spinel")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE FMRB_APP_ENGINE_DESKTOP_SPINEL)
    generate_ruby_spinel_command(
        ${FMRB_SPINEL_GEN_DIR}/system_desktop_combined.rb
        Init_system_desktop ${FMRB_SPINEL_GEN_DIR})
    # Same both-sides MC flags as the kernel combined (a mismatch is a silent ABI
    # break). Only this generated TU gets them, never the fmrb_spx shims.
    # Modern (the P4 boards and the Modern sim) compiles this one TU for size:
    # at -O2 the Spinel desktop made the P4 image about 1 MB larger and it
    # did not fit the app partition; -Os takes its .text down by about a
    # quarter and it is still far faster than the mruby desktop
    # (doc/archive/launcher_curation/report/l5b.md). The source-level option comes
    # after the component's -O2 on the command line, so it wins. Retro (the
    # S3) keeps -O2 for now; the report has the numbers for widening it.
    set(SPINEL_DESKTOP_TU_FLAGS "${SPINEL_GEN_TU_FLAGS}")
    if(FMRB_BUILD_IS_MODERN)
        set(SPINEL_DESKTOP_TU_FLAGS "${SPINEL_DESKTOP_TU_FLAGS};-Os")
    endif()
    set_source_files_properties(${FMRB_SPINEL_GEN_DIR}/system_desktop_combined.c
        PROPERTIES COMPILE_OPTIONS
        "${SPINEL_DESKTOP_TU_FLAGS}")
endif()

if(FMRB_NO_TRANSFER_APP)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE FMRB_NO_TRANSFER_APP)
endif()
if(FMRB_NO_OTHER_LANGS)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE FMRB_NO_OTHER_LANGS)
endif()
if(FMRB_NO_EDITOR)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE FMRB_NO_EDITOR)
endif()
if(FMRB_NO_DESKTOP)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE FMRB_NO_DESKTOP)
endif()
if(FMRB_NO_APPSTORE)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE FMRB_NO_APPSTORE)
endif()

# Editor app engine: the same wiring again for the Spinel-compiled editor
# (spawned NATIVE for both default/editor and default/editor_fs). Independent of
# the kernel and desktop engines.
if(FMRB_APP_ENGINE_EDITOR STREQUAL "spinel")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE FMRB_APP_ENGINE_EDITOR_SPINEL)
    generate_ruby_spinel_command(
        ${FMRB_SPINEL_GEN_DIR}/editor_combined.rb
        Init_editor ${FMRB_SPINEL_GEN_DIR})
    set_source_files_properties(${FMRB_SPINEL_GEN_DIR}/editor_combined.c
        PROPERTIES COMPILE_OPTIONS
        "${SPINEL_GEN_TU_FLAGS}")
endif()