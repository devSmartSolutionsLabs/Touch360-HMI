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

typedef struct {
    bool initialized;
    char info[96];
    char btn_start[16];
    char btn_stop[16];
    char spins[24];
    bool paper_up_cut;
    bool paper_down_cut;
    bool img_stop;
    int progress;
    uint32_t color;
} watcher_cache_t;

static watcher_cache_t s_cache;
static control_view_t s_last_view = CONTROL_VIEW_HOME;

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

static void push_progress(int percent) {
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

static bool update_text(char *cache,
                        size_t cache_size,
                        const char *type,
                        const char *widget,
                        const char *text) {
    if (s_cache.initialized && strcmp(cache, text) == 0) {
        return false;
    }
    snprintf(cache, cache_size, "%s", text);
    push_text(type, widget, text);
    return true;
}

static void update_visible(const char *widget, bool visible, bool *cache) {
    if (!s_cache.initialized || *cache != visible) {
        *cache = visible;
        push_visible(widget, visible);
    }
}

static void update_progress(int percent) {
    if (!s_cache.initialized || s_cache.progress != percent) {
        s_cache.progress = percent;
        push_progress(percent);
    }
}

static void update_color(uint32_t color) {
    if (!s_cache.initialized || s_cache.color != color) {
        s_cache.color = color;
        push_progress_color(color);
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

static const char *button_start_text(motor_status_t status) {
    if (status == MOTOR_RUNNING || status == MOTOR_RUNNING_WITH_BREAK) {
        return "Pausar";
    }
    if (status == MOTOR_PAUSED || status == MOTOR_PAUSED_BY_ERROR) {
        return "Seguir";
    }
    return "Iniciar";
}

static void watcher_task(void *argument) {
    (void)argument;

    while (true) {
        vTaskDelay(pdMS_TO_TICKS(WATCHER_PERIOD_MS));

        const control_view_t view = control_get_view();
        if (view != CONTROL_VIEW_HOME) {
            s_last_view = view;
            continue;
        }

        if (s_last_view != CONTROL_VIEW_HOME) {
            s_cache.initialized = false;
        }
        s_last_view = view;

        const motor_status_t status = motor_get_status();
        const int velocity = motor_get_velocity();
        const uint32_t spins = motor_get_spins();
        const uint32_t max_spins = motor_get_max_spins();

        char info[96];
        update_text(s_cache.info, sizeof(s_cache.info), "label", "lbDebug",
                    status_text(status, info, sizeof(info), velocity));

        const bool paper_up_cut =
            motor_get_paper_up() == COMMODITY_CUT;
        const bool paper_down_cut =
            motor_get_paper_down() == COMMODITY_CUT;
        update_visible("imgPaperUpX", paper_up_cut, &s_cache.paper_up_cut);
        update_visible("imgPaperDownX", paper_down_cut,
                       &s_cache.paper_down_cut);

        update_text(s_cache.btn_stop, sizeof(s_cache.btn_stop), "button",
                    "btnStop", status == MOTOR_FINISHED ? "Nuevo" : "Parar");
        update_text(s_cache.btn_start, sizeof(s_cache.btn_start), "button",
                    "btnStart", button_start_text(status));

        int percent = 0;
        if (max_spins > 0) {
            percent = (int)((spins * 100U + max_spins / 2U) / max_spins);
            if (percent > 100) {
                percent = 100;
            }
        }
        update_progress(percent);

        char spins_text[24];
        snprintf(spins_text, sizeof(spins_text), "%" PRIu32, spins);
        update_text(s_cache.spins, sizeof(s_cache.spins), "label",
                    "lblSpinsCurrent", spins_text);

        const bool running = status == MOTOR_RUNNING ||
                             status == MOTOR_RUNNING_WITH_BREAK;
        update_visible("imgStop", !running, &s_cache.img_stop);

        uint32_t color = s_cache.color;
        if (running) {
            color = PROGRESS_COLOR_RUNNING;
        } else if (status == MOTOR_HALTED || status == MOTOR_FINISHED) {
            color = PROGRESS_COLOR_STOPPED;
        }
        update_color(color);

        s_cache.initialized = true;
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
