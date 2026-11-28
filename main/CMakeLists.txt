idf_component_register(
    SRCS "main.cpp"
    INCLUDE_DIRS "."
    REQUIRES control display motor network stone_hmi watcher
    PRIV_REQUIRES esp_driver_gpio nvs_flash spi_flash
)
