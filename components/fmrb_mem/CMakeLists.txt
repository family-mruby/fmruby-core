idf_component_register(
    SRCS
        "fmrb_alloc.c"
        "fmrb_mempool.c"
        "fmrb_mempage.c"
    INCLUDE_DIRS "."
    REQUIRES fmrb_common fmrb_hal fmrb_log mem_allocator
)

# fmrb_mem_config.h sizes the /tmp arena per machine family, and fmrb_hal sizes
# its capacity from the same header. Both have to see the same definition or
# the filesystem hands out more than the arena holds.
include(${CMAKE_CURRENT_LIST_DIR}/../fmrb_common/fmrb_hw_defines.cmake)
fmrb_add_hw_defines()
# The desktop's pool is sized by its engine (fmrb_mem_config.h): the Spinel
# desktop keeps its code in flash and needs less of it. main/CMakeLists.txt
# defines the same macro for its own sources from the same variable.
if("$ENV{FMRB_APP_ENGINE_DESKTOP}" STREQUAL "spinel")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE FMRB_APP_ENGINE_DESKTOP_SPINEL)
endif()
# A firmware without the desktop or the editor (FMRB_DESKTOP=0, FMRB_EDITOR=0:
# the Mini boards' defaults) never hands out the desktop's two pools or the
# editor's document arena, so fmrb_mem_config.h keeps them at a token size
# (doc/headless_s3/report/ms3.md). Read from the same variables as
# main/CMakeLists.txt; the sizes are used in this component only.
if(NOT IDF_TARGET STREQUAL "linux")
    if("$ENV{FMRB_DESKTOP}" STREQUAL "0")
        target_compile_definitions(${COMPONENT_LIB} PRIVATE FMRB_NO_DESKTOP)
    endif()
    if("$ENV{FMRB_EDITOR}" STREQUAL "0")
        target_compile_definitions(${COMPONENT_LIB} PRIVATE FMRB_NO_EDITOR)
    endif()
endif()
