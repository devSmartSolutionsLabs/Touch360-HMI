#include "hmi_helpers.hpp"

#include <cstdio>

#include <Arduino.h>

#include "Stone_HMI_Define.h"

bool hmi_set_image_visible(const char *widget, bool visible) {
    if (widget == nullptr) {
        return false;
    }

    char json[192];
    const int written = snprintf(
        json, sizeof(json),
        "{\"cmd_code\":\"set_visible\",\"type\":\"widget\",\"widget\":\"%s\","
        "\"visible\":%s}",
        widget, visible ? "true" : "false");

    if (written <= 0 || written >= (int)sizeof(json)) {
        return false;
    }

    Serial.printf("HMI TX: %s\n", json);
    return Stone_HMI_Cmd_Send(json) != 0;
}

/* progress_bar: el manual usa value entero (0..max). */
bool hmi_set_progress(const char *widget, int percent) {
    if (widget == nullptr) {
        return false;
    }

    if (percent < 0) {
        percent = 0;
    } else if (percent > 100) {
        percent = 100;
    }

    char json[192];
    const int written = snprintf(
        json, sizeof(json),
        "{\"cmd_code\":\"set_value\",\"type\":\"progress_bar\",\"widget\":\"%s\","
        "\"value\":%d}",
        widget, percent);

    if (written <= 0 || written >= (int)sizeof(json)) {
        return false;
    }

    Serial.printf("HMI TX: %s\n", json);
    return Stone_HMI_Cmd_Send(json) != 0;
}

/* radio_button: el manual usa value booleano (true/false). */
bool hmi_set_radio(const char *widget, bool checked) {
    if (widget == nullptr) {
        return false;
    }

    char json[192];
    const int written = snprintf(
        json, sizeof(json),
        "{\"cmd_code\":\"set_value\",\"type\":\"radio_button\",\"widget\":\"%s\","
        "\"value\":%s}",
        widget, checked ? "true" : "false");

    if (written <= 0 || written >= (int)sizeof(json)) {
        return false;
    }

    Serial.printf("HMI TX: %s\n", json);
    return Stone_HMI_Cmd_Send(json) != 0;
}

/* text_selector (spinners): array de 4 enteros. */
bool hmi_set_spinner(const char *widget, int d0, int d1, int d2, int d3) {
    if (widget == nullptr) {
        return false;
    }

    char json[192];
    const int written = snprintf(
        json, sizeof(json),
        "{\"cmd_code\":\"set_value\",\"type\":\"text_selector\",\"widget\":\"%s\","
        "\"value\":[%d,%d,%d,%d]}",
        widget, d0, d1, d2, d3);

    if (written <= 0 || written >= (int)sizeof(json)) {
        return false;
    }

    Serial.printf("HMI TX: %s\n", json);
    return Stone_HMI_Cmd_Send(json) != 0;
}

/* slider: value entero. */
bool hmi_set_slider(const char *widget, int value) {
    if (widget == nullptr) {
        return false;
    }

    char json[192];
    const int written = snprintf(
        json, sizeof(json),
        "{\"cmd_code\":\"set_value\",\"type\":\"slider\",\"widget\":\"%s\","
        "\"value\":%d}",
        widget, value);

    if (written <= 0 || written >= (int)sizeof(json)) {
        return false;
    }

    Serial.printf("HMI TX: %s\n", json);
    return Stone_HMI_Cmd_Send(json) != 0;
}

