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

static bool vm_active;

static bool native_is_deinited(mp_obj_t native) {
    const displayio_protocol_t *protocol = displayio_get_protocol(native);
    return protocol == NULL || protocol->is_deinited == NULL || protocol->is_deinited(MP_OBJ_TO_PTR(native));
}

#if CIRCUITPY_PERSIST_USER_DISPLAY
displayio_proxy_t *displayio_proxy_new(const mp_obj_type_t *type) {
    if (!vm_active) {
        return NULL;
    }
    displayio_proxy_t *proxy = mp_obj_malloc_with_finaliser(displayio_proxy_t, type);
    proxy->native = MP_OBJ_NULL;
    proxy->gc_heap_pointers = NULL;
    return proxy;
}

void displayio_proxy_attach(mp_obj_t native, displayio_proxy_t *proxy) {
    proxy->native = native;
    displayio_native_get_link(native)->vm_root = MP_OBJ_FROM_PTR(proxy);
}
#endif

static mp_obj_t unwrap_native_base(mp_obj_t base, const mp_obj_type_t *type) {
    // An instance of a Python subclass may not have called super().__init__.
    // In that case the base slot still contains the native-init wrapper.
    if (mp_obj_get_type(base) != type) {
        return MP_OBJ_NULL;
    }
    #if CIRCUITPY_PERSIST_USER_DISPLAY
    if (gc_ptr_on_heap(MP_OBJ_TO_PTR(base))) {
        return ((displayio_proxy_t *)MP_OBJ_TO_PTR(base))->native;
    }
    #endif
    return base;
}

void *displayio_proxy_native(mp_obj_t obj, const mp_obj_type_t *type) {
    mp_obj_t base = mp_obj_cast_to_native_base(obj, MP_OBJ_FROM_PTR(type));
    if (base == MP_OBJ_NULL) {
        mp_raise_TypeError_varg(MP_ERROR_TEXT("expected %q"), type->name);
    }
    mp_obj_t native = unwrap_native_base(base, type);
    if (native == MP_OBJ_NULL) {
        raise_deinited_error();
    }
    return MP_OBJ_TO_PTR(native);
}

mp_obj_t displayio_native_obj(mp_obj_t obj, const mp_obj_type_t *type) {
    mp_obj_t base = mp_obj_cast_to_native_base(obj, MP_OBJ_FROM_PTR(type));
    return base == MP_OBJ_NULL ? MP_OBJ_NULL : unwrap_native_base(base, type);
}

mp_obj_t displayio_proxy_init(mp_obj_t native) {
    if (native == MP_OBJ_NULL) {
        return mp_const_none;
    }
    #if !CIRCUITPY_PERSIST_DISPLAY
    // No display outlives the VM, so each native object is its own Python
    // object. It has no VM references to set up.
    return native;
    #else
    displayio_native_link_t *link = displayio_native_get_link(native);
    if (link->static_allocation) {
        // The board object is its own Python object. Only its references
        // to the current VM need GC storage.
        if (vm_active && !native_is_deinited(native) && link->vm_root == MP_OBJ_NULL) {
            const displayio_protocol_t *protocol = displayio_get_protocol(native);
            if (protocol->on_vm_start != NULL) {
                link->vm_root = MP_OBJ_FROM_PTR(protocol->on_vm_start(MP_OBJ_TO_PTR(native)));
            }
        }
        return native;
    }
    #if CIRCUITPY_PERSIST_USER_DISPLAY
    if (!vm_active) {
        return link->vm_root;
    }
    // A dynamic object gets a proxy at construction or after a soft reload.
    displayio_proxy_t *volatile proxy = MP_OBJ_TO_PTR(link->vm_root);
    if (proxy == NULL) {
        proxy = displayio_proxy_new(mp_obj_get_type(native));
    }
    const displayio_protocol_t *protocol = displayio_get_protocol(native);
    if (proxy->gc_heap_pointers == NULL && protocol->on_vm_start != NULL) {
        proxy->gc_heap_pointers = protocol->on_vm_start(MP_OBJ_TO_PTR(native));
    }
    displayio_proxy_attach(native, proxy);
    return MP_OBJ_FROM_PTR(proxy);
    #else
    return native;
    #endif
    #endif
}

mp_obj_t displayio_proxy(mp_obj_t native) {
    if (native == MP_OBJ_NULL) {
        return mp_const_none;
    }
    #if !CIRCUITPY_PERSIST_DISPLAY
    return native;
    #else
    displayio_native_link_t *link = displayio_native_get_link(native);
    if (link->static_allocation) {
        return native;
    }
    #if CIRCUITPY_PERSIST_USER_DISPLAY
    return link->vm_root;
    #else
    return native;
    #endif
    #endif
}

void displayio_proxy_set_vm_active(bool active) {
    vm_active = active;
}

mp_obj_t displayio_unary_op(mp_unary_op_t op, mp_obj_t obj) {
    if (op != MP_UNARY_OP_BOOL) {
        return MP_OBJ_NULL;
    }

    if (mp_obj_is_instance_type(mp_obj_get_type(obj))) {
        obj = ((mp_obj_instance_t *)MP_OBJ_TO_PTR(obj))->subobj[0];
    }
    if (displayio_get_protocol(obj) == NULL) {
        // Preserve the default truth value of a subclass whose native base
        // constructor has not run yet.
        return mp_const_true;
    }
    #if CIRCUITPY_PERSIST_USER_DISPLAY
    if (gc_ptr_on_heap(MP_OBJ_TO_PTR(obj))) {
        displayio_proxy_t *proxy = MP_OBJ_TO_PTR(obj);
        if (proxy->native == MP_OBJ_NULL) {
            return mp_const_false;
        }
        obj = proxy->native;
    }
    #endif
    return mp_obj_new_bool(!native_is_deinited(obj));
}

void *displayio_proxy_gc_heap_pointers(mp_obj_t native) {
    #if !CIRCUITPY_PERSIST_DISPLAY
    // No display outlives the VM, so no object keeps its VM references in a
    // separate allocation.
    (void)native;
    return NULL;
    #else
    displayio_native_link_t *link = displayio_native_get_link(native);
    #if CIRCUITPY_PERSIST_USER_DISPLAY
    if (!link->static_allocation && link->vm_root != MP_OBJ_NULL) {
        return ((displayio_proxy_t *)MP_OBJ_TO_PTR(link->vm_root))->gc_heap_pointers;
    }
    #endif
    return MP_OBJ_TO_PTR(link->vm_root);
    #endif
}

void displayio_proxy_invalidate(mp_obj_t native) {
    #if !CIRCUITPY_PERSIST_DISPLAY
    // Nothing sets vm_root when no display outlives the VM.
    (void)native;
    #else
    displayio_native_link_t *link = displayio_native_get_link(native);
    #if CIRCUITPY_PERSIST_USER_DISPLAY
    if (!link->static_allocation && link->vm_root != MP_OBJ_NULL) {
        displayio_proxy_t *proxy = MP_OBJ_TO_PTR(link->vm_root);
        proxy->native = MP_OBJ_NULL;
        proxy->gc_heap_pointers = NULL;
    }
    #endif
    link->vm_root = MP_OBJ_NULL;
    #endif
}
