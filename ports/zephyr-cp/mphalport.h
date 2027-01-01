// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2015 Glenn Ruben Bakke
//
// SPDX-License-Identifier: MIT

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "shared/runtime/interrupt_char.h"
#include "py/mpconfig.h"
#include "supervisor/shared/tick.h"

#include <zephyr/kernel.h>

#if defined(CONFIG_CACHE_NRF_CACHE)
#include <zephyr/cache.h>

// py/emitglue.c calls these after loading native code. Nordic's cache is a separate peripheral, so
// CMSIS has no SCB cache functions for it.
#define MP_HAL_CLEAN_DCACHE(addr, size) sys_cache_data_flush_range((void *)(addr), (size))
#define SCB_InvalidateICache() sys_cache_instr_invd_all()
#endif

#define mp_hal_ticks_ms()       ((mp_uint_t)supervisor_ticks_ms32())

static inline void mp_hal_delay_us(mp_uint_t us) {
    k_busy_wait((uint32_t)us);
}

bool mp_hal_stdin_any(void);
