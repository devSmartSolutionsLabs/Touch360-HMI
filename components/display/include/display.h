#ifndef TOUCH360_DISPLAY_H
#define TOUCH360_DISPLAY_H

#include "esp_err.h"
#include "stone_hmi.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t display_init(void);

void display_handle_frame(const stone_hmi_frame_t *frame, void *user);

#ifdef __cplusplus
}
#endif

#endif
