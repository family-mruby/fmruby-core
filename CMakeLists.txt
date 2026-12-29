cmake_minimum_required(VERSION 3.16)

# Set component directories for Family mruby modules
set(EXTRA_COMPONENT_DIRS "components")
# The Tab5's camera and what it depends on (doc/camera): no other board has
# one, so no other board's build sees these components.
if(FMRB_HW_TARGET STREQUAL "TAB5")
    list(APPEND EXTRA_COMPONENT_DIRS "components_tab5")
endif()

# No "new versions available" check in the component manager. That check
# solves the dependencies afresh against the registry on every configure, and
# the solver reads the manifest of every version a range admits, not only the
# one it picks: esp_wifi_remote 0.8.5 asks for esp_hosted >=0.0.6, so the
# solver reads esp_hosted 3.1.0 (2026-11-05), whose optional USB dependencies
# name Kconfig options that the esp_hosted we hold (1.4.0, main/
# idf_component.yml) does not define. The manager then asks CMake to configure
# again for the missing options, and the second pass fails with "Missing
# required kconfig option after retry" -- every P4 build, at any commit, while
# the registry has that release. Holding a version does not help (the pin is
# already exact; the range that pulls 3.1.0 in is esp_wifi_remote's). A real
# solve (no dependencies.lock, or one made for the other chip) still reads
# 3.1.0, but it writes the lock before asking for the second pass, and the
# second pass uses the lock, so it goes through.
set(ENV{IDF_COMPONENT_CHECK_NEW_VERSION} 0)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# The Linux sim builds in build-linux/ beside the ESP32 build in build/
# (rakelib/build.rake), but the component manager knows one project-wide
# managed_components/ and dependencies.lock. Solved for linux, where every
# dependency in main/idf_component.yml is ruled out, it rewrote the lock and
# deleted every board's downloaded component, so the next ESP32 build fetched
# and compiled them all again. The sim needs none of them: the manager is
# off for it.
if(IDF_TARGET STREQUAL "linux")
    idf_build_set_property(IDF_COMPONENT_MANAGER 0)
endif()
# The esp-hosted line a board talks to its ESP32-C6 with (doc/corep4x/report/
# c2.md). The two lines do not talk across: the CoreP4X's C6 add-on ships with
# 2.12, the P4-Nano's C6 with 1.4, and the Tab5's with 1.4 too, but the
# firmware here speaks 2.x and updates that C6 from the desktop when the user
# says so (doc/c6_update). main/idf_component.yml picks esp_hosted and
# esp_wifi_remote by FMRB_ESP_HOSTED_LINE (the component manager reads the
# environment of this configure), and each line keeps a lock of its own, so
# building one board never re-solves or rewrites the other's: the 1.4 boards
# keep dependencies.lock as it was.
# FMRB_HOSTED2=1 in the environment builds the NARYA v4 for a C6 that has been
# updated to 2.12 (doc/wifi_latency); without it that board stays on 1.4.
if(FMRB_HW_TARGET STREQUAL "COREP4X" OR
   (FMRB_HW_TARGET STREQUAL "NARYAv4" AND "$ENV{FMRB_HOSTED2}" STREQUAL "1"))
    set(ENV{FMRB_ESP_HOSTED_LINE} 2)
    idf_build_set_property(DEPENDENCIES_LOCK dependencies.hosted2.lock)
elseif(FMRB_HW_TARGET STREQUAL "TAB5")
    # The 2.x line, and a lock of its own for the camera's components. The name
    # is not the one it had on the 1.4 line (dependencies.tab5.lock): a lock
    # left from then would hold esp_hosted at 1.4.0 without a word.
    set(ENV{FMRB_ESP_HOSTED_LINE} 2)
    idf_build_set_property(DEPENDENCIES_LOCK dependencies.tab5_hosted2.lock)
else()
    set(ENV{FMRB_ESP_HOSTED_LINE} 1)
endif()
project(fmruby-core)

# Generate storage image data directory (ESP32 only).
# The image is built from a staged copy of flash/ (its files that git tracks
# or rake setup generates, cmake/storage_copy_list.cmake), not flash/ itself, so
# runtime artifacts never ship: the Linux sim and past boots write caches
# (e.g. var/cache/launcher_index) into the working tree, and imaging flash/
# directly baked a stale dev cache into every locally flashed board. The
# var/cache directory itself must survive (with .keep): the desktop opens
# the cache file for writing without creating directories.
#
# flash/tmp is likewise dev-only: the Linux sim backs the RAM /tmp with that
# real directory, but on ESP32 /tmp is its own RAM-backed VFS. Baking a
# physical /flash/tmp made the mount point appear twice in the root listing
# (once real, once synthetic), so it is dropped from the image.
if(NOT IDF_TARGET STREQUAL "linux")
    set(STORAGE_STAGING ${CMAKE_BINARY_DIR}/storage_root)
    # Local-only overlay: flash_local/ (gitignored) is merged over flash/ so
    # personal, undistributable content (music, decks) reaches the DEVICE image
    # but can never leak into anything staged from git-tracked files (the web
    # bundle). Checked at configure time: create the directory and re-configure
    # (rake clean is enough) for it to start applying.
    if(EXISTS ${CMAKE_SOURCE_DIR}/flash_local)
        set(STORAGE_LOCAL_OVERLAY_CMD
            COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/flash_local ${STORAGE_STAGING})
    else()
        set(STORAGE_LOCAL_OVERLAY_CMD "")
    endif()
    # The generated /etc files (settings, service list, secrets, WiFi,
    # associations) come from this build's own directory, where rake
    # build:esp32 stages them. flash/etc has the Linux sim's, which it reads
    # live; the ones with these names are taken out of the copy first, so
    # nothing of the sim's reaches a board.
    set(FMRB_ETC_GEN ${CMAKE_BINARY_DIR}/fmrb_etc)
    set(FMRB_ETC_GEN_NAMES system_conf.toml system_conf.factory.toml services.toml
                           associations.toml secrets.toml wifi.toml)
    set(FMRB_ETC_GEN_RM "")
    foreach(name IN LISTS FMRB_ETC_GEN_NAMES)
        list(APPEND FMRB_ETC_GEN_RM COMMAND ${CMAKE_COMMAND} -E rm -f ${STORAGE_STAGING}/etc/${name})
    endforeach()
    add_custom_target(storage_staging
        # Settings first: the system_conf.toml and its factory copy are not
        # in git and are staged by rake build:esp32. Building without them
        # (or with another board's) used to succeed silently and produce an
        # image that boots with no settings -- and, with no factory copy, one
        # bad save away from needing a reflash. See the script for the detail.
        COMMAND ${CMAKE_COMMAND}
                -DSRC_DIR=${CMAKE_SOURCE_DIR}
                -DETC_DIR=${FMRB_ETC_GEN}
                -DIDF_TARGET=${IDF_TARGET}
                -DFMRB_HW_TARGET=${FMRB_HW_TARGET}
                -P ${CMAKE_SOURCE_DIR}/cmake/check_storage_inputs.cmake
        COMMAND ${CMAKE_COMMAND} -E rm -rf ${STORAGE_STAGING}
        # Of flash/, only what git tracks and rake setup generates
        # (build/fmrb_storage_files.txt, written by rake build:esp32 on the
        # host): the checkout's own files outside git -- the sim's /home,
        # store apps in /app/usr, flash/cache, flash/data -- never ship
        # (doc/headless_s3/report/ms3.md).
        COMMAND ${CMAKE_COMMAND}
                -DSRC=${CMAKE_SOURCE_DIR}/flash
                -DDST=${STORAGE_STAGING}
                -DLIST=${CMAKE_BINARY_DIR}/fmrb_storage_files.txt
                -P ${CMAKE_SOURCE_DIR}/cmake/storage_copy_list.cmake
        ${FMRB_ETC_GEN_RM}
        COMMAND ${CMAKE_COMMAND} -E copy_directory ${FMRB_ETC_GEN} ${STORAGE_STAGING}/etc
        ${STORAGE_LOCAL_OVERLAY_CMD}
        COMMAND ${CMAKE_COMMAND} -E rm -rf ${STORAGE_STAGING}/var/cache
        COMMAND ${CMAKE_COMMAND} -E make_directory ${STORAGE_STAGING}/var/cache
        COMMAND ${CMAKE_COMMAND} -E touch ${STORAGE_STAGING}/var/cache/.keep
        COMMAND ${CMAKE_COMMAND} -E rm -rf ${STORAGE_STAGING}/tmp
        COMMENT "Staging storage tree (runtime caches excluded)"
    )
    # Services are Modern-only (doc/user_extension/services/plan.md). The
    # sample services and both lists are in the tree because the simulator and
    # the Modern image want them; a Retro image must not carry them, so they
    # come back out of the staged copy here. The files themselves stay in git.
    # The mahjong declarations' voices (WAVs, the bundled ones and a
    # flash_local/ one) go too: Retro's play_wav does not play.
    include(${CMAKE_SOURCE_DIR}/components/fmrb_common/fmrb_hw_defines.cmake)
    fmrb_hw_family_is_modern(FMRB_IMAGE_IS_MODERN)
    if(NOT FMRB_IMAGE_IS_MODERN)
        add_custom_command(TARGET storage_staging POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E rm -rf ${STORAGE_STAGING}/home/services
            COMMAND ${CMAKE_COMMAND} -E rm -f  ${STORAGE_STAGING}/home/services.toml
            COMMAND ${CMAKE_COMMAND} -E rm -rf ${STORAGE_STAGING}/usr/share/services
            COMMAND ${CMAKE_COMMAND} -E rm -f  ${STORAGE_STAGING}/etc/services.toml
            COMMAND ${CMAKE_COMMAND} -E rm -f  ${STORAGE_STAGING}/etc/secrets.toml
            COMMAND ${CMAKE_COMMAND} -E rm -rf ${STORAGE_STAGING}/usr/share/sounds/voice/mahjong
            COMMENT "Retro image: leaving the service host's files and the voices out")
    endif()
    # What a board leaves out of its image, two lists, one path per line
    # relative to the storage root, # starts a comment:
    #   config/storage_exclude_common.txt  every board: what is put on a board
    #     over WiFi only when it is wanted (the test apps, the regression tools
    #     put them and take them away again; doc/flash_layout F0-F1)
    #   config/boards/<target>/storage_exclude.txt  this board (target
    #     lower-cased, e.g. boards/atoms3r/; no target is the NARYA v3,
    #     naryav3): what the board cannot use. A board without the file keeps
    #     the rest of the tree.
    # and two more that only this image reads (the browser bundle reads the
    # storage_exclude lists, not these; doc/archive/launcher_curation):
    #   config/image_exclude_common.txt  every board: apps the App Store
    #     installs and development tools sent over WiFi
    #   config/boards/<target>/image_exclude.txt  this board, when there is one
    # The files stay in git and in the simulator -- only the image goes
    # without. build/storage_root, which rake flash:app_sync compares with
    # the board, is this same staged tree.
    if(FMRB_HW_TARGET)
        string(TOLOWER "${FMRB_HW_TARGET}" FMRB_STORAGE_EXCLUDE_TARGET)
    else()
        set(FMRB_STORAGE_EXCLUDE_TARGET "naryav3")
    endif()
    set(FMRB_STORAGE_EXCLUDE_CMDS "")
    foreach(FMRB_STORAGE_EXCLUDE_FILE
            ${CMAKE_SOURCE_DIR}/config/storage_exclude_common.txt
            ${CMAKE_SOURCE_DIR}/config/boards/${FMRB_STORAGE_EXCLUDE_TARGET}/storage_exclude.txt
            ${CMAKE_SOURCE_DIR}/config/image_exclude_common.txt
            ${CMAKE_SOURCE_DIR}/config/boards/${FMRB_STORAGE_EXCLUDE_TARGET}/image_exclude.txt)
        if(NOT EXISTS ${FMRB_STORAGE_EXCLUDE_FILE})
            continue()
        endif()
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
                     ${FMRB_STORAGE_EXCLUDE_FILE})
        file(STRINGS ${FMRB_STORAGE_EXCLUDE_FILE} FMRB_STORAGE_EXCLUDE_LINES)
        foreach(line IN LISTS FMRB_STORAGE_EXCLUDE_LINES)
            string(REGEX REPLACE "#.*$" "" line "${line}")
            string(STRIP "${line}" line)
            if(line STREQUAL "")
                continue()
            endif()
            if(line MATCHES "^/" OR line MATCHES "(^|/)\\.\\.(/|$)")
                message(FATAL_ERROR "${FMRB_STORAGE_EXCLUDE_FILE}: '${line}' must be "
                                    "a path inside the storage root")
            endif()
            list(APPEND FMRB_STORAGE_EXCLUDE_CMDS
                 COMMAND ${CMAKE_COMMAND} -E rm -rf ${STORAGE_STAGING}/${line})
        endforeach()
    endforeach()
    if(FMRB_STORAGE_EXCLUDE_CMDS)
        add_custom_command(TARGET storage_staging POST_BUILD
            ${FMRB_STORAGE_EXCLUDE_CMDS}
            COMMENT "${FMRB_STORAGE_EXCLUDE_TARGET} image: leaving out what config/storage_exclude_common.txt, boards/${FMRB_STORAGE_EXCLUDE_TARGET}/storage_exclude.txt and the image_exclude lists list")
    endif()
    # A board with an allowlist (config/boards/<target>/storage_include.txt:
    # the Mini boards) keeps of the staged tree only the paths it and
    # config/storage_include_common.txt name, and the /etc files the build
    # generates; the rest of flash/ and flash_local/ stays out, so a file
    # added to flash/ later reaches it only once listed
    # (cmake/storage_keep_only.cmake, doc/headless_s3/report/ms1.md). A board
    # without one is left as the exclude lists made it.
    set(FMRB_STORAGE_INCLUDE_FILE
        ${CMAKE_SOURCE_DIR}/config/boards/${FMRB_STORAGE_EXCLUDE_TARGET}/storage_include.txt)
    if(EXISTS ${FMRB_STORAGE_INCLUDE_FILE})
        add_custom_command(TARGET storage_staging POST_BUILD
            COMMAND ${CMAKE_COMMAND}
                    -DROOT=${STORAGE_STAGING}
                    -DLIST=${CMAKE_SOURCE_DIR}/config/storage_include_common.txt$<SEMICOLON>${FMRB_STORAGE_INCLUDE_FILE}
                    -DETC_GEN=${FMRB_ETC_GEN}
                    -P ${CMAKE_SOURCE_DIR}/cmake/storage_keep_only.cmake
            VERBATIM
            COMMENT "${FMRB_STORAGE_EXCLUDE_TARGET} image: keeping only what config/storage_include_common.txt and boards/${FMRB_STORAGE_EXCLUDE_TARGET}/storage_include.txt list")
    endif()
    # The files only this board's image carries (config/boards/<target>/
    # storage/, laid out as the storage root: the StopWatch's timer), put in
    # last. They are not in flash/, so the simulator, the native program,
    # the browser bundle and the other boards never see them.
    set(FMRB_STORAGE_BOARD_DIR ${CMAKE_SOURCE_DIR}/config/boards/${FMRB_STORAGE_EXCLUDE_TARGET}/storage)
    if(IS_DIRECTORY ${FMRB_STORAGE_BOARD_DIR})
        add_custom_command(TARGET storage_staging POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_directory ${FMRB_STORAGE_BOARD_DIR} ${STORAGE_STAGING}
            COMMENT "${FMRB_STORAGE_EXCLUDE_TARGET} image: adding boards/${FMRB_STORAGE_EXCLUDE_TARGET}/storage")
    endif()
    littlefs_create_partition_image(storage ${STORAGE_STAGING} FLASH_IN_PROJECT
                                    DEPENDS storage_staging)
endif()

# The Japanese fonts' partition on the ESP32-P4 (doc/flash_layout F4): the
# image is made on the host before the configure (rake font_ja:image, which
# rake build:esp32 runs; the build container has no Ruby), copied into the
# build tree and written by `idf.py flash` -- not by app-flash, so the
# everyday app-only loop leaves it as it is. A build with FMRB_FONT_JA=0 has
# the partition but nothing to put in it.
if(IDF_TARGET STREQUAL "esp32p4" AND NOT "$ENV{FMRB_FONT_JA}" STREQUAL "0")
    set(FONT_JA_IMAGE_SRC ${CMAKE_SOURCE_DIR}/tmp/font_ja/font_ja.bin)
    set(FONT_JA_IMAGE ${CMAKE_BINARY_DIR}/font_ja.bin)
    if(NOT EXISTS ${FONT_JA_IMAGE_SRC})
        message(FATAL_ERROR "No Japanese font image (${FONT_JA_IMAGE_SRC}): run "
                            "`rake font_ja:image` on the host (rake build:esp32 does it first)")
    endif()
    partition_table_get_partition_info(font_ja_offset "--partition-name font_ja" "offset")
    partition_table_get_partition_info(font_ja_size "--partition-name font_ja" "size")
    if(NOT font_ja_offset)
        message(FATAL_ERROR "The partition table has no font_ja partition (config/boards/partitions_p4_common.csv)")
    endif()
    file(SIZE ${FONT_JA_IMAGE_SRC} font_ja_image_size)
    math(EXPR font_ja_size_dec "${font_ja_size}")
    if(font_ja_image_size GREATER font_ja_size_dec)
        message(FATAL_ERROR "The Japanese font image (${font_ja_image_size} bytes) is larger "
                            "than the font_ja partition (${font_ja_size})")
    endif()
    add_custom_command(OUTPUT ${FONT_JA_IMAGE}
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${FONT_JA_IMAGE_SRC} ${FONT_JA_IMAGE}
        DEPENDS ${FONT_JA_IMAGE_SRC}
        COMMENT "Japanese font image -> font_ja.bin")
    add_custom_target(font_ja_image ALL DEPENDS ${FONT_JA_IMAGE})
    esptool_py_flash_target_image(flash font_ja "${font_ja_offset}" "${FONT_JA_IMAGE}")
endif()
