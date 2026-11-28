#include "watcher.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "control.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "motor.h"
#include "stone_hmi.h"

#define WATCHER_PERIOD_MS 200
#define PROGRESS_COLOR_RUNNING 0xFF000080U
#define PROGRESS_COLOR_STOPPED 0xFF0000FEU

static const char *TAG = "watcher";

static void push_json(const char *json) {
    if (!control_ui_push_json(json)) {
        ESP_LOGW(TAG, "Cola de UI llena");
    }
}

static void push_text(const char *type,
                      const char *widget,
                      const char *text) {
    char json[512];
    if (stone_hmi_build_set_text(json, sizeof(json), type, widget, text) ==
        ESP_OK) {
        push_json(json);
    }
}

static void push_visible(const char *widget, bool visible) {
    char json[256];
    if (stone_hmi_build_set_visible(json, sizeof(json), widget, visible) ==
        ESP_OK) {
        push_json(json);
    }
}

static void push_progress(uint32_t spins, uint32_t max_spins) {
    int percent = 0;
    if (max_spins > 0) {
        percent = (int)((spins * 100U + max_spins / 2U) / max_spins);
        if (percent > 100) {
            percent = 100;
        }
    }

    char json[256];
    if (stone_hmi_build_set_value_int(json, sizeof(json), "progress_bar",
                                      "barProgress", percent) == ESP_OK) {
        push_json(json);
    }
}

static void push_progress_color(uint32_t color) {
    char json[256];
    if (stone_hmi_build_set_color(json, sizeof(json), "barProgress",
                                  "fg_color", color) == ESP_OK) {
        push_json(json);
    }
}

static const char *status_text(motor_status_t status, char *buffer,
                               size_t buffer_size, int velocity) {
    switch (status) {
        case MOTOR_OFF:
            return "off";
        case MOTOR_TEST:
            snprintf(buffer, buffer_size, "testing. Velocity %d", velocity);
            return buffer;
        case MOTOR_RUNNING:
            snprintf(buffer, buffer_size, "running. Velocity %d", velocity);
            return buffer;
        case MOTOR_RUNNING_WITH_BREAK:
            snprintf(buffer, buffer_size, "running with break. Velocity %d",
                     velocity);
            return buffer;
        case MOTOR_PAUSED:
            return "paused";
        case MOTOR_PAUSED_BY_ERROR:
            return "paused by error";
        case MOTOR_HALTED:
            return "halted";
        case MOTOR_FINISHED:
            return "finished";
    }
    return "unknown";
}

static void watcher_task(void *argument) {
    (void)argument;

    while (true) {
        vTaskDelay(pdMS_TO_TICKS(WATCHER_PERIOD_MS));

        if (control_get_view() != CONTROL_VIEW_HOME) {
            continue;
        }

        const motor_status_t status = motor_get_status();
        const int velocity = motor_get_velocity();
        const uint32_t spins = motor_get_spins();
        const uint32_t max_spins = motor_get_max_spins();

        char info[96];
        const char *text = status_text(status, info, sizeof(info), velocity);
        push_text("label", "lbDebug", text);

        push_visible("imgPaperUpX",
                     motor_get_paper_up() == COMMODITY_CUT);
        push_visible("imgPaperDownX",
                     motor_get_paper_down() == COMMODITY_CUT);

        push_text("button", "btnStop",
                  status == MOTOR_FINISHED ? "Nuevo" : "Parar");

        if (status == MOTOR_HALTED) {
            char json[256];
            if (stone_hmi_build_set_value_int(json, sizeof(json),
                                              "progress_bar", "barProgress",
                                              0) == ESP_OK) {
                push_json(json);
            }
        }

        if (status == MOTOR_HALTED || status == MOTOR_FINISHED) {
            push_progress_color(PROGRESS_COLOR_STOPPED);
        }

        if (status == MOTOR_PAUSED || status == MOTOR_PAUSED_BY_ERROR) {
            push_text("button", "btnStart", "Seguir");

            char spins_text[24];
            snprintf(spins_text, sizeof(spins_text), "%" PRIu32, spins);
            push_text("label", "lblSpinsCurrent", spins_text);
            push_progress(spins, max_spins);
        }

        if (status != MOTOR_RUNNING && status != MOTOR_RUNNING_WITH_BREAK) {
            push_visible("imgStop", true);
            continue;
        }

        push_visible("imgStop", false);
        push_text("button", "btnStop", "Parar");
        push_text("button", "btnStart", "Pausar");
        push_progress_color(PROGRESS_COLOR_RUNNING);

        char spins_text[24];
        snprintf(spins_text, sizeof(spins_text), "%" PRIu32, spins);
        push_text("label", "lblSpinsCurrent", spins_text);
        push_progress(spins, max_spins);
    }
}

esp_err_t watcher_init(void) {
    if (xTaskCreatePinnedToCore(watcher_task, "watcher", 4096, NULL, 4, NULL,
                                0) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    ESP_LOGI(TAG, "Tarea de watcher lista");
    return ESP_OK;
}
