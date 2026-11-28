#include "stone_hmi.h"

#include <stdarg.h>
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

static bool append(char *out,
                   size_t capacity,
                   size_t *used,
                   const char *format,
                   ...) {
    if (*used >= capacity) {
        return false;
    }

    va_list arguments;
    va_start(arguments, format);
    const int written =
        vsnprintf(out + *used, capacity - *used, format, arguments);
    va_end(arguments);

    if (written < 0 || (size_t)written >= capacity - *used) {
        return false;
    }

    *used += (size_t)written;
    return true;
}

esp_err_t stone_hmi_build_set_text(char *out,
                                   size_t out_size,
                                   const char *widget_type,
                                   const char *widget,
                                   const char *text) {
    if (out == NULL || out_size == 0 || widget_type == NULL ||
        widget == NULL || text == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    char escaped_type[64];
    char escaped_widget[64];
    char escaped_text[384];

    if (!json_escape(escaped_type, sizeof(escaped_type), widget_type) ||
        !json_escape(escaped_widget, sizeof(escaped_widget), widget) ||
        !json_escape(escaped_text, sizeof(escaped_text), text)) {
        return ESP_ERR_INVALID_SIZE;
    }

    const int written = snprintf(
        out, out_size,
        "{\"cmd_code\":\"set_text\",\"type\":\"%s\",\"widget\":\"%s\",\"text\":\"%s\"}",
        escaped_type, escaped_widget, escaped_text);

    return (written > 0 && (size_t)written < out_size) ? ESP_OK
                                                       : ESP_ERR_INVALID_SIZE;
}

esp_err_t stone_hmi_build_set_text_array(char *out,
                                         size_t out_size,
                                         const char *widget_type,
                                         const char *widget,
                                         const char *const *texts,
                                         size_t count) {
    if (out == NULL || out_size == 0 || widget_type == NULL ||
        widget == NULL || texts == NULL || count == 0) {
        return ESP_ERR_INVALID_ARG;
    }

    char escaped_type[64];
    char escaped_widget[64];
    if (!json_escape(escaped_type, sizeof(escaped_type), widget_type) ||
        !json_escape(escaped_widget, sizeof(escaped_widget), widget)) {
        return ESP_ERR_INVALID_SIZE;
    }

    size_t used = 0;
    if (!append(out, out_size, &used,
                "{\"cmd_code\":\"set_text\",\"type\":\"%s\",\"widget\":\"%s\",\"text\":[",
                escaped_type, escaped_widget)) {
        return ESP_ERR_INVALID_SIZE;
    }

    for (size_t i = 0; i < count; ++i) {
        char escaped[256];
        if (texts[i] == NULL ||
            !json_escape(escaped, sizeof(escaped), texts[i])) {
            return ESP_ERR_INVALID_SIZE;
        }
        if (!append(out, out_size, &used, "%s\"%s\"", i == 0 ? "" : ",",
                    escaped)) {
            return ESP_ERR_INVALID_SIZE;
        }
    }

    if (!append(out, out_size, &used, "]}")) {
        return ESP_ERR_INVALID_SIZE;
    }
    return ESP_OK;
}

esp_err_t stone_hmi_build_set_value_int(char *out,
                                        size_t out_size,
                                        const char *widget_type,
                                        const char *widget,
                                        int value) {
    if (out == NULL || out_size == 0 || widget_type == NULL ||
        widget == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    char escaped_type[64];
    char escaped_widget[64];
    if (!json_escape(escaped_type, sizeof(escaped_type), widget_type) ||
        !json_escape(escaped_widget, sizeof(escaped_widget), widget)) {
        return ESP_ERR_INVALID_SIZE;
    }

    const int written = snprintf(
        out, out_size,
        "{\"cmd_code\":\"set_value\",\"type\":\"%s\",\"widget\":\"%s\",\"value\":%d}",
        escaped_type, escaped_widget, value);

    return (written > 0 && (size_t)written < out_size) ? ESP_OK
                                                       : ESP_ERR_INVALID_SIZE;
}

esp_err_t stone_hmi_build_set_value_int_array(char *out,
                                              size_t out_size,
                                              const char *widget_type,
                                              const char *widget,
                                              const int *values,
                                              size_t count) {
    if (out == NULL || out_size == 0 || widget_type == NULL ||
        widget == NULL || values == NULL || count == 0) {
        return ESP_ERR_INVALID_ARG;
    }

    char escaped_type[64];
    char escaped_widget[64];
    if (!json_escape(escaped_type, sizeof(escaped_type), widget_type) ||
        !json_escape(escaped_widget, sizeof(escaped_widget), widget)) {
        return ESP_ERR_INVALID_SIZE;
    }

    size_t used = 0;
    if (!append(out, out_size, &used,
                "{\"cmd_code\":\"set_value\",\"type\":\"%s\",\"widget\":\"%s\",\"value\":[",
                escaped_type, escaped_widget)) {
        return ESP_ERR_INVALID_SIZE;
    }

    for (size_t i = 0; i < count; ++i) {
        if (!append(out, out_size, &used, "%s%d", i == 0 ? "" : ",",
                    values[i])) {
            return ESP_ERR_INVALID_SIZE;
        }
    }

    if (!append(out, out_size, &used, "]}")) {
        return ESP_ERR_INVALID_SIZE;
    }
    return ESP_OK;
}

esp_err_t stone_hmi_build_set_visible(char *out,
                                      size_t out_size,
                                      const char *widget,
                                      bool visible) {
    if (out == NULL || out_size == 0 || widget == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    char escaped[96];
    if (!json_escape(escaped, sizeof(escaped), widget)) {
        return ESP_ERR_INVALID_SIZE;
    }

    const int written = snprintf(
        out, out_size,
        "{\"cmd_code\":\"set_visible\",\"type\":\"widget\",\"widget\":\"%s\",\"visible\":%s}",
        escaped, visible ? "true" : "false");

    return (written > 0 && (size_t)written < out_size) ? ESP_OK
                                                       : ESP_ERR_INVALID_SIZE;
}

esp_err_t stone_hmi_build_set_color(char *out,
                                    size_t out_size,
                                    const char *widget,
                                    const char *color_object,
                                    uint32_t color) {
    if (out == NULL || out_size == 0 || widget == NULL ||
        color_object == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    char escaped_widget[96];
    char escaped_object[64];
    if (!json_escape(escaped_widget, sizeof(escaped_widget), widget) ||
        !json_escape(escaped_object, sizeof(escaped_object), color_object)) {
        return ESP_ERR_INVALID_SIZE;
    }

    const int written = snprintf(
        out, out_size,
        "{\"cmd_code\":\"set_color\",\"type\":\"widget\",\"widget\":\"%s\",\"color_object\":\"%s\",\"color\":%lu}",
        escaped_widget, escaped_object, (unsigned long)color);

    return (written > 0 && (size_t)written < out_size) ? ESP_OK
                                                       : ESP_ERR_INVALID_SIZE;
}

esp_err_t stone_hmi_build_open_win(char *out,
                                   size_t out_size,
                                   const char *window) {
    if (out == NULL || out_size == 0 || window == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    char escaped[96];
    if (!json_escape(escaped, sizeof(escaped), window)) {
        return ESP_ERR_INVALID_SIZE;
    }

    const int written = snprintf(
        out, out_size,
        "{\"cmd_code\":\"open_win\",\"type\":\"window\",\"widget\":\"%s\"}",
        escaped);

    return (written > 0 && (size_t)written < out_size) ? ESP_OK
                                                       : ESP_ERR_INVALID_SIZE;
}

esp_err_t stone_hmi_sys_hello(void) {
    return stone_hmi_send_json(
        "{\"cmd_code\":\"sys_hello\",\"type\":\"system\"}");
}

esp_err_t stone_hmi_set_text(const char *widget_type,
                             const char *widget,
                             const char *text) {
    char json[STONE_HMI_JSON_BUFFER];
    const esp_err_t error =
        stone_hmi_build_set_text(json, sizeof(json), widget_type, widget, text);
    if (error != ESP_OK) {
        return error;
    }
    return stone_hmi_send_json(json);
}

esp_err_t stone_hmi_open_win(const char *window) {
    char json[256];
    const esp_err_t error =
        stone_hmi_build_open_win(json, sizeof(json), window);
    if (error != ESP_OK) {
        return error;
    }
    return stone_hmi_send_json(json);
}
