set(COMMON_SRCS
    "fmrb_msg.c"
    "fmrb_hid_decode.c"
    "fmrb_file_transfer_msg.c"
)

idf_component_register(
    SRCS ${COMMON_SRCS}
    INCLUDE_DIRS "."
    REQUIRES fmrb_hal fmrb_common log
    PRIV_REQUIRES fmrb_log
)
