// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2022 Scott Shawcroft for Adafruit Industries
//
// SPDX-License-Identifier: MIT

#include "supervisor/port.h"

#include <string.h>

#include "py/mphal.h"
#include "py/runtime.h"
#include "py/gc.h"

// The TLSF defaults only where TLSF is built; a port without it has its own heap.
#if CIRCUITPY_LIB_TLSF
#include "lib/tlsf/tlsf.h"
#endif

#if CIRCUITPY_MICROCONTROLLER
#include "shared-bindings/microcontroller/Pin.h"
#endif

#ifdef CIRCUITPY_BOOT_BUTTON
#include "shared-bindings/digitalio/DigitalInOut.h"
#include "shared-bindings/time/__init__.h"
#endif

#if CIRCUITPY_LIB_TLSF
static tlsf_t heap;
#endif

MP_WEAK const char *port_board_id(void) {
    return CIRCUITPY_BOARD_ID;
}

MP_WEAK void port_wake_main_task(void) {
}

MP_WEAK void port_wake_main_task_from_isr(void) {
}

MP_WEAK void port_task_yield(void) {
}

MP_WEAK void port_task_sleep_ms(uint32_t msecs) {
    mp_hal_delay_ms(msecs);
}

MP_WEAK void port_boot_info(void) {
}

MP_WEAK void port_before_user_code(void) {
}

#if CIRCUITPY_MICROCONTROLLER
MP_WEAK void port_pin_in_use(const mcu_pin_obj_t *pin, qstr name) {
}
#endif

#if CIRCUITPY_LIB_TLSF
MP_WEAK void port_heap_init(void) {
    uint32_t *heap_bottom = port_heap_get_bottom();
    uint32_t *heap_top = port_heap_get_top();
    size_t size = (heap_top - heap_bottom) * sizeof(uint32_t);
    heap = tlsf_create_with_pool(heap_bottom, size, size);
}

MP_WEAK void *port_malloc(size_t size, bool dma_capable) {
    void *block = tlsf_malloc(heap, size);
    return block;
}
#endif

// Ensure allocated memory is zero.
MP_WEAK void *port_malloc_zero(size_t size, bool dma_capable) {
    void *ptr = port_malloc(size, dma_capable);
    if (ptr) {
        memset(ptr, 0, size);
    }
    return ptr;
}

#if CIRCUITPY_LIB_TLSF
MP_WEAK void port_free(void *ptr) {
    tlsf_free(heap, ptr);
}
#endif

// Safely free an object that may have been allocated from either the GC heap or port heap.
// If the pointer is on the GC heap, it will be freed by the GC automatically, so we do nothing.
// If the pointer is not on the GC heap (i.e., allocated with port_malloc), we free it with port_free.
// This is safe to call during shutdown when GC may not be available.
void circuitpy_free_obj(mp_obj_t obj) {
    if (obj == mp_const_none) {
        return;
    }
    void *ptr = MP_OBJ_TO_PTR(obj);
    if (gc_alloc_possible() && gc_ptr_on_heap(ptr)) {
        gc_free(ptr);
    } else {
        port_free(ptr);
    }
}

#if CIRCUITPY_LIB_TLSF
MP_WEAK void *port_realloc(void *ptr, size_t size, bool dma_capable) {
    return tlsf_realloc(heap, ptr, size);
}

static bool max_size_walker(void *ptr, size_t size, int used, void *user) {
    size_t *max_size = (size_t *)user;
    if (!used && *max_size < size) {
        *max_size = size;
    }
    return true;
}

MP_WEAK size_t port_heap_get_largest_free_size(void) {
    size_t max_size = 0;
    tlsf_walk_pool(tlsf_get_pool(heap), max_size_walker, &max_size);
    // IDF does this. Not sure why.
    return tlsf_fit_size(heap, max_size);
}
#endif

#if CIRCUITPY_INTERNAL_MEMORY
MP_WEAK bool port_heap_ptr_is_internal(const void *ptr) {
    return true;
}

MP_WEAK void *port_heap_grow_internal(size_t size) {
    return port_malloc(size, true);
}
#endif

MP_WEAK bool port_boot_button_pressed(void) {
    #if defined(CIRCUITPY_BOOT_BUTTON)
    // Init/deinit the boot button every time in case it is used for LEDs.
    digitalio_digitalinout_obj_t boot_button;
    common_hal_digitalio_digitalinout_construct(&boot_button, CIRCUITPY_BOOT_BUTTON);
    common_hal_digitalio_digitalinout_switch_to_input(&boot_button,
        CIRCUITPY_BOOT_BUTTON_ACTIVE_HIGH ? PULL_DOWN : PULL_UP);
    common_hal_time_delay_ms(1);
    bool value = common_hal_digitalio_digitalinout_get_value(&boot_button);
    common_hal_digitalio_digitalinout_deinit(&boot_button);
    return value == CIRCUITPY_BOOT_BUTTON_ACTIVE_HIGH;
    #else
    return false;
    #endif
}

// Ports may provide an implementation of this function if it is needed
MP_WEAK void port_gc_collect(void) {
}

// Ports may provide an implementation of this function if it is needed
MP_WEAK void port_gc_deinit(void) {
}

// Allocates an object in the port heap, not the VM heap, and also sets type, for mp_obj_malloc{,_var} macros.
MP_NOINLINE void *mp_obj_port_malloc_helper(size_t num_bytes, const mp_obj_type_t *type) {
    mp_obj_base_t *base = (mp_obj_base_t *)port_malloc_zero(num_bytes, false);
    if (base == NULL) {
        m_malloc_fail(num_bytes);
    }
    base->type = type;
    return base;
}

// Creates a tuple on the port heap, not the VM heap.
// Implementation copied from py/objtuple.c.
mp_obj_t mp_obj_new_port_tuple(size_t n, const mp_obj_t *items) {
    if (n == 0) {
        return mp_const_empty_tuple;
    }
    mp_obj_tuple_t *o = mp_obj_port_malloc_var(mp_obj_tuple_t, items, mp_obj_t, n, &mp_type_tuple);
    o->len = n;
    if (items) {
        for (size_t i = 0; i < n; i++) {
            o->items[i] = items[i];
        }
    }
    return MP_OBJ_FROM_PTR(o);
}
