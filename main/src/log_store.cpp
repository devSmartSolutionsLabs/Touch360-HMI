#include "log_store.hpp"

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <sys/stat.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "esp_vfs_fat.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "wear_levelling.h"

static const char *TAG = "log";
static const char *MOUNT_POINT = "/storage";
static const char *LOG_PATH = "/storage/crit.log";
static const char *LOG_OLD = "/storage/crit.old";
static const size_t MAX_LOG_SIZE = 128 * 1024;

static SemaphoreHandle_t s_mutex = nullptr;
static wl_handle_t s_wl = WL_INVALID_HANDLE;
static bool s_ready = false;

esp_err_t log_store_init(void) {
    if (s_mutex == nullptr) {
        s_mutex = xSemaphoreCreateMutex();
    }

    esp_vfs_fat_mount_config_t mount = {};
    mount.format_if_mount_failed = true;
    mount.max_files = 4;
    mount.allocation_unit_size = 4096;

    const esp_err_t error = esp_vfs_fat_spiflash_mount_rw_wl(
        MOUNT_POINT, "storage", &mount, &s_wl);
    s_ready = (error == ESP_OK);
    if (!s_ready) {
        ESP_LOGW(TAG, "No se pudo montar storage: %s",
                 esp_err_to_name(error));
    }
    return error;
}

static void make_timestamp(char *buffer, size_t size) {
    const time_t now = time(nullptr);
    struct tm info = {};
    if (now > 1700000000 && localtime_r(&now, &info) != nullptr) {
        strftime(buffer, size, "%Y-%m-%d %H:%M:%S", &info);
        return;
    }
    snprintf(buffer, size, "t+%llu.%03llus",
             (unsigned long long)(esp_timer_get_time() / 1000000),
             (unsigned long long)((esp_timer_get_time() / 1000) % 1000));
}

void log_event(const char *format, ...) {
    if (!s_ready || s_mutex == nullptr) {
        return;
    }

    char message[160];
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(message, sizeof(message), format, arguments);
    va_end(arguments);

    char timestamp[32];
    make_timestamp(timestamp, sizeof(timestamp));

    char line[224];
    snprintf(line, sizeof(line), "[%s] %s\n", timestamp, message);

    xSemaphoreTake(s_mutex, portMAX_DELAY);

    struct stat info = {};
    if (stat(LOG_PATH, &info) == 0 && (size_t)info.st_size > MAX_LOG_SIZE) {
        remove(LOG_OLD);
        rename(LOG_PATH, LOG_OLD);
    }

    FILE *file = fopen(LOG_PATH, "a");
    if (file != nullptr) {
        fputs(line, file);
        fclose(file);
    }

    xSemaphoreGive(s_mutex);
}

size_t log_store_read(char *buffer, size_t max_length) {
    if (!s_ready || buffer == nullptr || max_length == 0) {
        return 0;
    }

    xSemaphoreTake(s_mutex, portMAX_DELAY);

    size_t read = 0;
    FILE *file = fopen(LOG_PATH, "r");
    if (file != nullptr) {
        fseek(file, 0, SEEK_END);
        long size = ftell(file);
        if (size > 0) {
            long start = size > (long)max_length
                             ? size - (long)max_length
                             : 0;
            fseek(file, start, SEEK_SET);
            read = fread(buffer, 1, max_length, file);
        }
        fclose(file);
    }

    xSemaphoreGive(s_mutex);
    return read;
}
