idf_component_register(
    SRCS "network.c"
    INCLUDE_DIRS "include"
    REQUIRES app_update esp_event esp_http_server esp_netif esp_wifi lwip mbedtls
)
