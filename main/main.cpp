#include "esp_err.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "network.hpp"
#include "web_server.hpp"
#include "nvs_flash.h"

extern void setup();

static const char *TAG = "touch360";

extern "C" void app_main(void) {
    esp_err_t error = nvs_flash_init();
    if (error == ESP_ERR_NVS_NO_FREE_PAGES ||
        error == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        error = nvs_flash_init();
    }
    ESP_ERROR_CHECK(error);

    ESP_LOGI(TAG, "Touch360 HMI (port ESP-IDF del codigo de la rama)");
    network_init();
    web_server_start();
    setup();
    esp_ota_mark_app_valid_cancel_rollback();

    while (true) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
