#include "can_link.h"

#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "esp_twai.h"
#include "esp_twai_onchip.h"
#include "freertos/queue.h"

static const char *TAG = "can_link";

struct can_link {
    twai_node_handle_t node;
    QueueHandle_t rx_queue;
    twai_frame_t isr_frame;
    uint8_t isr_buf[TWAI_FRAME_MAX_LEN];
    uint8_t tx_buf[CAN_LINK_MAX_DLC];
    volatile uint32_t rx_frames;
    volatile uint32_t tx_frames;
    volatile uint32_t err_events;
    volatile bool bus_off;
};

/* ------------------------------------------------------------------ */
/* Callbacks (contexto ISR)                                            */
/* ------------------------------------------------------------------ */
static bool IRAM_ATTR can_link_on_rx(twai_node_handle_t node,
                                     const twai_rx_done_event_data_t *edata,
                                     void *user_ctx)
{
    (void)edata;
    struct can_link *link = (struct can_link *)user_ctx;
    BaseType_t woken = pdFALSE;

    if(twai_node_receive_from_isr(node, &link->isr_frame) != ESP_OK) {
        return false;
    }

    can_frame_t frame;
    frame.id = link->isr_frame.header.id;
    frame.dlc = (uint8_t)(link->isr_frame.header.dlc > CAN_LINK_MAX_DLC
                              ? CAN_LINK_MAX_DLC
                              : link->isr_frame.header.dlc);
    frame.extended = link->isr_frame.header.ide != 0;
    frame.rtr = link->isr_frame.header.rtr != 0;
    frame.timestamp_us = link->isr_frame.header.timestamp;
    for(uint8_t i = 0; i < CAN_LINK_MAX_DLC; ++i) {
        frame.data[i] = (i < frame.dlc) ? link->isr_frame.buffer[i] : 0;
    }

    link->rx_frames++;
    if(xQueueSendFromISR(link->rx_queue, &frame, &woken) != pdTRUE) {
        /* Cola llena: se descarta la trama. */
    }
    return woken == pdTRUE;
}

static bool IRAM_ATTR can_link_on_error(twai_node_handle_t node,
                                       const twai_error_event_data_t *edata,
                                       void *user_ctx)
{
    (void)node;
    (void)edata;
    struct can_link *link = (struct can_link *)user_ctx;
    link->err_events++;
    return false;
}

static bool IRAM_ATTR can_link_on_state(
    twai_node_handle_t node, const twai_state_change_event_data_t *edata,
    void *user_ctx)
{
    (void)node;
    struct can_link *link = (struct can_link *)user_ctx;
    link->bus_off = (edata->new_sta == TWAI_ERROR_BUS_OFF);
    return false;
}

/* ------------------------------------------------------------------ */
/* API publica                                                         */
/* ------------------------------------------------------------------ */
can_link_t *can_link_create(gpio_num_t tx_gpio, gpio_num_t rx_gpio,
                            uint32_t bitrate)
{
    struct can_link *link = calloc(1, sizeof(*link));
    if(link == NULL) {
        return NULL;
    }

    link->rx_queue = xQueueCreate(CAN_LINK_RX_QUEUE_LEN, sizeof(can_frame_t));
    if(link->rx_queue == NULL) {
        free(link);
        return NULL;
    }

    link->isr_frame.buffer = link->isr_buf;
    link->isr_frame.buffer_len = sizeof(link->isr_buf);

    twai_onchip_node_config_t config = {
        .io_cfg = {
            .tx = tx_gpio,
            .rx = rx_gpio,
            .quanta_clk_out = GPIO_NUM_NC,
            .bus_off_indicator = GPIO_NUM_NC,
        },
        .bit_timing = {
            .bitrate = bitrate,
        },
        .fail_retry_cnt = 3,
        .tx_queue_depth = 8,
        .timestamp_resolution_hz = 1000000,
    };

    esp_err_t err = twai_new_node_onchip(&config, &link->node);
    if(err != ESP_OK) {
        ESP_LOGE(TAG, "twai_new_node_onchip: %s", esp_err_to_name(err));
        vQueueDelete(link->rx_queue);
        free(link);
        return NULL;
    }

    twai_event_callbacks_t callbacks = {
        .on_rx_done = can_link_on_rx,
        .on_error = can_link_on_error,
        .on_state_change = can_link_on_state,
    };
    err = twai_node_register_event_callbacks(link->node, &callbacks, link);
    if(err != ESP_OK) {
        ESP_LOGE(TAG, "register_callbacks: %s", esp_err_to_name(err));
        twai_node_delete(link->node);
        vQueueDelete(link->rx_queue);
        free(link);
        return NULL;
    }

    ESP_LOGI(TAG, "nodo creado TX=%d RX=%d %u bps", (int)tx_gpio, (int)rx_gpio,
             (unsigned)bitrate);
    return link;
}

esp_err_t can_link_start(can_link_t *link)
{
    if(link == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    return twai_node_enable(link->node);
}

esp_err_t can_link_send(can_link_t *link, uint32_t id, const uint8_t *data,
                        uint8_t dlc, int timeout_ms)
{
    if(link == NULL || data == NULL || dlc > CAN_LINK_MAX_DLC) {
        return ESP_ERR_INVALID_ARG;
    }

    /* El driver puede conservar el puntero hasta completar el envio, por eso
       copiamos a un buffer propiedad del enlace y esperamos el fin. */
    memcpy(link->tx_buf, data, dlc);

    twai_frame_t frame = {0};
    frame.header.id = id;
    frame.header.ide = 0;
    frame.header.rtr = 0;
    frame.buffer = link->tx_buf;
    frame.buffer_len = dlc;

    esp_err_t err = twai_node_transmit(link->node, &frame, timeout_ms);
    if(err != ESP_OK) {
        return err;
    }
    err = twai_node_transmit_wait_all_done(link->node, timeout_ms);
    if(err == ESP_OK) {
        link->tx_frames++;
    }
    return err;
}

bool can_link_receive(can_link_t *link, can_frame_t *out,
                      TickType_t timeout_ticks)
{
    if(link == NULL || out == NULL) {
        return false;
    }
    return xQueueReceive(link->rx_queue, out, timeout_ticks) == pdTRUE;
}

void can_link_get_stats(can_link_t *link, can_link_stats_t *out)
{
    if(link == NULL || out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));

    twai_node_status_t status;
    if(twai_node_get_info(link->node, &status, NULL) == ESP_OK) {
        out->state = (int)status.state;
        out->tx_error_count = status.tx_error_count;
        out->rx_error_count = status.rx_error_count;
    }
    out->tx_frames = link->tx_frames;
    out->rx_frames = link->rx_frames;
    out->err_events = link->err_events;
    out->bus_off = link->bus_off;
}

esp_err_t can_link_recover(can_link_t *link)
{
    if(link == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    link->bus_off = false;
    return twai_node_recover(link->node);
}

const char *can_link_state_name(int state)
{
    switch(state) {
        case TWAI_ERROR_ACTIVE:
            return "active";
        case TWAI_ERROR_WARNING:
            return "warning";
        case TWAI_ERROR_PASSIVE:
            return "passive";
        case TWAI_ERROR_BUS_OFF:
            return "bus_off";
        default:
            return "desconocido";
    }
}
