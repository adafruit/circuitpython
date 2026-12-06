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
static uint32_t _output;                // pins set up as outputs
// The last level written to each pin: a write may come before the pin is made an output, and the
// output must then start at that level.
static uint32_t _level;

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

bool pb_pin_free(uint8_t pin) {
    return pb_pin_ok(pin) && !(pb_bus_pins & (1u << pin));
}

void pb_gpio_reset(uint32_t keep_mask) {
    for (uint8_t pin = 0; pin < PB_PIN_COUNT; pin++) {
        if (pb_pin_ok(pin) && !(keep_mask & (1u << pin))) {
            gpio_init(pin);
            gpio_disable_pulls(pin);
            _open_drain &= ~(1u << pin);
            _output &= ~(1u << pin);
            _level &= ~(1u << pin);
        }
    }
}

static void _write(uint8_t pin, bool level) {
    uint32_t bit = 1u << pin;
    _level = level ? _level | bit : _level & ~bit;
    if (_open_drain & bit) {
        // Only an output lets go or pulls low; an input keeps the level for later.
        if (_output & bit) {
            gpio_put(pin, 0);
            gpio_set_dir(pin, !level);
        }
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
            uint32_t bit = 1u << pin;
            // Not gpio_init(): it would clear the level a write just set.
            gpio_set_function(pin, GPIO_FUNC_SIO);
            gpio_set_pulls(pin, pull == PB_PULL_UP, pull == PB_PULL_DOWN);
            _open_drain = (flags & PB_GPIO_OPEN_DRAIN) ? _open_drain | bit : _open_drain & ~bit;
            if (flags & PB_GPIO_OUTPUT) {
                _output |= bit;
                _write(pin, (_level & bit) != 0);
                if (!(_open_drain & bit)) {
                    gpio_set_dir(pin, GPIO_OUT);
                }
            } else {
                _output &= ~bit;
                gpio_set_dir(pin, GPIO_IN);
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
