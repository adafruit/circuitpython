// neopixel: native_sim transmit.
//
// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Adafruit Industries LLC
//
// SPDX-License-Identifier: MIT

// Exercise the neopixel_write API through gpio_emul. Native_sim advances its
// clock in whole microseconds, so stretch the WS2812 waveform to 1 us high
// for zero, 2 us high for one and a 3 us bit period. Tests decode these pulses
// from the GPIO Perfetto trace; the time scaling is specific to this emulator.

#include <errno.h>

#include <zephyr/drivers/gpio.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>

#include <iobroker/iobroker.h>
#include <neopixel/neopixel.h>

typedef const struct device *neopixel_bitbang_context_t;

static ALWAYS_INLINE int emul_set(neopixel_bitbang_context_t port, uint32_t mask) {
    return gpio_port_set_bits_raw(port, mask);
}

static ALWAYS_INLINE int emul_clear(neopixel_bitbang_context_t port, uint32_t mask) {
    return gpio_port_clear_bits_raw(port, mask);
}

static ALWAYS_INLINE void emul_delay(neopixel_bitbang_context_t port, uint32_t usec) {
    (void)port;
    k_busy_wait(usec);
}

static ALWAYS_INLINE uint32_t emul_now(neopixel_bitbang_context_t port) {
    (void)port;
    return 0;
}

static ALWAYS_INLINE uint32_t emul_elapsed(neopixel_bitbang_context_t port, uint32_t start) {
    (void)port;
    (void)start;
    return 0;
}

#define NEOPIXEL_BITBANG_SET(context, mask) emul_set(context, mask)
#define NEOPIXEL_BITBANG_CLEAR(context, mask) emul_clear(context, mask)
#define NEOPIXEL_BITBANG_DELAY(context, ticks) emul_delay(context, ticks)
#define NEOPIXEL_BITBANG_NOW(context) emul_now(context)
#define NEOPIXEL_BITBANG_ELAPSED(context, start) emul_elapsed(context, start)
#include "../neopixel_bitbang.h"

int neopixel_send(package_pin_t pin, const uint8_t *pixels, size_t num_bytes,
    void *pattern_buffer, size_t pattern_buffer_size) {
    if (pattern_buffer_size < NEOPIXEL_PATTERN_BUFFER_SIZE(num_bytes) ||
        ((uintptr_t)pattern_buffer & 3) != 0) {
        return -EINVAL;
    }

    const struct device *port;
    gpio_pin_t number;
    int ret = iobroker_gpio_allocate(pin, &port, &number);
    if (ret == 0) {
        ret = gpio_pin_configure(port, number, GPIO_OUTPUT_LOW);
        if (ret == 0) {
            const neopixel_bitbang_timing_t timing = {
                .interval = 3,
                .t0 = 1,
                .t1 = 2,
            };
            ret = neopixel_bitbang_send(port, BIT(number), pixels, num_bytes, timing, 1);
        }
        (void)iobroker_gpio_release(port, number);
    }
    return ret;
}
