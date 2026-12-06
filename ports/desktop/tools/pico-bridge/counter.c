// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

// countio, as ports/raspberrypi counts: a PWM slice clocked by its channel B pin's edges, its
// wraps counted in the PWM interrupt.

#include "hardware/gpio.h"
#include "hardware/irq.h"
#include "hardware/pwm.h"
#include "hardware/sync.h"

#include "bridge_fw.h"

#define SLICES 8

static uint8_t _pin[SLICES] = { PB_NO_PIN, PB_NO_PIN, PB_NO_PIN, PB_NO_PIN, PB_NO_PIN, PB_NO_PIN, PB_NO_PIN, PB_NO_PIN };
static volatile uint32_t _wraps[SLICES];
static bool _irq_on;

static void _wrap(void) {
    uint32_t mask = pwm_get_irq_status_mask();
    for (uint8_t s = 0; s < SLICES; s++) {
        if (mask & (1u << s)) {
            pwm_clear_irq(s);
            _wraps[s]++;
        }
    }
}

static void _stop(uint8_t s) {
    pwm_set_enabled(s, false);
    pwm_set_irq_enabled(s, false);
    pwm_clear_irq(s);
    pwm_config cfg = pwm_get_default_config();
    pwm_init(s, &cfg, false);
    gpio_init(_pin[s]);
    pb_bus_pins &= ~(1u << _pin[s]);
    pb_pwm_release_slice(s);
    _pin[s] = PB_NO_PIN;
}

void pb_counter_off(void) {
    for (uint8_t s = 0; s < SLICES; s++) {
        if (_pin[s] != PB_NO_PIN) {
            _stop(s);
        }
    }
}

static uint32_t _count(uint8_t s) {
    uint32_t irq = save_and_disable_interrupts();
    uint32_t wraps = _wraps[s];
    uint16_t c = pwm_get_counter(s);
    // A wrap not yet taken by the interrupt: read again, after it.
    if (pwm_get_irq_status_mask() & (1u << s)) {
        wraps++;
        c = pwm_get_counter(s);
    }
    restore_interrupts(irq);
    return wraps * 65536u + c;
}

size_t pb_handle_counter(uint8_t cmd, const uint8_t *in, size_t len, uint8_t *out) {
    out[0] = PB_OK;
    if (len < 1 || in[0] >= PB_PIN_COUNT) {
        out[0] = len < 1 ? PB_BAD_ARG : PB_BAD_PIN;
        return 1;
    }
    uint8_t pin = in[0];
    uint8_t s = pin / 2 % SLICES;
    switch (cmd) {
        case PB_COUNT_START: {
            if (len != 3) {
                out[0] = PB_BAD_ARG;
                return 1;
            }
            uint8_t edge = in[1], pull = in[2];
            if (!pb_pin_ok(pin) || pin % 2 != 1) {
                out[0] = PB_BAD_PIN;
                return 1;
            }
            if (edge > 1 || pull > PB_PULL_DOWN) {
                out[0] = PB_BAD_ARG;
                return 1;
            }
            if (_pin[s] != PB_NO_PIN || !pb_pin_free(pin) || !pb_pwm_claim_slice(s)) {
                out[0] = PB_PIN_IN_USE;
                return 1;
            }
            if (!_irq_on) {
                irq_set_exclusive_handler(PWM_DEFAULT_IRQ_NUM(), _wrap);
                irq_set_enabled(PWM_DEFAULT_IRQ_NUM(), true);
                _irq_on = true;
            }
            _pin[s] = pin;
            _wraps[s] = 0;
            pb_bus_pins |= 1u << pin;
            pwm_config cfg = pwm_get_default_config();
            pwm_config_set_clkdiv_mode(&cfg, edge == 0 ? PWM_DIV_B_RISING : PWM_DIV_B_FALLING);
            pwm_init(s, &cfg, false);
            pwm_set_counter(s, 0);
            gpio_set_function(pin, GPIO_FUNC_PWM);
            gpio_set_pulls(pin, pull == PB_PULL_UP, pull == PB_PULL_DOWN);
            pwm_clear_irq(s);
            pwm_set_irq_enabled(s, true);
            pwm_set_enabled(s, true);
            return 1;
        }
        case PB_COUNT_READ: {
            if (_pin[s] != pin) {
                out[0] = PB_BAD_ARG;
                return 1;
            }
            uint32_t n = _count(s);
            for (int i = 0; i < 4; i++) {
                out[1 + i] = n >> (8 * i);
            }
            return 5;
        }
        case PB_COUNT_STOP:
            if (_pin[s] == pin) {
                _stop(s);
            }
            return 1;
        default:
            out[0] = PB_BAD_COMMAND;
            return 1;
    }
}
