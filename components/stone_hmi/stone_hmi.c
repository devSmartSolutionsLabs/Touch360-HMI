#include "stone_hmi.h"

#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "stone_hmi";

static uart_port_t s_port = UART_NUM_2;
static stone_hmi_parser_t s_parser;
static bool s_initialized = false;

static void stone_hmi_rx_task(void *arg) {
    (void)arg;
    uint8_t buffer[256];

    while (true) {
        const int read = uart_read_bytes(s_port, buffer, sizeof(buffer),
                                         portMAX_DELAY);
        if (read > 0) {
            stone_hmi_parser_feed(&s_parser, buffer, (size_t)read);
        }
    }
}

esp_err_t stone_hmi_init(uart_port_t port,
                         int tx_pin,
                         int rx_pin,
                         int baud,
                         stone_hmi_frame_cb_t callback,
                         void *user) {
    const uart_config_t config = {
        .baud_rate = baud,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };

    esp_err_t error = uart_driver_install(port, 4096, 4096, 0, NULL, 0);
    if (error != ESP_OK) {
        ESP_LOGE(TAG, "uart_driver_install: %s", esp_err_to_name(error));
        return error;
    }

    error = uart_param_config(port, &config);
    if (error != ESP_OK) {
        ESP_LOGE(TAG, "uart_param_config: %s", esp_err_to_name(error));
        return error;
    }

    error = uart_set_pin(port, tx_pin, rx_pin, UART_PIN_NO_CHANGE,
                         UART_PIN_NO_CHANGE);
    if (error != ESP_OK) {
        ESP_LOGE(TAG, "uart_set_pin: %s", esp_err_to_name(error));
        return error;
    }

    s_port = port;
    stone_hmi_parser_init(&s_parser, callback, user);

    if (xTaskCreate(stone_hmi_rx_task, "stone_rx", 4096, NULL, 10, NULL) !=
        pdPASS) {
        ESP_LOGE(TAG, "No se pudo crear la tarea de recepción");
        return ESP_ERR_NO_MEM;
    }

    s_initialized = true;
    ESP_LOGI(TAG, "UART%d lista: TX=%d RX=%d baud=%d", (int)port, tx_pin,
             rx_pin, baud);
    return ESP_OK;
}

esp_err_t stone_hmi_send_json(const char *json) {
    if (!s_initialized || json == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    const size_t json_len = strlen(json);
    const size_t total = json_len + 6;
    if (total > STONE_HMI_MAX_TX) {
        ESP_LOGE(TAG, "JSON demasiado largo: %u", (unsigned)json_len);
        return ESP_ERR_INVALID_SIZE;
    }

    uint8_t *tx = (uint8_t *)malloc(total);
    if (tx == NULL) {
        return ESP_ERR_NO_MEM;
    }

    tx[0] = 'S';
    tx[1] = 'T';
    tx[2] = '<';
    memcpy(tx + 3, json, json_len);
    tx[json_len + 3] = '>';
    tx[json_len + 4] = 'E';
    tx[json_len + 5] = 'T';

    ESP_LOGD(TAG, "TX %s", json);
    const int written = uart_write_bytes(s_port, tx, total);
    free(tx);

    return (written == (int)total) ? ESP_OK : ESP_FAIL;
}
