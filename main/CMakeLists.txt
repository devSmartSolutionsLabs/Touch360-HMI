idf_component_register(
    SRCS "main.cpp"
    INCLUDE_DIRS "."
    REQUIRES stone_hmi motor
    PRIV_REQUIRES esp_driver_gpio spi_flash
)
