# C libraries added later as gems (doc/native_lib/plan.md): .fnl files, their
# one copy in PSRAM. What a library is compiled with is sdk/c/fmrb_nlib.h.
set(NLIB_SRCS "nlib_image.c" "fmrb_nlib_loader.c")
set(NLIB_REQUIRES fmrb_common fmrb_hal fmrb_log)
set(NLIB_PRIV_INCLUDES "")
if(IDF_TARGET STREQUAL "linux")
    list(APPEND NLIB_SRCS "platform/posix/nlib_exec_posix.c")
else()
    # Memory that runs code is mruby-pico-aot's part for these chips. It is
    # compiled here, for main too (FMRB_PICO_AOT), as every build has this.
    set(PAOT_ESP32_DIR "${CMAKE_CURRENT_LIST_DIR}/../../lib/gems/mruby-pico-aot/ports/esp32")
    list(APPEND NLIB_SRCS "platform/esp32/nlib_exec_esp32.c" "${PAOT_ESP32_DIR}/paot_esp32.c")
    list(APPEND NLIB_REQUIRES esp_mm)
    set(NLIB_PRIV_INCLUDES "${PAOT_ESP32_DIR}")
endif()
idf_component_register(
    SRCS ${NLIB_SRCS}
    INCLUDE_DIRS "." "../../sdk/c"
    PRIV_INCLUDE_DIRS ${NLIB_PRIV_INCLUDES}
    REQUIRES ${NLIB_REQUIRES}
)
