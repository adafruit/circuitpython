// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

// pulseio.PulseIn: one pin, the time between its edges in microseconds, from the GPIO interrupt
// into a ring the host empties.

#include "hardware/gpio.h"
#include "hardware/sync.h"
#include "hardware/timer.h"
#include "pico/time.h"

#include "bridge_fw.h"

#define RING 1024

static uint8_t _pin = PB_NO_PIN;
static uint16_t _ring[RING];
static volatile uint16_t _head, _tail;  // written at head (interrupt), read at tail
static uint32_t _last_us;
static bool _started;                   // an edge has come since the start
static bool _idle;                      // the level between pulses
static bool _level;                     // the level after the last edge taken

bool pb_pulse_owns(unsigned pin) {
    return _pin != PB_NO_PIN && pin == _pin;
}

// The line is now at level: one duration ends (the first change, away from idle, only starts).
// Each duration taken is one change of level, so they alternate away from idle and back.
static void _changed(bool level, uint32_t now) {
    if (level == _level) {
        return;
    }
    _level = level;
    if (_started) {
        uint32_t d = now - _last_us;
        uint16_t next = (_head + 1) % RING;
        if (next != _tail) {
            _ring[_head] = d > 0xffff ? 0xffff : (uint16_t)d;
            _head = next;
        }
    }
    _started = true;
    _last_us = now;
}

void pb_pulse_edge(unsigned pin) {
    // Edges too close for the interrupt come as one: an unchanged level is a pulse missed whole.
    _changed(gpio_get(pin), time_us_32());
}

void pb_pulse_resync(unsigned pin) {
    // The interrupt was off: the level it missed ends a duration of about the time since.
    uint32_t irq = save_and_disable_interrupts();
    _changed(gpio_get(pin), time_us_32());
    restore_interrupts(irq);
}

void pb_pulse_off(void) {
    if (_pin == PB_NO_PIN) {
        return;
    }
    gpio_set_irq_enabled(_pin, GPIO_IRQ_EDGE_RISE | GPIO_IRQ_EDGE_FALL, false);
    gpio_init(_pin);
    pb_bus_pins &= ~(1u << _pin);
    _pin = PB_NO_PIN;
    _head = _tail = 0;
}

size_t pb_handle_pulse(uint8_t cmd, const uint8_t *in, size_t len, uint8_t *out) {
    out[0] = PB_OK;
    switch (cmd) {
        case PB_PULSE_IN_START: {
            if (len != 4) {
                out[0] = PB_BAD_ARG;
                return 1;
            }
            uint8_t pin = in[0];
            bool idle = in[1] != 0;
            uint16_t trigger = in[2] | in[3] << 8;
            if (!pb_pin_ok(pin)) {
                out[0] = PB_BAD_PIN;
                return 1;
            }
            // The same pin again is a resume: the pin stays, the ring keeps what it has.
            if (pin != _pin && (_pin != PB_NO_PIN || !pb_pin_free(pin))) {
                out[0] = PB_PIN_IN_USE;
                return 1;
            }
            if (pin == _pin) {
                gpio_set_irq_enabled(pin, GPIO_IRQ_EDGE_RISE | GPIO_IRQ_EDGE_FALL, false);
            }
            gpio_init(pin);
            if (trigger > 0) {
                // A pulse away from the idle level, the way a sensor is asked to answer.
                gpio_put(pin, !idle);
                gpio_set_dir(pin, GPIO_OUT);
                busy_wait_us(trigger);
                gpio_set_dir(pin, GPIO_IN);
            }
            gpio_set_pulls(pin, idle, !idle);
            _pin = pin;
            _idle = idle;
            _level = idle;
            _started = false;
            pb_bus_pins |= 1u << pin;
            gpio_set_irq_enabled(pin, GPIO_IRQ_EDGE_RISE | GPIO_IRQ_EDGE_FALL, true);
            return 1;
        }
        case PB_PULSE_IN_READ: {
            if (len != 2) {
                out[0] = PB_BAD_ARG;
                return 1;
            }
            size_t most = in[0] | in[1] << 8;
            size_t n = 0;
            while (_tail != _head && n < most && 1 + 2 * (n + 1) <= PB_PAYLOAD_MAX) {
                uint16_t d = _ring[_tail];
                _tail = (_tail + 1) % RING;
                out[1 + 2 * n] = d & 0xff;
                out[2 + 2 * n] = d >> 8;
                n++;
            }
            return 1 + 2 * n;
        }
        case PB_PULSE_IN_STOP:
            pb_pulse_off();
            return 1;
        default:
            out[0] = PB_BAD_COMMAND;
            return 1;
    }
}
