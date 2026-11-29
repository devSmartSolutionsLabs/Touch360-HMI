#include "time_sync.hpp"

#include <cstdlib>
#include <sys/time.h>

#include "esp_log.h"
#include "esp_netif_sntp.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "log_store.hpp"
#include "nvs.h"

static const char *TAG = "time";

static bool s_sntp_started = false;

static bool time_valid(time_t value) { return value > 1700000000; }

bool time_sync_valid(void) { return time_valid(time(nullptr)); }

void time_sync_save(void) {
    const time_t now = time(nullptr);
    if (!time_valid(now)) {
        return;
    }

    nvs_handle_t handle;
    if (nvs_open("time", NVS_READWRITE, &handle) != ESP_OK) {
        return;
    }
    nvs_set_u64(handle, "last", (uint64_t)now);
    nvs_commit(handle);
    nvs_close(handle);
}

static void sntp_sync_callback(struct timeval *tv) {
    (void)tv;
    ESP_LOGI(TAG, "Hora sincronizada por SNTP");
    log_event("TIME_SYNCED");
    time_sync_save();
}

void time_sync_start_sntp(void) {
    if (s_sntp_started) {
        return;
    }

    esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    config.sync_cb = sntp_sync_callback;
    config.wait_for_sync = false;

    const esp_err_t error = esp_netif_sntp_init(&config);
    if (error == ESP_OK) {
        s_sntp_started = true;
        ESP_LOGI(TAG, "SNTP iniciado");
        log_event("SNTP_START");
    } else {
        ESP_LOGW(TAG, "esp_netif_sntp_init: %s", esp_err_to_name(error));
    }
}

static void time_save_task(void *argument) {
    (void)argument;

    int minutes = 0;
    while (true) {
        vTaskDelay(pdMS_TO_TICKS(60000));
        if (++minutes >= 30) {
            minutes = 0;
            time_sync_save();
        }
    }
}

void time_sync_init(void) {
    setenv("TZ", "PET-5", 1);
    tzset();

    nvs_handle_t handle;
    uint64_t last = 0;
    if (nvs_open("time", NVS_READONLY, &handle) == ESP_OK) {
        nvs_get_u64(handle, "last", &last);
        nvs_close(handle);
    }

    if (last > 1700000000ULL) {
        struct timeval tv = {};
        tv.tv_sec = (time_t)last;
        settimeofday(&tv, nullptr);
        ESP_LOGI(TAG, "Hora recuperada de NVS");
        log_event("TIME_FROM_NVS");
    } else {
        ESP_LOGW(TAG, "Sin hora guardada; se usara uptime hasta SNTP");
        log_event("TIME_UNSYNCED");
    }

    xTaskCreate(time_save_task, "time_save", 3072, nullptr, 2, nullptr);
}
