idf_component_register(
    SRCS "can_link.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_driver_twai esp_driver_gpio
)
