#ifndef CAN_LINK_H
#define CAN_LINK_H

#include <stdbool.h>
#include <stdint.h>

#include "driver/gpio.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"

#define CAN_LINK_MAX_DLC 8
#define CAN_LINK_RX_QUEUE_LEN 32

/** Trama CAN clasica (2.0B) normalizada para la aplicacion. */
typedef struct {
    uint32_t id;
    uint8_t dlc;
    bool extended;
    bool rtr;
    uint8_t data[CAN_LINK_MAX_DLC];
    uint64_t timestamp_us;
} can_frame_t;

typedef struct {
    int state; /* twai_error_state_t */
    uint16_t tx_error_count;
    uint16_t rx_error_count;
    uint32_t tx_frames;
    uint32_t rx_frames;
    uint32_t err_events;
    bool bus_off;
} can_link_stats_t;

typedef struct can_link can_link_t;

/** Crea el nodo TWAI (controlador interno del ESP32-S3). */
can_link_t *can_link_create(gpio_num_t tx_gpio, gpio_num_t rx_gpio,
                            uint32_t bitrate);

/** Habilita el nodo en el bus. */
esp_err_t can_link_start(can_link_t *link);

/** Envia una trama. Bloquea hasta que la transmision termina o expira. */
esp_err_t can_link_send(can_link_t *link, uint32_t id, const uint8_t *data,
                        uint8_t dlc, int timeout_ms);

/** Espera una trama de la cola de recepcion. */
bool can_link_receive(can_link_t *link, can_frame_t *out,
                      TickType_t timeout_ticks);

/** Estado y contadores del nodo. */
void can_link_get_stats(can_link_t *link, can_link_stats_t *out);

/** Intenta recuperar el nodo tras un bus-off. */
esp_err_t can_link_recover(can_link_t *link);

/** Nombre legible de twai_error_state_t. */
const char *can_link_state_name(int state);

#endif /* CAN_LINK_H */
