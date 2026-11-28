#include "network.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_ota_ops.h"
#include "esp_sntp.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mbedtls/base64.h"

#define NETWORK_MAX_RETRIES 5
#define OTA_BUFFER_SIZE 1024

static const char *TAG = "network";
static volatile bool s_connected = false;
static int s_retry = 0;
static httpd_handle_t s_server = NULL;
static char s_auth_header[192];
static bool s_sntp_started = false;

static void start_sntp(void) {
    if (s_sntp_started) {
        return;
    }
    setenv("TZ", "<-05>5", 1);
    tzset();

    esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, "pool.ntp.org");
    esp_sntp_init();
    s_sntp_started = true;
    ESP_LOGI(TAG, "SNTP iniciado (UTC-5)");
}

static void wifi_event_handler(void *arg,
                               esp_event_base_t event_base,
                               int32_t event_id,
                               void *event_data) {
    (void)arg;
    (void)event_data;

    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (event_base == WIFI_EVENT &&
               event_id == WIFI_EVENT_STA_DISCONNECTED) {
        s_connected = false;
        if (s_retry < NETWORK_MAX_RETRIES) {
            ++s_retry;
            ESP_LOGW(TAG, "WiFi desconectado, reintento %d/%d", s_retry,
                     NETWORK_MAX_RETRIES);
            esp_wifi_connect();
        } else {
            ESP_LOGE(TAG, "WiFi sin conexión tras %d intentos",
                     NETWORK_MAX_RETRIES);
        }
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *event =
            (const ip_event_got_ip_t *)event_data;
        s_connected = true;
        s_retry = 0;
        ESP_LOGI(TAG, "WiFi conectado, IP " IPSTR, IP2STR(&event->ip_info.ip));
        ESP_LOGI(TAG, "OTA disponible en http://" IPSTR "/",
                 IP2STR(&event->ip_info.ip));
        start_sntp();
    }
}

static bool check_auth(httpd_req_t *request) {
    if (CONFIG_TOUCH360_OTA_PASSWORD[0] == '\0') {
        return true;
    }

    char header[sizeof(s_auth_header)];
    if (httpd_req_get_hdr_value_str(request, "Authorization", header,
                                    sizeof(header)) != ESP_OK) {
        return false;
    }
    return strcmp(header, s_auth_header) == 0;
}

static esp_err_t send_unauthorized(httpd_req_t *request) {
    httpd_resp_set_status(request, "401 Unauthorized");
    httpd_resp_set_hdr(request, "WWW-Authenticate",
                       "Basic realm=\"Touch360\"");
    return httpd_resp_send(request, "Authentication required",
                           HTTPD_RESP_USE_STRLEN);
}

static esp_err_t ota_get_handler(httpd_req_t *request) {
    if (!check_auth(request)) {
        return send_unauthorized(request);
    }

    static const char page[] =
        "<!doctype html><html><head><meta charset='utf-8'>"
        "<title>Touch360 OTA</title></head><body>"
        "<h1>Touch360 OTA</h1>"
        "<p>Selecciona el firmware .bin y pulsa actualizar.</p>"
        "<input type='file' id='fw'>"
        "<button onclick='upload()'>Actualizar</button>"
        "<pre id='log'></pre>"
        "<script>"
        "async function upload(){"
        "const f=document.getElementById('fw').files[0];"
        "if(!f){document.getElementById('log').textContent='Selecciona un archivo';return;}"
        "const log=document.getElementById('log');"
        "log.textContent='Subiendo '+f.name+'...';"
        "const r=await fetch('/ota',{method:'POST',body:f});"
        "log.textContent=await r.text();"
        "}"
        "</script></body></html>";

    httpd_resp_set_type(request, "text/html");
    return httpd_resp_send(request, page, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t ota_post_handler(httpd_req_t *request) {
    if (!check_auth(request)) {
        return send_unauthorized(request);
    }

    const esp_partition_t *update = esp_ota_get_next_update_partition(NULL);
    if (update == NULL) {
        return httpd_resp_send_err(request, HTTPD_500_INTERNAL_SERVER_ERROR,
                                   "No hay particion OTA");
    }
    if (request->content_len == 0 ||
        request->content_len > update->size) {
        return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST,
                                   "Tamano de firmware invalido");
    }

    esp_ota_handle_t handle = 0;
    bool begun = false;
    esp_err_t error = esp_ota_begin(update, OTA_SIZE_UNKNOWN, &handle);
    if (error == ESP_OK) {
        begun = true;
    }

    char buffer[OTA_BUFFER_SIZE];
    size_t remaining = request->content_len;

    while (error == ESP_OK && remaining > 0) {
        const size_t chunk =
            remaining > sizeof(buffer) ? sizeof(buffer) : remaining;
        const int received = httpd_req_recv(request, buffer, chunk);
        if (received == HTTPD_SOCK_ERR_TIMEOUT) {
            continue;
        }
        if (received <= 0) {
            error = ESP_FAIL;
            break;
        }
        error = esp_ota_write(handle, buffer, (size_t)received);
        if (error != ESP_OK) {
            break;
        }
        remaining -= (size_t)received;
    }

    if (error == ESP_OK) {
        error = esp_ota_end(handle);
        begun = false;
    }

    if (error != ESP_OK) {
        if (begun) {
            esp_ota_abort(handle);
        }
        ESP_LOGE(TAG, "OTA falló: %s", esp_err_to_name(error));
        return httpd_resp_send_err(request, HTTPD_500_INTERNAL_SERVER_ERROR,
                                   esp_err_to_name(error));
    }

    error = esp_ota_set_boot_partition(update);
    if (error != ESP_OK) {
        ESP_LOGE(TAG, "No se pudo fijar la partición de arranque: %s",
                 esp_err_to_name(error));
        return httpd_resp_send_err(request, HTTPD_500_INTERNAL_SERVER_ERROR,
                                   esp_err_to_name(error));
    }

    ESP_LOGI(TAG, "OTA completada, reiniciando...");
    httpd_resp_set_type(request, "text/plain");
    httpd_resp_sendstr(request, "OTA OK. Reiniciando...");
    vTaskDelay(pdMS_TO_TICKS(1000));
    esp_restart();
    return ESP_OK;
}

static void start_http_server(void) {
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port = 80;
    config.max_uri_handlers = 4;
    config.stack_size = 8192;
    config.lru_purge_enable = true;

    if (CONFIG_TOUCH360_OTA_PASSWORD[0] != '\0') {
        char credentials[128];
        snprintf(credentials, sizeof(credentials), "%s:%s",
                 CONFIG_TOUCH360_OTA_USERNAME,
                 CONFIG_TOUCH360_OTA_PASSWORD);
        unsigned char encoded[160];
        size_t encoded_length = 0;
        const int result = mbedtls_base64_encode(
            encoded, sizeof(encoded) - 1, &encoded_length,
            (const unsigned char *)credentials, strlen(credentials));
        if (result == 0) {
            encoded[encoded_length] = '\0';
            snprintf(s_auth_header, sizeof(s_auth_header), "Basic %s",
                     (char *)encoded);
        }
    } else {
        ESP_LOGW(TAG, "OTA sin autenticación: configure una contraseña");
    }

    if (httpd_start(&s_server, &config) != ESP_OK) {
        ESP_LOGE(TAG, "No se pudo iniciar el servidor HTTP");
        return;
    }

    static const httpd_uri_t root_uri = {
        .uri = "/",
        .method = HTTP_GET,
        .handler = ota_get_handler,
        .user_ctx = NULL,
    };
    static const httpd_uri_t ota_uri = {
        .uri = "/ota",
        .method = HTTP_POST,
        .handler = ota_post_handler,
        .user_ctx = NULL,
    };

    httpd_register_uri_handler(s_server, &root_uri);
    httpd_register_uri_handler(s_server, &ota_uri);
    ESP_LOGI(TAG, "Servidor OTA iniciado en el puerto 80");
}

esp_err_t network_init(void) {
    if (CONFIG_TOUCH360_WIFI_SSID[0] == '\0') {
        ESP_LOGW(TAG,
                 "WiFi no configurado. Use menuconfig -> Touch360 HMI -> "
                 "WiFi SSID");
        return ESP_ERR_INVALID_STATE;
    }

    esp_err_t error = esp_netif_init();
    if (error != ESP_OK && error != ESP_ERR_INVALID_STATE) {
        return error;
    }

    error = esp_event_loop_create_default();
    if (error != ESP_OK && error != ESP_ERR_INVALID_STATE) {
        return error;
    }

    if (esp_netif_create_default_wifi_sta() == NULL) {
        return ESP_FAIL;
    }

    wifi_init_config_t init_config = WIFI_INIT_CONFIG_DEFAULT();
    error = esp_wifi_init(&init_config);
    if (error != ESP_OK) {
        return error;
    }

    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL, NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, NULL, NULL));

    wifi_config_t wifi_config = {0};
    strncpy((char *)wifi_config.sta.ssid, CONFIG_TOUCH360_WIFI_SSID,
            sizeof(wifi_config.sta.ssid) - 1);
    strncpy((char *)wifi_config.sta.password, CONFIG_TOUCH360_WIFI_PASSWORD,
            sizeof(wifi_config.sta.password) - 1);
    wifi_config.sta.threshold.authmode =
        CONFIG_TOUCH360_WIFI_PASSWORD[0] != '\0' ? WIFI_AUTH_WPA2_PSK
                                                 : WIFI_AUTH_OPEN;

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_config));
    ESP_ERROR_CHECK(esp_wifi_start());

    start_http_server();
    ESP_LOGI(TAG, "WiFi STA iniciando con SSID '%s'",
             CONFIG_TOUCH360_WIFI_SSID);
    return ESP_OK;
}

bool network_is_connected(void) {
    return s_connected;
}
