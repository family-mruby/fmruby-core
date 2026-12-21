# MicroPython guest VM.
#
# mp_embed/ is the output of "rake micropython:gen" (the MicroPython embed
# port), committed so this build compiles plain C. Its source list comes from
# mp_embed_srcs.cmake, which the same task rewrites -- do not glob and do not
# hand-edit either of them; change port/mpconfigport.h and regenerate.
# A Mini board's firmware (FMRB_OTHER_LANGS=0, the Rakefile's
# MINI_BUILD_DEFAULTS) runs Ruby only: the component keeps its headers, which
# main includes, and compiles nothing (main/CMakeLists.txt FMRB_NO_OTHER_LANGS).
if(NOT IDF_TARGET STREQUAL "linux" AND "$ENV{FMRB_OTHER_LANGS}" STREQUAL "0")
    idf_component_register(INCLUDE_DIRS "include"
                           REQUIRES fmrb_mem fmrb_common fmrb_log fmrb_msg fmrb_gfx fmrb_hal fmrb_transport log)
    return()
endif()

include(${CMAKE_CURRENT_LIST_DIR}/mp_embed_srcs.cmake)

set(FMRB_MP_SRCS
    "fmrb_mp.c"
    "port/mpport.c"
    # The _fmrb module: modules/fmrb_module.c is the MicroPython side (and the
    # only file "rake micropython:gen" preprocesses), fmrb_bridge.c the
    # firmware side.
    "modules/fmrb_module.c"
    "modules/fmrb_bridge.c"
)

# The heap grows where the app pools are paged (doc/vm_mem_pages P3): the
# simulation and Modern (fmrb_mem_config.h, FMRB_MEM_PAGED_APP_POOLS). The
# split heap adds a GC stack of area pointers to mp_state_ctx, so on the P4
# the VM state moves to PSRAM (fmrb_mp_psram.lf) rather than grow internal RAM.
set(FMRB_MP_GROW_HEAP OFF)
set(FMRB_MP_LDFRAGMENTS "")
if(IDF_TARGET STREQUAL "linux" OR IDF_TARGET STREQUAL "esp32p4")
    set(FMRB_MP_GROW_HEAP ON)
endif()
if(IDF_TARGET STREQUAL "esp32p4" AND CONFIG_SPIRAM_ALLOW_BSS_SEG_EXTERNAL_MEMORY)
    list(APPEND FMRB_MP_LDFRAGMENTS "fmrb_mp_psram.lf")
endif()

idf_component_register(
    SRCS ${MP_EMBED_SRCS} ${FMRB_MP_SRCS}
    INCLUDE_DIRS "include" "mp_embed" "port" "modules" "prelude"
    REQUIRES fmrb_mem fmrb_common fmrb_log fmrb_msg fmrb_gfx fmrb_hal fmrb_transport log
    # main, for fmrb_kernel_sync_file / fmrb_kernel_get_config: the same
    # private dependency picoruby-esp32 takes for the same two calls.
    PRIV_REQUIRES main
    LDFRAGMENTS ${FMRB_MP_LDFRAGMENTS}
)
if(FMRB_MP_GROW_HEAP)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE FMRB_MP_GROW_HEAP=1)
endif()

# embed_util.c defines __assert_func when NDEBUG is absent, as an infinite
# loop. newlib declares the same symbol, so on ESP32 that definition wins for
# the whole firmware and every failed assert() anywhere would hang silently
# instead of aborting with a message. NDEBUG on this one translation unit drops
# the definition; the file has no assert() of its own to lose.
set_source_files_properties(mp_embed/port/embed_util.c
    PROPERTIES COMPILE_DEFINITIONS "NDEBUG")
