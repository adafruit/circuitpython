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
    if (cmd > PB_OW_WRITE_BIT) {
        out[0] = PB_BAD_COMMAND;
        return 1;
    }
    if (len != (cmd == PB_OW_WRITE_BIT ? 2u : 1u)) {
        out[0] = PB_BAD_ARG;
        return 1;
    }
    uint8_t pin = in[0];
    if (!pb_pin_free(pin)) {
        out[0] = pb_pin_ok(pin) ? PB_PIN_IN_USE : PB_BAD_PIN;
        return 1;
    }
    // Interrupts are off only where a late step would misread the line: a longer reset low or gap
    // between slots is within the spec, and PulseIn, the encoders and the UARTs keep their timing.
    switch (cmd) {
        case PB_OW_RESET: {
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
            return 2;
        }
        case PB_OW_READ_BIT: {
            uint32_t irq = save_and_disable_interrupts();
            _low(pin);
            busy_wait_us(6);
            _release(pin);
            busy_wait_us(6);
            bool value = gpio_get(pin);
            restore_interrupts(irq);
            busy_wait_us(55);
            out[1] = value;
            return 2;
        }
        default:                        // PB_OW_WRITE_BIT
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
