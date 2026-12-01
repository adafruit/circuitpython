// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-License-Identifier: MIT

#pragma once

#include "py/obj.h"

#if !CIRCUITPY_DISPLAY_LIFETIME_SIMPLE
// Python sees one shared, same-type proxy for every display and bus. native is
// MP_OBJ_NULL after release, making finalization and deinitialization
// idempotent. vm is an opaque, implementation-owned VM-heap object containing
// the native object's GC-visible references.
typedef struct {
    mp_obj_base_t base;
    mp_obj_t native;
    void *vm;
} displayio_proxy_t;

// Allocate a proxy before its native object so failed construction is covered
// by finalization. Attach it once the native object's lifetime link is ready.
displayio_proxy_t *displayio_proxy_new(const mp_obj_type_t *type);
void displayio_proxy_attach(mp_obj_t native, displayio_proxy_t *proxy);
void displayio_proxy_start_vm(void);
void displayio_proxy_stop_vm(void);
void displayio_proxy_invalidate(mp_obj_t native);
void *displayio_proxy_vm(mp_obj_t native);
#else
static inline void *displayio_proxy_vm(mp_obj_t native) {
    (void)native;
    return NULL;
}
#endif

// Shared proxy conversion and lazy proxy creation. Public bindings unwrap with
// the expected native type; native code uses the typed pointers directly.
void *displayio_proxy_native(mp_obj_t obj, const mp_obj_type_t *type);
// Like displayio_proxy_native() but returns MP_OBJ_NULL when the object has
// been deinitialized. Works with both lifetime implementations.
mp_obj_t displayio_native_obj(mp_obj_t obj, const mp_obj_type_t *type);
// Return the Python proxy for a native object, creating its VM state as needed.
mp_obj_t displayio_proxy(mp_obj_t native);
