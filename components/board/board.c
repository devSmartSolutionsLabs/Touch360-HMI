#include "board.h"

#include <string.h>

#include "driver/i2c_master.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "board";

static i2c_master_bus_handle_t s_bus = NULL;
static i2c_master_dev_handle_t s_pcf = NULL;
static i2c_master_dev_handle_t s_pca = NULL;
static uint8_t s_pcf_outputs = 0xFF;

static esp_err_t pca_write_register(uint8_t reg, uint8_t value) {
    const uint8_t buffer[2] = {reg, value};
    return i2c_master_transmit(s_pca, buffer, sizeof(buffer), 100);
}

esp_err_t board_pca_read_register(uint8_t reg, uint8_t *value) {
    if (s_pca == NULL || value == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    return i2c_master_transmit_receive(s_pca, &reg, 1, value, 1, 100);
}

esp_err_t board_pcf_write(uint8_t value) {
    if (s_pcf == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    s_pcf_outputs = value;
    return i2c_master_transmit(s_pcf, &value, 1, 100);
}

esp_err_t board_pcf_read(uint8_t *value) {
    if (s_pcf == NULL || value == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    return i2c_master_receive(s_pcf, value, 1, 100);
}

esp_err_t board_pcf_set_outputs(bool motor_enabled, bool valve_energized) {
    uint8_t outputs = 0xFF;
    if (motor_enabled) {
        outputs &= (uint8_t)~(1U << 0);
    }
    if (valve_energized) {
        outputs &= (uint8_t)~(1U << 2);
    }
    if (outputs == s_pcf_outputs) {
        return ESP_OK;
    }
    return board_pcf_write(outputs);
}

esp_err_t board_pca_set_pwm(uint8_t channel, uint16_t value) {
    if (s_pca == NULL || channel > 15) {
        return ESP_ERR_INVALID_ARG;
    }
    if (value > 4095) {
        value = 4095;
    }

    uint8_t buffer[5];
    buffer[0] = (uint8_t)(0x06 + 4U * channel);
    buffer[1] = 0;
    buffer[2] = 0;
    buffer[3] = (uint8_t)(value & 0xFF);
    buffer[4] = (uint8_t)(value >> 8);
    return i2c_master_transmit(s_pca, buffer, sizeof(buffer), 100);
}

esp_err_t board_init(void) {
    i2c_master_bus_config_t bus_config = {0};
    bus_config.i2c_port = I2C_NUM_0;
    bus_config.sda_io_num = BOARD_I2C_SDA_GPIO;
    bus_config.scl_io_num = BOARD_I2C_SCL_GPIO;
    bus_config.clk_source = I2C_CLK_SRC_DEFAULT;
    bus_config.glitch_ignore_cnt = 7;
    bus_config.flags.enable_internal_pullup = true;

    ESP_RETURN_ON_ERROR(i2c_new_master_bus(&bus_config, &s_bus), TAG,
                        "No se pudo crear el bus I2C");

    i2c_device_config_t device_config = {0};
    device_config.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    device_config.scl_speed_hz = 100000;

    device_config.device_address = BOARD_PCF8574_ADDR;
    ESP_RETURN_ON_ERROR(
        i2c_master_bus_add_device(s_bus, &device_config, &s_pcf), TAG,
        "No se pudo agregar el PCF8574 0x%02x", BOARD_PCF8574_ADDR);

    device_config.device_address = BOARD_PCA9685_ADDR;
    ESP_RETURN_ON_ERROR(
        i2c_master_bus_add_device(s_bus, &device_config, &s_pca), TAG,
        "No se pudo agregar el PCA9685 0x%02x", BOARD_PCA9685_ADDR);

    ESP_RETURN_ON_ERROR(board_pcf_write(0xFF), TAG,
                        "No se pudo inicializar el PCF8574");

    ESP_RETURN_ON_ERROR(pca_write_register(0x01, 0x04), TAG,
                        "PCA9685 MODE2");
    ESP_RETURN_ON_ERROR(pca_write_register(0x00, 0x10), TAG,
                        "PCA9685 sleep");
    ESP_RETURN_ON_ERROR(pca_write_register(0xFE, 6), TAG,
                        "PCA9685 prescale");
    ESP_RETURN_ON_ERROR(pca_write_register(0x00, 0x20), TAG,
                        "PCA9685 auto-increment");
    vTaskDelay(pdMS_TO_TICKS(5));
    ESP_RETURN_ON_ERROR(pca_write_register(0x00, 0xA0), TAG,
                        "PCA9685 restart");

    for (uint8_t channel = 0; channel < 16; ++channel) {
        ESP_RETURN_ON_ERROR(board_pca_set_pwm(channel, 0), TAG,
                            "PCA9685 canal %u", channel);
    }

    uint8_t mode1 = 0;
    uint8_t prescale = 0;
    board_pca_read_register(0x00, &mode1);
    board_pca_read_register(0xFE, &prescale);

    ESP_LOGI(TAG, "I2C listo: SDA=%d SCL=%d, PCF8574=0x%02x, PCA9685=0x%02x",
             BOARD_I2C_SDA_GPIO, BOARD_I2C_SCL_GPIO, BOARD_PCF8574_ADDR,
             BOARD_PCA9685_ADDR);
    ESP_LOGI(TAG, "PCA9685 MODE1=0x%02x PRESCALE=%u (objetivo 1000 Hz)", mode1,
             prescale);
    return ESP_OK;
}
