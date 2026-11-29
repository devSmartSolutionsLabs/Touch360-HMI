#ifndef WEB_SERVER_HPP
#define WEB_SERVER_HPP

#include "esp_err.h"

/** Arranca el servidor HTTP (puerto 80) en AP o STA. */
esp_err_t web_server_start(void);

#endif
