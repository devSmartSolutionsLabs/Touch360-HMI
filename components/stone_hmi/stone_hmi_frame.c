#include "stone_hmi.h"

#include <string.h>

static void stone_hmi_parser_process(stone_hmi_parser_t *parser) {
    while (parser->length >= 12) {
        if (parser->buffer[0] != 'S' ||
            parser->buffer[1] != 'T' ||
            parser->buffer[2] != '<') {
            size_t drop = 1;
            while (drop + 2 < parser->length &&
                   !(parser->buffer[drop] == 'S' &&
                     parser->buffer[drop + 1] == 'T' &&
                     parser->buffer[drop + 2] == '<')) {
                ++drop;
            }
            if (drop + 2 >= parser->length) {
                parser->length = 0;
                return;
            }
            memmove(parser->buffer, parser->buffer + drop, parser->length - drop);
            parser->length -= drop;
            continue;
        }

        const uint16_t payload_len =
            (uint16_t)((parser->buffer[5] << 8) | parser->buffer[6]);

        if (payload_len > STONE_HMI_MAX_PAYLOAD) {
            memmove(parser->buffer, parser->buffer + 1, parser->length - 1);
            parser->length -= 1;
            continue;
        }

        const size_t total = (size_t)payload_len + 12;
        if (parser->length < total) {
            return;
        }

        const size_t trailer = (size_t)payload_len + 7;
        if (parser->buffer[trailer] != '>' ||
            parser->buffer[trailer + 1] != 'E' ||
            parser->buffer[trailer + 2] != 'T') {
            memmove(parser->buffer, parser->buffer + 1, parser->length - 1);
            parser->length -= 1;
            continue;
        }

        const uint16_t crc_calculated =
            stone_hmi_crc16(parser->buffer, (size_t)payload_len + 10);
        const uint16_t crc_received =
            (uint16_t)((parser->buffer[trailer + 3] << 8) |
                       parser->buffer[trailer + 4]);

        if (crc_calculated != crc_received) {
            memmove(parser->buffer, parser->buffer + 1, parser->length - 1);
            parser->length -= 1;
            continue;
        }

        stone_hmi_frame_t frame = {};
        frame.cmd = (uint16_t)((parser->buffer[3] << 8) | parser->buffer[4]);
        frame.len = payload_len;
        memcpy(frame.data, parser->buffer + 7, payload_len);
        frame.data[payload_len] = '\0';

        if (parser->callback != NULL) {
            parser->callback(&frame, parser->user);
        }

        memmove(parser->buffer, parser->buffer + total, parser->length - total);
        parser->length -= total;
    }
}

uint16_t stone_hmi_crc16(const uint8_t *data, size_t length) {
    uint16_t crc = 0xFFFF;
    while (length-- > 0) {
        crc ^= *data++;
        for (uint8_t bit = 0; bit < 8; ++bit) {
            if ((crc & 0x0001) != 0) {
                crc = (uint16_t)((crc >> 1) ^ 0xA001);
            } else {
                crc >>= 1;
            }
        }
    }
    return crc;
}

void stone_hmi_parser_init(stone_hmi_parser_t *parser,
                           stone_hmi_frame_cb_t callback,
                           void *user) {
    parser->length = 0;
    parser->callback = callback;
    parser->user = user;
    memset(parser->buffer, 0, sizeof(parser->buffer));
}

void stone_hmi_parser_feed(stone_hmi_parser_t *parser,
                           const uint8_t *data,
                           size_t length) {
    if (length == 0) {
        return;
    }

    if (length > sizeof(parser->buffer)) {
        data += length - sizeof(parser->buffer);
        length = sizeof(parser->buffer);
    }

    if (parser->length + length > sizeof(parser->buffer)) {
        size_t drop = parser->length + length - sizeof(parser->buffer);
        if (drop > parser->length) {
            drop = parser->length;
        }
        memmove(parser->buffer, parser->buffer + drop, parser->length - drop);
        parser->length -= drop;
    }

    memcpy(parser->buffer + parser->length, data, length);
    parser->length += length;
    stone_hmi_parser_process(parser);
}
