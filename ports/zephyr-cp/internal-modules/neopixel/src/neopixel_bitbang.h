// neopixel: shared bit-bang transmit loop.
//
// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Adafruit Industries LLC
//
// SPDX-License-Identifier: MIT

// A platform includes this header once after defining a context type and the
// five operations below. Macros rather than runtime callbacks keep direct GPIO
// stores and timer reads inline in the sub-microsecond timing loop.
//
// typedef ... neopixel_bitbang_context_t;
// #define NEOPIXEL_BITBANG_SET(context, mask) ...       // int, 0 on success
// #define NEOPIXEL_BITBANG_CLEAR(context, mask) ...     // int, 0 on success
// #define NEOPIXEL_BITBANG_DELAY(context, ticks) ...    // void
// #define NEOPIXEL_BITBANG_NOW(context) ...             // uint32_t
// #define NEOPIXEL_BITBANG_ELAPSED(context, start) ...  // uint32_t
// #include <relative/path/to/neopixel_bitbang.h>
//
// NOW/ELAPSED detect preemption and drive retries. A platform that does not
// need retries can return zero from both and pass max_attempts = 1. DELAY uses
// the same units as the timing structure: timer ticks on hardware, or scaled
// microseconds on native_sim.

#ifndef NEOPIXEL_BITBANG_H
#define NEOPIXEL_BITBANG_H

#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <zephyr/irq.h>
#include <zephyr/kernel.h>

typedef struct {
    uint32_t interval;
    uint32_t t0;
    uint32_t t1;
} neopixel_bitbang_timing_t;

// WS2812 timing used by CircuitPython's nRF port: a 1.11 us bit period with
// 0.28 us and 0.64 us high times for zero and one. Loop overhead stretches
// these slightly.
static inline neopixel_bitbang_timing_t neopixel_bitbang_ws2812_timing(uint32_t timer_hz) {
    return (neopixel_bitbang_timing_t) {
               .interval = timer_hz / 900000,
               .t0 = timer_hz / 3500000,
               .t1 = timer_hz / 1560000,
    };
}

static int neopixel_bitbang_send(neopixel_bitbang_context_t context, uint32_t mask,
    const uint8_t *pixels, size_t num_bytes, neopixel_bitbang_timing_t timing,
    int max_attempts) {
    for (int attempt = 0; attempt < max_attempts; attempt++) {
        bool preempted = false;
        int ret = 0;
        unsigned int key = irq_lock();
        for (size_t n = 0; n < num_bytes && ret == 0; n++) {
            const uint8_t pix = pixels[n];
            for (uint8_t bit_mask = 0x80; bit_mask > 0; bit_mask >>= 1) {
                const uint32_t high = (pix & bit_mask) ? timing.t1 : timing.t0;
                const uint32_t bit_start = NEOPIXEL_BITBANG_NOW(context);
                ret = NEOPIXEL_BITBANG_SET(context, mask);
                if (ret < 0) {
                    break;
                }
                NEOPIXEL_BITBANG_DELAY(context, high);
                ret = NEOPIXEL_BITBANG_CLEAR(context, mask);
                if (ret < 0) {
                    break;
                }
                NEOPIXEL_BITBANG_DELAY(context, timing.interval - high);
                if (NEOPIXEL_BITBANG_ELAPSED(context, bit_start) > timing.interval * 2) {
                    preempted = true;
                }
            }
        }
        irq_unlock(key);
        if (ret < 0) {
            return ret;
        }
        if (!preempted) {
            return 0;
        }
        if (attempt + 1 < max_attempts) {
            // Let the strip latch the interrupted frame, then resend the whole
            // frame rather than trying to resume in the middle of a pixel.
            k_busy_wait(300);
        }
    }
    return -EIO;
}

#endif // NEOPIXEL_BITBANG_H

#undef NEOPIXEL_BITBANG_SET
#undef NEOPIXEL_BITBANG_CLEAR
#undef NEOPIXEL_BITBANG_DELAY
#undef NEOPIXEL_BITBANG_NOW
#undef NEOPIXEL_BITBANG_ELAPSED
