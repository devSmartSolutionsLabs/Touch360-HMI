#include "web_server.hpp"

#include <cstdio>
#include <cstring>

#include "Motor.hpp"
#include "Status.hpp"
#include "esp_app_desc.h"
#include "esp_http_server.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "network.hpp"

static const char *TAG = "web";

/* ------------------------------------------------------------------ */
/* Utilidades                                                          */
/* ------------------------------------------------------------------ */
static void url_decode(char *destination, const char *source, size_t size) {
    size_t out = 0;
    while (*source != '\0' && out + 1 < size) {
        char c = *source++;
        if (c == '+') {
            c = ' ';
        } else if (c == '%' && source[0] != '\0' && source[1] != '\0') {
            auto hex = [](char h) -> int {
                if (h >= '0' && h <= '9') return h - '0';
                if (h >= 'a' && h <= 'f') return h - 'a' + 10;
                if (h >= 'A' && h <= 'F') return h - 'A' + 10;
                return 0;
            };
            c = (char)((hex(source[0]) << 4) | hex(source[1]));
            source += 2;
        }
        destination[out++] = c;
    }
    destination[out] = '\0';
}

static bool form_value(const char *body, const char *key, char *out,
                       size_t out_size) {
    const size_t key_length = strlen(key);
    const char *p = body;
    while (p != nullptr && *p != '\0') {
        if (strncmp(p, key, key_length) == 0 && p[key_length] == '=') {
            p += key_length + 1;
            const char *end = strchr(p, '&');
            const size_t length =
                end != nullptr ? (size_t)(end - p) : strlen(p);
            char encoded[128] = {};
            if (length >= sizeof(encoded)) {
                return false;
            }
            memcpy(encoded, p, length);
            encoded[length] = '\0';
            url_decode(out, encoded, out_size);
            return true;
        }
        p = strchr(p, '&');
        if (p != nullptr) {
            ++p;
        }
    }
    return false;
}

static const char *state_name(MachineState state) {
    switch (state) {
        case MachineState::IDLE: return "IDLE";
        case MachineState::RUNNING: return "RUNNING";
        case MachineState::PAUSED: return "PAUSED";
        case MachineState::STOPPED: return "STOPPED";
        case MachineState::COMPLETED: return "COMPLETED";
        case MachineState::TEST: return "TEST";
    }
    return "?";
}

/* ------------------------------------------------------------------ */
/* HTML                                                                */
/* ------------------------------------------------------------------ */
static const char *INDEX_HTML =
    "<!DOCTYPE html><html><head><meta charset='utf-8'>"
    "<meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<title>Touch360</title>"
    "<style>body{font-family:sans-serif;margin:16px;background:#f7f7f7}"
    "section{background:#fff;border-radius:8px;padding:12px;margin-bottom:12px;"
    "box-shadow:0 1px 3px #ccc}input,button{padding:8px;margin:4px 0;width:100%;"
    "box-sizing:border-box}button{cursor:pointer}pre{background:#eee;padding:8px;"
    "white-space:pre-wrap;word-break:break-all}</style></head><body>"
    "<h1>Bobinadora Touch360</h1>"
    "<section><h2>WiFi</h2>"
    "<label>Red (SSID)<input id='ssid'></label>"
    "<label>Contrase&ntilde;a<input id='pass' type='password'></label>"
    "<button onclick='scan()'>Escanear redes</button>"
    "<button onclick='connect()'>Conectar</button>"
    "<pre id='scanout'></pre></section>"
    "<section><h2>Estado</h2><pre id='status'>...</pre></section>"
    "<script>"
    "async function refresh(){try{const r=await fetch('/status');"
    "document.getElementById('status').textContent=await r.text();}catch(e){}}"
    "async function scan(){const r=await fetch('/scan');const j=await r.json();"
    "document.getElementById('scanout').textContent=j.map(x=>x.ssid+' ('+x.rssi+' dBm)').join('\\n');}"
    "async function connect(){const ssid=document.getElementById('ssid').value;"
    "const p=document.getElementById('pass').value;"
    "const r=await fetch('/connect',{method:'POST',"
    "headers:{'Content-Type':'application/x-www-form-urlencoded'},"
    "body:'ssid='+encodeURIComponent(ssid)+'&pass='+encodeURIComponent(p)});"
    "alert(await r.text());}"
    "setInterval(refresh,3000);refresh();"
    "</script></body></html>";

/* ------------------------------------------------------------------ */
/* Handlers                                                            */
/* ------------------------------------------------------------------ */
static esp_err_t index_handler(httpd_req_t *request) {
    httpd_resp_set_type(request, "text/html");
    return httpd_resp_send(request, INDEX_HTML, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t status_handler(httpd_req_t *request) {
    char ip[16] = {};
    char ssid[33] = {};
    net_get_ip(ip, sizeof(ip));
    net_get_ssid(ssid, sizeof(ssid));

    char json[256];
    snprintf(json, sizeof(json),
             "{\"mode\":%d,\"connected\":%s,\"ap\":%s,\"ip\":\"%s\","
             "\"ssid\":\"%s\",\"version\":\"%s\",\"state\":\"%s\"}",
             (int)net_get_mode(), net_is_connected() ? "true" : "false",
             net_is_ap() ? "true" : "false", ip, ssid,
             esp_app_get_description()->version,
             state_name(Motor::getInstance()->getState()));

    httpd_resp_set_type(request, "application/json");
    return httpd_resp_send(request, json, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t scan_handler(httpd_req_t *request) {
    net_scan_result_t results[16] = {};
    const int count = net_scan(results, 16);

    char json[16 * 96 + 8];
    size_t used = 0;
    used += snprintf(json + used, sizeof(json) - used, "[");
    for (int index = 0; index < count && used < sizeof(json); ++index) {
        used += snprintf(json + used, sizeof(json) - used,
                         "%s{\"ssid\":\"%s\",\"rssi\":%d,\"secure\":%s}",
                         index == 0 ? "" : ",", results[index].ssid,
                         results[index].rssi,
                         results[index].secure ? "true" : "false");
    }
    if (used < sizeof(json)) {
        snprintf(json + used, sizeof(json) - used, "]");
    }

    httpd_resp_set_type(request, "application/json");
    return httpd_resp_send(request, json, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t connect_handler(httpd_req_t *request) {
    char body[256] = {};
    int received = httpd_req_recv(request, body, sizeof(body) - 1);
    if (received <= 0) {
        return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST,
                                   "Sin datos");
    }
    body[received] = '\0';

    char ssid[33] = {};
    char password[65] = {};
    if (!form_value(body, "ssid", ssid, sizeof(ssid)) || ssid[0] == '\0') {
        return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST,
                                   "Falta SSID");
    }
    form_value(body, "pass", password, sizeof(password));

    if (!net_save_credentials(ssid, password)) {
        return httpd_resp_send_err(request, HTTPD_500_INTERNAL_SERVER_ERROR,
                                   "No se pudo guardar");
    }

    net_reconnect_sta();
    ESP_LOGI(TAG, "Credenciales WiFi guardadas para '%s'", ssid);
    return httpd_resp_sendstr(request, "Credenciales guardadas. Conectando...");
}

static esp_err_t reset_handler(httpd_req_t *request) {
    net_clear_credentials();
    httpd_resp_sendstr(request, "Credenciales borradas. Reiniciando...");
    vTaskDelay(pdMS_TO_TICKS(500));
    esp_restart();
    return ESP_OK;
}

/* ------------------------------------------------------------------ */
/* Start                                                               */
/* ------------------------------------------------------------------ */
esp_err_t web_server_start(void) {
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.lru_purge_enable = true;

    httpd_handle_t server = nullptr;
    esp_err_t error = httpd_start(&server, &config);
    if (error != ESP_OK) {
        ESP_LOGE(TAG, "httpd_start: %s", esp_err_to_name(error));
        return error;
    }

    const httpd_uri_t index_uri = {
        .uri = "/", .method = HTTP_GET, .handler = index_handler, .user_ctx = nullptr};
    const httpd_uri_t status_uri = {
        .uri = "/status", .method = HTTP_GET, .handler = status_handler, .user_ctx = nullptr};
    const httpd_uri_t scan_uri = {
        .uri = "/scan", .method = HTTP_GET, .handler = scan_handler, .user_ctx = nullptr};
    const httpd_uri_t connect_uri = {
        .uri = "/connect", .method = HTTP_POST, .handler = connect_handler, .user_ctx = nullptr};
    const httpd_uri_t reset_uri = {
        .uri = "/wifi/reset", .method = HTTP_POST, .handler = reset_handler, .user_ctx = nullptr};

    httpd_register_uri_handler(server, &index_uri);
    httpd_register_uri_handler(server, &status_uri);
    httpd_register_uri_handler(server, &scan_uri);
    httpd_register_uri_handler(server, &connect_uri);
    httpd_register_uri_handler(server, &reset_uri);

    ESP_LOGI(TAG, "Servidor web iniciado en el puerto 80");
    return ESP_OK;
}
