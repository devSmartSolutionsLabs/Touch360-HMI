#ifndef STONE_HMI_H
#define STONE_HMI_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "driver/uart.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define STONE_HMI_MAX_PAYLOAD 256
#define STONE_HMI_RX_BUFFER 1024
#define STONE_HMI_MAX_TX 1024

typedef struct {
    uint16_t cmd;
    uint16_t len;
    uint8_t data[STONE_HMI_MAX_PAYLOAD + 1];
} stone_hmi_frame_t;

typedef void (*stone_hmi_frame_cb_t)(const stone_hmi_frame_t *frame, void *user);

typedef struct {
    uint8_t buffer[STONE_HMI_RX_BUFFER];
    size_t length;
    stone_hmi_frame_cb_t callback;
    void *user;
} stone_hmi_parser_t;

uint16_t stone_hmi_crc16(const uint8_t *data, size_t length);

void stone_hmi_parser_init(stone_hmi_parser_t *parser,
                           stone_hmi_frame_cb_t callback,
                           void *user);

void stone_hmi_parser_feed(stone_hmi_parser_t *parser,
                           const uint8_t *data,
                           size_t length);

/**
 * Configura UART2 y arranca la tarea de recepción.
 *
 * @param port    Puerto UART (normalmente UART_NUM_2).
 * @param tx_pin  Pin TX hacia la HMI.
 * @param rx_pin  Pin RX desde la HMI.
 * @param baud    Baudaje (115200 para STONE).
 */
esp_err_t stone_hmi_init(uart_port_t port,
                         int tx_pin,
                         int rx_pin,
                         int baud,
                         stone_hmi_frame_cb_t callback,
                         void *user);

esp_err_t stone_hmi_set_pins(int tx_pin, int rx_pin);

uint32_t stone_hmi_rx_count(void);

void stone_hmi_reset_rx_count(void);

/**
 * Envía un comando JSON con el formato legado MCU->HMI: ST<json>ET.
 */
esp_err_t stone_hmi_send_json(const char *json);

esp_err_t stone_hmi_sys_hello(void);

esp_err_t stone_hmi_set_text(const char *widget_type,
                             const char *widget,
                             const char *text);

esp_err_t stone_hmi_open_win(const char *window);

esp_err_t stone_hmi_build_set_text(char *out,
                                   size_t out_size,
                                   const char *widget_type,
                                   const char *widget,
                                   const char *text);

esp_err_t stone_hmi_build_set_text_array(char *out,
                                         size_t out_size,
                                         const char *widget_type,
                                         const char *widget,
                                         const char *const *texts,
                                         size_t count);

esp_err_t stone_hmi_build_set_value_int(char *out,
                                        size_t out_size,
                                        const char *widget_type,
                                        const char *widget,
                                        int value);

esp_err_t stone_hmi_build_set_value_int_array(char *out,
                                              size_t out_size,
                                              const char *widget_type,
                                              const char *widget,
                                              const int *values,
                                              size_t count);

esp_err_t stone_hmi_build_set_visible(char *out,
                                      size_t out_size,
                                      const char *widget,
                                      bool visible);

esp_err_t stone_hmi_build_set_color(char *out,
                                    size_t out_size,
                                    const char *widget,
                                    const char *color_object,
                                    uint32_t color);

esp_err_t stone_hmi_build_open_win(char *out,
                                   size_t out_size,
                                   const char *window);

#ifdef __cplusplus
}
#endif

#endif
