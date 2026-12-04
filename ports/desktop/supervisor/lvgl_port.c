// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

// LVGL for the LVGL=1 build: one thread, pumped from the background tick (espressif uses a task).
#include "py/mpconfig.h"
#if CIRCUITPY_DISPLAYIO_LVGL
#include "lvgl.h"
#include "shared-module/displayio/lvgl/lvgl_internal.h"
#include "supervisor/background_callback.h"
#include "supervisor/port_heap.h"
#include "supervisor/shared/safe_mode.h"
#include "supervisor/shared/tick.h"

#include "lvgl_port.h"

static bool _inited;
// The lock of a single thread: while it is held, the pump does not render.
static uint32_t _lock_depth;
static background_callback_t _busdisplay_refresh_cb;

void lv_mem_init(void) {
}

void lv_mem_deinit(void) {
}

lv_mem_pool_t lv_mem_add_pool(void *mem, size_t bytes) {
    LV_UNUSED(mem);
    LV_UNUSED(bytes);
    return NULL;
}

void lv_mem_remove_pool(lv_mem_pool_t pool) {
    LV_UNUSED(pool);
}

// LVGL dereferences a NULL allocation, so running out is safe mode, as on espressif.
void *lv_malloc_core(size_t size) {
    void *ptr = port_malloc(size, false);
    if (ptr == NULL) {
        reset_into_safe_mode(SAFE_MODE_LVGL_OUT_OF_MEMORY);
    }
    return ptr;
}

void *lv_realloc_core(void *p, size_t new_size) {
    void *grown = port_realloc(p, new_size, false);
    if (grown == NULL) {
        reset_into_safe_mode(SAFE_MODE_LVGL_OUT_OF_MEMORY);
    }
    return grown;
}

void lv_free_core(void *p) {
    port_free(p);
}

void lv_mem_monitor_core(lv_mem_monitor_t *mon_p) {
    lv_memzero(mon_p, sizeof(*mon_p));
}

lv_result_t lv_mem_test_core(void) {
    return LV_RESULT_OK;
}

// LVGL's clock is the program's, so --fast-time moves it too.
static uint32_t _tick_cb(void) {
    return supervisor_ticks_ms32();
}

void displayio_lvgl_port_lock(void) {
    _lock_depth++;
}

void displayio_lvgl_port_unlock(void) {
    if (_lock_depth > 0) {
        _lock_depth--;
    }
}

static void _busdisplay_refresh(void *unused) {
    LV_UNUSED(unused);
    displayio_lvgl_refresh_unsafe_displays();
}

// As on espressif: a BusDisplay flushes from a background callback, outside lv_timer_handler().
static void _busdisplay_refr_timer_cb(lv_timer_t *timer) {
    lv_timer_pause(timer);
    background_callback_add(&_busdisplay_refresh_cb, _busdisplay_refresh, NULL);
}

void displayio_lvgl_port_install_busdisplay_refresh(lv_display_t *display) {
    lv_timer_t *refr_timer = lv_display_get_refr_timer(display);
    if (refr_timer != NULL) {
        lv_timer_set_cb(refr_timer, _busdisplay_refr_timer_cb);
    }
}

void displayio_lvgl_port_frame_boundary(void) {
    displayio_lvgl_refresh_paced_displays();
}

void displayio_lvgl_port_init(void) {
    if (_inited) {
        return;
    }
    _inited = true;
    lv_init();
    lv_tick_set_cb(_tick_cb);
    // The pump runs on the tick, which stays on from here, as espressif's does.
    supervisor_enable_tick();
}

void desktop_lvgl_tick(void) {
    if (!_inited || _lock_depth > 0 || !displayio_lvgl_auto_refresh()) {
        return;
    }
    _lock_depth++;
    lv_timer_handler();
    _lock_depth--;
}
#endif
