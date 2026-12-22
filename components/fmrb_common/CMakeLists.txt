# Platform-specific requirements for RTOS abstraction
if(IDF_TARGET STREQUAL "linux")
    set(PLATFORM_REQUIRES pthread log)
else()
    # ESP32: RTOS implementation is header-only (macros wrapping FreeRTOS)
    set(PLATFORM_REQUIRES freertos log)
endif()

idf_component_register(
    SRCS "src/fmrb_task.c" "src/fmrb_reply.c" "src/fmrb_present_pace.c" "src/fmrb_debug.c" "src/fmrb_sysinfo.c" "src/fmrb_printf.c" "src/fmrb_log_console.c"
         "platform/esp_idf/fmrb_log_port_idf.c"
    INCLUDE_DIRS "include"
    REQUIRES picoruby-esp32 fmrb_wire ${PLATFORM_REQUIRES}
    PRIV_REQUIRES fmrb_mem   # fmrb_reply.c
)
