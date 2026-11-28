#include "control.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "nvs.h"

#define CONTROL_NAME_SIZE 32
#define CONTROL_DEFAULT_MAX_VELOCITY 600
#define CONTROL_MAX_VELOCITY 1200

typedef struct {
    nvs_handle_t handle;
    uint32_t spins;
    char name[CONTROL_NAME_SIZE];
} control_roll_t;

typedef struct {
    bool initialized;
    nvs_handle_t global;
    control_roll_t rolls[CONTROL_ROLL_COUNT];
    int max_velocity;
    control_view_t view;
    SemaphoreHandle_t mutex;
    QueueHandle_t ui_queue;
} control_state_t;

static const char *TAG = "control";
static control_state_t s_control;

static int clamp_velocity(int value) {
    if (value < 0) {
        return 0;
    }
    return value > CONTROL_MAX_VELOCITY ? CONTROL_MAX_VELOCITY : value;
}

static void default_roll_name(unsigned int index, char *out, size_t out_size) {
    snprintf(out, out_size, "roll%u", index);
}

esp_err_t control_init(void) {
    if (s_control.initialized) {
        return ESP_OK;
    }

    memset(&s_control, 0, sizeof(s_control));
    s_control.view = CONTROL_VIEW_HOME;
    s_control.mutex = xSemaphoreCreateMutex();
    s_control.ui_queue =
        xQueueCreate(CONTROL_UI_QUEUE_LENGTH, sizeof(control_ui_message_t));
    if (s_control.mutex == NULL || s_control.ui_queue == NULL) {
        ESP_LOGE(TAG, "No se pudieron crear mutex/cola de UI");
        return ESP_ERR_NO_MEM;
    }

    esp_err_t error = nvs_open("global", NVS_READWRITE, &s_control.global);
    if (error != ESP_OK) {
        ESP_LOGE(TAG, "nvs_open(global): %s", esp_err_to_name(error));
        return error;
    }

    int32_t velocity = 0;
    error = nvs_get_i32(s_control.global, "maxVelocity", &velocity);
    if (error == ESP_ERR_NVS_NOT_FOUND || velocity <= 0) {
        velocity = CONTROL_DEFAULT_MAX_VELOCITY;
        ESP_ERROR_CHECK(nvs_set_i32(s_control.global, "maxVelocity", velocity));
        ESP_ERROR_CHECK(nvs_commit(s_control.global));
    }
    s_control.max_velocity = clamp_velocity((int)velocity);

    for (unsigned int index = 0; index < CONTROL_ROLL_COUNT; ++index) {
        char namespace_name[16];
        snprintf(namespace_name, sizeof(namespace_name), "roll%u", index);
        error = nvs_open(namespace_name, NVS_READWRITE,
                         &s_control.rolls[index].handle);
        if (error != ESP_OK) {
            ESP_LOGE(TAG, "nvs_open(%s): %s", namespace_name,
                     esp_err_to_name(error));
            return error;
        }

        uint32_t spins = 0;
        error = nvs_get_u32(s_control.rolls[index].handle, "spins", &spins);
        if (error == ESP_ERR_NVS_NOT_FOUND) {
            spins = 0;
            ESP_ERROR_CHECK(nvs_set_u32(s_control.rolls[index].handle, "spins",
                                        spins));
            ESP_ERROR_CHECK(nvs_commit(s_control.rolls[index].handle));
        } else if (error != ESP_OK) {
            return error;
        }
        s_control.rolls[index].spins = spins;

        size_t name_length = sizeof(s_control.rolls[index].name);
        error = nvs_get_str(s_control.rolls[index].handle, "name",
                            s_control.rolls[index].name, &name_length);
        if (error == ESP_ERR_NVS_NOT_FOUND || name_length <= 1) {
            default_roll_name(index, s_control.rolls[index].name,
                              sizeof(s_control.rolls[index].name));
            ESP_ERROR_CHECK(nvs_set_str(s_control.rolls[index].handle, "name",
                                        s_control.rolls[index].name));
            ESP_ERROR_CHECK(nvs_commit(s_control.rolls[index].handle));
        } else if (error != ESP_OK) {
            return error;
        }

        ESP_LOGI(TAG, "roll%u: name='%s' spins=%" PRIu32, index,
                 s_control.rolls[index].name, s_control.rolls[index].spins);
    }

    s_control.initialized = true;
    ESP_LOGI(TAG, "maxVelocity=%d view=%d", s_control.max_velocity,
             (int)s_control.view);
    return ESP_OK;
}

uint32_t control_get_roll_spins(unsigned int index) {
    if (!s_control.initialized || index >= CONTROL_ROLL_COUNT) {
        return 0;
    }
    xSemaphoreTake(s_control.mutex, portMAX_DELAY);
    const uint32_t spins = s_control.rolls[index].spins;
    xSemaphoreGive(s_control.mutex);
    return spins;
}

static esp_err_t save_roll_spins(unsigned int index, uint32_t spins) {
    esp_err_t error =
        nvs_set_u32(s_control.rolls[index].handle, "spins", spins);
    if (error == ESP_OK) {
        error = nvs_commit(s_control.rolls[index].handle);
    }
    return error;
}

esp_err_t control_set_roll_spins(unsigned int index, uint32_t spins) {
    if (!s_control.initialized || index >= CONTROL_ROLL_COUNT ||
        spins > 9999) {
        return ESP_ERR_INVALID_ARG;
    }

    xSemaphoreTake(s_control.mutex, portMAX_DELAY);
    s_control.rolls[index].spins = spins;
    const esp_err_t error = save_roll_spins(index, spins);
    xSemaphoreGive(s_control.mutex);
    return error;
}

esp_err_t control_set_roll_digit(unsigned int index,
                                 unsigned int position,
                                 unsigned int digit) {
    if (!s_control.initialized || index >= CONTROL_ROLL_COUNT ||
        position > 3 || digit > 9) {
        return ESP_ERR_INVALID_ARG;
    }

    xSemaphoreTake(s_control.mutex, portMAX_DELAY);
    uint32_t quantity = s_control.rolls[index].spins;
    unsigned int digits[4] = {
        quantity % 10U,
        (quantity / 10U) % 10U,
        (quantity / 100U) % 10U,
        (quantity / 1000U) % 10U,
    };
    digits[position] = digit;

    quantity = digits[0] + digits[1] * 10U + digits[2] * 100U +
               digits[3] * 1000U;
    s_control.rolls[index].spins = quantity;
    const esp_err_t error = save_roll_spins(index, quantity);
    xSemaphoreGive(s_control.mutex);

    ESP_LOGI(TAG, "roll%u spins=%" PRIu32, index, quantity);
    return error;
}

esp_err_t control_copy_roll_name(unsigned int index,
                                 char *out,
                                 size_t out_size) {
    if (!s_control.initialized || index >= CONTROL_ROLL_COUNT ||
        out == NULL || out_size == 0) {
        return ESP_ERR_INVALID_ARG;
    }
    xSemaphoreTake(s_control.mutex, portMAX_DELAY);
    snprintf(out, out_size, "%s", s_control.rolls[index].name);
    xSemaphoreGive(s_control.mutex);
    return ESP_OK;
}

esp_err_t control_set_roll_name(unsigned int index, const char *name) {
    if (!s_control.initialized || index >= CONTROL_ROLL_COUNT ||
        name == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    const size_t length = strlen(name);
    if (length == 0 || length >= CONTROL_NAME_SIZE) {
        return ESP_ERR_INVALID_SIZE;
    }

    xSemaphoreTake(s_control.mutex, portMAX_DELAY);
    snprintf(s_control.rolls[index].name,
             sizeof(s_control.rolls[index].name), "%s", name);
    esp_err_t error = nvs_set_str(s_control.rolls[index].handle, "name",
                                  s_control.rolls[index].name);
    if (error == ESP_OK) {
        error = nvs_commit(s_control.rolls[index].handle);
    }
    xSemaphoreGive(s_control.mutex);

    ESP_LOGI(TAG, "roll%u name='%s'", index, name);
    return error;
}

int control_get_max_velocity(void) {
    if (!s_control.initialized) {
        return CONTROL_DEFAULT_MAX_VELOCITY;
    }
    xSemaphoreTake(s_control.mutex, portMAX_DELAY);
    const int velocity = s_control.max_velocity;
    xSemaphoreGive(s_control.mutex);
    return velocity;
}

esp_err_t control_set_max_velocity(int velocity) {
    if (!s_control.initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    const int clamped = clamp_velocity(velocity);

    xSemaphoreTake(s_control.mutex, portMAX_DELAY);
    s_control.max_velocity = clamped;
    esp_err_t error = nvs_set_i32(s_control.global, "maxVelocity", clamped);
    if (error == ESP_OK) {
        error = nvs_commit(s_control.global);
    }
    xSemaphoreGive(s_control.mutex);

    ESP_LOGI(TAG, "maxVelocity=%d", clamped);
    return error;
}

control_view_t control_get_view(void) {
    if (!s_control.initialized) {
        return CONTROL_VIEW_HOME;
    }
    xSemaphoreTake(s_control.mutex, portMAX_DELAY);
    const control_view_t view = s_control.view;
    xSemaphoreGive(s_control.mutex);
    return view;
}

void control_set_view(control_view_t view) {
    if (!s_control.initialized) {
        return;
    }
    xSemaphoreTake(s_control.mutex, portMAX_DELAY);
    s_control.view = view;
    xSemaphoreGive(s_control.mutex);
    ESP_LOGI(TAG, "view=%d", (int)view);
}

bool control_ui_push_json(const char *json) {
    if (!s_control.initialized || json == NULL) {
        return false;
    }
    control_ui_message_t message;
    const size_t length = strlen(json);
    if (length >= sizeof(message.json)) {
        return false;
    }
    memcpy(message.json, json, length + 1);
    return xQueueSend(s_control.ui_queue, &message, 0) == pdTRUE;
}

bool control_ui_pop_json(control_ui_message_t *message, TickType_t timeout) {
    if (!s_control.initialized || message == NULL) {
        return false;
    }
    return xQueueReceive(s_control.ui_queue, message, timeout) == pdTRUE;
}
