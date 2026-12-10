// neopixel: WCH CH32V transmit.
//
// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Adafruit Industries LLC
//
// SPDX-License-Identifier: MIT

// Bit-bang the waveform through the GPIO port's atomic set and reset
// registers. Zephyr's GPIO API has too much call overhead for the sub-
// microsecond pulses, so use the register address from iobroker's controller
// table. The CH32V SysTick counter supplies the timing; it is also Zephyr's
// system timer and is already running at HCLK (HCLK / 8 on QingKe V3A).

#include <errno.h>

#include <hal_ch32fun.h>

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/util.h>

#include <iobroker/iobroker.h>
#include <neopixel/neopixel.h>

LOG_MODULE_REGISTER(neopixel, CONFIG_LOG_DEFAULT_LEVEL);

#define BITBANG_MAX_ATTEMPTS 8

#define SYSTICK_BASE DT_REG_ADDR(DT_NODELABEL(systick))
#define SYSTICK_CNT (*(volatile uint32_t *)(SYSTICK_BASE + 0x08))
#define SYSTICK_CMP (*(volatile uint32_t *)(SYSTICK_BASE + 0x10))

typedef GPIO_TypeDef *neopixel_bitbang_context_t;

static ALWAYS_INLINE uint32_t systick32(void) {
    // Read only the low word: some headers declare CNT as uint64_t, which
    // would otherwise add an unnecessary high-word load to every delay loop.
    return SYSTICK_CNT;
}

static ALWAYS_INLINE uint32_t systick_elapsed(uint32_t start) {
    const uint32_t now = systick32();
    if (now >= start) {
        return now - start;
    }
    // Zephyr resets SysTick at CMP on every system tick. Account for that
    // compare/reset wrap rather than treating it as a long preemption.
    return SYSTICK_CMP - start + now;
}

static ALWAYS_INLINE int wch_set(neopixel_bitbang_context_t port, uint32_t mask) {
    port->BSHR = mask;
    return 0;
}

static ALWAYS_INLINE int wch_clear(neopixel_bitbang_context_t port, uint32_t mask) {
    port->BCR = mask;
    return 0;
}

static ALWAYS_INLINE void wch_delay(neopixel_bitbang_context_t port, uint32_t ticks) {
    (void)port;
    const uint32_t start = systick32();
    while (systick_elapsed(start) < ticks) {
    }
}

static ALWAYS_INLINE uint32_t wch_now(neopixel_bitbang_context_t port) {
    (void)port;
    return systick32();
}

static ALWAYS_INLINE uint32_t wch_elapsed(neopixel_bitbang_context_t port, uint32_t start) {
    (void)port;
    return systick_elapsed(start);
}

#define NEOPIXEL_BITBANG_SET(context, mask) wch_set(context, mask)
#define NEOPIXEL_BITBANG_CLEAR(context, mask) wch_clear(context, mask)
#define NEOPIXEL_BITBANG_DELAY(context, ticks) wch_delay(context, ticks)
#define NEOPIXEL_BITBANG_NOW(context) wch_now(context)
#define NEOPIXEL_BITBANG_ELAPSED(context, start) wch_elapsed(context, start)
#include "../../neopixel_bitbang.h"

static int bitbang_send(GPIO_TypeDef *port, uint32_t mask, const uint8_t *pixels,
    size_t num_bytes) {
    #if defined(CONFIG_SOC_SERIES_QINGKE_V3A)
    const uint32_t timer_hz = CONFIG_SYS_CLOCK_HW_CYCLES_PER_SEC / 8;
    #else
    const uint32_t timer_hz = CONFIG_SYS_CLOCK_HW_CYCLES_PER_SEC;
    #endif
    int ret = neopixel_bitbang_send(port, mask, pixels, num_bytes,
        neopixel_bitbang_ws2812_timing(timer_hz), BITBANG_MAX_ATTEMPTS);
    if (ret == -EIO) {
        LOG_WRN("bit-bang frame preempted %d times; giving up", BITBANG_MAX_ATTEMPTS);
    }
    return ret;
}

int neopixel_send(package_pin_t pin, const uint8_t *pixels, size_t num_bytes,
    void *pattern_buffer, size_t pattern_buffer_size) {
    // Bit-banging builds no waveform, so the pattern buffer has size zero.
    // Keep the API's alignment check even though the buffer is not accessed.
    if (pattern_buffer_size < NEOPIXEL_PATTERN_BUFFER_SIZE(num_bytes) ||
        ((uintptr_t)pattern_buffer & 3) != 0) {
        return -EINVAL;
    }

    const struct device *port;
    gpio_pin_t number;
    int ret = iobroker_gpio_allocate(pin, &port, &number);
    if (ret < 0) {
        return ret;
    }

    GPIO_TypeDef *regs = iobroker_gpio_port_regs(port);
    if (regs == NULL) {
        LOG_WRN("%s has no register entry", port->name);
        ret = -ENODEV;
    } else {
        ret = gpio_pin_configure(port, number, GPIO_OUTPUT_LOW);
        if (ret == 0) {
            ret = bitbang_send(regs, BIT(number), pixels, num_bytes);
        }
    }

    (void)iobroker_gpio_release(port, number);
    return ret;
}
