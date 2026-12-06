// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

// onewireio: a reset and single bits on any free pin, timed here (shared-module/onewireio's
// timing); the pin needs a pull-up, as on a board.

#include "hardware/gpio.h"
#include "hardware/sync.h"
#include "hardware/timer.h"

#include "bridge_fw.h"

static void _low(uint8_t pin) {
    gpio_put(pin, 0);
    gpio_set_dir(pin, GPIO_OUT);
}

static void _release(uint8_t pin) {
    gpio_set_dir(pin, GPIO_IN);
}

size_t pb_handle_onewire(uint8_t cmd, const uint8_t *in, size_t len, uint8_t *out) {
    out[0] = PB_OK;
    if (cmd > PB_ONEWIRE_WRITE_BIT) {
        out[0] = PB_BAD_COMMAND;
        return 1;
    }
    if (len != (cmd == PB_ONEWIRE_WRITE_BIT ? 3u : 2u)) {
        out[0] = PB_BAD_ARG;
        return 1;
    }
    // Out of spec, asked for by the board file: the Pico's own ~50 kOhm pull-up rises too slowly
    // for a sample at 12 us, so the read samples at 25 us, while a DS18B20 still holds a 0.
    bool weak = in[len - 1] & PB_ONEWIRE_INTERNAL_PULLUP;
    unsigned sample = weak ? 19 : 6;
    uint8_t pin = in[0];
    if (!pb_pin_free(pin)) {
        out[0] = pb_pin_ok(pin) ? PB_PIN_IN_USE : PB_BAD_PIN;
        return 1;
    }
    if (weak) {
        gpio_pull_up(pin);
    }
    // Interrupts are off only where a late step would misread the line: a longer reset low or gap
    // between slots is within the spec, and PulseIn, the encoders and the UARTs keep their timing.
    switch (cmd) {
        case PB_ONEWIRE_RESET: {
            _low(pin);
            busy_wait_us(480);
            uint32_t irq = save_and_disable_interrupts();
            _release(pin);
            busy_wait_us(70);
            bool value = gpio_get(pin);
            restore_interrupts(irq);
            busy_wait_us(410);
            bool idle = gpio_get(pin);
            out[1] = value || !idle;
            out[2] = !idle;                 // no pull-up, or a short to ground
            return 3;
        }
        case PB_ONEWIRE_READ_BIT: {
            uint32_t irq = save_and_disable_interrupts();
            _low(pin);
            busy_wait_us(6);
            _release(pin);
            busy_wait_us(sample);
            bool value = gpio_get(pin);
            restore_interrupts(irq);
            busy_wait_us(61 - sample);
            out[1] = value;
            return 2;
        }
        default:                        // PB_ONEWIRE_WRITE_BIT
        {
            bool bit = in[1] != 0;
            uint32_t irq = save_and_disable_interrupts();
            _low(pin);
            busy_wait_us(bit ? 6 : 60);
            _release(pin);
            restore_interrupts(irq);
            busy_wait_us(bit ? 64 : 10);
            return 1;
        }
    }
}
