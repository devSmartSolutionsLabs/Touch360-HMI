#include "stone_hmi.h"

#include <stdio.h>
#include <string.h>

#define STONE_HMI_JSON_BUFFER 768

static bool json_escape(char *destination,
                        size_t capacity,
                        const char *source) {
    size_t out = 0;

    for (const unsigned char *p = (const unsigned char *)source; *p != 0; ++p) {
        const unsigned char c = *p;
        const char *escape = NULL;
        char unicode[7];

        switch (c) {
            case '"':
                escape = "\\\"";
                break;
            case '\\':
                escape = "\\\\";
                break;
            case '\n':
                escape = "\\n";
                break;
            case '\r':
                escape = "\\r";
                break;
            case '\t':
                escape = "\\t";
                break;
            default:
                break;
        }

        if (escape != NULL) {
            if (out + 2 >= capacity) {
                return false;
            }
            destination[out++] = escape[0];
            destination[out++] = escape[1];
        } else if (c < 0x20) {
            snprintf(unicode, sizeof(unicode), "\\u%04x", c);
            if (out + 6 >= capacity) {
                return false;
            }
            memcpy(destination + out, unicode, 6);
            out += 6;
        } else {
            if (out + 1 >= capacity) {
                return false;
            }
            destination[out++] = (char)c;
        }
    }

    destination[out] = '\0';
    return true;
}

esp_err_t stone_hmi_sys_hello(void) {
    return stone_hmi_send_json("{\"cmd_code\":\"sys_hello\",\"type\":\"system\"}");
}

esp_err_t stone_hmi_set_text(const char *widget_type,
                             const char *widget,
                             const char *text) {
    char escaped_type[64];
    char escaped_widget[64];
    char escaped_text[384];
    char json[STONE_HMI_JSON_BUFFER];

    if (widget_type == NULL || widget == NULL || text == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    if (!json_escape(escaped_type, sizeof(escaped_type), widget_type) ||
        !json_escape(escaped_widget, sizeof(escaped_widget), widget) ||
        !json_escape(escaped_text, sizeof(escaped_text), text)) {
        return ESP_ERR_INVALID_SIZE;
    }

    const int length = snprintf(
        json, sizeof(json),
        "{\"cmd_code\":\"set_text\",\"type\":\"%s\",\"widget\":\"%s\",\"text\":\"%s\"}",
        escaped_type, escaped_widget, escaped_text);

    if (length <= 0 || (size_t)length >= sizeof(json)) {
        return ESP_ERR_INVALID_SIZE;
    }

    return stone_hmi_send_json(json);
}

esp_err_t stone_hmi_open_win(const char *window) {
    char escaped[96];
    char json[256];

    if (window == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    if (!json_escape(escaped, sizeof(escaped), window)) {
        return ESP_ERR_INVALID_SIZE;
    }

    const int length = snprintf(
        json, sizeof(json),
        "{\"cmd_code\":\"open_win\",\"type\":\"window\",\"widget\":\"%s\"}",
        escaped);

    if (length <= 0 || (size_t)length >= sizeof(json)) {
        return ESP_ERR_INVALID_SIZE;
    }

    return stone_hmi_send_json(json);
}
