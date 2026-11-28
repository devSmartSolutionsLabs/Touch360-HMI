#include <cinttypes>
#include <cstdio>
#include <cstring>

#include "driver/gpio.h"
#include "esp_chip_info.h"
#include "esp_flash.h"
#include "esp_idf_version.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "control.h"
#include "display.h"
#include "motor.h"
#include "network.h"
#include "nvs_flash.h"
#include "stone_hmi.h"
#include "watcher.h"

#ifndef CONFIG_TOUCH360_HMI_UART_TX
#define CONFIG_TOUCH360_HMI_UART_TX 14
#endif
#ifndef CONFIG_TOUCH360_HMI_UART_RX
#define CONFIG_TOUCH360_HMI_UART_RX 5
#endif

static const char *TAG = "touch360";
static constexpr int HMI_UART_TX = CONFIG_TOUCH360_HMI_UART_TX;
static constexpr int HMI_UART_RX = CONFIG_TOUCH360_HMI_UART_RX;

struct TestState {
    int frames;
    uint16_t cmd;
    uint16_t len;
    char data[STONE_HMI_MAX_PAYLOAD + 1];
};

static size_t build_frame(uint8_t *out, uint16_t cmd, const char *payload) {
    const size_t len = strlen(payload);
    out[0] = 'S';
    out[1] = 'T';
    out[2] = '<';
    out[3] = (uint8_t)(cmd >> 8);
    out[4] = (uint8_t)(cmd & 0xFF);
    out[5] = (uint8_t)(len >> 8);
    out[6] = (uint8_t)(len & 0xFF);
    memcpy(out + 7, payload, len);
    out[7 + len] = '>';
    out[8 + len] = 'E';
    out[9 + len] = 'T';

    const uint16_t crc = stone_hmi_crc16(out, len + 10);
    out[10 + len] = (uint8_t)(crc >> 8);
    out[11 + len] = (uint8_t)(crc & 0xFF);
    return len + 12;
}

struct UartProbe {
    int tx;
    int rx;
};

static void probe_hmi_pins(void) {
    stone_hmi_reset_rx_count();
    vTaskDelay(pdMS_TO_TICKS(1500));
    if (stone_hmi_rx_count() > 0) {
        ESP_LOGI(TAG, "HMI detectada en TX=%d RX=%d", HMI_UART_TX, HMI_UART_RX);
        return;
    }

    static const UartProbe probes[] = {
        {13, 5},
        {5, 13},
        {14, 13},
        {13, 14},
    };

    for (size_t index = 0; index < sizeof(probes) / sizeof(probes[0]); ++index) {
        stone_hmi_set_pins(probes[index].tx, probes[index].rx);
        stone_hmi_reset_rx_count();
        stone_hmi_sys_hello();
        vTaskDelay(pdMS_TO_TICKS(1500));
        if (stone_hmi_rx_count() > 0) {
            ESP_LOGI(TAG, "HMI detectada en TX=%d RX=%d", probes[index].tx,
                     probes[index].rx);
            return;
        }
    }

    stone_hmi_set_pins(HMI_UART_TX, HMI_UART_RX);
    ESP_LOGW(TAG,
             "HMI sin respuesta en 5/14, 13/5, 5/13, 14/13 y 13/14. "
             "Revisar TX/RX/GND, alimentación y baudaje.");
}

static void test_frame_cb(const stone_hmi_frame_t *frame, void *user) {
    auto *state = static_cast<TestState *>(user);
    state->frames++;
    state->cmd = frame->cmd;
    state->len = frame->len;
    memcpy(state->data, frame->data, frame->len);
    state->data[frame->len] = '\0';
}

static bool stone_parser_self_test(void) {
    bool ok = true;
    uint8_t frame[512];
    stone_hmi_parser_t parser;
    TestState state = {};

    stone_hmi_parser_init(&parser, test_frame_cb, &state);
    size_t length = build_frame(frame, 0x0001, "hello");
    stone_hmi_parser_feed(&parser, frame, 5);
    if (state.frames != 0) {
        ok = false;
    }
    stone_hmi_parser_feed(&parser, frame + 5, length - 5);
    if (state.frames != 1 || state.cmd != 0x0001 ||
        strcmp(state.data, "hello") != 0) {
        ok = false;
    }

    state = {};
    stone_hmi_parser_init(&parser, test_frame_cb, &state);
    uint8_t two[512];
    const size_t first = build_frame(two, 0x0002, "a");
    const size_t second = build_frame(two + first, 0x0003, "b");
    stone_hmi_parser_feed(&parser, two, first + second);
    if (state.frames != 2 || state.cmd != 0x0003) {
        ok = false;
    }

    state = {};
    stone_hmi_parser_init(&parser, test_frame_cb, &state);
    length = build_frame(frame, 0x0004, "crc");
    frame[length - 1] ^= 0xFF;
    stone_hmi_parser_feed(&parser, frame, length);
    if (state.frames != 0) {
        ok = false;
    }
    length = build_frame(frame, 0x0005, "ok");
    stone_hmi_parser_feed(&parser, frame, length);
    if (state.frames != 1 || state.cmd != 0x0005) {
        ok = false;
    }

    state = {};
    stone_hmi_parser_init(&parser, test_frame_cb, &state);
    const uint8_t oversized[7] = {'S', 'T', '<', 0x00, 0x06, 0x01, 0x01};
    stone_hmi_parser_feed(&parser, oversized, sizeof(oversized));
    length = build_frame(frame, 0x0006, "after");
    stone_hmi_parser_feed(&parser, frame, length);
    if (state.frames != 1 || state.cmd != 0x0006) {
        ok = false;
    }

    state = {};
    stone_hmi_parser_init(&parser, test_frame_cb, &state);
    uint8_t garbage[512] = {'x', 'y', 'z'};
    length = build_frame(garbage + 3, 0x0007, "noise");
    stone_hmi_parser_feed(&parser, garbage, length + 3);
    if (state.frames != 1 || state.cmd != 0x0007) {
        ok = false;
    }

    ESP_LOGI(TAG, "parser self-test: %s", ok ? "PASS" : "FAIL");
    return ok;
}



extern "C" void app_main(void) {
    esp_chip_info_t chip_info;
    esp_chip_info(&chip_info);

    uint8_t mac[6] = {};
    esp_read_mac(mac, ESP_MAC_WIFI_STA);

    uint32_t flash_size = 0;
    esp_flash_get_size(NULL, &flash_size);

    ESP_LOGI(TAG, "ESP-IDF %s", esp_get_idf_version());
    ESP_LOGI(TAG, "chip model=%d cores=%d revision=%d",
             static_cast<int>(chip_info.model),
             static_cast<int>(chip_info.cores),
             static_cast<int>(chip_info.revision));
    ESP_LOGI(TAG, "MAC %02x:%02x:%02x:%02x:%02x:%02x",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    ESP_LOGI(TAG, "flash %" PRIu32 " bytes (%" PRIu32 " MB)",
             flash_size, flash_size / (1024U * 1024U));

    gpio_config_t io = {};
    io.pin_bit_mask = (1ULL << 25) | (1ULL << 26) | (1ULL << 27);
    io.mode = GPIO_MODE_OUTPUT;
    io.pull_up_en = GPIO_PULLUP_DISABLE;
    io.pull_down_en = GPIO_PULLDOWN_DISABLE;
    io.intr_type = GPIO_INTR_DISABLE;
    ESP_ERROR_CHECK(gpio_config(&io));

    gpio_set_level(GPIO_NUM_25, 0);
    gpio_set_level(GPIO_NUM_26, 0);
    gpio_set_level(GPIO_NUM_27, 0);

    stone_parser_self_test();

    esp_err_t nvs_error = nvs_flash_init();
    if (nvs_error == ESP_ERR_NVS_NO_FREE_PAGES ||
        nvs_error == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        nvs_error = nvs_flash_init();
    }
    ESP_ERROR_CHECK(nvs_error);

    ESP_ERROR_CHECK(control_init());

    ESP_ERROR_CHECK(stone_hmi_init(UART_NUM_2, HMI_UART_TX, HMI_UART_RX,
                                   115200, display_handle_frame, NULL));
    ESP_LOGI(TAG, "STONE V2.1 en UART2 (TX=%d, RX=%d)", HMI_UART_TX,
             HMI_UART_RX);
    probe_hmi_pins();

    const esp_err_t motor_error = motor_init();
    if (motor_error != ESP_OK) {
        ESP_LOGE(TAG, "motor_init: %s", esp_err_to_name(motor_error));
    } else {
        motor_set_max_velocity(control_get_max_velocity());
        motor_set_max_spins(control_get_roll_spins(0));
        ESP_LOGI(TAG, "Fase 2/3: motor, NVS y control listos");
    }

    ESP_ERROR_CHECK(display_init());
    ESP_ERROR_CHECK(watcher_init());

    const esp_err_t network_error = network_init();
    if (network_error != ESP_OK) {
        ESP_LOGW(TAG, "network_init: %s", esp_err_to_name(network_error));
    }

    stone_hmi_sys_hello();

    while (true) {
        ESP_LOGI(TAG,
                 "status=%d velocity=%d spins=%" PRIu32 "/%" PRIu32
                 " paperUp=%d paperDown=%d view=%d wifi=%d",
                 (int)motor_get_status(), motor_get_velocity(),
                 motor_get_spins(), motor_get_max_spins(),
                 (int)motor_get_paper_up(), (int)motor_get_paper_down(),
                 (int)control_get_view(), network_is_connected() ? 1 : 0);
        vTaskDelay(pdMS_TO_TICKS(5000));
    }
}
