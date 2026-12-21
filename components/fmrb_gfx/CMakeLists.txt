idf_component_register(
    SRCS
        "fmrb_gfx.c"
        "fmrb_gfx_cmd.c"
        # The integer 3D of draw_mesh / draw_lines3d (doc/line_batch_3d)
        "fmrb_gfx3d.c"
        "fmrb_app_canvas.c"
    INCLUDE_DIRS "."
    REQUIRES fmrb_hal fmrb_transport fmrb_common fmrb_msg log
)
# fmrb_app_canvas.c holds an app to its family's number of extra canvases
# (FMRB_APP_MAX_EXTRA_CANVAS in fmrb_app.h, from FMRB_HW_FAMILY_MODERN).
include(${CMAKE_CURRENT_LIST_DIR}/../fmrb_common/fmrb_hw_defines.cmake)
fmrb_add_hw_defines()

# fmrb_gfx3d.c is reached only from the far end of the component cycle:
# libmruby's gem init -> picoruby-esp32 (ports/esp32/gfx3d.c) -> main
# (app/fmrb_boundary_gfx3d.c). The link line repeats the cycle twice with
# libfmrb_gfx.a before libpicoruby-esp32.a and libmain.a each time, so when
# nothing earlier in the line names the 3D code (a firmware without the
# Spinel desktop and editor, whose fmrb_spx_gfx.c does), its object is never
# taken out of the archive and the link fails. Ask for it up front.
target_link_libraries(${COMPONENT_LIB} INTERFACE "-u fmrb_g3d_setup")
