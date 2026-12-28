# FMRB_HW_* compile macros shared by every component that includes
# fmrb_pin_assign.h (main, fmrb_hal, picoruby-esp32 gem ports).
#
# Two independent axes:
#   Chip generation (from IDF_TARGET):
#     FMRB_HW_MODERN       ESP32-P4 (board-independent Modern code)
#     FMRB_HW_FAMILY_MODERN  This build is a Modern machine, or a simulator
#                          standing in for one. Unlike FMRB_HW_MODERN it is
#                          also set for the Linux build (from FMRB_HW_FAMILY,
#                          which rake passes from FMRB_HW_TARGET), so code
#                          that only asks "which machine's habits?" -- what
#                          fonts exist, say -- gets the same answer in the
#                          simulator as on the device. Code that touches P4
#                          hardware must keep using FMRB_HW_MODERN.
#   Board (from FMRB_HW_TARGET):
#     FMRB_HW_TAB5         M5Stack Tab5 (current Modern dev board)
#     FMRB_HW_NARYAV4      Narya v4, the dedicated Modern board being
#                          designed. Its pins are those of the bring-up
#                          hardware it is modelled on, an ESP32-P4-Nano
#                          (doc/naryav4/).
#     FMRB_HW_COREP4X      M5Stack CoreP4X: a 480x480 square touch panel
#                          (doc/corep4x/).
#     FMRB_HW_ATOM_DISPLAY AtomS3 + Atom Display (Retro)
#     FMRB_HW_ATOMS3R      M5Stack AtomS3R, an ESP32-S3 with a 128x128 LCD of
#                          its own and no child chip (doc/headless_s3/)
#     FMRB_HW_STICKS3      M5Stack StickS3, the same shape with a 135x240 LCD,
#                          two buttons and a power manager (M5PM1)
#     FMRB_HW_STOPWATCH    M5Stack StopWatch, the same shape with a round
#                          466x466 AMOLED on QSPI, two buttons, the M5PM1 and
#                          the M5IOE1 I/O expander (doc/stopwatch_timer/)
#     FMRB_HW_STACKCHAN    M5Stack StackChan (K151), the same shape with a
#                          320x240 LCD: a CoreS3 on a body with two servos
#                          (doc/stackchan/)
#     (no macro)           Narya v3 (Retro default)
#   Machine family, besides FMRB_HW_FAMILY_MODERN above:
#     FMRB_HW_FAMILY_MINI  a small single-app machine (AtomS3R, StickS3). Neither
#                          Retro (no WROVER) nor Modern (no P4).
#   What the board has, for code that asks about a capability rather than a
#   chip or a board:
#     FMRB_HAS_LOCAL_DISPLAY  this chip composites and drives the screen
#                          itself (display_local_task + the local link), instead
#                          of shipping draw commands to a child chip. Both P4
#                          boards, the AtomS3R and the StickS3. (The hosted builds -- wasm, native -- are the same
#                          shape and say so with FMRB_PLATFORM_HOSTED.)
#     FMRB_HAS_PPA         the P4's 2D engine (PPA) and JPEG codec exist.
#     FMRB_HAS_USB_HOST    a USB host port for keyboards and mice.
#     FMRB_HAS_WIFI        a radio for WiFi STA.
#     FMRB_HAS_CAMERA      a camera (doc/camera); the board's part of it is
#                          named by fmrb_hw_camera_driver() below.
#   Build options, for every board (rake passes them in the environment):
#     FMRB_NO_FONT_JA      built with FMRB_FONT_JA=0: the efontJA fonts
#                          (16 / 12 / 12 bold) are not in the firmware and
#                          set_font(:ja, ...) selects misaki 8 instead.
#                          Where the fonts live in another chip's firmware
#                          (Retro's WROVER) only the selection changes.
#
# The FMRB_HW_TARGET values of the mini family: an ESP32-S3 that draws on its
# own SPI panel and runs one app (doc/headless_s3/). They share the build
# shape (sources, local link, no USB host); only the pins and the board
# display implementation (board/<target lower-cased>/) differ.
set(FMRB_HW_MINI_TARGETS ATOMS3R STICKS3 STOPWATCH STACKCHAN)

# fmrb_hw_family_is_modern(<out_var>) answers the same question at configure
# time, for build lists rather than compile macros: whether this build is a
# Modern machine or a simulator standing in for one. Callable before
# idf_component_register (it only reads variables), so a CMakeLists can drop
# Modern-only sources from a glob.
function(fmrb_hw_family_is_modern out_var)
    if(IDF_TARGET STREQUAL "esp32p4")
        set(${out_var} TRUE PARENT_SCOPE)
    elseif(IDF_TARGET STREQUAL "linux" AND FMRB_HW_FAMILY STREQUAL "modern")
        set(${out_var} TRUE PARENT_SCOPE)
    else()
        set(${out_var} FALSE PARENT_SCOPE)
    endif()
endfunction()

# fmrb_hw_camera_driver(<out_var>): the component that drives this board's
# camera (components/fmrb_camera/include/fmrb_camera_driver.h), empty for a
# board without one. The one place in the CMake files that says which board has
# a camera; the rake side (libmruby's gem) is lib/upstream/
# family_mruby_esp32p4.rb. From the environment, not the FMRB_HW_TARGET
# variable: IDF's early requirement scan does not see the -D variables.
function(fmrb_hw_camera_driver out_var)
    if("$ENV{FMRB_HW_TARGET}" STREQUAL "TAB5" AND NOT IDF_TARGET STREQUAL "linux")
        set(${out_var} "fmrb_camera_tab5" PARENT_SCOPE)
    else()
        set(${out_var} "" PARENT_SCOPE)
    endif()
endfunction()

# Call fmrb_add_hw_defines() AFTER idf_component_register: IDF's early
# requirement scan runs component CMakeLists in script mode (stopping at the
# register call), where target_compile_definitions does not exist.
function(fmrb_add_hw_defines)
    if("$ENV{FMRB_FONT_JA}" STREQUAL "0")
        target_compile_definitions(${COMPONENT_LIB} PRIVATE FMRB_NO_FONT_JA)
    endif()
    if(IDF_TARGET STREQUAL "linux")
        # The simulator has no hardware to speak of, but it does stand in for
        # one machine or the other, and rake says which.
        if(FMRB_HW_FAMILY STREQUAL "modern")
            target_compile_definitions(${COMPONENT_LIB} PRIVATE FMRB_HW_FAMILY_MODERN)
        endif()
        return()
    endif()
    fmrb_hw_camera_driver(camera_driver)
    if(camera_driver)
        target_compile_definitions(${COMPONENT_LIB} PRIVATE FMRB_HAS_CAMERA)
    endif()
    if(IDF_TARGET STREQUAL "esp32p4")
        target_compile_definitions(${COMPONENT_LIB} PRIVATE FMRB_HW_MODERN)
        target_compile_definitions(${COMPONENT_LIB} PRIVATE FMRB_HW_FAMILY_MODERN)
        if(FMRB_HW_TARGET STREQUAL "NARYAv4")
            target_compile_definitions(${COMPONENT_LIB} PRIVATE FMRB_HW_NARYAV4)
        elseif(FMRB_HW_TARGET STREQUAL "COREP4X")
            target_compile_definitions(${COMPONENT_LIB} PRIVATE FMRB_HW_COREP4X)
        else()
            target_compile_definitions(${COMPONENT_LIB} PRIVATE FMRB_HW_TAB5)
        endif()
        target_compile_definitions(${COMPONENT_LIB} PRIVATE
            FMRB_HAS_LOCAL_DISPLAY FMRB_HAS_PPA FMRB_HAS_USB_HOST)
        # WiFi STA: radio on the C6 coprocessor via esp_wifi_remote
        target_compile_definitions(${COMPONENT_LIB} PRIVATE FMRB_HAS_WIFI)
    elseif(FMRB_HW_TARGET STREQUAL "ATOM_DISPLAY")
        target_compile_definitions(${COMPONENT_LIB} PRIVATE FMRB_HW_ATOM_DISPLAY)
    elseif(FMRB_HW_TARGET STREQUAL "ATOMS3R")
        # AtomS3R (ESP32-S3): draws on its own panel, native WiFi, no USB
        # host (the only USB port is the console).
        target_compile_definitions(${COMPONENT_LIB} PRIVATE
            FMRB_HW_ATOMS3R FMRB_HW_FAMILY_MINI FMRB_HAS_LOCAL_DISPLAY
            FMRB_HAS_WIFI)
    elseif(FMRB_HW_TARGET STREQUAL "STICKS3")
        # StickS3 (ESP32-S3): the AtomS3R's shape -- draws on its own panel,
        # native WiFi, no USB host.
        target_compile_definitions(${COMPONENT_LIB} PRIVATE
            FMRB_HW_STICKS3 FMRB_HW_FAMILY_MINI FMRB_HAS_LOCAL_DISPLAY
            FMRB_HAS_WIFI)
    elseif(FMRB_HW_TARGET STREQUAL "STOPWATCH")
        # StopWatch (ESP32-S3): the same shape. The radio is there (and BLE
        # carries the setup mode), but its system_conf leaves WiFi off.
        target_compile_definitions(${COMPONENT_LIB} PRIVATE
            FMRB_HW_STOPWATCH FMRB_HW_FAMILY_MINI FMRB_HAS_LOCAL_DISPLAY
            FMRB_HAS_WIFI)
    elseif(FMRB_HW_TARGET STREQUAL "STACKCHAN")
        # StackChan (ESP32-S3): the same shape, with native WiFi.
        target_compile_definitions(${COMPONENT_LIB} PRIVATE
            FMRB_HW_STACKCHAN FMRB_HW_FAMILY_MINI FMRB_HAS_LOCAL_DISPLAY
            FMRB_HAS_WIFI)
    else()
        # Narya v3 (Retro, ESP32-S3): native WiFi. Runtime policy keeps it
        # mutually exclusive with BLE (no coexistence, see wifi_task.c).
        target_compile_definitions(${COMPONENT_LIB} PRIVATE
            FMRB_HAS_WIFI FMRB_HAS_USB_HOST)
    endif()
endfunction()

# Configure-time twin of FMRB_HAS_LOCAL_DISPLAY, for source lists: whether this
# firmware composites and drives its own screen (the display_local sources and
# the local link) rather than talking to a child chip.
function(fmrb_hw_has_local_display out_var)
    if(IDF_TARGET STREQUAL "esp32p4" OR FMRB_HW_TARGET IN_LIST FMRB_HW_MINI_TARGETS)
        set(${out_var} TRUE PARENT_SCOPE)
    else()
        set(${out_var} FALSE PARENT_SCOPE)
    endif()
endfunction()

# The board display interface implementation (main/drivers/display_local/
# board/<name>/, see board_display.h there) for a firmware that composites
# its own screen: tab5, naryav4, corep4x, atoms3r, sticks3, stopwatch or stackchan. Empty when the screen belongs to
# a child chip (Retro) or there is no local display. The browser build uses
# board/none and says so in wasm/CMakeLists.txt.
function(fmrb_hw_board_display out_var)
    if(IDF_TARGET STREQUAL "esp32p4")
        if(FMRB_HW_TARGET STREQUAL "NARYAv4")
            set(${out_var} "naryav4" PARENT_SCOPE)
        elseif(FMRB_HW_TARGET STREQUAL "COREP4X")
            set(${out_var} "corep4x" PARENT_SCOPE)
        else()
            set(${out_var} "tab5" PARENT_SCOPE)
        endif()
    elseif(IDF_TARGET STREQUAL "esp32s3" AND FMRB_HW_TARGET IN_LIST FMRB_HW_MINI_TARGETS)
        string(TOLOWER "${FMRB_HW_TARGET}" board)
        set(${out_var} "${board}" PARENT_SCOPE)
    else()
        set(${out_var} "" PARENT_SCOPE)
    endif()
endfunction()
