// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

// The GPIO edge interrupt, shared by the encoders and PulseIn.

#include "hardware/gpio.h"

#include "bridge_fw.h"

static void _edge(unsigned pin, uint32_t events) {
    (void)events;
    if (pb_pulse_owns(pin)) {
        pb_pulse_edge(pin);
    } else if (pb_encoder_owns(pin)) {
        pb_encoder_edge(pin);
    }
}

void pb_edges_init(void) {
    gpio_set_irq_callback(_edge);
    irq_set_enabled(IO_IRQ_BANK0, true);
}
