#include "esp_err.h"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "log_store.hpp"
#include "time_sync.hpp"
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
    log_store_init();
    time_sync_init();
    log_event("BOOT version=%s", esp_app_get_description()->version);
    network_init();
    web_server_start();
    setup();
    esp_ota_mark_app_valid_cancel_rollback();
    ESP_LOGI(TAG, "heap libre=%u bytes", (unsigned)esp_get_free_heap_size());

    uint32_t seconds = 0;
    while (true) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        if (++seconds >= 30) {
            seconds = 0;
            ESP_LOGI(TAG, "heap=%u min=%u", (unsigned)esp_get_free_heap_size(),
                     (unsigned)esp_get_minimum_free_heap_size());
        }
    }
}
