#include "web_server.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "Motor.hpp"
#include "Status.hpp"
#include "esp_app_desc.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_http_server.h"
#include "esp_https_ota.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "log_store.hpp"
#include "network.hpp"
#include "nvs.h"

static const char *TAG = "web";

/* ------------------------------------------------------------------ */
/* Estado OTA                                                          */
/* ------------------------------------------------------------------ */
enum {
    OTA_STATE_IDLE = 0,
    OTA_STATE_RUNNING = 1,
    OTA_STATE_DONE = 2,
    OTA_STATE_ERROR = 3,
};

static volatile int s_ota_state = OTA_STATE_IDLE;
static volatile int s_ota_progress = 0;
static char s_ota_message[128] = "Sin actualizacion";
static volatile bool s_update_available = false;

/* ------------------------------------------------------------------ */
/* NVS repo                                                            */
/* ------------------------------------------------------------------ */
static void load_repo(char *out, size_t size) {
    out[0] = '\0';
    nvs_handle_t handle;
    if (nvs_open("ota", NVS_READONLY, &handle) == ESP_OK) {
        size_t length = size;
        nvs_get_str(handle, "repo", out, &length);
        nvs_close(handle);
    }
}

static bool save_repo(const char *repo) {
    nvs_handle_t handle;
    if (nvs_open("ota", NVS_READWRITE, &handle) != ESP_OK) {
        return false;
    }
    nvs_set_str(handle, "repo", repo);
    const esp_err_t error = nvs_commit(handle);
    nvs_close(handle);
    return error == ESP_OK;
}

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

static void trim(char *text) {
    char *start = text;
    while (*start == ' ' || *start == '\r' || *start == '\n' ||
           *start == '\t') {
        ++start;
    }
    if (start != text) {
        memmove(text, start, strlen(start) + 1);
    }
    size_t length = strlen(text);
    while (length > 0 && (text[length - 1] == ' ' || text[length - 1] == '\r' ||
                          text[length - 1] == '\n' || text[length - 1] == '\t')) {
        text[--length] = '\0';
    }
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
/* HTTP GET de texto (version.txt)                                     */
/* ------------------------------------------------------------------ */
static bool http_get_text(const char *url, char *out, size_t out_size) {
    esp_http_client_config_t config = {};
    config.url = url;
    config.crt_bundle_attach = esp_crt_bundle_attach;
    config.timeout_ms = 15000;
    config.max_redirection_count = 10;

    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == nullptr) {
        return false;
    }

    bool ok = false;
    if (esp_http_client_open(client, 0) == ESP_OK) {
        esp_http_client_fetch_headers(client);
        const int status = esp_http_client_get_status_code(client);
        const int read = esp_http_client_read(client, out, out_size - 1);
        if (read > 0 && status == 200) {
            out[read] = '\0';
            ok = true;
        } else if (read >= 0 && read < (int)out_size) {
            out[read > 0 ? read : 0] = '\0';
        }
        esp_http_client_close(client);
    }
    esp_http_client_cleanup(client);
    return ok;
}

/* ------------------------------------------------------------------ */
/* Tarea OTA                                                           */
/* ------------------------------------------------------------------ */
static void ota_task(void *argument) {
    char *url = static_cast<char *>(argument);

    esp_http_client_config_t http = {};
    http.url = url;
    http.crt_bundle_attach = esp_crt_bundle_attach;
    http.timeout_ms = 30000;
    http.keep_alive_enable = true;
    http.max_redirection_count = 10;

    esp_https_ota_config_t ota_config = {};
    ota_config.http_config = &http;

    s_ota_state = OTA_STATE_RUNNING;
    s_ota_progress = 0;
    snprintf(s_ota_message, sizeof(s_ota_message), "Descargando firmware...");

    esp_https_ota_handle_t handle = nullptr;
    esp_err_t error = esp_https_ota_begin(&ota_config, &handle);
    if (error != ESP_OK) {
        s_ota_state = OTA_STATE_ERROR;
        snprintf(s_ota_message, sizeof(s_ota_message), "Error inicio: %s",
                 esp_err_to_name(error));
        free(url);
        vTaskDelete(nullptr);
        return;
    }

    const int total = esp_https_ota_get_image_size(handle);
    while (true) {
        error = esp_https_ota_perform(handle);
        if (error != ESP_ERR_HTTPS_OTA_IN_PROGRESS) {
            break;
        }
        const int read = esp_https_ota_get_image_len_read(handle);
        if (total > 0 && read >= 0) {
            int progress = (read * 100) / total;
            if (progress > 100) {
                progress = 100;
            }
            s_ota_progress = progress;
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }

    const bool complete = esp_https_ota_is_complete_data_received(handle);
    if (error != ESP_OK || !complete) {
        esp_https_ota_abort(handle);
        s_ota_state = OTA_STATE_ERROR;
        snprintf(s_ota_message, sizeof(s_ota_message), "Error OTA: %s",
                 esp_err_to_name(error));
    } else {
        error = esp_https_ota_finish(handle);
        if (error == ESP_OK) {
            s_ota_state = OTA_STATE_DONE;
            s_ota_progress = 100;
            snprintf(s_ota_message, sizeof(s_ota_message),
                     "Completado. Reiniciando...");
            vTaskDelay(pdMS_TO_TICKS(1500));
            esp_restart();
        } else {
            s_ota_state = OTA_STATE_ERROR;
            snprintf(s_ota_message, sizeof(s_ota_message), "Error fin: %s",
                     esp_err_to_name(error));
        }
    }

    free(url);
    vTaskDelete(nullptr);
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
    "<section><h2>Firmware</h2>"
    "<label>Repo GitHub (owner/repo)<input id='repo' placeholder='owner/repo'></label>"
    "<button onclick='saveRepo()'>Guardar repo</button>"
    "<button onclick='checkOta()'>Buscar actualizaci&oacute;n</button>"
    "<button id='install' onclick='installOta()' disabled>Instalar</button>"
    "<pre id='ota'>...</pre></section>"
    "<section><h2>Estado</h2><pre id='status'>...</pre>"
    "<button onclick=\"window.open('/logs')\">Ver logs cr&iacute;ticos</button>"
    "</section>"
    "<script>"
    "function show(id,t){document.getElementById(id).textContent=t;}"
    "async function refresh(){try{const r=await fetch('/status');const j=await r.json();"
    "show('status',JSON.stringify(j,null,2));"
    "if(j.repo)document.getElementById('repo').value=j.repo;"
    "if(j.ota){show('ota',j.ota.message+' ('+j.ota.progress+'%)');"
    "document.getElementById('install').disabled="
    "!(j.update && j.ota.state===0 && (j.state==='IDLE'||j.state==='COMPLETED'));}}catch(e){}}"
    "async function scan(){const r=await fetch('/scan');const j=await r.json();"
    "show('scanout',j.map(x=>x.ssid+' ('+x.rssi+' dBm)').join('\\n'));}"
    "async function connect(){const ssid=document.getElementById('ssid').value;"
    "const p=document.getElementById('pass').value;"
    "const r=await fetch('/connect',{method:'POST',"
    "headers:{'Content-Type':'application/x-www-form-urlencoded'},"
    "body:'ssid='+encodeURIComponent(ssid)+'&pass='+encodeURIComponent(p)});"
    "alert(await r.text());refresh();}"
    "async function saveRepo(){const repo=document.getElementById('repo').value;"
    "const r=await fetch('/ota/repo',{method:'POST',"
    "headers:{'Content-Type':'application/x-www-form-urlencoded'},"
    "body:'repo='+encodeURIComponent(repo)});alert(await r.text());refresh();}"
    "async function checkOta(){show('ota','Consultando...');const r=await fetch('/check');"
    "const j=await r.json();show('ota',j.message);refresh();}"
    "async function installOta(){if(!confirm('Instalar firmware nuevo?'))return;"
    "const r=await fetch('/update',{method:'POST'});alert(await r.text());refresh();}"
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
    char repo[96] = {};
    net_get_ip(ip, sizeof(ip));
    net_get_ssid(ssid, sizeof(ssid));
    load_repo(repo, sizeof(repo));

    char json[512];
    snprintf(json, sizeof(json),
             "{\"mode\":%d,\"connected\":%s,\"ap\":%s,\"ip\":\"%s\","
             "\"ssid\":\"%s\",\"version\":\"%s\",\"state\":\"%s\","
             "\"repo\":\"%s\",\"update\":%s,\"heap\":%u,"
             "\"ota\":{\"state\":%d,\"progress\":%d,\"message\":\"%s\"}}",
             (int)net_get_mode(), net_is_connected() ? "true" : "false",
             net_is_ap() ? "true" : "false", ip, ssid,
             esp_app_get_description()->version,
             state_name(Motor::getInstance()->getState()), repo,
             s_update_available ? "true" : "false",
             (unsigned)esp_get_free_heap_size(), s_ota_state,
             s_ota_progress, s_ota_message);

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

static esp_err_t logs_handler(httpd_req_t *request) {
    const size_t max_length = 8192;
    char *buffer = (char *)malloc(max_length + 1);
    if (buffer == nullptr) {
        return httpd_resp_send_err(request, HTTPD_500_INTERNAL_SERVER_ERROR,
                                   "Sin memoria");
    }
    const size_t length = log_store_read(buffer, max_length);
    buffer[length] = '\0';
    httpd_resp_set_type(request, "text/plain");
    const esp_err_t error = httpd_resp_send(request, buffer, length);
    free(buffer);
    return error;
}

static esp_err_t repo_handler(httpd_req_t *request) {
    char body[192] = {};
    int received = httpd_req_recv(request, body, sizeof(body) - 1);
    if (received <= 0) {
        return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST,
                                   "Sin datos");
    }
    body[received] = '\0';

    char repo[96] = {};
    if (!form_value(body, "repo", repo, sizeof(repo))) {
        snprintf(repo, sizeof(repo), "%s", body);
        trim(repo);
    }

    if (repo[0] == '\0' || strchr(repo, ' ') != nullptr ||
        strchr(repo, '/') == nullptr) {
        return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST,
                                   "Formato esperado: owner/repo");
    }

    if (!save_repo(repo)) {
        return httpd_resp_send_err(request, HTTPD_500_INTERNAL_SERVER_ERROR,
                                   "No se pudo guardar");
    }
    s_update_available = false;
    return httpd_resp_sendstr(request, "Repo guardado");
}

static esp_err_t check_handler(httpd_req_t *request) {
    char repo[96] = {};
    load_repo(repo, sizeof(repo));
    if (repo[0] == '\0') {
        httpd_resp_set_type(request, "application/json");
        return httpd_resp_sendstr(
            request,
            "{\"update\":false,\"message\":\"Configure el repo GitHub\"}");
    }

    char url[256];
    snprintf(url, sizeof(url),
             "https://github.com/%s/releases/latest/download/version.txt",
             repo);

    char remote[64] = {};
    const bool ok = http_get_text(url, remote, sizeof(remote));
    trim(remote);

    const char *current = esp_app_get_description()->version;
    s_update_available =
        ok && remote[0] != '\0' && strcmp(remote, current) != 0;

    char json[320];
    if (!ok) {
        snprintf(json, sizeof(json),
                 "{\"update\":false,\"current\":\"%s\",\"message\":"
                 "\"No se pudo consultar GitHub\"}",
                 current);
    } else if (s_update_available) {
        snprintf(json, sizeof(json),
                 "{\"update\":true,\"current\":\"%s\",\"remote\":\"%s\","
                 "\"message\":\"Actualizacion disponible: %s -> %s\"}",
                 current, remote, current, remote);
    } else {
        snprintf(json, sizeof(json),
                 "{\"update\":false,\"current\":\"%s\",\"remote\":\"%s\","
                 "\"message\":\"Ya esta actualizado (%s)\"}",
                 current, remote, current);
    }

    httpd_resp_set_type(request, "application/json");
    return httpd_resp_sendstr(request, json);
}

static esp_err_t update_handler(httpd_req_t *request) {
    const MachineState state = Motor::getInstance()->getState();
    if (state != MachineState::IDLE && state != MachineState::COMPLETED) {
        return httpd_resp_send_err(
            request, HTTPD_400_BAD_REQUEST,
            "Detenga la maquina (IDLE/COMPLETED) antes de actualizar");
    }
    if (s_ota_state == OTA_STATE_RUNNING) {
        return httpd_resp_sendstr(request, "OTA ya en curso");
    }

    char repo[96] = {};
    load_repo(repo, sizeof(repo));
    if (repo[0] == '\0') {
        return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST,
                                   "Configure el repo GitHub");
    }

    char url[256];
    snprintf(url, sizeof(url),
             "https://github.com/%s/releases/latest/download/"
             "touch360_hmi.bin",
             repo);

    char *url_copy = strdup(url);
    if (url_copy == nullptr) {
        return httpd_resp_send_err(request, HTTPD_500_INTERNAL_SERVER_ERROR,
                                   "Sin memoria");
    }

    s_ota_state = OTA_STATE_RUNNING;
    s_ota_progress = 0;
    snprintf(s_ota_message, sizeof(s_ota_message), "Iniciando OTA...");

    if (xTaskCreate(ota_task, "ota", 8192, url_copy, 5, nullptr) != pdPASS) {
        free(url_copy);
        s_ota_state = OTA_STATE_ERROR;
        snprintf(s_ota_message, sizeof(s_ota_message), "No se pudo crear tarea");
        return httpd_resp_send_err(request, HTTPD_500_INTERNAL_SERVER_ERROR,
                                   "No se pudo crear tarea");
    }

    return httpd_resp_sendstr(request, "OTA iniciada. No apague el equipo.");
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

    const httpd_uri_t index_uri = {"/", HTTP_GET, index_handler, nullptr};
    const httpd_uri_t status_uri = {"/status", HTTP_GET, status_handler, nullptr};
    const httpd_uri_t scan_uri = {"/scan", HTTP_GET, scan_handler, nullptr};
    const httpd_uri_t connect_uri = {"/connect", HTTP_POST, connect_handler,
                                     nullptr};
    const httpd_uri_t reset_uri = {"/wifi/reset", HTTP_POST, reset_handler,
                                   nullptr};
    const httpd_uri_t repo_uri = {"/ota/repo", HTTP_POST, repo_handler, nullptr};
    const httpd_uri_t check_uri = {"/check", HTTP_GET, check_handler, nullptr};
    const httpd_uri_t update_uri = {"/update", HTTP_POST, update_handler,
                                    nullptr};
    const httpd_uri_t logs_uri = {"/logs", HTTP_GET, logs_handler, nullptr};

    httpd_register_uri_handler(server, &index_uri);
    httpd_register_uri_handler(server, &status_uri);
    httpd_register_uri_handler(server, &scan_uri);
    httpd_register_uri_handler(server, &connect_uri);
    httpd_register_uri_handler(server, &reset_uri);
    httpd_register_uri_handler(server, &repo_uri);
    httpd_register_uri_handler(server, &check_uri);
    httpd_register_uri_handler(server, &update_uri);
    httpd_register_uri_handler(server, &logs_uri);

    ESP_LOGI(TAG, "Servidor web iniciado en el puerto 80");
    return ESP_OK;
}
