idf_component_register(
    SRCS
        "main.cpp"
        "src/app.cpp"
        "src/Control.cpp"
        "src/Motor.cpp"
        "src/Watcher.cpp"
        "src/Thread.cpp"
        "src/hmi_helpers.cpp"
        "src/network.cpp"
        "src/web_server.cpp"
        "src/log_store.cpp"
        "src/time_sync.cpp"
    INCLUDE_DIRS "include"
    REQUIRES arduino_compat stone esp_timer driver nvs_flash esp_wifi esp_netif esp_event lwip esp_http_server esp_app_format esp_https_ota esp_http_client mbedtls app_update fatfs wear_levelling esp_partition vfs
)

# Código heredado de la rama Arduino: sus warnings no deben romper el build.
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-error)
