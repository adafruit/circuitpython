// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

#pragma once

#include <stddef.h>
#include <stdint.h>

#include "protocol.h"

// A frame into out: the bytes written, 0 when it does not fit.
size_t pb_frame_encode(uint8_t *out, size_t cap, uint8_t seq, uint8_t cmd, const uint8_t *payload, size_t len);

// Frames from a byte stream.
typedef struct {
    uint8_t buf[PB_HEADER + PB_PAYLOAD_MAX];
    size_t have;
} pb_reader_t;

// Takes bytes until a frame is whole: 1 then (*used says how many it took), 0 when it needs more
// (all taken), -1 when the length is over the largest payload (the reader starts again empty).
int pb_reader_feed(pb_reader_t *r, const uint8_t *data, size_t len, size_t *used);
// After a 1: drops that frame so the next one can come in.
void pb_reader_next(pb_reader_t *r);

static inline uint8_t pb_frame_seq(const pb_reader_t *r) {
    return r->buf[2];
}

static inline uint8_t pb_frame_cmd(const pb_reader_t *r) {
    return r->buf[3];
}

static inline const uint8_t *pb_frame_payload(const pb_reader_t *r) {
    return r->buf + PB_HEADER;
}

static inline size_t pb_frame_payload_len(const pb_reader_t *r) {
    return (size_t)(r->buf[0] | r->buf[1] << 8) - 2;
}
