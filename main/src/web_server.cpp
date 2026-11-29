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
static const char *INDEX_HTML = R"PAGE(
<!DOCTYPE html>
<html lang="es"><head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Bobinadora Automatica</title>
<style>
:root{--bg:#0b1220;--card:#121c2e;--line:#22314a;--accent:#22d3ee;--accent2:#0ea5e9;--text:#e5edf7;--muted:#93a4bd;--ok:#22c55e;--warn:#f59e0b;--err:#ef4444}
*{box-sizing:border-box}
body{margin:0;min-height:100vh;padding:24px 16px 40px;font-family:system-ui,"Segoe UI",Roboto,Arial,sans-serif;color:var(--text);background:radial-gradient(1100px 550px at 15% -10%,#12304d 0%,#0b1220 55%,#070c15 100%)}
.wrap{max-width:780px;margin:0 auto}
header{display:flex;align-items:center;justify-content:space-between;gap:12px;margin-bottom:18px}
h1{font-size:1.35rem;margin:0;font-weight:700;letter-spacing:.3px}
h1 em{font-style:normal;color:var(--accent)}
.badge{padding:5px 11px;border-radius:999px;background:#082f3a;border:1px solid #0e7490;color:var(--accent);font-size:.78rem;font-weight:600}
.card{background:linear-gradient(180deg,rgba(24,36,56,.96),rgba(13,21,35,.96));border:1px solid var(--line);border-radius:16px;padding:18px;margin-bottom:14px;box-shadow:0 12px 30px rgba(0,0,0,.35)}
.card h2{margin:0 0 12px;font-size:.78rem;letter-spacing:1.6px;text-transform:uppercase;color:var(--accent);font-weight:700}
label{display:block;margin:10px 0 5px;font-size:.78rem;color:var(--muted);letter-spacing:.4px}
input{width:100%;padding:12px 13px;border-radius:10px;border:1px solid #2a3b57;background:#0a1322;color:var(--text);font-size:.95rem;outline:none;transition:.18s}
input:focus{border-color:var(--accent);box-shadow:0 0 0 3px rgba(34,211,238,.12)}
.row{display:flex;gap:10px;flex-wrap:wrap;margin-top:12px}
button{flex:1;min-width:130px;padding:11px 14px;border-radius:10px;border:1px solid #2f4463;background:#17243a;color:var(--text);font-weight:600;font-size:.9rem;cursor:pointer;transition:.18s}
button:hover{transform:translateY(-1px);border-color:var(--accent);color:#fff}
button.primary{background:linear-gradient(90deg,var(--accent2),var(--accent));border:0;color:#04131c}
button.danger{background:#391a22;border-color:#7f1d1d;color:#fecaca}
button:disabled{opacity:.4;cursor:not-allowed;transform:none}
.list{margin-top:12px;max-height:190px;overflow:auto;border:1px solid var(--line);border-radius:10px;background:#0a1322}
.net{display:flex;justify-content:space-between;gap:10px;padding:11px 13px;border-bottom:1px solid #1b2a42;font-size:.88rem;cursor:pointer}
.net:last-child{border-bottom:0}
.net:hover{background:#122136}
.muted{color:var(--muted);font-size:.8rem}
.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(150px,1fr));gap:10px}
.kv{background:#0a1322;border:1px solid #1e2d46;border-radius:10px;padding:11px}
.kv .k{font-size:.68rem;letter-spacing:.8px;text-transform:uppercase;color:var(--muted)}
.kv .v{margin-top:3px;font-size:1rem;font-weight:600;word-break:break-all}
.pill{display:inline-block;padding:3px 10px;border-radius:999px;font-size:.74rem;font-weight:700;letter-spacing:.3px}
.pill.idle,.pill.completed{background:#06281a;border:1px solid #166534;color:#4ade80}
.pill.running{background:#062e3a;border:1px solid #0e7490;color:#67e8f9}
.pill.paused,.pill.stopped{background:#33200a;border:1px solid #92400e;color:#fbbf24}
.pill.test{background:#1b1740;border:1px solid #4338ca;color:#a5b4fc}
.bar{height:10px;margin-top:12px;border-radius:999px;background:#0a1322;border:1px solid #1e2d46;overflow:hidden}
.bar>div{height:100%;width:0;background:linear-gradient(90deg,var(--accent2),var(--accent));transition:width .35s}
.msg{min-height:1.2em;margin-top:10px;font-size:.82rem;color:var(--muted)}
a{color:var(--accent)}
footer{text-align:center;color:#5d718f;font-size:.72rem;margin-top:18px}
</style></head>
<body><div class="wrap">
<header><h1>Bobinadora <em>Automatica</em></h1><div class="badge" id="ver">v--</div></header>

<section class="card"><h2>WiFi</h2>
<label>Red</label><input id="ssid" placeholder="Nombre de la red" autocomplete="off">
<label>Contrasena</label><input id="pass" type="password" placeholder="********">
<div class="row"><button onclick="scan()">Escanear redes</button><button class="primary" onclick="connectWifi()">Conectar</button></div>
<div class="list" id="nets"></div>
<div class="msg" id="wifimsg"></div></section>

<section class="card"><h2>Firmware</h2>
<label>Repositorio GitHub (owner/repo)</label><input id="repo" placeholder="owner/repo" autocomplete="off">
<div class="row"><button onclick="saveRepo()">Guardar repo</button><button onclick="checkOta()">Buscar actualizacion</button></div>
<div class="row"><button id="install" class="primary" onclick="installOta()" disabled>Instalar actualizacion</button></div>
<div class="bar"><div id="otabar"></div></div>
<div class="msg" id="otamsg"></div></section>

<section class="card"><h2>Control de velocidad</h2>
<div class="grid">
<div class="kv"><div class="k">Real (rev/s)</div><div class="v" id="vreal">--</div></div>
<div class="kv"><div class="k">Referencia</div><div class="v" id="vref">--</div></div>
<div class="kv"><div class="k">Salida</div><div class="v" id="vout">--</div></div>
</div>
<label>Kp</label><input id="kp" type="number" step="0.1">
<label>Ki</label><input id="ki" type="number" step="0.1">
<label>Kd</label><input id="kd" type="number" step="0.1">
<label>Velocidad minima (rev/s)</label><input id="vmin" type="number" step="0.05">
<label>Velocidad maxima 100% (rev/s)</label><input id="vmax" type="number" step="0.1">
<label>Aceleracion (rev/s2)</label><input id="accel" type="number" step="0.05">
<div class="row"><button class="primary" onclick="saveCtrl()">Guardar control</button></div>
<div class="msg" id="ctrlmsg"></div>
</section>

<section class="card"><h2>Estado</h2>
<div class="grid">
<div class="kv"><div class="k">Maquina</div><div class="v"><span id="st" class="pill idle">--</span></div></div>
<div class="kv"><div class="k">Red</div><div class="v" id="net">--</div></div>
<div class="kv"><div class="k">IP</div><div class="v" id="ip">--</div></div>
<div class="kv"><div class="k">Heap</div><div class="v" id="heap">--</div></div>
</div>
<div class="row"><button onclick="window.open('/logs')">Ver logs criticos</button></div></section>

<footer>Bobinadora Automatica &middot; ESP32 + HMI STONE</footer>
</div>
<script>
var S = {};
function el(id) { return document.getElementById(id); }
function msg(id, text) { el(id).textContent = text || ''; }

async function refresh() {
  try {
    var r = await fetch('/status');
    var j = await r.json();
    S = j;
    el('ver').textContent = 'v' + j.version;
    el('st').textContent = j.state;
    el('st').className = 'pill ' + j.state.toLowerCase();
    el('net').textContent = j.ssid || '--';
    el('ip').textContent = j.ip || '--';
    el('heap').textContent = Math.round((j.heap || 0) / 1024) + ' KB';
    if (j.repo) el('repo').value = j.repo;
    if (j.ota) {
      el('otabar').style.width = (j.ota.progress || 0) + '%';
      msg('otamsg', j.ota.message);
    }
    if (j.ctrl) {
      el('vreal').textContent = (j.ctrl.meas || 0).toFixed(2);
      el('vref').textContent = (j.ctrl.ref || 0).toFixed(2);
      el('vout').textContent = j.ctrl.out || 0;
      if (document.activeElement !== el('kp')) el('kp').value = j.ctrl.kp;
      if (document.activeElement !== el('ki')) el('ki').value = j.ctrl.ki;
      if (document.activeElement !== el('kd')) el('kd').value = j.ctrl.kd;
      if (document.activeElement !== el('vmin')) el('vmin').value = j.ctrl.vmin;
      if (document.activeElement !== el('vmax')) el('vmax').value = j.ctrl.vmax;
      if (document.activeElement !== el('accel')) el('accel').value = j.ctrl.accel;
    }
    el('install').disabled = !(j.update && j.ota && j.ota.state === 0 &&
      (j.state === 'IDLE' || j.state === 'COMPLETED'));
  } catch (e) {}
}

async function scan() {
  msg('wifimsg', 'Escaneando...');
  try {
    var r = await fetch('/scan');
    var j = await r.json();
    var box = el('nets');
    box.innerHTML = '';
    if (!j.length) {
      box.innerHTML = '<div class="net muted">No se encontraron redes</div>';
    }
    j.forEach(function(n) {
      var d = document.createElement('div');
      d.className = 'net';
      var safe = n.ssid.replace(/</g, '&lt;').replace(/>/g, '&gt;');
      d.innerHTML = '<span>' + safe + '</span><span class="muted">' +
        n.rssi + ' dBm ' + (n.secure ? '&#128274;' : '') + '</span>';
      d.onclick = function() { el('ssid').value = n.ssid; };
      box.appendChild(d);
    });
    msg('wifimsg', '');
  } catch (e) { msg('wifimsg', 'Error al escanear'); }
}

async function connectWifi() {
  msg('wifimsg', 'Conectando...');
  try {
    var r = await fetch('/connect', {
      method: 'POST',
      headers: {'Content-Type': 'application/x-www-form-urlencoded'},
      body: 'ssid=' + encodeURIComponent(el('ssid').value) +
            '&pass=' + encodeURIComponent(el('pass').value)
    });
    msg('wifimsg', await r.text());
    refresh();
  } catch (e) { msg('wifimsg', 'Error de conexion'); }
}

async function saveRepo() {
  msg('otamsg', 'Guardando...');
  try {
    var r = await fetch('/ota/repo', {
      method: 'POST',
      headers: {'Content-Type': 'application/x-www-form-urlencoded'},
      body: 'repo=' + encodeURIComponent(el('repo').value)
    });
    msg('otamsg', await r.text());
    refresh();
  } catch (e) { msg('otamsg', 'Error al guardar'); }
}

async function checkOta() {
  msg('otamsg', 'Consultando GitHub...');
  try {
    var r = await fetch('/check');
    var j = await r.json();
    msg('otamsg', j.message);
    refresh();
  } catch (e) { msg('otamsg', 'No se pudo consultar'); }
}

async function installOta() {
  if (!confirm('Instalar el firmware nuevo? No apague el equipo.')) return;
  msg('otamsg', 'Iniciando OTA...');
  try {
    var r = await fetch('/update', {method: 'POST'});
    msg('otamsg', await r.text());
    refresh();
  } catch (e) { msg('otamsg', 'Error al iniciar OTA'); }
}

async function saveCtrl() {
  msg('ctrlmsg', 'Guardando...');
  try {
    var r = await fetch('/ctrl', {
      method: 'POST',
      headers: {'Content-Type': 'application/x-www-form-urlencoded'},
      body: 'kp=' + encodeURIComponent(el('kp').value) +
            '&ki=' + encodeURIComponent(el('ki').value) +
            '&kd=' + encodeURIComponent(el('kd').value) +
            '&vmin=' + encodeURIComponent(el('vmin').value) +
            '&vmax=' + encodeURIComponent(el('vmax').value) +
            '&accel=' + encodeURIComponent(el('accel').value)
    });
    msg('ctrlmsg', await r.text());
    refresh();
  } catch (e) { msg('ctrlmsg', 'Error al guardar'); }
}

setInterval(refresh, 3000);
refresh();
</script>
</body></html>
)PAGE";


/* ------------------------------------------------------------------ */
/* Handlers                                                            */
/* ------------------------------------------------------------------ */
static const char *LOGS_HTML = R"LOGS(
<!DOCTYPE html>
<html lang="es"><head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Logs - Bobinadora Automatica</title>
<style>
:root{--line:#22314a;--accent:#22d3ee;--accent2:#0ea5e9;--text:#e5edf7;--muted:#93a4bd}
*{box-sizing:border-box}
body{margin:0;min-height:100vh;padding:24px 16px 40px;font-family:system-ui,"Segoe UI",Roboto,Arial,sans-serif;color:var(--text);background:radial-gradient(1100px 550px at 15% -10%,#12304d 0%,#0b1220 55%,#070c15 100%)}
.wrap{max-width:860px;margin:0 auto}
header{display:flex;align-items:center;justify-content:space-between;gap:12px;margin-bottom:18px}
h1{font-size:1.35rem;margin:0;font-weight:700}
h1 em{font-style:normal;color:var(--accent)}
.badge{padding:5px 11px;border-radius:999px;background:#082f3a;border:1px solid #0e7490;color:var(--accent);font-size:.78rem;font-weight:600}
.card{background:linear-gradient(180deg,rgba(24,36,56,.96),rgba(13,21,35,.96));border:1px solid var(--line);border-radius:16px;padding:18px;box-shadow:0 12px 30px rgba(0,0,0,.35)}
.row{display:flex;gap:10px;flex-wrap:wrap;margin-bottom:14px}
button{flex:1;min-width:130px;padding:11px 14px;border-radius:10px;border:1px solid #2f4463;background:#17243a;color:var(--text);font-weight:600;font-size:.9rem;cursor:pointer}
button:hover{border-color:var(--accent)}
button.primary{background:linear-gradient(90deg,var(--accent2),var(--accent));border:0;color:#04131c}
.list{border:1px solid var(--line);border-radius:10px;background:#0a1322;overflow:auto;max-height:70vh}
.log{display:grid;grid-template-columns:150px 1.2fr 1fr;gap:10px;padding:10px 13px;border-bottom:1px solid #1b2a42;font-size:.86rem;align-items:center}
.log:last-child{border-bottom:0}
.log:nth-child(odd){background:rgba(255,255,255,.015)}
.t{color:var(--muted);font-variant-numeric:tabular-nums;font-size:.78rem}
.n{font-weight:600}
.d{color:var(--muted);word-break:break-all}
.empty{padding:24px;text-align:center;color:var(--muted)}
a{color:var(--accent)}
@media(max-width:560px){.log{grid-template-columns:1fr;gap:2px}}
</style></head>
<body><div class="wrap">
<header><h1>Logs <em>criticos</em></h1><div class="badge" id="count">0 eventos</div></header>
<section class="card">
<div class="row">
<button class="primary" onclick="load()">Actualizar</button>
<button onclick="window.open('/logs/raw')">Descargar texto</button>
<button onclick="location.href='/'">Volver</button>
</div>
<div class="list" id="list"></div>
</section>
</div>
<script>
var NAMES = {
  BOOT: 'Equipo iniciado',
  START: 'Inicio de produccion',
  PAUSE: 'Pausa',
  RESUME: 'Reanudacion',
  STOP: 'Parada por Stop',
  COMPLETED: 'Ciclo completado',
  'ACK->IDLE': 'Reconocido, vuelve a IDLE',
  TEST_ON: 'Modo test activado',
  TEST_OFF: 'Modo test desactivado',
  RESTART: 'Reinicio de ciclo',
  START_REJECTED: 'Inicio rechazado',
  PAPER_CUT: 'Corte de papel',
  TIME_SYNCED: 'Hora sincronizada por Internet',
  TIME_FROM_NVS: 'Hora recuperada de memoria',
  TIME_UNSYNCED: 'Sin hora de Internet (uptime)',
  SNTP_START: 'Servicio de hora iniciado',
  NET_CONNECTED: 'WiFi/Internet conectado',
  NET_LOST: 'WiFi/Internet perdido',
  AP_ON: 'Punto de acceso activado',
  AP_OFF: 'Punto de acceso desactivado'
};
function esc(s) {
  return String(s).replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;');
}
function describe(line) {
  var i = line.indexOf('] ');
  if (i < 0) return null;
  var time = line.slice(1, i);
  var rest = line.slice(i + 2);
  var sp = rest.indexOf(' ');
  var code = sp < 0 ? rest : rest.slice(0, sp);
  var detail = sp < 0 ? '' : rest.slice(sp + 1);
  var name = NAMES[code] || code;
  if (code === 'START_REJECTED') {
    name = detail.indexOf('paper') >= 0 ? 'Inicio rechazado: falta papel'
                                        : 'Inicio rechazado: sin vueltas';
  } else if (code === 'PAPER_CUT') {
    name = detail.indexOf('up') >= 0 ? 'Corte de papel superior'
                                     : 'Corte de papel inferior';
  }
  return {time: time, name: name, detail: detail};
}
async function load() {
  try {
    var r = await fetch('/logs/raw');
    var text = await r.text();
    var lines = text.split('\n').filter(function(x) { return x.charAt(0) === '['; });
    lines.reverse();
    var box = document.getElementById('list');
    box.innerHTML = '';
    document.getElementById('count').textContent = lines.length + ' eventos';
    if (!lines.length) {
      box.innerHTML = '<div class="empty">Sin registros todavia</div>';
      return;
    }
    lines.forEach(function(line) {
      var e = describe(line);
      if (!e) return;
      var row = document.createElement('div');
      row.className = 'log';
      row.innerHTML = '<span class="t">' + esc(e.time) + '</span>' +
        '<span class="n">' + esc(e.name) + '</span>' +
        '<span class="d">' + esc(e.detail) + '</span>';
      box.appendChild(row);
    });
  } catch (e) {}
}
setInterval(load, 10000);
load();
</script>
</body></html>
)LOGS";

static esp_err_t index_handler(httpd_req_t *request) {
    httpd_resp_set_type(request, "text/html");
    return httpd_resp_send(request, INDEX_HTML, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t logs_handler(httpd_req_t *request) {
    httpd_resp_set_type(request, "text/html");
    return httpd_resp_send(request, LOGS_HTML, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t ctrl_handler(httpd_req_t *request) {
    char body[256] = {};
    const int received = httpd_req_recv(request, body, sizeof(body) - 1);
    if (received <= 0) {
        return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST,
                                   "Sin datos");
    }
    body[received] = '\0';

    char kp_text[16] = {};
    char ki_text[16] = {};
    char kd_text[16] = {};
    char vmin_text[16] = {};
    char vmax_text[16] = {};
    char accel_text[16] = {};
    float kp = Motor::getInstance()->getKp();
    float ki = Motor::getInstance()->getKi();
    float kd = Motor::getInstance()->getKd();
    float vmin = Motor::getInstance()->getMinSpeed();
    float vmax = Motor::getInstance()->getMaxSpeed();
    float accel = Motor::getInstance()->getAccel();

    if (form_value(body, "kp", kp_text, sizeof(kp_text))) {
        kp = strtof(kp_text, nullptr);
    }
    if (form_value(body, "ki", ki_text, sizeof(ki_text))) {
        ki = strtof(ki_text, nullptr);
    }
    if (form_value(body, "kd", kd_text, sizeof(kd_text))) {
        kd = strtof(kd_text, nullptr);
    }
    if (form_value(body, "vmin", vmin_text, sizeof(vmin_text))) {
        vmin = strtof(vmin_text, nullptr);
    }
    if (form_value(body, "vmax", vmax_text, sizeof(vmax_text))) {
        vmax = strtof(vmax_text, nullptr);
    }
    if (form_value(body, "accel", accel_text, sizeof(accel_text))) {
        accel = strtof(accel_text, nullptr);
    }

    if (kp < 0.0f || ki < 0.0f || kd < 0.0f || vmin < 0.0f || vmax < 0.1f ||
        vmax > 10.0f || accel < 0.05f || accel > 2.0f) {
        return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST,
                                   "Valores invalidos");
    }

    Motor::getInstance()->setControlGains(kp, ki, kd, vmin, vmax, accel);
    return httpd_resp_sendstr(request, "Control guardado");
}

static esp_err_t status_handler(httpd_req_t *request) {
    char ip[16] = {};
    char ssid[33] = {};
    char repo[96] = {};
    net_get_ip(ip, sizeof(ip));
    net_get_ssid(ssid, sizeof(ssid));
    load_repo(repo, sizeof(repo));

    char json[896];
    snprintf(json, sizeof(json),
             "{\"mode\":%d,\"connected\":%s,\"ap\":%s,\"ip\":\"%s\","
             "\"ssid\":\"%s\",\"version\":\"%s\",\"state\":\"%s\","
             "\"repo\":\"%s\",\"update\":%s,\"heap\":%u,"
             "\"ctrl\":{\"kp\":%.2f,\"ki\":%.2f,\"kd\":%.2f,\"vmin\":%.3f,"
             "\"vmax\":%.3f,\"accel\":%.3f,"
             "\"ref\":%.3f,\"meas\":%.3f,\"out\":%d},"
             "\"ota\":{\"state\":%d,\"progress\":%d,\"message\":\"%s\"}}",
             (int)net_get_mode(), net_is_connected() ? "true" : "false",
             net_is_ap() ? "true" : "false", ip, ssid,
             esp_app_get_description()->version,
             state_name(Motor::getInstance()->getState()), repo,
             s_update_available ? "true" : "false",
             (unsigned)esp_get_free_heap_size(),
             Motor::getInstance()->getKp(), Motor::getInstance()->getKi(),
             Motor::getInstance()->getKd(),
             Motor::getInstance()->getMinSpeed(),
             Motor::getInstance()->getMaxSpeed(),
             Motor::getInstance()->getAccel(),
             Motor::getInstance()->getReferenceSpeed(),
             Motor::getInstance()->getMeasuredSpeed(),
             Motor::getInstance()->getOutputUnits(), s_ota_state,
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

static esp_err_t logs_raw_handler(httpd_req_t *request) {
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
    config.max_uri_handlers = 16;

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
    const httpd_uri_t logs_raw_uri = {"/logs/raw", HTTP_GET,
                                      logs_raw_handler, nullptr};
    const httpd_uri_t ctrl_uri = {"/ctrl", HTTP_POST, ctrl_handler, nullptr};

    httpd_register_uri_handler(server, &index_uri);
    httpd_register_uri_handler(server, &status_uri);
    httpd_register_uri_handler(server, &scan_uri);
    httpd_register_uri_handler(server, &connect_uri);
    httpd_register_uri_handler(server, &reset_uri);
    httpd_register_uri_handler(server, &repo_uri);
    httpd_register_uri_handler(server, &check_uri);
    httpd_register_uri_handler(server, &update_uri);
    httpd_register_uri_handler(server, &logs_uri);
    httpd_register_uri_handler(server, &logs_raw_uri);
    httpd_register_uri_handler(server, &ctrl_uri);

    ESP_LOGI(TAG, "Servidor web iniciado en el puerto 80");
    return ESP_OK;
}
