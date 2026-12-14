idf_component_register(
    SRCS
        "fmrb_gfx.c"
        "fmrb_gfx_cmd.c"
        "fmrb_app_canvas.c"
    INCLUDE_DIRS "."
    REQUIRES fmrb_hal fmrb_transport fmrb_common fmrb_msg log
)
# fmrb_app_canvas.c holds an app to its family's number of extra canvases
# (FMRB_APP_MAX_EXTRA_CANVAS in fmrb_app.h, from FMRB_HW_FAMILY_MODERN).
include(${CMAKE_CURRENT_LIST_DIR}/../fmrb_common/fmrb_hw_defines.cmake)
fmrb_add_hw_defines()
