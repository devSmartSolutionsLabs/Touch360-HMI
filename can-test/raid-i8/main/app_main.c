#include <stdint.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_log.h"
#include "esp_timer.h"

#include "can_link.h"

/* ------------------------------------------------------------------ */
/* RAIDI-8 - Fase 1: enlace TWAI crudo a 250 kbps                     */
/* Transceptor: TJA1050 a 3.3 V                                       */
/* ------------------------------------------------------------------ */
#define TWAI_TX_GPIO GPIO_NUM_18
#define TWAI_RX_GPIO GPIO_NUM_17
#define CAN_BITRATE 250000U

#define CAN_ID_RAIDI 0x123
#define CAN_ID_ENV 0x124
#define SEND_PERIOD_MS 500
#define STATUS_PERIOD_MS 5000

static const char *TAG = "raid-i8";

static void log_frame(const char *tag, const can_frame_t *frame)
{
    ESP_LOGI(TAG,
             "%s id=0x%03X dlc=%u data=%02X %02X %02X %02X %02X %02X %02X %02X",
             tag, (unsigned)frame->id, (unsigned)frame->dlc, frame->data[0],
             frame->data[1], frame->data[2], frame->data[3], frame->data[4],
             frame->data[5], frame->data[6], frame->data[7]);
}

void app_main(void)
{
    ESP_LOGI(TAG, "RAIDI-8 TWAI test TX=%d RX=%d %u bps",
             (int)TWAI_TX_GPIO, (int)TWAI_RX_GPIO, (unsigned)CAN_BITRATE);

    can_link_t *link = can_link_create(TWAI_TX_GPIO, TWAI_RX_GPIO, CAN_BITRATE);
    if(link == NULL) {
        ESP_LOGE(TAG, "No se pudo crear el nodo TWAI");
        return;
    }
    ESP_ERROR_CHECK(can_link_start(link));

    uint8_t seq = 0;
    uint32_t rx_env = 0;
    uint32_t rx_other = 0;
    uint32_t last_status_ms = 0;

    while(true) {
        uint8_t data[CAN_LINK_MAX_DLC] = {0};
        const uint32_t ms = (uint32_t)(esp_timer_get_time() / 1000);
        data[0] = seq++;
        data[1] = (uint8_t)(ms);
        data[2] = (uint8_t)(ms >> 8);
        data[3] = (uint8_t)(ms >> 16);
        data[4] = (uint8_t)(ms >> 24);
        data[5] = 0xA5;
        data[6] = 'R';
        data[7] = 'D';

        esp_err_t err =
            can_link_send(link, CAN_ID_RAIDI, data, CAN_LINK_MAX_DLC, 100);
        if(err == ESP_OK) {
            ESP_LOGI(TAG, "TX 0x%03X seq=%u", CAN_ID_RAIDI, data[0]);
        } else {
            ESP_LOGW(TAG, "TX 0x%03X error: %s", CAN_ID_RAIDI,
                     esp_err_to_name(err));
        }

        const TickType_t until =
            xTaskGetTickCount() + pdMS_TO_TICKS(SEND_PERIOD_MS);
        while(xTaskGetTickCount() < until) {
            can_frame_t rx;
            if(can_link_receive(link, &rx, pdMS_TO_TICKS(50))) {
                if(rx.id == CAN_ID_ENV) {
                    ++rx_env;
                    log_frame("RX", &rx);
                } else {
                    ++rx_other;
                    log_frame("RX-otro", &rx);
                }
            }
        }

        const uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000);
        if(now_ms - last_status_ms >= STATUS_PERIOD_MS) {
            last_status_ms = now_ms;
            can_link_stats_t st;
            can_link_get_stats(link, &st);
            ESP_LOGI(TAG,
                     "estado=%s tx=%u rx=%u (env=%u otros=%u) err=%u TEC=%u "
                     "REC=%u",
                     can_link_state_name(st.state), (unsigned)st.tx_frames,
                     (unsigned)st.rx_frames, (unsigned)rx_env,
                     (unsigned)rx_other, (unsigned)st.err_events,
                     (unsigned)st.tx_error_count, (unsigned)st.rx_error_count);
            if(st.bus_off) {
                ESP_LOGW(TAG, "bus-off detectado, recuperando");
                can_link_recover(link);
            }
        }
    }
}
