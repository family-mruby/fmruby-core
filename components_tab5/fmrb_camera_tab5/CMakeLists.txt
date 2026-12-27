idf_component_register(
    SRCS "camera_sc202cs.c"
    PRIV_REQUIRES fmrb_camera fmrb_common fmrb_log esp_driver_cam esp_driver_isp esp_driver_ppa esp_timer main
    LDFRAGMENTS "linker.lf"
)
