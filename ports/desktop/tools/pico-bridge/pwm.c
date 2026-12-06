// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

// pwmio and PulseOut's carrier. Slice n / 2 % 8 drives GPn, channel n % 2. Two pins share a
// slice only at one fixed frequency, as ports/raspberrypi's pwmout_allocate() rules.

#include "hardware/clocks.h"
#include "hardware/gpio.h"
#include "hardware/pwm.h"
#include "hardware/timer.h"

#include "bridge_fw.h"

#define SLICES 8
#define MAX_TOP 65534                   // CC = TOP + 1 is then full on

static uint32_t _target_hz[SLICES];     // 0: the slice is off
static uint8_t _variable;               // slices one pin may retune
static uint8_t _channels[SLICES];       // bit 0 A, bit 1 B: in use
static uint16_t _top[SLICES];
static uint32_t _actual_hz[SLICES];
static uint32_t _pins;                  // pins running PWM

static uint8_t _slice(uint8_t pin) {
    return pin / 2 % SLICES;
}

static void _set_duty(uint8_t pin, uint16_t duty) {
    uint8_t s = _slice(pin);
    uint32_t cc;
    if (duty == 65535) {
        cc = (uint32_t)_top[s] + 1;
    } else {
        cc = ((uint32_t)duty * _top[s] + MAX_TOP / 2) / MAX_TOP;
        if (cc == 0 && duty != 0) {
            cc = 1;
        }
    }
    pwm_set_chan_level(s, pin % 2, (uint16_t)cc);
}

static uint32_t _set_frequency(uint8_t s, uint32_t hz) {
    uint32_t sys = clock_get_hz(clk_sys);
    _target_hz[s] = hz;
    if (hz <= sys / (1 << 16)) {
        // Slow: the divider (8.4 bits) keeps the whole duty resolution.
        uint64_t f16 = (uint64_t)sys / (1 << 12);
        uint64_t div16 = f16 / hz;
        if (f16 % hz >= hz / 2) {
            div16++;
        }
        if (div16 >= (1 << 12)) {
            div16 = (1 << 12) - 1;
        }
        _actual_hz[s] = (uint32_t)((f16 + div16 / 2) / div16);
        _top[s] = MAX_TOP;
        pwm_set_clkdiv_int_frac(s, (uint8_t)(div16 / 16), div16 % 16);
    } else {
        uint32_t top = sys / hz - 1;
        _actual_hz[s] = sys / (top + 1);
        _top[s] = top > MAX_TOP ? MAX_TOP : (uint16_t)top;
        pwm_set_clkdiv_int_frac(s, 1, 0);
    }
    pwm_set_wrap(s, _top[s]);
    return _actual_hz[s];
}

static void _stop(uint8_t pin) {
    uint8_t s = _slice(pin);
    pwm_set_chan_level(s, pin % 2, 0);
    _channels[s] &= ~(1u << (pin % 2));
    if (_channels[s] == 0) {
        pwm_set_enabled(s, false);
        _target_hz[s] = 0;
        _variable &= ~(1u << s);
    }
    gpio_init(pin);
    _pins &= ~(1u << pin);
    pb_bus_pins &= ~(1u << pin);
}

bool pb_pwm_claim_slice(uint8_t s) {
    if (_channels[s] != 0) {
        return false;
    }
    _channels[s] = 3;
    return true;
}

void pb_pwm_release_slice(uint8_t s) {
    _channels[s] = 0;
}

void pb_pwm_off(void) {
    for (uint8_t pin = 0; pin < PB_PIN_COUNT; pin++) {
        if (_pins & (1u << pin)) {
            _stop(pin);
        }
    }
}

static void _put32(uint8_t *out, uint32_t v) {
    for (int i = 0; i < 4; i++) {
        out[i] = v >> (8 * i);
    }
}

static bool _running(const uint8_t *in, size_t len) {
    return len >= 1 && in[0] < PB_PIN_COUNT && (_pins & (1u << in[0]));
}

size_t pb_handle_pwm(uint8_t cmd, const uint8_t *in, size_t len, uint8_t *out) {
    out[0] = PB_OK;
    switch (cmd) {
        case PB_PWM_START: {
            if (len != 8) {
                out[0] = PB_BAD_ARG;
                return 1;
            }
            uint8_t pin = in[0];
            uint32_t hz = in[1] | in[2] << 8 | in[3] << 16 | (uint32_t)in[4] << 24;
            uint16_t duty = in[5] | in[6] << 8;
            bool variable = in[7] != 0;
            if (!pb_pin_ok(pin)) {
                out[0] = PB_BAD_PIN;
                return 1;
            }
            if (hz == 0 || hz > clock_get_hz(clk_sys) / 2) {
                out[0] = PB_BAD_ARG;
                return 1;
            }
            uint8_t s = _slice(pin);
            bool shared = _target_hz[s] > 0;
            if (!pb_pin_free(pin) || (_channels[s] & (1u << (pin % 2)))
                || (shared && (variable || (_variable & (1u << s)) || _target_hz[s] != hz))) {
                out[0] = PB_PIN_IN_USE;
                return 1;
            }
            _channels[s] |= 1u << (pin % 2);
            if (variable) {
                _variable |= 1u << s;
            }
            if (!shared) {
                pwm_set_counter(s, 0);
                _set_frequency(s, hz);
                pwm_set_enabled(s, true);
            }
            _set_duty(pin, duty);
            _pins |= 1u << pin;
            pb_bus_pins |= 1u << pin;
            // The pad last, so it starts with these settings.
            gpio_set_function(pin, GPIO_FUNC_PWM);
            _put32(out + 1, _actual_hz[s]);
            return 5;
        }
        case PB_PWM_DUTY:
            if (len != 3 || !_running(in, len)) {
                out[0] = PB_BAD_ARG;
                return 1;
            }
            _set_duty(in[0], in[1] | in[2] << 8);
            return 1;
        case PB_PWM_FREQ: {
            if (len != 7 || !_running(in, len)) {
                out[0] = PB_BAD_ARG;
                return 1;
            }
            uint32_t hz = in[1] | in[2] << 8 | in[3] << 16 | (uint32_t)in[4] << 24;
            uint16_t duty = in[5] | in[6] << 8;
            if (hz == 0 || hz > clock_get_hz(clk_sys) / 2) {
                out[0] = PB_BAD_ARG;
                return 1;
            }
            uint8_t s = _slice(in[0]);
            _put32(out + 1, _set_frequency(s, hz));
            // The duty is relative to the new period.
            _set_duty(in[0], duty);
            return 5;
        }
        case PB_PWM_STOP:
            if (len != 1 || !_running(in, len)) {
                out[0] = PB_BAD_ARG;
                return 1;
            }
            _stop(in[0]);
            return 1;
        case PB_PULSE_OUT: {
            // pin, u16 duty while on, then durations: on, off, on, ...
            if (len < 3 || len % 2 == 0 || !_running(in, len)) {
                out[0] = PB_BAD_ARG;
                return 1;
            }
            uint8_t pin = in[0];
            uint16_t duty = in[1] | in[2] << 8;
            for (size_t i = 3, k = 0; i < len; i += 2, k++) {
                _set_duty(pin, k % 2 == 0 ? duty : 0);
                busy_wait_us(in[i] | in[i + 1] << 8);
            }
            _set_duty(pin, 0);
            return 1;
        }
        default:
            out[0] = PB_BAD_COMMAND;
            return 1;
    }
}
