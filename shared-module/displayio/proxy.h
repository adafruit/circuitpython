// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-License-Identifier: MIT

#pragma once

#include "py/obj.h"

#if CIRCUITPY_PERSIST_USER_DISPLAY
// Proxy objects are allocated on the GC heap so that they get swept when user
// code no longer references them. When swept, the native objects `deinit()`
// will be called.
typedef struct {
    // The type of the native object so the VM sees the right object shape. The
    // implementation functions must unwrap the `self` pointer into the native
    // pointer.
    mp_obj_base_t base;
    // native is the native object that is allocated outside of the GC heap
    // because it may live longer than the GC heap. Explicit deinit calls the native
    // deinit but retains the native object until proxy finalization so the
    // driver can define post-deinit behavior.
    mp_obj_t native;
    // An opaque, implementation-owned GC-heap allocation containing the native
    // object's GC-allocated references so that they are collected when the
    // proxy is. (The collection process ignores the native object because it is
    // allocated outside of the GC heap.)
    void *gc_heap_pointers;
} displayio_proxy_t;

// Allocate a proxy before its native object so failed construction is covered
// by finalization. Attach it once the native object's lifetime link is ready.
displayio_proxy_t *displayio_proxy_new(const mp_obj_type_t *type);
void displayio_proxy_attach(mp_obj_t native, displayio_proxy_t *proxy);
#endif

void displayio_proxy_set_vm_active(bool active);
// Displays and display buses are true until deinitialized. Also handles
// Python subclasses and detached proxies without raising.
mp_obj_t displayio_unary_op(mp_unary_op_t op, mp_obj_t obj);
// Drop the VM references and detach the proxy, if there is one.
void displayio_proxy_invalidate(mp_obj_t native);
void *displayio_proxy_gc_heap_pointers(mp_obj_t native);

// Shared proxy conversion and lazy proxy creation. Public bindings unwrap with
// the expected native type; native code uses the typed pointers directly.
void *displayio_proxy_native(mp_obj_t obj, const mp_obj_type_t *type);
// Non-raising conversion: return MP_OBJ_NULL if the type does not match or
// there is no native object to unwrap.
mp_obj_t displayio_native_obj(mp_obj_t obj, const mp_obj_type_t *type);
// Allocate and initialize the Python proxy and its VM references at native
// registration or VM start.
mp_obj_t displayio_proxy_init(mp_obj_t native);
// Return the existing Python object for a native object. Does not allocate.
mp_obj_t displayio_proxy(mp_obj_t native);
