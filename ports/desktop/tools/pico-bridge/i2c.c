// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

#include "hardware/gpio.h"
#include "hardware/i2c.h"

#include "bridge_fw.h"

#define TIMEOUT_US 100000

static i2c_inst_t *_bus;
static uint8_t _scl, _sda;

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
            pb_i2c_off();
            uint32_t others = pb_bus_pins;
            if (!_pins_ok(scl, sda) || (others & ((1u << scl) | (1u << sda)))) {
                out[0] = _pins_ok(scl, sda) ? PB_PIN_IN_USE : PB_BAD_PIN;
                return 1;
            }
            if (hz == 0) {
                out[0] = PB_BAD_ARG;
                return 1;
            }
            _bus = (sda / 2 % 2) ? i2c1 : i2c0;
            _scl = scl;
            _sda = sda;
            uint32_t actual = i2c_init(_bus, hz);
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
                // The block cannot send a write of no bytes: a one-byte read addresses the device instead.
                uint8_t ignored;
                r = i2c_read_timeout_us(_bus, in[0], &ignored, 1, false, TIMEOUT_US);
            } else {
                r = i2c_write_timeout_us(_bus, in[0], in + 2, len - 2, in[1] == 0, TIMEOUT_US);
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
            int r = i2c_read_timeout_us(_bus, in[0], out + 1, want, false, TIMEOUT_US);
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
