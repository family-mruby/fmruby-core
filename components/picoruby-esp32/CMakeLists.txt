set(PICORUBY_DIR ${COMPONENT_DIR}/picoruby)
include(${CMAKE_CURRENT_LIST_DIR}/../fmrb_common/fmrb_hw_defines.cmake)

# Set platform-specific build configuration and dependencies
if(IDF_TARGET STREQUAL "linux")
    set(MRUBY_CONFIG "${CMAKE_SOURCE_DIR}/lib/upstream/family_mruby_linux.rb")
    set(MRUBY_BUILD_DIR "family-mruby-linux")
    set(LIBMRUBY_FILE ${PICORUBY_DIR}/build/family-mruby-linux/lib/libmruby.a)
    set(MRBGEMS_DIR ${PICORUBY_DIR}/build/family-mruby-linux/mrbgems)
    set(PICORUBY_BUILD_INCLUDE ${COMPONENT_DIR}/picoruby/build/family-mruby-linux/include)
    set(PLATFORM_PRIV_REQUIRES
        fmrb_hal
        fmrb_gfx
        fmrb_log
        fmrb_nlib
    )

    if(ENABLE_ASAN)
        set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -fsanitize=address -g -fno-omit-frame-pointer")
        set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fsanitize=address -g -fno-omit-frame-pointer")
        set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -fsanitize=address")
    endif()

else()
    # libmruby.a must be built with the matching toolchain: Xtensa for the Retro
    # esp32* targets, RISC-V for the Modern esp32p4 target. Separate build dir
    # per ISA so objects never get mixed.
    if(IDF_TARGET STREQUAL "esp32p4")
        set(MRUBY_CONFIG "${CMAKE_SOURCE_DIR}/lib/upstream/family_mruby_esp32p4.rb")
        set(MRUBY_BUILD_DIR "esp32p4")
    else()
        set(MRUBY_CONFIG "${CMAKE_SOURCE_DIR}/lib/upstream/family_mruby_esp32.rb")  # ESP32ビルド用
        set(MRUBY_BUILD_DIR "esp32")
    endif()
    set(LIBMRUBY_FILE ${PICORUBY_DIR}/build/${MRUBY_BUILD_DIR}/lib/libmruby.a)
    set(MRBGEMS_DIR ${PICORUBY_DIR}/build/${MRUBY_BUILD_DIR}/mrbgems)
    set(PICORUBY_BUILD_INCLUDE ${COMPONENT_DIR}/picoruby/build/${MRUBY_BUILD_DIR}/include)
    set(PLATFORM_PRIV_REQUIRES
        freertos
        spi_flash
        esp_timer
        esp_driver_gpio
        esp_adc
        esp_driver_spi
        esp_driver_uart
        esp_driver_ledc
        esp_driver_rmt
        esp_driver_i2c
        esp_hw_support
        esp_psram
        esp_system
        # esp_app_get_description(): the firmware's build date, for About.
        # Only Modern's main happens to pull this in, so without it here the
        # S3 build stops at const.c while the P4 one goes through.
        esp_app_format
        lwip
        fmrb_camera
        fmrb_hal
        fmrb_gfx
        fmrb_log
        fmrb_nlib
    )
endif()

# Set platform-specific source files
if(IDF_TARGET STREQUAL "linux")
    file(GLOB FMRB_APP_PORTS_SRCS "${COMPONENT_DIR}/picoruby/mrbgems/picoruby-fmrb-app/ports/esp32/*.c")
    file(GLOB FMRB_KERNEL_PORTS_SRCS "${COMPONENT_DIR}/picoruby/mrbgems/picoruby-fmrb-kernel/ports/esp32/*.c")
    file(GLOB FMRB_CONST_PORTS_SRCS "${COMPONENT_DIR}/picoruby/mrbgems/picoruby-fmrb-const/ports/esp32/*.c")
    file(GLOB FMRB_LOG_PORTS_SRCS "${COMPONENT_DIR}/picoruby/mrbgems/picoruby-fmrb-log/ports/esp32/*.c")
    file(GLOB FMRB_IO_PORTS_SRCS "${COMPONENT_DIR}/picoruby/mrbgems/picoruby-fmrb-io/ports/esp32/*.c")
    file(GLOB FMRB_FILESYSTEM_PORTS_SRCS "${COMPONENT_DIR}/picoruby/mrbgems/picoruby-fmrb-filesystem/ports/esp32/*.c")
    file(GLOB FMRB_MSGPACK_PORTS_SRCS "${COMPONENT_DIR}/picoruby/mrbgems/picoruby-fmrb-msgpack/ports/esp32/*.c")
    file(GLOB FMRB_BMP332_PORTS_SRCS "${COMPONENT_DIR}/picoruby/mrbgems/picoruby-fmrb-bmp332/ports/esp32/*.c")
    file(GLOB FMRB_FFT_PORTS_SRCS "${COMPONENT_DIR}/picoruby/mrbgems/picoruby-fmrb-fft/ports/esp32/*.c")
    file(GLOB FMRB_SPINEL_HELLO_PORTS_SRCS "${COMPONENT_DIR}/picoruby/mrbgems/picoruby-fmrb-spinel-hello/ports/esp32/*.c")
    file(GLOB FMRB_RAYCAST_PORTS_SRCS "${COMPONENT_DIR}/picoruby/mrbgems/picoruby-fmrb-raycast/ports/esp32/*.c")
    file(GLOB FMRB_AREA512_PORTS_SRCS "${COMPONENT_DIR}/picoruby/mrbgems/picoruby-fmrb-area512/ports/esp32/*.c")
    file(GLOB FMRB_NATIVE_LIB_PORTS_SRCS "${COMPONENT_DIR}/picoruby/mrbgems/picoruby-fmrb-native-lib/ports/esp32/*.c")
    file(GLOB FMRB_DEBUG_PORTS_SRCS "${COMPONENT_DIR}/picoruby/mrbgems/picoruby-fmrb-debug/ports/esp32/*.c")
    file(GLOB FMRB_EDITOR_CORE_PORTS_SRCS "${COMPONENT_DIR}/picoruby/mrbgems/picoruby-fmrb-editor-core/ports/esp32/*.c")
    file(GLOB FMRB_MIDI_PORTS_SRCS "${COMPONENT_DIR}/picoruby/mrbgems/picoruby-fmrb-midi/ports/esp32/*.c")
    set(PICORUBY_SRCS
        ${FMRB_APP_PORTS_SRCS}
        ${FMRB_KERNEL_PORTS_SRCS}
        ${FMRB_CONST_PORTS_SRCS}
        ${FMRB_LOG_PORTS_SRCS}
        ${FMRB_IO_PORTS_SRCS}
        ${FMRB_FILESYSTEM_PORTS_SRCS}
        ${FMRB_MSGPACK_PORTS_SRCS}
        ${FMRB_BMP332_PORTS_SRCS}
        ${FMRB_FFT_PORTS_SRCS}
        ${FMRB_SPINEL_HELLO_PORTS_SRCS}
        ${FMRB_RAYCAST_PORTS_SRCS}
        ${FMRB_AREA512_PORTS_SRCS}
        ${FMRB_NATIVE_LIB_PORTS_SRCS}
        ${FMRB_DEBUG_PORTS_SRCS}
        ${FMRB_EDITOR_CORE_PORTS_SRCS}
        ${FMRB_MIDI_PORTS_SRCS}
        ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-fmrb-bmp332/src/fmrb_bmp332.c
        # The mruby-task case-D tick (top-half) needs FreeRTOS headers, so it is
        # compiled here (this component PRIV_REQUIRES freertos) rather than by the
        # rake mruby build. A name-only hal-task-freertos gem stops mruby-task
        # from compiling its own posix (SIGALRM) port. hal_freertos.c is gone:
        # its tick manager moved into this port.
        ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-mruby/lib/mruby/mrbgems/mruby-task/ports/freertos/task_hal.c
        ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-machine/ports/common/machine.c
        ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-rng/ports/posix/rng.c
        # NOTE: picoruby-socket / picoruby-mbedtls / picoruby-machine posix port
        # sources are NOT listed here for linux: with conf.ports :posix the rake
        # build compiles each gem's ports/posix (and picoruby-machine console)
        # automatically. SSL on linux uses OpenSSL (linked below).
    )
else()
    file(GLOB FMRB_APP_PORTS_SRCS "${COMPONENT_DIR}/picoruby/mrbgems/picoruby-fmrb-app/ports/esp32/*.c")
    file(GLOB FMRB_KERNEL_PORTS_SRCS "${COMPONENT_DIR}/picoruby/mrbgems/picoruby-fmrb-kernel/ports/esp32/*.c")
    file(GLOB FMRB_CONST_PORTS_SRCS "${COMPONENT_DIR}/picoruby/mrbgems/picoruby-fmrb-const/ports/esp32/*.c")
    file(GLOB FMRB_LOG_PORTS_SRCS "${COMPONENT_DIR}/picoruby/mrbgems/picoruby-fmrb-log/ports/esp32/*.c")
    file(GLOB FMRB_IO_PORTS_SRCS "${COMPONENT_DIR}/picoruby/mrbgems/picoruby-fmrb-io/ports/esp32/*.c")
    file(GLOB FMRB_FILESYSTEM_PORTS_SRCS "${COMPONENT_DIR}/picoruby/mrbgems/picoruby-fmrb-filesystem/ports/esp32/*.c")
    file(GLOB FMRB_MSGPACK_PORTS_SRCS "${COMPONENT_DIR}/picoruby/mrbgems/picoruby-fmrb-msgpack/ports/esp32/*.c")
    file(GLOB FMRB_BMP332_PORTS_SRCS "${COMPONENT_DIR}/picoruby/mrbgems/picoruby-fmrb-bmp332/ports/esp32/*.c")
    file(GLOB FMRB_FFT_PORTS_SRCS "${COMPONENT_DIR}/picoruby/mrbgems/picoruby-fmrb-fft/ports/esp32/*.c")
    file(GLOB FMRB_SPINEL_HELLO_PORTS_SRCS "${COMPONENT_DIR}/picoruby/mrbgems/picoruby-fmrb-spinel-hello/ports/esp32/*.c")
    file(GLOB FMRB_RAYCAST_PORTS_SRCS "${COMPONENT_DIR}/picoruby/mrbgems/picoruby-fmrb-raycast/ports/esp32/*.c")
    file(GLOB FMRB_AREA512_PORTS_SRCS "${COMPONENT_DIR}/picoruby/mrbgems/picoruby-fmrb-area512/ports/esp32/*.c")
    file(GLOB FMRB_NATIVE_LIB_PORTS_SRCS "${COMPONENT_DIR}/picoruby/mrbgems/picoruby-fmrb-native-lib/ports/esp32/*.c")
    file(GLOB FMRB_DEBUG_PORTS_SRCS "${COMPONENT_DIR}/picoruby/mrbgems/picoruby-fmrb-debug/ports/esp32/*.c")
    file(GLOB FMRB_EDITOR_CORE_PORTS_SRCS "${COMPONENT_DIR}/picoruby/mrbgems/picoruby-fmrb-editor-core/ports/esp32/*.c")
    file(GLOB FMRB_MIDI_PORTS_SRCS "${COMPONENT_DIR}/picoruby/mrbgems/picoruby-fmrb-midi/ports/esp32/*.c")

    set(PICORUBY_SRCS
        ${FMRB_APP_PORTS_SRCS}
        ${FMRB_KERNEL_PORTS_SRCS}
        ${FMRB_CONST_PORTS_SRCS}
        ${FMRB_LOG_PORTS_SRCS}
        ${FMRB_IO_PORTS_SRCS}
        ${FMRB_FILESYSTEM_PORTS_SRCS}
        ${FMRB_MSGPACK_PORTS_SRCS}
        ${FMRB_BMP332_PORTS_SRCS}
        ${FMRB_FFT_PORTS_SRCS}
        ${FMRB_SPINEL_HELLO_PORTS_SRCS}
        ${FMRB_RAYCAST_PORTS_SRCS}
        ${FMRB_AREA512_PORTS_SRCS}
        ${FMRB_NATIVE_LIB_PORTS_SRCS}
        ${FMRB_DEBUG_PORTS_SRCS}
        ${FMRB_EDITOR_CORE_PORTS_SRCS}
        ${FMRB_MIDI_PORTS_SRCS}
        ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-fmrb-bmp332/src/fmrb_bmp332.c
        # case-D tick top-half + mruby-task HAL (same consolidation as linux:
        # the machine esp32 port no longer carries its own tick manager)
        ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-mruby/lib/mruby/mrbgems/mruby-task/ports/freertos/task_hal.c
        ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-machine/ports/esp32/machine.c
        ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-machine/ports/common/machine.c
        # (picoruby-machine's src/machine.c is not listed: the rake build
        # compiles it into libmruby.a with the estalloc allocator, and a second
        # copy here defined debug_printf and the gem's init/final again)
        ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-io-console/ports/esp32/io-console.c
        ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-env/ports/esp32/env.c
        ${CMAKE_CURRENT_SOURCE_DIR}/../../lib/upstream/picoruby-gpio-proxy/gpio.c
        ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-adc/ports/esp32/adc.c
        ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-spi/ports/esp32/spi.c
        ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-rng/ports/esp32/rng.c
        # picorb_random_bytes() behind mrb_hal_urandom (Random.urandom), for
        # picoruby-random, which mbedtls and net-websocket depend on
        ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-random/ports/esp32/random.c
        ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-pwm/ports/esp32/pwm.c
        ${CMAKE_CURRENT_SOURCE_DIR}/../../lib/upstream/picoruby-rmt-proxy/rmt.c
        ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-watchdog/ports/esp32/watchdog.c
        ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-mbedtls/ports/esp32/timing_alt.c
        ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-mbedtls/ports/common/cipher.c
        ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-mbedtls/ports/common/digest.c
        ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-mbedtls/ports/common/cmac.c
        ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-mbedtls/ports/common/hmac.c
        ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-mbedtls/ports/common/md.c
        ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-mbedtls/ports/common/pkey.c
        ${CMAKE_CURRENT_SOURCE_DIR}/../../lib/upstream/picoruby-i2c-proxy/i2c.c
        ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-uart/ports/esp32/uart.c
        ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-require/ports/esp32/platform.c
        ${CMAKE_CURRENT_SOURCE_DIR}/../../lib/upstream/hal-esp32-dir/dir_hal.c
    )

    # Camera, on a board that has one (lib/upstream/family_mruby_esp32p4.rb
    # has the gem then)
    fmrb_hw_camera_driver(CAMERA_DRIVER)
    if(CAMERA_DRIVER)
        list(APPEND PICORUBY_SRCS
            ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-fmrb-camera/ports/esp32/camera.c)
    endif()

    # The app's side of the StackChan's HTTP API (lib/upstream/
    # family_mruby_esp32.rb has the gem then)
    if(FMRB_HW_TARGET STREQUAL "STACKCHAN")
        list(APPEND PICORUBY_SRCS
            ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-fmrb-stackchan/ports/esp32/stackchan.c)
    endif()

    # mrb_ro_data_p for libmruby (MRB_USE_CUSTOM_RO_DATA_P, S3 and P4:
    # lib/upstream/family_mruby_esp32.rb, family_mruby_esp32p4.rb). It reads
    # the linker's _rodata_start/_rodata_end, so it is compiled here, not by
    # rake.
    if(IDF_TARGET STREQUAL "esp32s3" OR IDF_TARGET STREQUAL "esp32p4")
        list(APPEND PICORUBY_SRCS
            ${CMAKE_CURRENT_SOURCE_DIR}/../../lib/upstream/mruby-ro-data-esp32/ro_data.c)
    endif()

    # Ruby networking (picoruby-socket) ESP-IDF port: every WiFi-capable
    # target -- P4 (radio on the C6) and Narya S3 (native radio). ATOM keeps
    # WiFi off, so its build config omits the gems and these sources too.
    # The gems are enabled in lib/upstream/family_mruby_esp32{,p4}.rb; these
    # sources use ESP-IDF LwIP (BSD sockets) and mbedTLS. tcp_socket.c is
    # patched via lib/upstream/patch/picoruby-socket (default timeouts).
    if(IDF_TARGET STREQUAL "esp32p4" OR
       (IDF_TARGET STREQUAL "esp32s3" AND NOT FMRB_HW_TARGET STREQUAL "ATOM_DISPLAY"))
        list(APPEND PICORUBY_SRCS
            ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-socket/ports/esp32/tcp_socket.c
            ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-socket/ports/esp32/udp_socket.c
            ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-socket/ports/esp32/tcp_server.c
            ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-socket/ports/esp32/ssl_socket.c
            ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-socket/ports/esp32/net_helpers.c
        )
    endif()

    # Zenoh client (picoruby-asterism-zenoh, doc/ruby_asterism): every P4, and
    # an S3 built with FMRB_ASTERISM=1 (NARYAv3, AtomS3R, StickS3 by default;
    # see the Rakefile), like
    # the gem in lib/upstream/family_mruby_esp32p4.rb / family_mruby_esp32.rb, which
    # read the same variable inside the container. The rake build compiles the
    # zenoh-pico core and the gem; the platform files that need ESP-IDF
    # headers are compiled here: the gem's system layer (zenoh-pico's ESP-IDF
    # port with a PSRAM allocator), its TCP link, its TLS stream (mbedTLS,
    # tls/ locators: doc/ruby_asterism/report/g2a.md), and zenoh-pico's own
    # socket helpers. The defines must match the gem's mrbgem.rake (ESP-IDF branch);
    # config.h is generated by that mrbgem.rake into the gem's build dir.
    # Their compile properties are set after idf_component_register (below).
    if(IDF_TARGET STREQUAL "esp32p4" OR
       (IDF_TARGET STREQUAL "esp32s3" AND "$ENV{FMRB_ASTERISM}" STREQUAL "1"))
        set(ZENOH_GEM_DIR ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-asterism-zenoh)
        set(ZENOH_PICO_SRC_DIR ${ZENOH_GEM_DIR}/vendor/zenoh-pico/src)
        set(ZENOH_PORT_SRCS
            ${ZENOH_GEM_DIR}/ports/esp32/zp_system_esp32.c
            ${ZENOH_GEM_DIR}/ports/esp32/zp_tcp_esp32.c
            ${ZENOH_GEM_DIR}/ports/esp32/zp_tls_esp32.c
            ${ZENOH_PICO_SRC_DIR}/system/socket/esp32.c
        )
        list(APPEND PICORUBY_SRCS ${ZENOH_PORT_SRCS})
    endif()
endif()

# The editor's gems (picoruby-fmrb-editor-core, picoruby-fmrb-debug) are not
# in an ESP32 firmware built with FMRB_EDITOR=0 (the AtomS3R's and StickS3's
# default; the Rakefile), so neither are their ports. lib/upstream/family_mruby.gembox
# reads the same variable inside the container for the gems themselves. The
# Linux simulation always has them.
if(NOT IDF_TARGET STREQUAL "linux" AND "$ENV{FMRB_EDITOR}" STREQUAL "0")
    list(REMOVE_ITEM PICORUBY_SRCS ${FMRB_DEBUG_PORTS_SRCS} ${FMRB_EDITOR_CORE_PORTS_SRCS})
endif()

# Add a dummy source file for Linux build to avoid INTERFACE library
if(IDF_TARGET STREQUAL "linux")
  file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/dummy.c "// Dummy file for Linux build\n")
  list(APPEND PICORUBY_SRCS ${CMAKE_CURRENT_BINARY_DIR}/dummy.c)
endif()

idf_component_register(
  SRCS ${PICORUBY_SRCS}
  INCLUDE_DIRS
    ${COMPONENT_DIR}
    ${COMPONENT_DIR}/picoruby/include
    ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-machine/include
    ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-io-console/include
    ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-mbedtls/include
    ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-fmrb-const/include
    ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-fmrb-bmp332/include
    ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-fmrb-midi/include
    ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-fmrb-app/include
    ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-fmrb-app/ports
    ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-fmrb-msgpack/include
    ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-fmrb-debug/include
    ${COMPONENT_DIR}/picoruby/mrbgems/mruby-compiler/include
    ${COMPONENT_DIR}/picoruby/mrbgems/mruby-compiler/lib/prism/include
    # (Prism 2's generated headers, picoruby/build/prism/include, are added
    # with target_include_directories below: they do not exist until
    # libmruby is built, and INCLUDE_DIRS wants directories that do)
    # picoruby-ti: only the public API headers. The engine's own sources are
    # compiled by the rake mruby build (it is an ordinary mrbgem, see
    # lib/upstream/family_mruby.gembox), NOT here -- listing them in PICORUBY_SRCS
    # too builds all 22 of them a second time into this component's archive.
    ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-ti/include
    ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-mruby/lib/mruby/include
    ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-mruby/include
    ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-mruby/lib/mruby/mrbgems/mruby-task/include
    ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-mruby/lib/mruby/mrbgems/mruby-dir/include
    # dir_hal_features.h for mruby-dir's dir_hal.h: what hal-esp32-dir/dir_hal.c
    # (compiled above on the devices) implements
    ${CMAKE_CURRENT_SOURCE_DIR}/../../lib/upstream/hal-esp32-dir/include
    ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-gpio/include
    ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-i2c/include
    ${COMPONENT_DIR}/picoruby/mrbgems/picoruby-rmt/include
  PRIV_REQUIRES
    ${PLATFORM_PRIV_REQUIRES}
    mbedtls
    msgpack-esp32
    main
)

# picoruby-asterism-zenoh port sources: zenoh-pico's build settings, for these
# files only. Must come after idf_component_register (not scriptable).
if(ZENOH_PORT_SRCS)
  set(ZENOH_BOARD_DEFS "")
  if(FMRB_HW_TARGET STREQUAL "STACKCHAN")
    # As lib/upstream/family_mruby_esp32.rb gives the gem (the reason is there).
    set(ZENOH_BOARD_DEFS ";Z_FEATURE_AUTO_RECONNECT=0;Z_TRANSPORT_CONNECT_TIMEOUT=1000;PICORUBY_ZENOH_CONNECT_TIMEOUT_MS=1000;PICORUBY_ZENOH_SEND_TIMEOUT_MS=1000;PICORUBY_ZENOH_TLS_HANDSHAKE_TIMEOUT_MS=1500")
  endif()
  set_source_files_properties(${ZENOH_PORT_SRCS} PROPERTIES
    COMPILE_DEFINITIONS "ZENOH_GENERIC;ZENOH_ESPIDF;ZENOH_C_STANDARD=11;ZENOH_COMPILER_GCC;ZENOH_LOG_ERROR${ZENOH_BOARD_DEFS}"
    COMPILE_OPTIONS "-std=gnu11"
    INCLUDE_DIRECTORIES "${ZENOH_GEM_DIR}/include;${MRBGEMS_DIR}/picoruby-asterism-zenoh/zp_include;${ZENOH_GEM_DIR}/vendor/zenoh-pico/include;${ZENOH_PICO_SRC_DIR}"
  )
endif()

# Add platform-specific dependencies for Linux
if(IDF_TARGET STREQUAL "linux")
  target_link_libraries(${COMPONENT_LIB} PRIVATE mbedtls)
  # OpenSSL for the picoruby-socket POSIX SSL port (libssl-dev in the container)
  target_link_libraries(${COMPONENT_LIB} PRIVATE ssl crypto)
  # Disable optimization for debugging
  # Todo: disable it on official release
  target_compile_options(${COMPONENT_LIB} PRIVATE -O0 -g3)
endif()

# Add platform-specific compile definitions.
# All layout-affecting MRB_* macros come from mruby_abi_defines.cmake and must
# match the rake-built libmruby exactly (see that file for the sync rules).
include(${CMAKE_CURRENT_LIST_DIR}/mruby_abi_defines.cmake)
fmrb_add_mruby_abi_defines()

# Machine code for apps (doc/pico_aot): FmrbApp#_init (picoruby-fmrb-app) has
# the call, main/ the rest.
if(IDF_TARGET MATCHES "^esp32(p4|s3)$" AND "$ENV{FMRB_PICO_AOT}" MATCHES "^[12]$")
  target_compile_definitions(${COMPONENT_LIB} PRIVATE FMRB_PICO_AOT)
endif()

# Self-supplied mruby timeslice (doc/wasm/, P2). Off by default: the tick top-half
# (the mruby_tick task) runs as before. With FMRB_TASK_SELF_TICK=1 the top-half is
# not created and the VM converts elapsed wall-clock time into ticks from its own
# dispatch loop instead -- which is the only thing that can work on the
# cooperative wasm port, where a separate timer task never gets to run while a
# CPU-bound Ruby program holds the CPU.
#
# NOT an ABI define (no struct changes), but it still has to match the rake side:
# vm.c is compiled by the rake mruby build and task_hal.c here. Both read this
# one environment variable inside the container (see lib/upstream/family_mruby_*.rb),
# so they cannot disagree. Getting it onto only one side is not silent: without
# vm.c nothing ticks, and without task_hal.c the link fails on
# mrb_hal_task_self_tick.
if("$ENV{FMRB_TASK_SELF_TICK}" STREQUAL "1")
  add_compile_definitions(MRB_TASK_TICK_SELF_SUPPLY)
endif()

if(IDF_TARGET STREQUAL "linux")
  add_compile_definitions(PICORB_PLATFORM_POSIX)
  add_compile_definitions(PICORB_VM_MRUBY=1)
else()
  add_compile_definitions(PICORB_VM_MRUBY=1)
  add_compile_definitions(NDEBUG)
  #MRBC definitions is used by machine.
  add_definitions(
    -DMRBC_TICK_UNIT=10
    -DMRBC_TIMESLICE_TICK_COUNT=1
    -DMRBC_USE_FLOAT=2
    -DMRC_CUSTOM_ALLOC
    -DMRBC_CONVERT_CRLF=1
  )
endif()

# Select the board section of fmrb_pin_assign.h for gem port sources compiled
# by this component (e.g. picoruby-fmrb-const const.c, which exposes
# FmrbHw::PIN_* to Ruby). The macros are PRIVATE per component, so the shared
# helper must be called here too or the constants silently fall back to Retro
# pins.
fmrb_add_hw_defines()


# Create build directories to avoid CMake validation errors
execute_process(
  COMMAND ${CMAKE_COMMAND} -E make_directory ${PICORUBY_BUILD_INCLUDE}
  COMMAND ${CMAKE_COMMAND} -E make_directory ${MRBGEMS_DIR}
)

# Build PicoRuby
add_custom_command(
  OUTPUT ${LIBMRUBY_FILE}
  COMMAND ${CMAKE_COMMAND} -E echo "MRUBY_CONFIG=${MRUBY_CONFIG} rake"
  COMMAND ${CMAKE_COMMAND} -E env MRUBY_CONFIG=${MRUBY_CONFIG} rake
  WORKING_DIRECTORY ${PICORUBY_DIR}
  COMMENT "PicoRuby build (${MRUBY_CONFIG})"
  VERBATIM
)

add_prebuilt_library(
  libmruby ${LIBMRUBY_FILE}
  REQUIRES ${COMPONENT_NAME}
)
target_link_libraries(${COMPONENT_LIB} PRIVATE libmruby)
target_include_directories(
  ${COMPONENT_LIB}
  PUBLIC
    ${COMPONENT_DIR}/picoruby/mrbgems/mruby-compiler/include
    ${COMPONENT_DIR}/picoruby/mrbgems/mruby-compiler/lib/prism/include
    # Prism 2 generates ast.h and the like under picoruby's build/, not in its
    # source tree (lib/picoruby/build.rb, common)
    ${COMPONENT_DIR}/picoruby/build/prism/include
    ${PICORUBY_BUILD_INCLUDE}
    ${MRBGEMS_DIR}
)

# mruby-checkpoint's header, for picoruby-fmrb-app's FmrbGfx dump and restore
# (gfx.c, doc/checkpoint F3). Where libmruby carries the gem: Linux, the P4
# and the S3 (FMRB_HAVE_CHECKPOINT, mruby_abi_defines.cmake).
if(IDF_TARGET STREQUAL "linux" OR IDF_TARGET STREQUAL "esp32p4" OR IDF_TARGET STREQUAL "esp32s3")
    target_include_directories(${COMPONENT_LIB} PRIVATE
        ${COMPONENT_DIR}/picoruby/mrbgems/mruby-checkpoint/include)
endif()

add_custom_target(
  picoruby DEPENDS ${LIBMRUBY_FILE}
  DEPENDS ${LIBMRUBY_FILE}
)
add_dependencies(${COMPONENT_LIB} picoruby)

# No Ruby files to compile - main application is handled by picoruby-fmrb-app mrbgem
