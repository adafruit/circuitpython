// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

// rotaryio: up to four quadrature encoders, counted in quarter steps from GPIO edges.

#include "hardware/gpio.h"
#include "hardware/sync.h"

#include "bridge_fw.h"

#define ENCODERS 4

typedef struct {
    uint8_t a, b;                       // PB_NO_PIN: a free slot
    uint8_t state;                      // a << 1 | b
    volatile int32_t count;
} encoder_t;

static encoder_t _enc[ENCODERS] = {
    { PB_NO_PIN, PB_NO_PIN }, { PB_NO_PIN, PB_NO_PIN }, { PB_NO_PIN, PB_NO_PIN }, { PB_NO_PIN, PB_NO_PIN },
};
static uint32_t _pins;

// The step from one a,b state to the next: +1, -1, or 0 (none, or a missed one).
static const int8_t _step[16] = { 0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0 };

static uint8_t _read(const encoder_t *e) {
    return (uint8_t)(gpio_get(e->a) << 1 | gpio_get(e->b));
}

bool pb_encoder_owns(unsigned pin) {
    return pin < 32 && (_pins & (1u << pin));
}

void pb_encoder_edge(unsigned pin) {
    for (int i = 0; i < ENCODERS; i++) {
        encoder_t *e = &_enc[i];
        if (e->a == pin || e->b == pin) {
            uint8_t now = _read(e);
            e->count += _step[e->state << 2 | now];
            e->state = now;
        }
    }
}

void pb_encoder_resync(unsigned pin) {
    uint32_t irq = save_and_disable_interrupts();
    for (int i = 0; i < ENCODERS; i++) {
        encoder_t *e = &_enc[i];
        if (e->a == pin || e->b == pin) {
            e->state = _read(e);
        }
    }
    restore_interrupts(irq);
}

static void _stop(encoder_t *e) {
    uint8_t pins[2] = { e->a, e->b };
    for (int i = 0; i < 2; i++) {
        gpio_set_irq_enabled(pins[i], GPIO_IRQ_EDGE_RISE | GPIO_IRQ_EDGE_FALL, false);
        gpio_init(pins[i]);
        _pins &= ~(1u << pins[i]);
        pb_bus_pins &= ~(1u << pins[i]);
    }
    e->a = e->b = PB_NO_PIN;
}

void pb_encoder_off(void) {
    for (int i = 0; i < ENCODERS; i++) {
        if (_enc[i].a != PB_NO_PIN) {
            _stop(&_enc[i]);
        }
    }
}

static encoder_t *_find(uint8_t a) {
    for (int i = 0; i < ENCODERS; i++) {
        if (_enc[i].a == a) {
            return &_enc[i];
        }
    }
    return NULL;
}

size_t pb_handle_encoder(uint8_t cmd, const uint8_t *in, size_t len, uint8_t *out) {
    out[0] = PB_OK;
    if (cmd == PB_ENCODER_START) {
        if (len != 2) {
            out[0] = PB_BAD_ARG;
            return 1;
        }
        uint8_t a = in[0], b = in[1];
        if (!pb_pin_ok(a) || !pb_pin_ok(b) || a == b) {
            out[0] = PB_BAD_PIN;
            return 1;
        }
        encoder_t *e = _find(PB_NO_PIN);
        if (!pb_pin_free(a) || !pb_pin_free(b) || e == NULL) {
            out[0] = PB_PIN_IN_USE;
            return 1;
        }
        uint8_t pins[2] = { a, b };
        for (int i = 0; i < 2; i++) {
            gpio_init(pins[i]);
            gpio_pull_up(pins[i]);
        }
        e->a = a;
        e->b = b;
        e->count = 0;
        e->state = _read(e);
        _pins |= 1u << a | 1u << b;
        pb_bus_pins |= 1u << a | 1u << b;
        for (int i = 0; i < 2; i++) {
            gpio_set_irq_enabled(pins[i], GPIO_IRQ_EDGE_RISE | GPIO_IRQ_EDGE_FALL, true);
        }
        return 1;
    }
    if (cmd != PB_ENCODER_READ && cmd != PB_ENCODER_STOP) {
        out[0] = PB_BAD_COMMAND;
        return 1;
    }
    encoder_t *e = len == 1 && in[0] != PB_NO_PIN ? _find(in[0]) : NULL;
    if (e == NULL) {
        out[0] = PB_BAD_ARG;
        return 1;
    }
    if (cmd == PB_ENCODER_STOP) {
        _stop(e);
        return 1;
    }
    uint32_t count = (uint32_t)e->count;
    for (int i = 0; i < 4; i++) {
        out[1 + i] = count >> (8 * i);
    }
    return 5;
}
