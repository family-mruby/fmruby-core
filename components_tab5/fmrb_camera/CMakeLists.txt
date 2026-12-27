idf_component_register(
    SRCS "fmrb_camera.c"
    INCLUDE_DIRS "."
    REQUIRES fmrb_common
    PRIV_REQUIRES fmrb_log esp_driver_cam esp_driver_isp esp_driver_ppa esp_timer main
    LDFRAGMENTS "linker.lf"
)
