#ifndef NETWORK_HPP
#define NETWORK_HPP

#include <cstddef>
#include <cstdint>

typedef enum {
    NET_MODE_OFF = 0,
    NET_MODE_AP,
    NET_MODE_STA_CONNECTING,
    NET_MODE_STA_CONNECTED,
} net_mode_t;

typedef struct {
    char ssid[33];
    int8_t rssi;
    bool secure;
} net_scan_result_t;

/** Inicializa WiFi. Si hay credenciales en NVS intenta STA; si no, abre AP. */
void network_init(void);

bool net_is_connected(void);
bool net_is_ap(void);
net_mode_t net_get_mode(void);

void net_get_ip(char *buffer, size_t length);
void net_get_ssid(char *buffer, size_t length);

bool net_has_credentials(void);
bool net_save_credentials(const char *ssid, const char *password);
void net_clear_credentials(void);
void net_reconnect_sta(void);

/** Escanea redes (bloqueante). Devuelve el número de resultados. */
int net_scan(net_scan_result_t *results, int max_results);

#endif
