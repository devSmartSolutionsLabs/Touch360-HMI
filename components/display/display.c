#include "display.h"

#include <stdio.h>
#include <string.h>

#include "control.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "motor.h"

static const char *TAG = "display";
static const char *HOME_WINDOW = "home_page";
static const char *CONFIG_WINDOW = "configPage";
static const char *HISTORY_WINDOW = "historyPage";
static const char *CREDITS_WINDOW = "sslPage";

static void push_json(const char *json) {
    if (!control_ui_push_json(json)) {
        ESP_LOGW(TAG, "Cola de UI llena, mensaje descartado");
    }
}

static void push_open_window(const char *window) {
    char json[256];
    if (stone_hmi_build_open_win(json, sizeof(json), window) == ESP_OK) {
        push_json(json);
    }
}

static void push_set_text(const char *type,
                          const char *widget,
                          const char *text) {
    char json[512];
    if (stone_hmi_build_set_text(json, sizeof(json), type, widget, text) ==
        ESP_OK) {
        push_json(json);
    }
}

static void push_set_visible(const char *widget, bool visible) {
    char json[256];
    if (stone_hmi_build_set_visible(json, sizeof(json), widget, visible) ==
        ESP_OK) {
        push_json(json);
    }
}

static void push_spinner(const char *widget, uint32_t spins) {
    const int values[4] = {
        (int)(spins % 10U),
        (int)((spins / 10U) % 10U),
        (int)((spins / 100U) % 10U),
        (int)((spins / 1000U) % 10U),
    };
    char json[256];
    if (stone_hmi_build_set_value_int_array(json, sizeof(json), "text_selector",
                                            widget, values, 4) == ESP_OK) {
        push_json(json);
    }
}

static void display_push_home(void) {
    char names[CONTROL_ROLL_COUNT][32];
    const char *name_pointers[CONTROL_ROLL_COUNT];

    for (unsigned int index = 0; index < CONTROL_ROLL_COUNT; ++index) {
        control_copy_roll_name(index, names[index], sizeof(names[index]));
        name_pointers[index] = names[index];
    }

    char json[768];
    if (stone_hmi_build_set_text_array(json, sizeof(json), "label",
                                       "lblSelected1_3", name_pointers,
                                       CONTROL_ROLL_COUNT) == ESP_OK) {
        push_json(json);
    }
}

static void display_push_config(void) {
    char names[CONTROL_ROLL_COUNT][32];
    const char *name_pointers[CONTROL_ROLL_COUNT];

    for (unsigned int index = 0; index < CONTROL_ROLL_COUNT; ++index) {
        control_copy_roll_name(index, names[index], sizeof(names[index]));
        name_pointers[index] = names[index];
    }

    char json[768];
    if (stone_hmi_build_set_value_int(json, sizeof(json), "slider", "slider1",
                                      control_get_max_velocity()) == ESP_OK) {
        push_json(json);
    }
    if (stone_hmi_build_set_text_array(json, sizeof(json), "edit",
                                       "edtPaper1_3", name_pointers,
                                       CONTROL_ROLL_COUNT) == ESP_OK) {
        push_json(json);
    }
    push_spinner("spinner11_14", control_get_roll_spins(0));
    push_spinner("spinner21_24", control_get_roll_spins(1));
    push_spinner("spinner31_34", control_get_roll_spins(2));
}

static bool payload_starts(const stone_hmi_frame_t *frame, const char *text) {
    const size_t length = strlen(text);
    return frame->len >= length &&
           memcmp(frame->data, text, length) == 0;
}

static void display_update_view_from_window(const stone_hmi_frame_t *frame) {
    if (payload_starts(frame, HOME_WINDOW)) {
        control_set_view(CONTROL_VIEW_HOME);
        display_push_home();
    } else if (payload_starts(frame, CONFIG_WINDOW)) {
        control_set_view(CONTROL_VIEW_CONFIGURATION);
        display_push_config();
    } else if (payload_starts(frame, HISTORY_WINDOW)) {
        control_set_view(CONTROL_VIEW_HISTORY);
    } else if (payload_starts(frame, CREDITS_WINDOW)) {
        control_set_view(CONTROL_VIEW_CREDITS);
    } else {
        ESP_LOGW(TAG, "Ventana desconocida: %.*s", (int)frame->len,
                 (const char *)frame->data);
    }
}

static void display_handle_button(const stone_hmi_frame_t *frame) {
    if (payload_starts(frame, "btnStart") ||
        payload_starts(frame, "btn_start")) {
        motor_toggle();
        return;
    }

    if (payload_starts(frame, "btnStop") ||
        payload_starts(frame, "btn_stop")) {
        motor_halt();
        push_set_text("label", "lblSpinsCurrent", "0");
        push_set_text("button", "btnStart", "Iniciar");
        push_set_visible("imgStop", true);
        return;
    }

    if (payload_starts(frame, "btnHome")) {
        control_set_view(CONTROL_VIEW_HOME);
        push_open_window(HOME_WINDOW);
        display_push_home();
        return;
    }

    if (payload_starts(frame, "btnConfig")) {
        control_set_view(CONTROL_VIEW_CONFIGURATION);
        push_open_window(CONFIG_WINDOW);
        display_push_config();
        return;
    }

    if (payload_starts(frame, "btnHistory")) {
        control_set_view(CONTROL_VIEW_HISTORY);
        push_open_window(HISTORY_WINDOW);
        return;
    }

    if (payload_starts(frame, "btnLogo")) {
        control_set_view(CONTROL_VIEW_CREDITS);
        push_open_window(CREDITS_WINDOW);
        return;
    }

    ESP_LOGW(TAG, "Botón desconocido: %.*s", (int)frame->len,
             (const char *)frame->data);
}

void display_handle_frame(const stone_hmi_frame_t *frame, void *user) {
    (void)user;
    ESP_LOGI(TAG, "STONE RX cmd=0x%04x len=%u data=%.*s", frame->cmd,
             (unsigned)frame->len, (int)frame->len,
             (const char *)frame->data);

    switch (frame->cmd) {
        case 0x0000: // HMI boot
            control_set_view(CONTROL_VIEW_HOME);
            push_open_window(HOME_WINDOW);
            display_push_home();
            return;

        case 0x1001: // system button
        case 0x1002: // user button
            display_handle_button(frame);
            return;

        case 0x2007: // window opened
            display_update_view_from_window(frame);
            return;

        default:
            if (frame->cmd >= 0x1040 && frame->cmd <= 0x1082) {
                ESP_LOGW(TAG,
                         "Comando de widget pendiente de portar: cmd=0x%04x "
                         "len=%u",
                         frame->cmd, (unsigned)frame->len);
                ESP_LOG_BUFFER_HEXDUMP(TAG, frame->data, frame->len,
                                       ESP_LOG_WARN);
            }
            return;
    }
}

static void display_task(void *argument) {
    (void)argument;
    control_ui_message_t message;

    while (true) {
        if (!control_ui_pop_json(&message, pdMS_TO_TICKS(100))) {
            continue;
        }

        const esp_err_t error = stone_hmi_send_json(message.json);
        if (error != ESP_OK) {
            ESP_LOGW(TAG, "No se pudo enviar a la HMI: %s",
                     esp_err_to_name(error));
        }
        vTaskDelay(pdMS_TO_TICKS(5));
    }
}

esp_err_t display_init(void) {
    if (xTaskCreatePinnedToCore(display_task, "display", 4096, NULL, 5, NULL,
                                0) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    ESP_LOGI(TAG, "Tarea de display lista");
    return ESP_OK;
}
