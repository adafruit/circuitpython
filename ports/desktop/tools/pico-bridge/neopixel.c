// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

// neopixel_write: the bytes as given, MSB first, through one PIO state machine. Between writes
// the pin is the digital output digitalio made it.

#include "hardware/clocks.h"
#include "hardware/gpio.h"
#include "hardware/pio.h"
#include "pico/time.h"

#include "bridge_fw.h"
#include "ws2812.pio.h"

#define CYCLES_PER_BIT (ws2812_T1 + ws2812_T2 + ws2812_T3)
#define LATCH_US 300                    // low this long ends a frame

static PIO _pio;
static uint _sm, _offset;
static bool _ready;
static absolute_time_t _latched;

void pb_neopixel_init(void) {
    _ready = pio_claim_free_sm_and_add_program(&ws2812_program, &_pio, &_sm, &_offset);
}

size_t pb_handle_neopixel(uint8_t cmd, const uint8_t *in, size_t len, uint8_t *out) {
    if (cmd != PB_NEOPIXEL) {
        out[0] = PB_BAD_COMMAND;
        return 1;
    }
    if (len < 1 || !_ready) {
        out[0] = PB_BAD_ARG;
        return 1;
    }
    uint8_t pin = in[0];
    if (!pb_pin_ok(pin)) {
        out[0] = PB_BAD_PIN;
        return 1;
    }
    if (!pb_pin_free(pin)) {
        out[0] = PB_PIN_IN_USE;
        return 1;
    }
    busy_wait_until(_latched);
    pio_sm_config c = ws2812_program_get_default_config(_offset);
    sm_config_set_sideset_pins(&c, pin);
    sm_config_set_out_shift(&c, false, true, 8);
    sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
    sm_config_set_clkdiv(&c, (float)clock_get_hz(clk_sys) / (800000.0f * CYCLES_PER_BIT));
    pio_sm_init(_pio, _sm, _offset, &c);
    pio_sm_set_pins_with_mask(_pio, _sm, 0, 1u << pin);
    pio_sm_set_consecutive_pindirs(_pio, _sm, pin, 1, true);
    pio_gpio_init(_pio, pin);
    uint32_t stall = 1u << (PIO_FDEBUG_TXSTALL_LSB + _sm);
    _pio->fdebug = stall;
    pio_sm_set_enabled(_pio, _sm, true);
    for (size_t i = 1; i < len; i++) {
        pio_sm_put_blocking(_pio, _sm, (uint32_t)in[i] << 24);
    }
    // The last bit is out when the machine stalls on an empty FIFO.
    _pio->fdebug = stall;
    while (!(_pio->fdebug & stall)) {
    }
    pio_sm_set_enabled(_pio, _sm, false);
    gpio_set_function(pin, GPIO_FUNC_SIO);
    _latched = make_timeout_time_us(LATCH_US);
    out[0] = PB_OK;
    return 1;
}
