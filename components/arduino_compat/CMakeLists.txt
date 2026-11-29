idf_component_register(
    SRCS "arduino_compat.cpp"
    INCLUDE_DIRS "include"
    REQUIRES esp_driver_uart esp_driver_gpio esp_driver_i2c esp_timer nvs_flash
)

target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-error)
