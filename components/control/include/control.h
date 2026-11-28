#ifndef TOUCH360_CONTROL_H
#define TOUCH360_CONTROL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "freertos/FreeRTOS.h"

#ifdef __cplusplus
extern "C" {
#endif

#define CONTROL_ROLL_COUNT 3
#define CONTROL_UI_MESSAGE_SIZE 512
#define CONTROL_UI_QUEUE_LENGTH 32

typedef enum {
    CONTROL_VIEW_HOME = 0,
    CONTROL_VIEW_CONFIGURATION,
    CONTROL_VIEW_HISTORY,
    CONTROL_VIEW_CREDITS,
} control_view_t;

typedef struct {
    char json[CONTROL_UI_MESSAGE_SIZE];
} control_ui_message_t;

esp_err_t control_init(void);

uint32_t control_get_roll_spins(unsigned int index);

esp_err_t control_set_roll_spins(unsigned int index, uint32_t spins);

esp_err_t control_set_roll_digit(unsigned int index,
                                 unsigned int position,
                                 unsigned int digit);

esp_err_t control_copy_roll_name(unsigned int index,
                                 char *out,
                                 size_t out_size);

esp_err_t control_set_roll_name(unsigned int index, const char *name);

int control_get_max_velocity(void);

esp_err_t control_set_max_velocity(int velocity);

control_view_t control_get_view(void);

void control_set_view(control_view_t view);

bool control_ui_push_json(const char *json);

bool control_ui_pop_json(control_ui_message_t *message, TickType_t timeout);

#ifdef __cplusplus
}
#endif

#endif
