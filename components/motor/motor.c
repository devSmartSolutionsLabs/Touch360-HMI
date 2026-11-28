#include "motor.h"

#include <inttypes.h>
#include <string.h>

#include "board.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#ifndef CONFIG_TOUCH360_MOTOR_MAX_VELOCITY
#define CONFIG_TOUCH360_MOTOR_MAX_VELOCITY 600
#endif
#ifndef CONFIG_TOUCH360_REQUIRE_PAPER
#define CONFIG_TOUCH360_REQUIRE_PAPER 0
#endif

#define MOTOR_MAX_VELOCITY 1200
#define MOTOR_TEST_VELOCITY 100
#define MOTOR_TICK_MS 10
#define MOTOR_TEST_DEBOUNCE_TICKS 100
#define PAPER_DEBOUNCE_TICKS 3

#define PCF_PIN_MOTOR 0
#define PCF_PIN_ELECTROVALVE 2
#define PCF_PIN_PAPER_UP 4
#define PCF_PIN_PAPER_DOWN 5
#define PCF_PIN_SPIN 6
#define PCF_PIN_TEST 7

typedef enum {
    MOTOR_CMD_TOGGLE = 0,
    MOTOR_CMD_HALT,
    MOTOR_CMD_SET_MAX_SPINS,
    MOTOR_CMD_SET_MAX_VELOCITY,
} motor_cmd_type_t;

typedef struct {
    motor_cmd_type_t type;
    uint32_t value;
} motor_cmd_t;

typedef struct {
    volatile motor_status_t status;
    volatile int velocity;
    volatile uint32_t spins;
    volatile uint32_t max_spins;
    volatile int max_velocity;
    volatile commodity_t paper_up;
    volatile commodity_t paper_down;
    bool last_spin;
    bool first_input;
    int test_ticks;
    int paper_up_ticks;
    int paper_down_ticks;
    QueueHandle_t queue;
} motor_state_t;

static const char *TAG = "motor";
static motor_state_t s_motor;
static int s_last_pwm = -1;

static int clamp_velocity(int value) {
    if (value < 0) {
        return 0;
    }
    return value > MOTOR_MAX_VELOCITY ? MOTOR_MAX_VELOCITY : value;
}

static const char *status_name(motor_status_t status) {
    switch (status) {
        case MOTOR_OFF:
            return "OFF";
        case MOTOR_TEST:
            return "TEST";
        case MOTOR_RUNNING:
            return "RUNNING";
        case MOTOR_RUNNING_WITH_BREAK:
            return "RUNNING_WITH_BREAK";
        case MOTOR_PAUSED:
            return "PAUSED";
        case MOTOR_PAUSED_BY_ERROR:
            return "PAUSED_BY_ERROR";
        case MOTOR_HALTED:
            return "HALTED";
        case MOTOR_FINISHED:
            return "FINISHED";
    }
    return "?";
}

static const char *commodity_name(commodity_t commodity) {
    switch (commodity) {
        case COMMODITY_MISSING:
            return "missing";
        case COMMODITY_PRESENT:
            return "present";
        case COMMODITY_CUT:
            return "cut";
    }
    return "?";
}

static void set_status(motor_status_t status) {
    if (s_motor.status == status) {
        return;
    }
    s_motor.status = status;
    ESP_LOGI(TAG, "status=%s velocity=%d spins=%" PRIu32 "/%" PRIu32,
             status_name(status), s_motor.velocity, s_motor.spins,
             s_motor.max_spins);
}

static void apply_outputs(void) {
    const bool enabled = s_motor.status == MOTOR_RUNNING ||
                         s_motor.status == MOTOR_RUNNING_WITH_BREAK ||
                         s_motor.status == MOTOR_TEST;
    const bool valve = enabled;

    board_pcf_set_outputs(enabled, valve);

    if (s_last_pwm != s_motor.velocity) {
        board_pca_set_pwm(BOARD_MOTOR_PWM_CHANNEL, (uint16_t)s_motor.velocity);
        s_last_pwm = s_motor.velocity;
    }
}

static void update_inputs(uint8_t raw) {
    const commodity_t paper_up =
        (raw & (1U << PCF_PIN_PAPER_UP)) ? COMMODITY_CUT : COMMODITY_PRESENT;
    const commodity_t paper_down =
        (raw & (1U << PCF_PIN_PAPER_DOWN)) ? COMMODITY_CUT : COMMODITY_PRESENT;

    if (paper_up != s_motor.paper_up) {
        if (++s_motor.paper_up_ticks >= PAPER_DEBOUNCE_TICKS) {
            s_motor.paper_up = paper_up;
            s_motor.paper_up_ticks = 0;
            ESP_LOGI(TAG, "paper up %s", commodity_name(paper_up));
        }
    } else {
        s_motor.paper_up_ticks = 0;
    }

    if (paper_down != s_motor.paper_down) {
        if (++s_motor.paper_down_ticks >= PAPER_DEBOUNCE_TICKS) {
            s_motor.paper_down = paper_down;
            s_motor.paper_down_ticks = 0;
            ESP_LOGI(TAG, "paper down %s", commodity_name(paper_down));
        }
    } else {
        s_motor.paper_down_ticks = 0;
    }

    const bool test_active = (raw & (1U << PCF_PIN_TEST)) == 0;
    if (test_active) {
        if (s_motor.test_ticks < MOTOR_TEST_DEBOUNCE_TICKS) {
            ++s_motor.test_ticks;
        }
    } else {
        s_motor.test_ticks = 0;
    }

    if (s_motor.test_ticks >= MOTOR_TEST_DEBOUNCE_TICKS &&
        (s_motor.status == MOTOR_OFF || s_motor.status == MOTOR_FINISHED ||
         s_motor.status == MOTOR_PAUSED ||
         s_motor.status == MOTOR_PAUSED_BY_ERROR ||
         s_motor.status == MOTOR_HALTED)) {
        s_motor.velocity = MOTOR_TEST_VELOCITY;
        set_status(MOTOR_TEST);
    }

    if (!test_active && s_motor.status == MOTOR_TEST) {
        s_motor.velocity = 0;
        set_status(MOTOR_OFF);
    }

    const bool spin = (raw & (1U << PCF_PIN_SPIN)) != 0;
    if (s_motor.first_input) {
        s_motor.last_spin = spin;
        s_motor.first_input = false;
    } else if (spin && !s_motor.last_spin) {
        if (s_motor.max_spins == 0 || s_motor.spins < s_motor.max_spins) {
            ++s_motor.spins;
        }
        s_motor.last_spin = spin;
    } else {
        s_motor.last_spin = spin;
    }

    if ((paper_up == COMMODITY_CUT || paper_down == COMMODITY_CUT) &&
        (s_motor.status == MOTOR_RUNNING ||
         s_motor.status == MOTOR_RUNNING_WITH_BREAK)) {
        s_motor.velocity = 0;
        s_motor.spins = 0;
        set_status(MOTOR_PAUSED_BY_ERROR);
    }
}

static void update_state(void) {
    switch (s_motor.status) {
        case MOTOR_RUNNING:
            if (s_motor.max_spins > 0 &&
                s_motor.spins >= s_motor.max_spins) {
                set_status(MOTOR_RUNNING_WITH_BREAK);
            } else if (s_motor.velocity < s_motor.max_velocity) {
                ++s_motor.velocity;
            }
            break;
        case MOTOR_RUNNING_WITH_BREAK:
            if (s_motor.velocity > 0) {
                --s_motor.velocity;
            } else {
                set_status(MOTOR_FINISHED);
            }
            break;
        case MOTOR_TEST:
            s_motor.velocity = MOTOR_TEST_VELOCITY;
            break;
        default:
            s_motor.velocity = 0;
            break;
    }
    apply_outputs();
}

static void apply_command(const motor_cmd_t *command) {
    switch (command->type) {
        case MOTOR_CMD_TOGGLE:
            if (s_motor.status == MOTOR_RUNNING ||
                s_motor.status == MOTOR_RUNNING_WITH_BREAK) {
                s_motor.velocity = 0;
                set_status(MOTOR_PAUSED);
            } else if (s_motor.status == MOTOR_TEST) {
                ESP_LOGW(TAG, "toggle ignorado en TEST");
            } else {
#if CONFIG_TOUCH360_REQUIRE_PAPER
                if (s_motor.paper_up != COMMODITY_PRESENT ||
                    s_motor.paper_down != COMMODITY_PRESENT) {
                    ESP_LOGW(TAG, "No se puede arrancar: falta papel");
                    break;
                }
#endif
                if (s_motor.status == MOTOR_HALTED ||
                    s_motor.status == MOTOR_PAUSED_BY_ERROR ||
                    s_motor.status == MOTOR_FINISHED ||
                    s_motor.status == MOTOR_OFF) {
                    s_motor.spins = 0;
                }
                s_motor.velocity = 0;
                set_status(MOTOR_RUNNING);
            }
            break;
        case MOTOR_CMD_HALT:
            s_motor.velocity = 0;
            s_motor.spins = 0;
            set_status(MOTOR_HALTED);
            break;
        case MOTOR_CMD_SET_MAX_SPINS:
            s_motor.max_spins = command->value;
            ESP_LOGI(TAG, "maxSpins=%" PRIu32, s_motor.max_spins);
            break;
        case MOTOR_CMD_SET_MAX_VELOCITY:
            s_motor.max_velocity = clamp_velocity((int)command->value);
            ESP_LOGI(TAG, "maxVelocity=%d", s_motor.max_velocity);
            break;
    }
    apply_outputs();
}

static void motor_task(void *argument) {
    (void)argument;
    TickType_t last_wake = xTaskGetTickCount();
    uint32_t read_errors = 0;

    while (true) {
        motor_cmd_t command;
        while (xQueueReceive(s_motor.queue, &command, 0) == pdTRUE) {
            apply_command(&command);
        }

        uint8_t raw = 0;
        const esp_err_t error = board_pcf_read(&raw);
        if (error == ESP_OK) {
            read_errors = 0;
            update_inputs(raw);
        } else if ((read_errors++ % 100U) == 0U) {
            ESP_LOGW(TAG, "PCF8574 read: %s", esp_err_to_name(error));
        }

        update_state();
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(MOTOR_TICK_MS));
    }
}

esp_err_t motor_init(void) {
    memset(&s_motor, 0, sizeof(s_motor));
    s_motor.status = MOTOR_OFF;
    s_motor.max_velocity =
        clamp_velocity(CONFIG_TOUCH360_MOTOR_MAX_VELOCITY);
    s_motor.paper_up = COMMODITY_MISSING;
    s_motor.paper_down = COMMODITY_MISSING;
    s_motor.first_input = true;
    s_last_pwm = -1;

    const esp_err_t error = board_init();
    if (error != ESP_OK) {
        ESP_LOGE(TAG, "board_init: %s", esp_err_to_name(error));
        return error;
    }

    board_pcf_set_outputs(false, false);
    board_pca_set_pwm(BOARD_MOTOR_PWM_CHANNEL, 0);

    s_motor.queue = xQueueCreate(8, sizeof(motor_cmd_t));
    if (s_motor.queue == NULL) {
        return ESP_ERR_NO_MEM;
    }

    if (xTaskCreatePinnedToCore(motor_task, "motor", 4096, NULL, 5, NULL, 1) !=
        pdPASS) {
        return ESP_ERR_NO_MEM;
    }

    ESP_LOGI(TAG, "Motor listo: status=OFF maxVelocity=%d maxSpins=0",
             s_motor.max_velocity);
    return ESP_OK;
}

static void send_command(motor_cmd_type_t type, uint32_t value) {
    if (s_motor.queue == NULL) {
        return;
    }
    const motor_cmd_t command = {.type = type, .value = value};
    if (xQueueSend(s_motor.queue, &command, 0) != pdTRUE) {
        ESP_LOGW(TAG, "Cola de comandos llena");
    }
}

void motor_toggle(void) {
    send_command(MOTOR_CMD_TOGGLE, 0);
}

void motor_halt(void) {
    send_command(MOTOR_CMD_HALT, 0);
}

void motor_set_max_spins(uint32_t spins) {
    send_command(MOTOR_CMD_SET_MAX_SPINS, spins);
}

void motor_set_max_velocity(int velocity) {
    send_command(MOTOR_CMD_SET_MAX_VELOCITY, (uint32_t)clamp_velocity(velocity));
}

motor_status_t motor_get_status(void) {
    return s_motor.status;
}

int motor_get_velocity(void) {
    return s_motor.velocity;
}

uint32_t motor_get_spins(void) {
    return s_motor.spins;
}

uint32_t motor_get_max_spins(void) {
    return s_motor.max_spins;
}

commodity_t motor_get_paper_up(void) {
    return s_motor.paper_up;
}

commodity_t motor_get_paper_down(void) {
    return s_motor.paper_down;
}
