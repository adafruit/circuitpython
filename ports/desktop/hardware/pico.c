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

#include "py/mperrno.h"
#include "supervisor/port.h"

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
// The bridge has one bus of each kind: whether it is in use, and the SPI settings it has.
static bool _i2c_open, _spi_open;
static uint32_t _i2c_hz;
static uint8_t _spi_sent[6];            // sck, mosi, miso, mode, bits, valid
static uint32_t _spi_sent_hz, _spi_actual_hz;

void pico_bridge_choose(const char *serial) {
    _chosen = serial;
}

uint8_t pico_bridge_board(void) {
    return _board;
}

// Looked up before the bridge is opened (Bluetooth starts first): the CDC 1 of the chosen bridge,
// or of the only one plugged in. Only W boards have it.
const char *pico_bridge_ble_path(void) {
    serial_host_usb_t found[8];
    int n = serial_host_list_usb(PB_VID, PB_PID, PB_BLE_INTERFACE, found, 8);
    _ble_path[0] = '\0';
    for (int i = 0; i < n; i++) {
        if (_chosen != NULL ? strcmp(found[i].serial, _chosen) == 0 : n == 1) {
            snprintf(_ble_path, sizeof(_ble_path), "%s", found[i].path);
        }
    }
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

// How long a reply may take: REPLY_MS, plus twice the longest transfer at the buses' clocks.
static int _reply_ms(void) {
    uint32_t ms = REPLY_MS;
    if (_spi_open && _spi_actual_hz > 0) {
        ms += (uint32_t)(2ull * PB_PAYLOAD_MAX * 8 * 1000 / _spi_actual_hz);
    }
    if (_i2c_open && _i2c_hz > 0) {
        ms += (uint32_t)(2ull * PB_PAYLOAD_MAX * 9 * 1000 / _i2c_hz);
    }
    return (int)ms;
}

// The replies to the unwaited requests: each must be OK.
static bool _drain(unsigned keep) {
    while (_unanswered > keep) {
        uint8_t seq = (uint8_t)(_seq - _unanswered + 1);
        if (!_reply(_reply_ms(), seq)) {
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
    return _request(cmd, payload, len, reply, cap, got, _reply_ms());
}

// HELLO's reply, skipping anything left over from an earlier session until the deadline.
static bool _hello(uint8_t *reply, size_t cap, size_t *got) {
    if (!_send(PB_HELLO, NULL, 0)) {
        return false;
    }
    uint64_t end = port_get_raw_ticks(NULL) + HELLO_MS * 1024 / 1000;
    for (;;) {
        uint64_t now = port_get_raw_ticks(NULL);
        if (now >= end) {
            return false;
        }
        if (!_next_frame((int)((end - now) * 1000 / 1024) + 1)) {
            continue;
        }
        if (pb_frame_seq(&_reader) == _seq && pb_frame_cmd(&_reader) == PB_HELLO && pb_frame_payload_len(&_reader) > 0) {
            break;
        }
    }
    _unanswered = 0;
    size_t n = pb_frame_payload_len(&_reader);
    n = n > cap ? cap : n;
    memcpy(reply, pb_frame_payload(&_reader), n);
    *got = n;
    return true;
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
    if (!_hello(hello, sizeof(hello), &got) || got < 7 || hello[0] != PB_OK) {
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
    // RESET turns the bridge's buses off.
    _i2c_open = _spi_open = false;
    _spi_sent[5] = 0;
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

static void _put32(uint8_t *out, uint32_t value) {
    for (int i = 0; i < 4; i++) {
        out[i] = value >> (8 * i);
    }
}

static uint32_t _get32(const uint8_t *in) {
    return in[0] | in[1] << 8 | in[2] << 16 | (uint32_t)in[3] << 24;
}

static int _status_errno(uint8_t status) {
    return status == PB_NACK ? -MP_ENODEV : status == PB_TIMEOUT ? -MP_ETIMEDOUT : -MP_EIO;
}

// I2C: one bus on the pins the program picks (SDA even, SCL odd, of the same block).
static uint8_t _i2c_pins[2];

static bool _i2c_use_pins(uint8_t scl, uint8_t sda) {
    if (_i2c_open) {
        // The bridge has one I2C bus: a second one would move the first to these pins.
        return false;
    }
    _i2c_pins[0] = scl;
    _i2c_pins[1] = sda;
    return _pin_ok(scl) && _pin_ok(sda) && sda % 2 == 0 && scl % 2 == 1 && sda / 2 % 2 == scl / 2 % 2;
}

static bool _i2c_construct(uint32_t frequency, uint32_t *actual_hz) {
    uint8_t req[6] = { _i2c_pins[0], _i2c_pins[1] };
    _put32(req + 2, frequency);
    uint8_t reply[5];
    size_t got;
    if (!pico_bridge_request(PB_I2C_CONFIG, req, sizeof(req), reply, sizeof(reply), &got)) {
        return false;
    }
    if (reply[0] != PB_OK || got < 5) {
        snprintf(desktop_bus_error, sizeof(desktop_bus_error), "the Pico refused I2C on GP%d/GP%d", _i2c_pins[0], _i2c_pins[1]);
        return false;
    }
    *actual_hz = _get32(reply + 1);
    _i2c_hz = *actual_hz;
    _i2c_open = true;
    return true;
}

static void _i2c_deinit(void) {
    uint8_t status;
    pico_bridge_request(PB_I2C_DEINIT, NULL, 0, &status, 1, NULL);
    _i2c_open = false;
}

static int _i2c_write(uint16_t address, const uint8_t *data, size_t len, bool stop) {
    static uint8_t req[PB_PAYLOAD_MAX];
    if (len > PB_PAYLOAD_MAX - 2) {
        return -MP_EINVAL;
    }
    req[0] = (uint8_t)address;
    req[1] = stop;
    if (len > 0) {
        memcpy(req + 2, data, len);
    }
    uint8_t status;
    if (!pico_bridge_request(PB_I2C_WRITE, req, 2 + len, &status, 1, NULL)) {
        return -MP_EIO;
    }
    return status == PB_OK ? 0 : _status_errno(status);
}

static int _i2c_read(uint16_t address, uint8_t *data, size_t len) {
    static uint8_t reply[PB_PAYLOAD_MAX];
    if (len > PB_PAYLOAD_MAX - 1) {
        return -MP_EINVAL;
    }
    uint8_t req[3] = { (uint8_t)address, len & 0xff, len >> 8 };
    size_t got;
    if (!pico_bridge_request(PB_I2C_READ, req, sizeof(req), reply, sizeof(reply), &got)) {
        return -MP_EIO;
    }
    if (reply[0] != PB_OK) {
        return _status_errno(reply[0]);
    }
    if (got != 1 + len) {
        return -MP_EIO;
    }
    memcpy(data, reply + 1, len);
    return 0;
}

static const desktop_i2c_ops_t _i2c_ops = {
    .scl = DESKTOP_BUS_CHOSEN_PIN,
    .sda = DESKTOP_BUS_CHOSEN_PIN,
    .construct = _i2c_construct,
    .deinit = _i2c_deinit,
    .write = _i2c_write,
    .read = _i2c_read,
    .use_pins = _i2c_use_pins,
};

// SPI: one bus on the pins the program picks (GPn: n % 4 is 0 MISO, 2 SCK, 3 MOSI; one block).
static uint8_t _spi_pins[3];

static bool _spi_role_ok(uint8_t pin, uint8_t role, uint8_t block) {
    return pin == PB_NO_PIN || (_pin_ok(pin) && pin % 4 == role && pin / 8 % 2 == block);
}

static bool _spi_use_pins(uint8_t sck, uint8_t mosi, uint8_t miso) {
    if (_spi_open) {
        // The bridge has one SPI bus: a second one would move the first to these pins.
        return false;
    }
    _spi_pins[0] = sck;
    _spi_pins[1] = mosi;
    _spi_pins[2] = miso;
    uint8_t block = sck / 8 % 2;
    return _spi_role_ok(sck, 2, block) && _spi_role_ok(mosi, 3, block) && _spi_role_ok(miso, 0, block);
}

static bool _spi_construct(bool has_mosi, bool has_miso) {
    (void)has_mosi;
    (void)has_miso;
    return !_lost;
}

static desktop_spi_result_t _spi_configure(uint32_t hz, uint8_t polarity, uint8_t phase, uint8_t bits, uint32_t *actual_hz) {
    if (bits != 8) {
        return DESKTOP_SPI_BAD_BITS;
    }
    uint8_t req[9] = { _spi_pins[0], _spi_pins[1], _spi_pins[2] };
    _put32(req + 3, hz);
    req[7] = (uint8_t)(polarity << 1 | phase);
    req[8] = bits;
    // Displays and SPIDevice configure before every transfer: the same settings again change
    // nothing, so they are not sent (sending them would wait for every write still on its way).
    uint8_t sent[6] = { req[0], req[1], req[2], req[7], req[8], 1 };
    if (_spi_open && hz == _spi_sent_hz && memcmp(sent, _spi_sent, sizeof(sent)) == 0) {
        *actual_hz = _spi_actual_hz;
        return DESKTOP_SPI_OK;
    }
    uint8_t reply[5];
    size_t got;
    if (!pico_bridge_request(PB_SPI_CONFIG, req, sizeof(req), reply, sizeof(reply), &got)) {
        return DESKTOP_SPI_FAILED;
    }
    if (reply[0] != PB_OK || got < 5) {
        snprintf(desktop_bus_error, sizeof(desktop_bus_error), "the Pico refused these SPI settings (status %d)", reply[0]);
        return DESKTOP_SPI_FAILED;
    }
    *actual_hz = _get32(reply + 1);
    memcpy(_spi_sent, sent, sizeof(sent));
    _spi_sent_hz = hz;
    _spi_actual_hz = *actual_hz;
    _spi_open = true;
    return DESKTOP_SPI_OK;
}

static void _spi_deinit(void) {
    uint8_t status;
    pico_bridge_request(PB_SPI_DEINIT, NULL, 0, &status, 1, NULL);
    _spi_open = false;
    _spi_sent[5] = 0;
}

// Writes go out in frames without waiting; a transfer that reads waits for each frame's bytes.
static bool _spi_transfer(const uint8_t *out, uint8_t fill, uint8_t *in, size_t len) {
    static uint8_t buf[PB_PAYLOAD_MAX];
    while (len > 0) {
        if (in == NULL) {
            size_t n = len < PB_PAYLOAD_MAX ? len : PB_PAYLOAD_MAX;
            const uint8_t *data = out;
            if (data == NULL) {
                memset(buf, fill, n);
                data = buf;
            }
            if (!pico_bridge_send(PB_SPI_WRITE, data, n)) {
                return false;
            }
            if (out != NULL) {
                out += n;
            }
            len -= n;
            continue;
        }
        size_t n = len < PB_PAYLOAD_MAX - 3 ? len : PB_PAYLOAD_MAX - 3;
        buf[0] = fill;
        buf[1] = n & 0xff;
        buf[2] = n >> 8;
        if (out != NULL) {
            memcpy(buf + 3, out, n);
        }
        static uint8_t reply[PB_PAYLOAD_MAX];
        size_t got;
        if (!pico_bridge_request(PB_SPI_TRANSFER, buf, out != NULL ? 3 + n : 3, reply, sizeof(reply), &got)) {
            return false;
        }
        if (reply[0] != PB_OK || got != 1 + n) {
            _set_lost("an SPI transfer it could not do");
            return false;
        }
        memcpy(in, reply + 1, n);
        in += n;
        if (out != NULL) {
            out += n;
        }
        len -= n;
    }
    return true;
}

static const desktop_spi_ops_t _spi_ops = {
    .sck = DESKTOP_BUS_CHOSEN_PIN,
    .mosi = DESKTOP_BUS_CHOSEN_PIN,
    .miso = DESKTOP_BUS_CHOSEN_PIN,
    .construct = _spi_construct,
    .deinit = _spi_deinit,
    .configure = _spi_configure,
    .transfer = _spi_transfer,
    .use_pins = _spi_use_pins,
};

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
    .i2c = &_i2c_ops,
    .spi = &_spi_ops,
};
