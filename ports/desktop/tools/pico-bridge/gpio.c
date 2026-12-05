// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

#include "hardware/gpio.h"

#include "bridge_fw.h"

uint32_t pb_bus_pins;

// Open drain has no hardware here: a high is the pin let go (an input).
static uint32_t _open_drain;

bool pb_pin_ok(uint8_t pin) {
    if (pin >= PB_PIN_COUNT) {
        return false;
    }
    #if PB_BOARD == PB_BOARD_PICO_W || PB_BOARD == PB_BOARD_PICO2_W
    if (pin == 23 || pin == 24 || pin == 25 || pin == 29) {
        return false;
    }
    #endif
    return true;
}

void pb_gpio_reset(uint32_t keep_mask) {
    for (uint8_t pin = 0; pin < PB_PIN_COUNT; pin++) {
        if (pb_pin_ok(pin) && !(keep_mask & (1u << pin))) {
            gpio_init(pin);
            gpio_disable_pulls(pin);
            _open_drain &= ~(1u << pin);
        }
    }
}

static void _write(uint8_t pin, bool level) {
    if (_open_drain & (1u << pin)) {
        gpio_put(pin, 0);
        gpio_set_dir(pin, !level);
    } else {
        gpio_put(pin, level);
    }
}

size_t pb_handle_gpio(uint8_t cmd, const uint8_t *in, size_t len, uint8_t *out) {
    if (cmd == PB_GPIO_READ_ALL) {
        uint32_t levels = gpio_get_all() & ((1u << PB_PIN_COUNT) - 1);
        out[0] = PB_OK;
        for (int i = 0; i < 4; i++) {
            out[1 + i] = levels >> (8 * i);
        }
        return 5;
    }
    size_t want = cmd == PB_GPIO_READ ? 1 : 2;
    if (len != want || (cmd != PB_GPIO_CONFIG && cmd != PB_GPIO_WRITE && cmd != PB_GPIO_READ)) {
        out[0] = len != want ? PB_BAD_ARG : PB_BAD_COMMAND;
        return 1;
    }
    uint8_t pin = in[0];
    if (!pb_pin_ok(pin)) {
        out[0] = PB_BAD_PIN;
        return 1;
    }
    if (pb_bus_pins & (1u << pin)) {
        out[0] = PB_PIN_IN_USE;
        return 1;
    }
    out[0] = PB_OK;
    switch (cmd) {
        case PB_GPIO_CONFIG: {
            uint8_t flags = in[1];
            uint8_t pull = (flags >> PB_GPIO_PULL_SHIFT) & 3;
            if (pull > PB_PULL_DOWN) {
                out[0] = PB_BAD_ARG;
                return 1;
            }
            gpio_init(pin);
            gpio_set_pulls(pin, pull == PB_PULL_UP, pull == PB_PULL_DOWN);
            if (flags & PB_GPIO_OPEN_DRAIN) {
                _open_drain |= 1u << pin;
            } else {
                _open_drain &= ~(1u << pin);
            }
            if (flags & PB_GPIO_OUTPUT) {
                if (_open_drain & (1u << pin)) {
                    _write(pin, true);
                } else {
                    gpio_set_dir(pin, GPIO_OUT);
                }
            }
            return 1;
        }
        case PB_GPIO_WRITE:
            _write(pin, in[1] != 0);
            return 1;
        default:
            out[1] = gpio_get(pin);
            return 2;
    }
}
