#ifndef TOUCH360_NETWORK_H
#define TOUCH360_NETWORK_H

#include <stdbool.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t network_init(void);

bool network_is_connected(void);

#ifdef __cplusplus
}
#endif

#endif
