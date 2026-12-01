// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2018 Scott Shawcroft for Adafruit Industries
//
// SPDX-License-Identifier: MIT

#include "shared-module/displayio/proxy.h"

#include "py/gc.h"
#include "py/objtype.h"
#include "py/runtime.h"
#include "shared-bindings/util.h"
#include "shared-module/displayio/lifetime.h"

#if !CIRCUITPY_DISPLAY_LIFETIME_SIMPLE
static bool vm_active;

displayio_proxy_t *displayio_proxy_new(const mp_obj_type_t *type) {
    if (!vm_active) {
        return NULL;
    }
    displayio_proxy_t *proxy = mp_obj_malloc_with_finaliser(displayio_proxy_t, type);
    proxy->native = MP_OBJ_NULL;
    proxy->vm = NULL;
    return proxy;
}

void displayio_proxy_attach(mp_obj_t native, displayio_proxy_t *proxy) {
    proxy->native = native;
    displayio_native_get_link(native)->proxy = MP_OBJ_FROM_PTR(proxy);
}
#endif

void *displayio_proxy_native(mp_obj_t obj, const mp_obj_type_t *type) {
    mp_obj_t base = mp_obj_cast_to_native_base(obj, MP_OBJ_FROM_PTR(type));
    if (base == MP_OBJ_NULL) {
        mp_raise_TypeError_varg(MP_ERROR_TEXT("expected %q"), type->name);
    }
    #if CIRCUITPY_DISPLAY_LIFETIME_SIMPLE
    if (mp_obj_get_type(base) != type || displayio_native_get_link(base)->deinited) {
        raise_deinited_error();
    }
    return MP_OBJ_TO_PTR(base);
    #else
    displayio_proxy_t *proxy = MP_OBJ_TO_PTR(base);
    if (gc_nbytes(proxy) == 0) {
        // Board dictionaries may expose their statically allocated native
        // display directly instead of a VM-heap proxy.
        return proxy;
    }
    if (proxy->native == MP_OBJ_NULL) {
        raise_deinited_error();
    }
    return MP_OBJ_TO_PTR(proxy->native);
    #endif
}

mp_obj_t displayio_native_obj(mp_obj_t obj, const mp_obj_type_t *type) {
    mp_obj_t base = mp_obj_cast_to_native_base(obj, MP_OBJ_FROM_PTR(type));
    if (base == MP_OBJ_NULL) {
        return MP_OBJ_NULL;
    }
    #if CIRCUITPY_DISPLAY_LIFETIME_SIMPLE
    return mp_obj_get_type(base) == type && !displayio_native_get_link(base)->deinited ? base : MP_OBJ_NULL;
    #else
    displayio_proxy_t *proxy = MP_OBJ_TO_PTR(base);
    if (gc_nbytes(proxy) == 0) {
        return base;
    }
    return proxy->native;
    #endif
}

mp_obj_t displayio_proxy(mp_obj_t native) {
    if (native == MP_OBJ_NULL) {
        return mp_const_none;
    }
    #if CIRCUITPY_DISPLAY_LIFETIME_SIMPLE
    return native;
    #else
    displayio_native_link_t *link = displayio_native_get_link(native);
    if (!vm_active) {
        return link->proxy;
    }
    displayio_proxy_t *volatile proxy;
    if (link->proxy != MP_OBJ_NULL) {
        // Dynamic objects receive a proxy before driver construction so failed
        // construction is covered by finalization. Finish VM setup at register.
        proxy = MP_OBJ_TO_PTR(link->proxy);
    } else {
        // Statically allocated board objects get their proxy lazily.
        proxy = mp_obj_malloc_with_finaliser(displayio_proxy_t, mp_obj_get_type(native));
        proxy->native = MP_OBJ_NULL;
        proxy->vm = NULL;
    }
    // Keep the proxy visible to the conservative GC while the driver's VM
    // state is allocated. Do not publish a half-created lazy proxy.
    const displayio_protocol_t *protocol = displayio_native_get_protocol(native);
    if (proxy->vm == NULL && protocol->start_vm != NULL) {
        proxy->vm = protocol->start_vm(MP_OBJ_TO_PTR(native));
    }
    proxy->native = native;
    link->proxy = MP_OBJ_FROM_PTR(proxy);
    return link->proxy;
    #endif
}

#if !CIRCUITPY_DISPLAY_LIFETIME_SIMPLE
void displayio_proxy_start_vm(void) {
    vm_active = true;
}

void displayio_proxy_stop_vm(void) {
    vm_active = false;
}

void *displayio_proxy_vm(mp_obj_t native) {
    mp_obj_t proxy_obj = displayio_native_get_link(native)->proxy;
    return proxy_obj == MP_OBJ_NULL ? NULL : ((displayio_proxy_t *)MP_OBJ_TO_PTR(proxy_obj))->vm;
}

void displayio_proxy_invalidate(mp_obj_t native) {
    displayio_native_link_t *link = displayio_native_get_link(native);
    if (link->proxy != MP_OBJ_NULL) {
        displayio_proxy_t *proxy = MP_OBJ_TO_PTR(link->proxy);
        proxy->native = MP_OBJ_NULL;
        proxy->vm = NULL;
        link->proxy = MP_OBJ_NULL;
    }
}
#endif
