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
//
// On the CH32V4x7, PA15 is sent by the ARGB peripheral instead: ARGB_OUT is
// PA15's default alternate function. DMA feeds it, so interrupts stay on.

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

#if defined(CONFIG_SOC_SERIES_CH32V4X7)
// ARGB peripheral registers (CH32V407 RM chapter 28). ch32fun has no CH32V4x7
// header.
typedef struct {
    volatile uint32_t CTLR;
    volatile uint32_t DAT_ARR;
    volatile uint32_t RST_ARR;
    volatile uint32_t CCRL;
    volatile uint32_t CCRH;
    volatile uint32_t DAT_CYC;
    volatile uint32_t DATAR;
    volatile uint32_t STATR;
    volatile uint32_t CNTR;
} argb_regs_t;

#define ARGB ((argb_regs_t *)0x40025000)
#define ARGB_CTLR_TE BIT(0)
#define ARGB_CTLR_DMAEN BIT(1)
#define ARGB_STATR_TCIF BIT(2)
#define ARGB_RCC_BIT BIT(7)
#define ARGB_PIN 15

// DMA1 channel 10 serves ARGB requests (RM table 11-2). Channels 8 to 13
// sit 0x10 apart from 0x40020090. No Zephyr DMA driver claims DMA1 here.
typedef struct {
    volatile uint32_t CFGR;
    volatile uint32_t CNTR;
    volatile uint32_t PADDR;
    volatile uint32_t MADDR;
} argb_dma_regs_t;

#define ARGB_DMA ((argb_dma_regs_t *)0x400200B0)
#define DMA_CFGR_EN BIT(0)
#define DMA_CFGR_DIR_FROM_MEMORY BIT(4)
#define DMA_CFGR_MINC BIT(7)
#define DMA_CFGR_PL_HIGH (2U << 12)
#define DMA1_RCC_BIT BIT(0)
// CNTR counts bytes in 16 bits.
#define ARGB_MAX_BYTES 0xffff

// Timing from WCH's ARGB example (EVT ARGB/PollingFilling), in HCLK cycles.
#define ARGB_CYCLES(ns) ((uint64_t)CONFIG_SYS_CLOCK_HW_CYCLES_PER_SEC * (ns) / 1000000000U)
#define ARGB_BIT_CYCLES ARGB_CYCLES(1450)
#define ARGB_T0H_CYCLES ARGB_CYCLES(300)
#define ARGB_T1H_CYCLES ARGB_CYCLES(900)
#define ARGB_RESET_CYCLES ARGB_CYCLES(80000)
BUILD_ASSERT(ARGB_BIT_CYCLES <= 0x3ff, "DAT_ARR, CCRL and CCRH are 10-bit fields");
BUILD_ASSERT(ARGB_RESET_CYCLES <= 0x1ffff, "RST_ARR is a 17-bit field");

#define PA15_CFGHR_SHIFT 28
#define PA15_CFGHR_MASK (0xfU << PA15_CFGHR_SHIFT)
// CNF 10, MODE 11: alternate function push-pull output, 50 MHz.
#define PA15_CFGHR_ARGB (0xbU << PA15_CFGHR_SHIFT)

// Set PA15's mode bits and return the previous ones. CFGHR is shared by
// PA8 to PA15, so the read-modify-write runs with interrupts locked.
static uint32_t pa15_set_mode(uint32_t mode) {
    unsigned int key = irq_lock();
    const uint32_t previous = GPIOA->CFGHR & PA15_CFGHR_MASK;
    GPIOA->CFGHR = (GPIOA->CFGHR & ~PA15_CFGHR_MASK) | mode;
    irq_unlock(key);
    return previous;
}

// Send the frame from the ARGB peripheral on PA15, which the caller has
// configured as a GPIO output driven low. The frame begins with the reset
// (low) time. DMA1 channel 10 copies the pixels into DATAR; the thread
// yields until the frame is out.
static int argb_send(const uint8_t *pixels, size_t num_bytes) {
    RCC->AHBPCENR |= ARGB_RCC_BIT | DMA1_RCC_BIT;
    // Reset ARGB so no flag or count is left from the last frame.
    RCC->AHBRSTR |= ARGB_RCC_BIT;
    RCC->AHBRSTR &= ~ARGB_RCC_BIT;

    // CTLR 0: reset time first, most significant bit first.
    ARGB->CTLR = 0;
    ARGB->DAT_ARR = ARGB_BIT_CYCLES;
    ARGB->RST_ARR = ARGB_RESET_CYCLES;
    ARGB->CCRL = ARGB_T0H_CYCLES;
    ARGB->CCRH = ARGB_T1H_CYCLES;
    ARGB->DAT_CYC = num_bytes - 1;

    ARGB_DMA->CFGR = 0;
    ARGB_DMA->PADDR = (uint32_t)&ARGB->DATAR;
    ARGB_DMA->MADDR = (uint32_t)pixels;
    ARGB_DMA->CNTR = num_bytes;
    ARGB_DMA->CFGR = DMA_CFGR_PL_HIGH | DMA_CFGR_MINC | DMA_CFGR_DIR_FROM_MEMORY | DMA_CFGR_EN;

    const uint32_t gpio_mode = pa15_set_mode(PA15_CFGHR_ARGB);
    ARGB->CTLR = ARGB_CTLR_DMAEN | ARGB_CTLR_TE;

    // Allow the frame's own length plus a few milliseconds.
    const uint64_t frame_cycles = ARGB_RESET_CYCLES + (uint64_t)num_bytes * 8 * ARGB_BIT_CYCLES;
    const int64_t deadline = k_uptime_get() + 5 +
        frame_cycles * 1000 / CONFIG_SYS_CLOCK_HW_CYCLES_PER_SEC;
    int ret = 0;
    while (!(ARGB->STATR & ARGB_STATR_TCIF)) {
        if (k_uptime_get() > deadline) {
            ret = -EIO;
            break;
        }
        k_yield();
    }

    pa15_set_mode(gpio_mode);
    ARGB->CTLR = 0;
    ARGB_DMA->CFGR = 0;
    RCC->AHBPCENR &= ~ARGB_RCC_BIT;
    return ret;
}
#endif // CONFIG_SOC_SERIES_CH32V4X7

static int send_frame(GPIO_TypeDef *regs, gpio_pin_t number, const uint8_t *pixels,
    size_t num_bytes) {
    #if defined(CONFIG_SOC_SERIES_CH32V4X7)
    if (regs == GPIOA && number == ARGB_PIN && num_bytes > 0 && num_bytes <= ARGB_MAX_BYTES) {
        return argb_send(pixels, num_bytes);
    }
    #endif
    return bitbang_send(regs, BIT(number), pixels, num_bytes);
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
            ret = send_frame(regs, number, pixels, num_bytes);
        }
    }

    (void)iobroker_gpio_release(port, number);
    return ret;
}
