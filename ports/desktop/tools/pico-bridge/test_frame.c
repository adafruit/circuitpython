// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

// The frame codec on the host: cc -I. test_frame.c frame.c && ./a.out (exit 0 = every check held).

#include <stdio.h>
#include <string.h>

#include "frame.h"
#include "protocol.h"

static int _failed;

static void _check(const char *name, int ok) {
    printf("%s %s\n", ok ? "PASS" : "FAIL", name);
    _failed |= !ok;
}

int main(void) {
    uint8_t out[16];
    size_t n = pb_frame_encode(out, sizeof(out), 7, PB_HELLO, NULL, 0);
    _check("HELLO, sequence 7, no payload: 02 00 07 00",
        n == 4 && memcmp(out, "\x02\x00\x07\x00", 4) == 0);
    _check("a frame that does not fit: 0",
        pb_frame_encode(out, 5, 1, PB_GPIO_WRITE, (const uint8_t *)"abcd", 4) == 0);

    uint8_t two[12];
    n = pb_frame_encode(two, sizeof(two), 1, PB_GPIO_WRITE, (const uint8_t *)"\x02\x01", 2);
    n += pb_frame_encode(two + n, sizeof(two) - n, 2, PB_GPIO_READ, (const uint8_t *)"\x03", 1);

    static pb_reader_t r;
    size_t used = 0;
    int got = 0;
    size_t last = 0;
    for (size_t i = 0; i < 6 && got == 0; i++) {
        size_t u;
        got = pb_reader_feed(&r, two + i, 1, &u);
        last = i;
    }
    _check("fed a byte at a time: whole at its last byte", got == 1 && last == 5);
    _check("its sequence, command and payload",
        pb_frame_seq(&r) == 1 && pb_frame_cmd(&r) == PB_GPIO_WRITE && pb_frame_payload_len(&r) == 2
        && memcmp(pb_frame_payload(&r), "\x02\x01", 2) == 0);

    static pb_reader_t r2;
    got = pb_reader_feed(&r2, two, n, &used);
    _check("two frames in one call: the first, and how much of the data it took",
        got == 1 && used == 6 && pb_frame_seq(&r2) == 1);
    pb_reader_next(&r2);
    got = pb_reader_feed(&r2, two + used, n - used, &used);
    _check("then the second", got == 1 && pb_frame_seq(&r2) == 2 && pb_frame_cmd(&r2) == PB_GPIO_READ
        && pb_frame_payload_len(&r2) == 1 && pb_frame_payload(&r2)[0] == 3);

    static pb_reader_t r3;
    uint16_t big = PB_PAYLOAD_MAX + 3;
    uint8_t head[2] = { big & 0xff, big >> 8 };
    _check("a length over the largest payload: -1", pb_reader_feed(&r3, head, 2, &used) == -1);
    return _failed;
}
