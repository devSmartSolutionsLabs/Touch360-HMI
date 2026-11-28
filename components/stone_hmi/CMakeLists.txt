idf_component_register(
    SRCS
        "stone_hmi.c"
        "stone_hmi_frame.c"
        "stone_hmi_cmd.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_driver_uart
)
