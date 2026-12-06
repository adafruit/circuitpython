// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

// The GPIO edge interrupt, shared by the encoders and PulseIn.

#include "hardware/gpio.h"
#include "hardware/timer.h"

#include "bridge_fw.h"

// More edges than this in a millisecond (a 200 kHz signal) would leave no time for USB.
#define MAX_EDGES_PER_MS 400

static uint32_t _window_us, _count;
static volatile uint32_t _paused;       // pins whose interrupt is off until the next window

static void _edge(unsigned pin, uint32_t events) {
    (void)events;
    uint32_t now = time_us_32();
    if (now - _window_us >= 1000) {
        _window_us = now;
        _count = 0;
    }
    if (++_count > MAX_EDGES_PER_MS) {
        gpio_set_irq_enabled(pin, GPIO_IRQ_EDGE_RISE | GPIO_IRQ_EDGE_FALL, false);
        _paused |= 1u << pin;
        return;
    }
    if (pb_pulse_owns(pin)) {
        pb_pulse_edge(pin);
    } else if (pb_encoder_owns(pin)) {
        pb_encoder_edge(pin);
    }
}

void pb_edges_poll(void) {
    if (_paused == 0 || time_us_32() - _window_us < 1000) {
        return;
    }
    uint32_t paused = _paused;
    _paused = 0;
    for (unsigned pin = 0; pin < 32; pin++) {
        if (!(paused & (1u << pin))) {
            continue;
        }
        // A pin let go meanwhile stays off.
        if (pb_pulse_owns(pin)) {
            pb_pulse_resync(pin);
        } else if (pb_encoder_owns(pin)) {
            pb_encoder_resync(pin);
        } else {
            continue;
        }
        gpio_set_irq_enabled(pin, GPIO_IRQ_EDGE_RISE | GPIO_IRQ_EDGE_FALL, true);
    }
}

void pb_edges_init(void) {
    gpio_set_irq_callback(_edge);
    irq_set_enabled(IO_IRQ_BANK0, true);
}
