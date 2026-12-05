// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

// A Pico's pins through tools/pico-bridge: frames on its CDC 0 (protocol.h). Writes go out without
// waiting for their replies; every read waits, and reads the replies before its own first.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "frame.h"
#include "pico.h"
#include "serial_host.h"

#define REPLY_MS 2000                   // an SPI write of 4 KB at a slow clock is well inside this
#define HELLO_MS 300
#define MAX_UNANSWERED 32               // unwaited requests before their replies are read

static serial_host_t _port = { .handle = -1 };
static bool _open;
static bool _lost;
static const char *_chosen;             // --board pico=SERIAL
static uint8_t _board;
static uint8_t _seq;
static unsigned _unanswered;            // requests sent whose replies are not read yet
static pb_reader_t _reader;
static uint8_t _in[4096];
static size_t _in_len, _in_at;
static char _ble_path[64];

void pico_bridge_choose(const char *serial) {
    _chosen = serial;
}

uint8_t pico_bridge_board(void) {
    return _board;
}

const char *pico_bridge_ble_path(void) {
    return _ble_path[0] != '\0' ? _ble_path : NULL;
}

static bool _w_board(void) {
    return _board == PB_BOARD_PICO_W || _board == PB_BOARD_PICO2_W;
}

static void _set_lost(const char *why) {
    if (!_lost) {
        fprintf(stderr, "circuitpython: Pico bridge lost: %s\n", why);
    }
    _lost = true;
}

static bool _lost_now(void) {
    return _lost;
}

static bool _write_all(const uint8_t *data, size_t len) {
    while (len > 0) {
        int n = serial_host_write(&_port, data, len, REPLY_MS);
        if (n <= 0) {
            _set_lost("cannot write to it");
            return false;
        }
        data += n;
        len -= (size_t)n;
    }
    return true;
}

// The next reply frame into _reader; false after timeout_ms or a broken stream.
static bool _next_frame(int timeout_ms) {
    pb_reader_next(&_reader);
    for (;;) {
        if (_in_at < _in_len) {
            size_t used;
            int r = pb_reader_feed(&_reader, _in + _in_at, _in_len - _in_at, &used);
            _in_at += used;
            if (r == 1) {
                return true;
            }
            if (r < 0) {
                return false;
            }
        }
        int n = serial_host_read(&_port, _in, sizeof(_in), timeout_ms);
        if (n <= 0) {
            return false;
        }
        _in_len = (size_t)n;
        _in_at = 0;
    }
}

// The reply to the oldest request sent; false when none came or it is out of step.
static bool _reply(int timeout_ms, uint8_t expect_seq) {
    if (!_next_frame(timeout_ms)) {
        _set_lost("no answer");
        return false;
    }
    _unanswered--;
    if (pb_frame_seq(&_reader) != expect_seq || pb_frame_payload_len(&_reader) == 0) {
        _set_lost("an answer out of step");
        return false;
    }
    return true;
}

// The replies to the unwaited requests: each must be OK.
static bool _drain(unsigned keep) {
    while (_unanswered > keep) {
        uint8_t seq = (uint8_t)(_seq - _unanswered + 1);
        if (!_reply(REPLY_MS, seq)) {
            return false;
        }
        if (pb_frame_payload(&_reader)[0] != PB_OK) {
            _set_lost("a write it could not do");
            return false;
        }
    }
    return true;
}

static bool _send(uint8_t cmd, const uint8_t *payload, size_t len) {
    static uint8_t frame[PB_HEADER + PB_PAYLOAD_MAX];
    if (_lost || !_open) {
        return false;
    }
    if (_unanswered >= MAX_UNANSWERED && !_drain(0)) {
        return false;
    }
    size_t n = pb_frame_encode(frame, sizeof(frame), (uint8_t)(_seq + 1), cmd, payload, len);
    if (n == 0) {
        return false;
    }
    if (!_write_all(frame, n)) {
        return false;
    }
    _seq++;
    _unanswered++;
    return true;
}

bool pico_bridge_send(uint8_t cmd, const uint8_t *payload, size_t len) {
    return _send(cmd, payload, len);
}

static bool _request(uint8_t cmd, const uint8_t *payload, size_t len, uint8_t *reply, size_t cap, size_t *got, int timeout_ms) {
    if (!_send(cmd, payload, len) || !_drain(1) || !_reply(timeout_ms, _seq)) {
        return false;
    }
    size_t n = pb_frame_payload_len(&_reader);
    if (n > cap) {
        n = cap;
    }
    memcpy(reply, pb_frame_payload(&_reader), n);
    if (got != NULL) {
        *got = n;
    }
    return true;
}

bool pico_bridge_request(uint8_t cmd, const uint8_t *payload, size_t len, uint8_t *reply, size_t cap, size_t *got) {
    return _request(cmd, payload, len, reply, cap, got, REPLY_MS);
}

// Pins 0-28 are the board's; on a W board 23-25 belong to the radio.
static bool _pin_ok(uint8_t pin) {
    if (pin > 28) {
        return false;
    }
    return !(_w_board() && pin >= 23 && pin <= 25);
}

static const char *_uf2_hint(void) {
    return "flash pico-bridge-<board>.uf2 (pico, picow, pico2 or pico2w) from the desktop release";
}

static bool _find_port(char *path, size_t len, char *serial, size_t serial_len) {
    const char *forced = getenv("CIRCUITPY_PICO_BRIDGE");
    if (forced != NULL && forced[0] != '\0') {
        snprintf(path, len, "%s", forced);
        serial[0] = '\0';
        return true;
    }
    serial_host_usb_t found[8];
    int n = serial_host_list_usb(PB_VID, PB_PID, 0, found, 8);
    if (_chosen != NULL) {
        for (int i = 0; i < n; i++) {
            if (strcmp(found[i].serial, _chosen) == 0) {
                snprintf(path, len, "%s", found[i].path);
                snprintf(serial, serial_len, "%s", found[i].serial);
                return true;
            }
        }
        fprintf(stderr, "circuitpython: --board pico=%s: no Pico bridge with that serial number (--list-boards shows them)\n", _chosen);
        return false;
    }
    if (n == 0) {
        fprintf(stderr, "circuitpython: --board pico: no Pico bridge found (%s)\n", _uf2_hint());
        return false;
    }
    if (n > 1) {
        fprintf(stderr, "circuitpython: --board pico: %d Pico bridges are plugged in; pick one with --board pico=SERIAL:\n", n);
        for (int i = 0; i < n; i++) {
            fprintf(stderr, "  %s  (%s)\n", found[i].serial[0] ? found[i].serial : "-", found[i].path);
        }
        return false;
    }
    snprintf(path, len, "%s", found[0].path);
    snprintf(serial, serial_len, "%s", found[0].serial);
    return true;
}

static bool _backend_present(void) {
    serial_host_usb_t found[1];
    return getenv("CIRCUITPY_PICO_BRIDGE") != NULL || serial_host_list_usb(PB_VID, PB_PID, 0, found, 1) > 0;
}

static bool _backend_open(void) {
    if (_open) {
        return true;
    }
    char path[64], serial[32], err[256];
    if (!_find_port(path, sizeof(path), serial, sizeof(serial))) {
        return false;
    }
    if (!serial_host_open(&_port, path, err, sizeof(err))) {
        fprintf(stderr, "circuitpython: %s\n", err);
        return false;
    }
    serial_host_configure(&_port, 115200, 8, 'N', 1);
    serial_host_flush_input(&_port);
    _lost = false;
    _open = true;
    _seq = 0;
    _unanswered = 0;
    _in_len = _in_at = 0;
    pb_reader_next(&_reader);
    uint8_t hello[16];
    size_t got = 0;
    if (!_request(PB_HELLO, NULL, 0, hello, sizeof(hello), &got, HELLO_MS) || got < 7 || hello[0] != PB_OK) {
        fprintf(stderr, "circuitpython: --board pico: the Pico on %s runs other firmware (u2if?); %s\n", path, _uf2_hint());
        serial_host_close(&_port);
        _open = false;
        return false;
    }
    if (hello[1] != PB_VERSION) {
        fprintf(stderr, "circuitpython: --board pico: the bridge speaks version %d, this program %d; %s\n", hello[1], PB_VERSION, _uf2_hint());
        serial_host_close(&_port);
        _open = false;
        return false;
    }
    _board = hello[2];
    _ble_path[0] = '\0';
    serial_host_usb_t ble[8];
    int n = _w_board() && serial[0] != '\0' ? serial_host_list_usb(PB_VID, PB_PID, 2, ble, 8) : 0;
    for (int i = 0; i < n; i++) {
        if (strcmp(ble[i].serial, serial) == 0) {
            snprintf(_ble_path, sizeof(_ble_path), "%s", ble[i].path);
        }
    }
    uint8_t keep[4] = { 0 };
    uint8_t status;
    if (!pico_bridge_request(PB_RESET, keep, sizeof(keep), &status, 1, NULL)) {
        serial_host_close(&_port);
        _open = false;
        return false;
    }
    return true;
}

static void _backend_close(void) {
    if (!_open) {
        return;
    }
    if (!_lost) {
        uint8_t keep[4] = { 0 };
        uint8_t status;
        pico_bridge_request(PB_RESET, keep, sizeof(keep), &status, 1, NULL);
    }
    serial_host_close(&_port);
    _open = false;
}

static void _backend_reset(uint32_t keep_mask) {
    uint8_t keep[4] = { keep_mask, keep_mask >> 8, keep_mask >> 16, keep_mask >> 24 };
    uint8_t status;
    pico_bridge_request(PB_RESET, keep, sizeof(keep), &status, 1, NULL);
}

static digitalinout_result_t _backend_configure(uint8_t pin, bool output, bool open_drain, digitalio_pull_t pull) {
    uint8_t p = pull == PULL_UP ? PB_PULL_UP : pull == PULL_DOWN ? PB_PULL_DOWN : PB_PULL_NONE;
    uint8_t req[2] = { pin, (uint8_t)((output ? PB_GPIO_OUTPUT : 0) | (open_drain ? PB_GPIO_OPEN_DRAIN : 0) | p << PB_GPIO_PULL_SHIFT) };
    uint8_t status;
    if (pico_bridge_request(PB_GPIO_CONFIG, req, sizeof(req), &status, 1, NULL) && status != PB_OK) {
        _set_lost("a pin it would not set up");
    }
    return DIGITALINOUT_OK;
}

static bool _backend_write(uint8_t pin, bool value) {
    uint8_t req[2] = { pin, value };
    return pico_bridge_send(PB_GPIO_WRITE, req, sizeof(req));
}

static bool _backend_read(uint8_t pin, bool *level) {
    uint8_t req[1] = { pin };
    uint8_t reply[2];
    size_t got;
    if (!pico_bridge_request(PB_GPIO_READ, req, sizeof(req), reply, sizeof(reply), &got)) {
        return false;
    }
    if (got < 2 || reply[0] != PB_OK) {
        _set_lost("a pin it would not read");
        return false;
    }
    *level = reply[1] != 0;
    return true;
}

static void _backend_release(uint8_t pin) {
    _backend_configure(pin, false, false, PULL_NONE);
}

const desktop_pin_backend_t desktop_pico_backend = {
    .name = "Pico bridge",
    .present = _backend_present,
    .open = _backend_open,
    .close = _backend_close,
    .reset = _backend_reset,
    .configure = _backend_configure,
    .write = _backend_write,
    .read = _backend_read,
    .lost = _lost_now,
    .pin_ok = _pin_ok,
    .release = _backend_release,
};
