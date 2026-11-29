#include "network.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/timers.h"
#include "log_store.hpp"
#include "nvs.h"
#include "time_sync.hpp"

static const char *TAG = "net";

static const char *AP_SSID = "Bobinadora-0001";
static const char *AP_PASSWORD = "20120415H";
static const int AP_CHANNEL = 1;
static const int AP_MAX_CONNECTION = 4;

static net_mode_t s_mode = NET_MODE_OFF;
static bool s_connected = false;
static bool s_ap_on = false;
static bool s_wifi_started = false;
static char s_ip[16] = "--";
static char s_ssid[33] = "";
static esp_netif_t *s_sta_netif = nullptr;
static esp_netif_t *s_ap_netif = nullptr;
static TimerHandle_t s_timeout_timer = nullptr;
static TimerHandle_t s_retry_timer = nullptr;

static void start_ap(void);
static void load_credentials(char *ssid, size_t ssid_length, char *password,
                             size_t password_length);

/* ------------------------------------------------------------------ */
/* NVS                                                                 */
/* ------------------------------------------------------------------ */
bool net_has_credentials(void) {
    char ssid[33] = {};
    char password[65] = {};
    load_credentials(ssid, sizeof(ssid), password, sizeof(password));
    return ssid[0] != '\0';
}

static void load_credentials(char *ssid,
                             size_t ssid_length,
                             char *password,
                             size_t password_length) {
    ssid[0] = '\0';
    password[0] = '\0';

    nvs_handle_t handle;
    if (nvs_open("wifi", NVS_READONLY, &handle) != ESP_OK) {
        return;
    }
    size_t length = ssid_length;
    nvs_get_str(handle, "ssid", ssid, &length);
    length = password_length;
    nvs_get_str(handle, "pass", password, &length);
    nvs_close(handle);
}

bool net_save_credentials(const char *ssid, const char *password) {
    if (ssid == nullptr || ssid[0] == '\0') {
        return false;
    }

    nvs_handle_t handle;
    if (nvs_open("wifi", NVS_READWRITE, &handle) != ESP_OK) {
        return false;
    }
    nvs_set_str(handle, "ssid", ssid);
    nvs_set_str(handle, "pass", password != nullptr ? password : "");
    const esp_err_t error = nvs_commit(handle);
    nvs_close(handle);
    return error == ESP_OK;
}

void net_clear_credentials(void) {
    nvs_handle_t handle;
    if (nvs_open("wifi", NVS_READWRITE, &handle) != ESP_OK) {
        return;
    }
    nvs_erase_key(handle, "ssid");
    nvs_erase_key(handle, "pass");
    nvs_commit(handle);
    nvs_close(handle);
}

/* ------------------------------------------------------------------ */
/* Estado                                                              */
/* ------------------------------------------------------------------ */
bool net_is_connected(void) { return s_connected; }

bool net_is_ap(void) { return s_ap_on; }

net_mode_t net_get_mode(void) { return s_mode; }

void net_get_ip(char *buffer, size_t length) {
    if (buffer == nullptr || length == 0) {
        return;
    }
    snprintf(buffer, length, "%s", s_ip);
}

void net_get_ssid(char *buffer, size_t length) {
    if (buffer == nullptr || length == 0) {
        return;
    }
    snprintf(buffer, length, "%s", s_ssid);
}

static void update_ip(void) {
    if (s_connected && s_sta_netif != nullptr) {
        esp_netif_ip_info_t info = {};
        if (esp_netif_get_ip_info(s_sta_netif, &info) == ESP_OK &&
            info.ip.addr != 0) {
            snprintf(s_ip, sizeof(s_ip), IPSTR, IP2STR(&info.ip));
            return;
        }
    }
    if (s_ap_on) {
        snprintf(s_ip, sizeof(s_ip), "192.168.4.1");
        return;
    }
    snprintf(s_ip, sizeof(s_ip), "--");
}

/* ------------------------------------------------------------------ */
/* AP / STA                                                            */
/* ------------------------------------------------------------------ */
static void stop_ap(void) {
    if (!s_ap_on) {
        return;
    }
    s_ap_on = false;
    esp_wifi_set_mode(WIFI_MODE_STA);
    ESP_LOGI(TAG, "AP apagado");
    log_event("AP_OFF");
}

static void retry_timer_cb(TimerHandle_t timer) {
    (void)timer;
    if (!s_connected) {
        ESP_LOGI(TAG, "Reintentando STA...");
        esp_wifi_connect();
    }
}

static void timeout_timer_cb(TimerHandle_t timer) {
    (void)timer;
    if (!s_connected) {
        ESP_LOGW(TAG, "STA sin conectar: se abre el AP");
        start_ap();
    }
}

static void start_ap(void) {
    if (s_ap_on) {
        return;
    }

    wifi_config_t config = {};
    snprintf((char *)config.ap.ssid, sizeof(config.ap.ssid), "%s", AP_SSID);
    snprintf((char *)config.ap.password, sizeof(config.ap.password), "%s",
             AP_PASSWORD);
    config.ap.ssid_len = strlen(AP_SSID);
    config.ap.channel = AP_CHANNEL;
    config.ap.max_connection = AP_MAX_CONNECTION;
    config.ap.authmode = WIFI_AUTH_WPA2_PSK;

    esp_wifi_set_mode(WIFI_MODE_APSTA);
    esp_wifi_set_config(WIFI_IF_AP, &config);
    if (!s_wifi_started) {
        esp_wifi_start();
        s_wifi_started = true;
    }

    s_ap_on = true;
    s_mode = NET_MODE_AP;
    snprintf(s_ssid, sizeof(s_ssid), "%s", AP_SSID);
    update_ip();
    ESP_LOGI(TAG, "AP \x27%s\x27 en %s", AP_SSID, s_ip);
    log_event("AP_ON %s", AP_SSID);
}

static void start_sta(void) {
    char ssid[33] = {};
    char password[65] = {};
    load_credentials(ssid, sizeof(ssid), password, sizeof(password));

    if (ssid[0] == '\0') {
        start_ap();
        return;
    }

    wifi_config_t config = {};
    snprintf((char *)config.sta.ssid, sizeof(config.sta.ssid), "%s", ssid);
    snprintf((char *)config.sta.password, sizeof(config.sta.password), "%s",
             password);
    config.sta.threshold.authmode = WIFI_AUTH_OPEN;

    esp_wifi_set_mode(s_ap_on ? WIFI_MODE_APSTA : WIFI_MODE_STA);
    esp_wifi_set_config(WIFI_IF_STA, &config);

    s_mode = NET_MODE_STA_CONNECTING;
    snprintf(s_ssid, sizeof(s_ssid), "%s", ssid);

    if (!s_wifi_started) {
        esp_wifi_start();
        s_wifi_started = true;
    } else {
        esp_wifi_connect();
    }

    if (s_timeout_timer != nullptr) {
        xTimerStop(s_timeout_timer, 0);
        xTimerStart(s_timeout_timer, 0);
    }
    ESP_LOGI(TAG, "Conectando a '%s'...", ssid);
}

void net_reconnect_sta(void) {
    s_connected = false;
    start_sta();
}

/* ------------------------------------------------------------------ */
/* Eventos                                                             */
/* ------------------------------------------------------------------ */
static void wifi_event_handler(void *argument,
                               esp_event_base_t base,
                               int32_t id,
                               void *data) {
    (void)argument;
    (void)data;

    if (base == WIFI_EVENT) {
        switch (id) {
            case WIFI_EVENT_STA_START:
                esp_wifi_connect();
                break;

            case WIFI_EVENT_STA_CONNECTED:
                s_connected = true;
                s_mode = NET_MODE_STA_CONNECTED;
                if (s_timeout_timer != nullptr) {
                    xTimerStop(s_timeout_timer, 0);
                }
                ESP_LOGI(TAG, "STA conectado");
                break;

            case WIFI_EVENT_STA_DISCONNECTED:
                s_connected = false;
                update_ip();
                if (!s_ap_on) {
                    start_ap();
                }
                s_mode = NET_MODE_STA_CONNECTING;
                if (s_retry_timer != nullptr) {
                    xTimerStart(s_retry_timer, 0);
                }
                time_sync_save();
                log_event("NET_LOST");
                ESP_LOGW(TAG, "STA desconectado");
                break;

            case WIFI_EVENT_AP_START:
                ESP_LOGI(TAG, "AP iniciado");
                break;

            default:
                break;
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        s_connected = true;
        s_mode = NET_MODE_STA_CONNECTED;
        update_ip();
        if (s_ap_on) {
            stop_ap();
        }
        ESP_LOGI(TAG, "IP %s en \x27%s\x27", s_ip, s_ssid);
        log_event("NET_CONNECTED %s %s", s_ssid, s_ip);
        time_sync_start_sntp();
    }
}

/* ------------------------------------------------------------------ */
/* Init                                                                */
/* ------------------------------------------------------------------ */
void network_init(void) {
    esp_netif_init();
    esp_event_loop_create_default();
    s_sta_netif = esp_netif_create_default_wifi_sta();
    s_ap_netif = esp_netif_create_default_wifi_ap();

    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    esp_wifi_init(&init);

    esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID,
                               &wifi_event_handler, nullptr);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                               &wifi_event_handler, nullptr);

    s_timeout_timer = xTimerCreate("wifi_timeout", pdMS_TO_TICKS(15000),
                                   pdFALSE, nullptr, timeout_timer_cb);
    s_retry_timer = xTimerCreate("wifi_retry", pdMS_TO_TICKS(5000), pdFALSE,
                                 nullptr, retry_timer_cb);

    if (net_has_credentials()) {
        start_sta();
    } else {
        start_ap();
    }
}

/* ------------------------------------------------------------------ */
/* Scan                                                                */
/* ------------------------------------------------------------------ */
int net_scan(net_scan_result_t *results, int max_results) {
    if (results == nullptr || max_results <= 0) {
        return 0;
    }

    wifi_scan_config_t config = {};
    if (esp_wifi_scan_start(&config, true) != ESP_OK) {
        return 0;
    }

    uint16_t count = 0;
    esp_wifi_scan_get_ap_num(&count);
    if (count > (uint16_t)max_results) {
        count = (uint16_t)max_results;
    }
    if (count == 0) {
        return 0;
    }

    wifi_ap_record_t *records =
        (wifi_ap_record_t *)calloc(count, sizeof(wifi_ap_record_t));
    if (records == nullptr) {
        return 0;
    }
    esp_wifi_scan_get_ap_records(&count, records);

    for (uint16_t index = 0; index < count; ++index) {
        snprintf(results[index].ssid, sizeof(results[index].ssid), "%s",
                 (const char *)records[index].ssid);
        results[index].rssi = records[index].rssi;
        results[index].secure = records[index].authmode != WIFI_AUTH_OPEN;
    }
    free(records);
    return count;
}
