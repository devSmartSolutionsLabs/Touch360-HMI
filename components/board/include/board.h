#ifndef TOUCH360_BOARD_H
#define TOUCH360_BOARD_H

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define BOARD_I2C_SDA_GPIO 4
#define BOARD_I2C_SCL_GPIO 16
#define BOARD_PCF8574_ADDR 0x24
#define BOARD_PCA9685_ADDR 0x40
#define BOARD_MOTOR_PWM_CHANNEL 7

esp_err_t board_init(void);

esp_err_t board_pcf_write(uint8_t value);

esp_err_t board_pcf_read(uint8_t *value);

/**
 * Salidas del PCF8574. El motor y la válvula son activos a nivel bajo.
 */
esp_err_t board_pcf_set_outputs(bool motor_enabled, bool valve_energized);

esp_err_t board_pca_set_pwm(uint8_t channel, uint16_t value);

esp_err_t board_pca_read_register(uint8_t reg, uint8_t *value);

#ifdef __cplusplus
}
#endif

#endif
