#ifndef TOUCH360_MOTOR_H
#define TOUCH360_MOTOR_H

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    MOTOR_OFF = 0,
    MOTOR_TEST,
    MOTOR_RUNNING,
    MOTOR_RUNNING_WITH_BREAK,
    MOTOR_PAUSED,
    MOTOR_PAUSED_BY_ERROR,
    MOTOR_HALTED,
    MOTOR_FINISHED,
} motor_status_t;

typedef enum {
    COMMODITY_MISSING = 0,
    COMMODITY_PRESENT,
    COMMODITY_CUT,
} commodity_t;

esp_err_t motor_init(void);

void motor_toggle(void);

void motor_halt(void);

void motor_set_max_spins(uint32_t spins);

void motor_set_max_velocity(int velocity);

motor_status_t motor_get_status(void);

int motor_get_velocity(void);

uint32_t motor_get_spins(void);

uint32_t motor_get_max_spins(void);

commodity_t motor_get_paper_up(void);

commodity_t motor_get_paper_down(void);

#ifdef __cplusplus
}
#endif

#endif
