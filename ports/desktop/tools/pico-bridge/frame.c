// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

#include <string.h>

#include "frame.h"

size_t pb_frame_encode(uint8_t *out, size_t cap, uint8_t seq, uint8_t cmd, const uint8_t *payload, size_t len) {
    if (len > PB_PAYLOAD_MAX || PB_HEADER + len > cap) {
        return 0;
    }
    size_t after = len + 2;
    out[0] = after & 0xff;
    out[1] = after >> 8;
    out[2] = seq;
    out[3] = cmd;
    if (len > 0) {
        memcpy(out + PB_HEADER, payload, len);
    }
    return PB_HEADER + len;
}

int pb_reader_feed(pb_reader_t *r, const uint8_t *data, size_t len, size_t *used) {
    size_t i = 0;
    while (i < len) {
        size_t need;
        if (r->have < 2) {
            need = 2;
        } else {
            size_t after = r->buf[0] | r->buf[1] << 8;
            if (after < 2 || after > PB_PAYLOAD_MAX + 2) {
                r->have = 0;
                *used = i;
                return -1;
            }
            need = 2 + after;
        }
        if (r->have == need) {
            break;
        }
        size_t take = need - r->have;
        if (take > len - i) {
            take = len - i;
        }
        memcpy(r->buf + r->have, data + i, take);
        r->have += take;
        i += take;
    }
    *used = i;
    if (r->have >= 2) {
        size_t after = r->buf[0] | r->buf[1] << 8;
        if (after < 2 || after > PB_PAYLOAD_MAX + 2) {
            r->have = 0;
            return -1;
        }
        return r->have == 2 + after;
    }
    return 0;
}

void pb_reader_next(pb_reader_t *r) {
    r->have = 0;
}
