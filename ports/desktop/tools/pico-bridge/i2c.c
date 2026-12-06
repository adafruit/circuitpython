// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

#include "hardware/gpio.h"
#include "hardware/i2c.h"
#include "hardware/timer.h"

#include "bridge_fw.h"

static i2c_inst_t *_bus;
static uint8_t _scl, _sda;
static uint32_t _hz;

// A deadline for a transfer of len bytes: twice its time on the wire (9 clocks a byte), plus 10 ms.
static uint32_t _timeout_us(size_t len) {
    return 10000 + (uint32_t)(2ull * (len + 1) * 9 * 1000000 / _hz);
}

void pb_i2c_off(void) {
    if (_bus == NULL) {
        return;
    }
    i2c_deinit(_bus);
    gpio_init(_scl);
    gpio_init(_sda);
    pb_bus_pins &= ~((1u << _scl) | (1u << _sda));
    _bus = NULL;
}

// GPn carries I2C(n / 2 % 2): SDA on an even pin, SCL on an odd one.
static bool _pins_ok(uint8_t scl, uint8_t sda) {
    return pb_pin_ok(scl) && pb_pin_ok(sda) && (sda % 2) == 0 && (scl % 2) == 1
           && (sda / 2 % 2) == (scl / 2 % 2);
}

// The block cannot send a write of no bytes, a scan's probe: as ports/raspberrypi does, the pins
// are bit-banged for it (open drain, the pull-ups high), then given back to the block, SCL first.
static void _line(uint8_t pin, bool high) {
    gpio_set_dir(pin, high ? GPIO_IN : GPIO_OUT);
}

static bool _scl_high(uint32_t half_us) {
    _line(_scl, true);
    // A device may hold SCL low (clock stretching), up to a millisecond here.
    for (int i = 0; i < 1000 && !gpio_get(_scl); i++) {
        busy_wait_us(1);
    }
    busy_wait_us(half_us);
    return gpio_get(_scl);
}

static int _probe(uint8_t addr) {
    uint32_t half_us = 500000 / _hz + 1;
    gpio_put(_scl, 0);
    gpio_put(_sda, 0);
    _line(_scl, true);
    _line(_sda, true);
    gpio_set_function(_scl, GPIO_FUNC_SIO);
    gpio_set_function(_sda, GPIO_FUNC_SIO);
    int r = PICO_ERROR_GENERIC;
    if (_scl_high(half_us) && gpio_get(_sda)) {
        _line(_sda, false);                     // start
        busy_wait_us(half_us);
        _line(_scl, false);
        uint8_t byte = (uint8_t)(addr << 1);    // write
        bool ok = true;
        for (int i = 7; i >= 0 && ok; i--) {
            _line(_sda, (byte >> i) & 1);
            busy_wait_us(half_us);
            ok = _scl_high(half_us);
            _line(_scl, false);
        }
        _line(_sda, true);                      // the device's ACK
        busy_wait_us(half_us);
        bool ack = ok && _scl_high(half_us) && !gpio_get(_sda);
        _line(_scl, false);
        _line(_sda, false);                     // stop
        busy_wait_us(half_us);
        _scl_high(half_us);
        _line(_sda, true);
        busy_wait_us(half_us);
        r = ack ? 0 : PICO_ERROR_GENERIC;
    }
    gpio_set_function(_scl, GPIO_FUNC_I2C);
    gpio_set_function(_sda, GPIO_FUNC_I2C);
    return r;
}

static uint8_t _status(int r) {
    return r == PICO_ERROR_TIMEOUT ? PB_TIMEOUT : PB_NACK;
}

size_t pb_handle_i2c(uint8_t cmd, const uint8_t *in, size_t len, uint8_t *out) {
    out[0] = PB_OK;
    switch (cmd) {
        case PB_I2C_CONFIG: {
            if (len != 6) {
                out[0] = PB_BAD_ARG;
                return 1;
            }
            uint8_t scl = in[0], sda = in[1];
            uint32_t hz = in[2] | in[3] << 8 | in[4] << 16 | (uint32_t)in[5] << 24;
            // Checked before the bus in use is turned off, so a refused request leaves it working.
            uint32_t own = _bus != NULL ? (1u << _scl) | (1u << _sda) : 0;
            uint32_t others = pb_bus_pins & ~own;
            if (!_pins_ok(scl, sda) || (others & ((1u << scl) | (1u << sda)))) {
                out[0] = _pins_ok(scl, sda) ? PB_PIN_IN_USE : PB_BAD_PIN;
                return 1;
            }
            if (hz == 0) {
                out[0] = PB_BAD_ARG;
                return 1;
            }
            pb_i2c_off();
            _bus = (sda / 2 % 2) ? i2c1 : i2c0;
            _scl = scl;
            _sda = sda;
            uint32_t actual = i2c_init(_bus, hz);
            _hz = actual;
            gpio_set_function(scl, GPIO_FUNC_I2C);
            gpio_set_function(sda, GPIO_FUNC_I2C);
            gpio_pull_up(scl);
            gpio_pull_up(sda);
            pb_bus_pins |= (1u << scl) | (1u << sda);
            for (int i = 0; i < 4; i++) {
                out[1 + i] = actual >> (8 * i);
            }
            return 5;
        }
        case PB_I2C_WRITE: {
            if (_bus == NULL || len < 2) {
                out[0] = PB_BAD_ARG;
                return 1;
            }
            int r;
            if (len == 2) {
                // A read instead would miss a device that NACKs reads without a command (an SHT40).
                r = _probe(in[0]);
            } else {
                r = i2c_write_timeout_us(_bus, in[0], in + 2, len - 2, in[1] == 0, _timeout_us(len - 2));
            }
            if (r < 0) {
                out[0] = _status(r);
            }
            return 1;
        }
        case PB_I2C_READ: {
            size_t want = len == 3 ? (size_t)(in[1] | in[2] << 8) : 0;
            if (_bus == NULL || len != 3) {
                out[0] = PB_BAD_ARG;
                return 1;
            }
            if (want > PB_PAYLOAD_MAX - 1) {
                out[0] = PB_TOO_LONG;
                return 1;
            }
            if (want == 0) {
                return 1;
            }
            int r = i2c_read_timeout_us(_bus, in[0], out + 1, want, false, _timeout_us(want));
            if (r < 0) {
                out[0] = _status(r);
                return 1;
            }
            return 1 + want;
        }
        case PB_I2C_DEINIT:
            pb_i2c_off();
            return 1;
        default:
            out[0] = PB_BAD_COMMAND;
            return 1;
    }
}
