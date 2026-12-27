# The camera's common part (doc/camera): who has it, how it goes back, and the
# forms of the pixels. The board's own camera is another component, named by
# fmrb_hw_camera_driver(). A board without one gets the header alone.
include(${CMAKE_CURRENT_LIST_DIR}/../fmrb_common/fmrb_hw_defines.cmake)
fmrb_hw_camera_driver(CAMERA_DRIVER)
if(CAMERA_DRIVER)
    idf_component_register(
        SRCS "fmrb_camera.c"
        INCLUDE_DIRS "include"
        REQUIRES fmrb_common
        PRIV_REQUIRES fmrb_hal fmrb_log main ${CAMERA_DRIVER}
    )
    fmrb_add_hw_defines()
    # The two components need each other, and the linker reads the driver's
    # archive first: ask for its table from the start.
    target_link_libraries(${COMPONENT_LIB} INTERFACE "-u fmrb_camera_driver")
else()
    idf_component_register(INCLUDE_DIRS "include" REQUIRES fmrb_common)
endif()
