// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2018 Scott Shawcroft for Adafruit Industries
//
// SPDX-License-Identifier: MIT

#include <string.h>

#include "shared-module/displayio/__init__.h"
#include "shared-bindings/displayio/__init__.h"

#include "py/gc.h"
#include "py/objtype.h"
#include "py/runtime.h"
#include "shared/runtime/interrupt_char.h"
#include "supervisor/port.h"
#include "supervisor/shared/display.h"
#include "supervisor/shared/reload.h"

static mp_obj_t displays;
static mp_obj_t buses;
static mp_obj_t primary_display;
static mp_obj_t primary_display_identity;
static bool primary_display_set_by_user;

typedef struct {
    mp_obj_base_t base;
    displayio_native_link_t link;
} native_with_link_t;

static displayio_native_link_t *native_link(mp_obj_t native) {
    return &((native_with_link_t *)MP_OBJ_TO_PTR(native))->link;
}

static displayio_display_link_t *display_link(mp_obj_t native) {
    return (displayio_display_link_t *)native_link(native);
}

const displayio_protocol_t *displayio_get_protocol(mp_obj_t obj) {
    const displayio_protocol_t *protocol = mp_proto_get(MP_QSTR_protocol_displayio, obj);
    if (protocol == NULL) {
        // Framebuffer protocols embed displayio_protocol_t as their first member.
        protocol = mp_proto_get(MP_QSTR_protocol_framebuffer, obj);
    }
    return protocol;
}

displayio_native_link_t *displayio_native_get_link(mp_obj_t native) {
    return native_link(native);
}

static void list_append(mp_obj_t *head, mp_obj_t native) {
    while (*head != MP_OBJ_NULL) {
        head = &native_link(*head)->next;
    }
    *head = native;
}

static void list_remove(mp_obj_t *head, mp_obj_t native) {
    while (*head != MP_OBJ_NULL) {
        displayio_native_link_t *link = native_link(*head);
        if (*head == native) {
            *head = link->next;
            link->next = MP_OBJ_NULL;
            return;
        }
        head = &link->next;
    }
}

static bool list_contains(mp_obj_t head, mp_obj_t native) {
    for (mp_obj_t entry = head; entry != MP_OBJ_NULL; entry = native_link(entry)->next) {
        if (entry == native) {
            return true;
        }
    }
    return false;
}

#if CIRCUITPY_PERSIST_DISPLAY
static bool display_survives(mp_obj_t native) {
    return native == primary_display || display_link(native)->board;
}
#endif

static bool protocol_is_bus(const displayio_protocol_t *protocol) {
    return protocol->background == NULL;
}

void displayio_display_background_noop(void *self) {
    (void)self;
}

static bool bus_has_display(mp_obj_t bus) {
    for (mp_obj_t native = displays; native != MP_OBJ_NULL; native = native_link(native)->next) {
        if (display_link(native)->bus == bus) {
            return true;
        }
    }
    return false;
}

static void *native_init(void *native, const mp_obj_type_t *type,
    size_t size, mp_obj_t bus, bool board, bool internal) {
    bool static_allocation = native != NULL;
    #if CIRCUITPY_PERSIST_USER_DISPLAY
    displayio_proxy_t *volatile proxy = NULL;
    #endif
    if (!static_allocation) {
        #if CIRCUITPY_PERSIST_USER_DISPLAY
        // Allocate the proxy first so its finalizer can clean up if driver
        // construction fails after the native allocation succeeds.
        proxy = displayio_proxy_new(type);
        native = port_malloc_zero(size, internal);
        if (native == NULL) {
            mp_raise_msg(&mp_type_MemoryError, NULL);
        }
        #else
        // Without persistence the native object is itself a GC object.
        #if MICROPY_GC_INTERNAL_AREAS
        if (internal) {
            gc_internal_memory_enter();
        }
        #endif
        #if MICROPY_ENABLE_FINALISER
        native = m_malloc_helper(size, M_MALLOC_COLLECT | M_MALLOC_WITH_FINALISER);
        #else
        native = m_malloc_helper(size, M_MALLOC_COLLECT);
        #endif
        #if MICROPY_GC_INTERNAL_AREAS
        if (internal) {
            gc_internal_memory_exit();
        }
        #endif
        if (native == NULL) {
            m_malloc_fail(size);
        }
        memset(native, 0, size);
        #endif
    }
    mp_obj_t object = MP_OBJ_FROM_PTR(native);
    ((mp_obj_base_t *)native)->type = type;
    displayio_native_link_t *link = native_link(object);
    *link = (displayio_native_link_t) {
        .static_allocation = static_allocation,
    };
    #if CIRCUITPY_PERSIST_USER_DISPLAY
    if (proxy != NULL) {
        displayio_proxy_attach(object, proxy);
    }
    #endif

    if (protocol_is_bus(displayio_get_protocol(object))) {
        return native;
    }

    displayio_display_link_t *display = display_link(object);
    display->bus = bus;
    display->board = board;
    // Start with the flag clear. A board display's static storage keeps the flag
    // after the display is released, and board_init() can construct the display
    // again in that storage without a reset, such as when waking from fake deep sleep.
    display->release_at_vm_stop = false;
    return native;
}

// Parenthesizing the name stops the macro in lifetime.h from expanding in
// this definition.
void *(displayio_native_init)(void *native, const mp_obj_type_t *type,
    size_t size, mp_obj_t bus, bool board) {
    return native_init(native, type, size, bus, board, false);
}

void *displayio_native_malloc(const mp_obj_type_t *type,
    size_t size, mp_obj_t bus, bool internal) {
    return native_init(NULL, type, size, bus, false, internal);
}

mp_obj_t displayio_register(mp_obj_t native) {
    mp_obj_t *head = protocol_is_bus(displayio_get_protocol(native)) ? &buses : &displays;
    bool registered = list_contains(*head, native);
    // Set up VM state before publishing the object in case setup raises.
    mp_obj_t proxy = displayio_proxy_init(native);
    if (!registered) {
        list_append(head, native);
    }
    return proxy;
}

mp_obj_t displayio_find_registered_bus(mp_obj_t obj) {
    if (obj == MP_OBJ_NULL) {
        return MP_OBJ_NULL;
    }
    // Usually obj is already the bus or proxy. Only a Python subclass needs
    // a native-base lookup.
    bool is_instance = mp_obj_is_instance_type(mp_obj_get_type(obj));
    for (mp_obj_t native = buses; native != MP_OBJ_NULL; native = native_link(native)->next) {
        mp_obj_t base = is_instance ? mp_obj_cast_to_native_base(obj, MP_OBJ_FROM_PTR(mp_obj_get_type(native))) : obj;
        if (base == native) {
            return native;
        }
        #if CIRCUITPY_PERSIST_USER_DISPLAY
        displayio_native_link_t *link = native_link(native);
        if (!link->static_allocation && base != MP_OBJ_NULL && base == link->vm_root) {
            return native;
        }
        #endif
    }
    return MP_OBJ_NULL;
}

void displayio_on_vm_start(void) {
    displayio_proxy_set_vm_active(true);
    #if CIRCUITPY_PERSIST_DISPLAY
    // Recreate bus proxies first because display VM-reference initialization
    // looks up the existing bus proxy.
    for (mp_obj_t bus = buses; bus != MP_OBJ_NULL; bus = native_link(bus)->next) {
        displayio_proxy_init(bus);
    }
    // Give surviving displays new VM references. Static board objects keep their
    // original storage; only their references are allocated in the new heap.
    for (mp_obj_t native = displays; native != MP_OBJ_NULL; native = native_link(native)->next) {
        if (display_survives(native)) {
            displayio_proxy_init(native);
        }
    }
    #endif
}

bool displayio_is_primary_display(const void *native) {
    return primary_display == MP_OBJ_FROM_PTR(native);
}

mp_obj_t displayio_primary_display_native(void) {
    return primary_display;
}

mp_obj_t displayio_display_bus_native(mp_obj_t native) {
    return native == MP_OBJ_NULL ? MP_OBJ_NULL : display_link(native)->bus;
}

mp_obj_t displayio_bus_next(mp_obj_t bus) {
    return bus == MP_OBJ_NULL ? buses : native_link(bus)->next;
}

static void deinit_native_with_protocol(mp_obj_t native, const displayio_protocol_t *protocol) {
    protocol->deinit(MP_OBJ_TO_PTR(native));
    #if CIRCUITPY_PERSIST_DISPLAY
    displayio_native_link_t *link = native_link(native);
    #endif
    #if CIRCUITPY_PERSIST_USER_DISPLAY
    if (!link->static_allocation && link->vm_root != MP_OBJ_NULL) {
        // Keep the native allocation until the proxy is finalized, but drop
        // its VM references so owned resources can be collected immediately.
        displayio_proxy_t *proxy = MP_OBJ_TO_PTR(link->vm_root);
        proxy->gc_heap_pointers = NULL;
    }
    #endif
    #if CIRCUITPY_PERSIST_DISPLAY
    if (link->static_allocation) {
        displayio_proxy_invalidate(native);
    }
    #endif
}

#if CIRCUITPY_PERSIST_USER_DISPLAY
// Only dynamically allocated objects have a proxy finalizer.
static void free_native(mp_obj_t native) {
    displayio_proxy_invalidate(native);
    port_free(MP_OBJ_TO_PTR(native));
}
#endif

static void deinit_native(mp_obj_t native) {
    deinit_native_with_protocol(native, displayio_get_protocol(native));
}

static void bus_deinit(mp_obj_t bus);

static void clear_primary_display(void) {
    primary_display = MP_OBJ_NULL;
    primary_display_identity = MP_OBJ_NULL;
    primary_display_set_by_user = false;
    supervisor_stop_terminal();
}

static void display_deinit(mp_obj_t native, bool release_empty_bus) {
    mp_obj_t bus = display_link(native)->bus;
    list_remove(&displays, native);
    if (native == primary_display) {
        clear_primary_display();
    }
    deinit_native(native);
    if (release_empty_bus && bus != MP_OBJ_NULL && !bus_has_display(bus)) {
        bus_deinit(bus);
    }
}

void displayio_display_deinit(mp_obj_t native) {
    if (native == MP_OBJ_NULL) {
        return;
    }
    display_deinit(native, true);
}

static void bus_deinit(mp_obj_t bus) {
    for (mp_obj_t *cursor = &displays; *cursor != MP_OBJ_NULL;) {
        mp_obj_t native = *cursor;
        if (display_link(native)->bus == bus) {
            display_deinit(native, false);
        } else {
            cursor = &native_link(native)->next;
        }
    }
    list_remove(&buses, bus);
    deinit_native(bus);
}

void displayio_bus_deinit(mp_obj_t native) {
    if (native == MP_OBJ_NULL) {
        return;
    }
    bus_deinit(native);
}

#if CIRCUITPY_PERSIST_DISPLAY
static bool stop_vm_native(mp_obj_t native) {
    const displayio_protocol_t *protocol = displayio_get_protocol(native);
    if (protocol->set_root_group != NULL) {
        protocol->set_root_group(MP_OBJ_TO_PTR(native), NULL);
        if (native == primary_display && !circuitpython_splash.in_group) {
            protocol->set_root_group(MP_OBJ_TO_PTR(native), &circuitpython_splash);
        }
    }
    return protocol->on_vm_stop == NULL || protocol->on_vm_stop(MP_OBJ_TO_PTR(native));
}
#endif

void displayio_display_finalise(void *obj) {
    #if CIRCUITPY_PERSIST_USER_DISPLAY
    if (!gc_ptr_on_heap(obj)) {
        return; // Static board objects aren't finalized.
    }
    displayio_proxy_t *proxy = obj;
    mp_obj_t native = proxy->native;
    if (native == MP_OBJ_NULL) {
        return;
    }
    if (!list_contains(displays, native)) {
        // Construction failed or the display was explicitly deinitialized.
        // The proxy retains the original type even if driver cleanup changed
        // the native type.
        deinit_native_with_protocol(native, displayio_get_protocol(MP_OBJ_FROM_PTR(proxy)));
        free_native(native);
    } else if (display_survives(native) && stop_vm_native(native)) {
        displayio_proxy_invalidate(native);
    } else {
        display_deinit(native, false);
        free_native(native);
    }
    #else
    mp_obj_t native = MP_OBJ_FROM_PTR(obj);
    // The last display can be collected while its bus is still in use
    // by Python. Only the bus's own finalizer should collect it.
    display_deinit(native, false);
    #endif
}

void displayio_bus_finalise(void *obj) {
    #if CIRCUITPY_PERSIST_USER_DISPLAY
    if (!gc_ptr_on_heap(obj)) {
        return;
    }
    displayio_proxy_t *proxy = obj;
    mp_obj_t native = proxy->native;
    if (native == MP_OBJ_NULL) {
        return;
    }
    if (!list_contains(buses, native)) {
        // Construction failed or the bus was explicitly deinitialized.
        deinit_native_with_protocol(native, displayio_get_protocol(MP_OBJ_FROM_PTR(proxy)));
        free_native(native);
    } else if (!bus_has_display(native)) {
        bus_deinit(native);
        free_native(native);
    }
    #else
    mp_obj_t native = MP_OBJ_FROM_PTR(obj);
    // If the bus is finalized first, tear down its attached displays
    // before releasing the hardware they may still need for cleanup.
    bus_deinit(native);
    #endif
}

void displayio_bus_deinit_obj(mp_obj_t obj, const mp_obj_type_t *type) {
    mp_obj_t native = displayio_native_obj(obj, type);
    if (native != MP_OBJ_NULL) {
        displayio_bus_deinit(native);
    }
}

void common_hal_displayio_release_displays(void) {
    for (;;) {
        mp_obj_t native = primary_display;
        if (native == MP_OBJ_NULL) {
            for (native = displays; native != MP_OBJ_NULL; native = native_link(native)->next) {
                if (display_link(native)->board) {
                    break;
                }
            }
        }
        if (native == MP_OBJ_NULL) {
            break;
        }
        mp_obj_t bus = display_link(native)->bus;
        if (bus != MP_OBJ_NULL) {
            bus_deinit(bus);
        } else {
            display_deinit(native, false);
        }
    }
}

#if CIRCUITPY_PERSIST_DISPLAY
static bool stop_vm_display(mp_obj_t native) {
    if (!stop_vm_native(native)) {
        display_deinit(native, true);
        return false;
    }
    displayio_proxy_invalidate(native);
    return true;
}
#endif

void displayio_on_vm_stop(void) {
    // Board displays normally survive a VM stop. Release one now if code cleared
    // it with `supervisor.runtime.display = None` and didn't assign it back
    // afterward. A user display that isn't the primary display is released the
    // same way. The display's bus is also released if no other display uses it.
    for (mp_obj_t *cursor = &displays; *cursor != MP_OBJ_NULL;) {
        mp_obj_t native = *cursor;
        if (display_link(native)->release_at_vm_stop && native != primary_display) {
            display_deinit(native, true);
        } else {
            cursor = &native_link(native)->next;
        }
    }

    #if CIRCUITPY_PERSIST_USER_DISPLAY
    // Release the displays that don't survive this VM stop. Do this before the
    // bus loop below, which releases each bus that no longer has a display.
    // The loop keeps the other buses for the next VM, and moves their objects
    // that are on the VM heap, such as a busio.SPI, out of the heap.
    for (mp_obj_t *cursor = &displays; *cursor != MP_OBJ_NULL;) {
        mp_obj_t native = *cursor;
        if (!display_survives(native)) {
            display_deinit(native, false);
        } else {
            cursor = &native_link(native)->next;
        }
    }
    for (mp_obj_t *cursor = &buses; *cursor != MP_OBJ_NULL;) {
        mp_obj_t native = *cursor;
        if (!bus_has_display(native) || !stop_vm_native(native)) {
            bus_deinit(native);
        } else {
            cursor = &native_link(native)->next;
        }
    }
    #else
    // The VM's finalizers handle user displays. Only clear the primary slot.
    if (primary_display != MP_OBJ_NULL && !display_link(primary_display)->board) {
        clear_primary_display();
    }
    #endif

    #if CIRCUITPY_PERSIST_DISPLAY
    // Detach old root groups from non-primary board displays before putting
    // the terminal splash on the primary.
    for (mp_obj_t *cursor = &displays; *cursor != MP_OBJ_NULL;) {
        mp_obj_t native = *cursor;
        if (native == primary_display || !display_link(native)->board || stop_vm_display(native)) {
            cursor = &native_link(native)->next;
        }
    }
    if (primary_display != MP_OBJ_NULL) {
        stop_vm_display(primary_display);
    }
    for (mp_obj_t bus = buses; bus != MP_OBJ_NULL; bus = native_link(bus)->next) {
        displayio_proxy_invalidate(bus);
    }
    #endif
    primary_display_identity = MP_OBJ_NULL;
    displayio_proxy_set_vm_active(false);
}

void displayio_gc_collect(void) {
    gc_collect_root(&primary_display_identity, 1);
    #if !CIRCUITPY_PERSIST_USER_DISPLAY
    gc_collect_root(&primary_display, 1);
    #endif
    #if CIRCUITPY_PERSIST_DISPLAY
    for (mp_obj_t native = displays; native != MP_OBJ_NULL; native = native_link(native)->next) {
        displayio_native_link_t *link = native_link(native);
        if (link->static_allocation || display_survives(native)) {
            #if CIRCUITPY_PERSIST_USER_DISPLAY
            gc_collect_root(&link->vm_root, 1);
            #else
            if (link->static_allocation) {
                // Static board objects are outside the GC heap, so trace their
                // separately allocated VM references.
                gc_collect_root(&link->vm_root, 1);
            } else {
                // Dynamic native objects are GC allocations in this mode.
                // Marking one also traces the pointers in its native area.
                gc_collect_root(&native, 1);
            }
            #endif
        }
        #if CIRCUITPY_PERSIST_USER_DISPLAY
        // Keep the bus alive until its displays have finished finalizing.
        mp_obj_t bus = display_link(native)->bus;
        if (bus != MP_OBJ_NULL) {
            gc_collect_root(&native_link(bus)->vm_root, 1);
        }
        #endif
    }
    for (mp_obj_t bus = buses; bus != MP_OBJ_NULL; bus = native_link(bus)->next) {
        displayio_native_link_t *link = native_link(bus);
        if (link->static_allocation) {
            gc_collect_root(&link->vm_root, 1);
        }
    }
    #endif
    #if CIRCUITPY_DISPLAYIO_LVGL
    displayio_lvgl_gc_collect();
    #endif
}

mp_obj_t common_hal_supervisor_runtime_get_display(void) {
    return primary_display_identity != MP_OBJ_NULL ?
           primary_display_identity : displayio_proxy(primary_display);
}

static mp_obj_t find_display(mp_obj_t obj) {
    for (mp_obj_t native = displays; native != MP_OBJ_NULL; native = native_link(native)->next) {
        const mp_obj_type_t *type = mp_obj_get_type(native);
        if (displayio_native_obj(obj, type) == native) {
            return native;
        }
    }
    return MP_OBJ_NULL;
}

void common_hal_supervisor_runtime_set_display(mp_obj_t new_primary, bool set_by_user) {
    if (new_primary == mp_const_none) {
        if (primary_display != MP_OBJ_NULL && display_link(primary_display)->board) {
            display_link(primary_display)->release_at_vm_stop = true;
        }
        clear_primary_display();
        return;
    }
    mp_obj_t native = find_display(new_primary);
    if (native != MP_OBJ_NULL) {
        display_link(native)->release_at_vm_stop = false;
        primary_display = native;
        primary_display_identity = new_primary;
        primary_display_set_by_user = set_by_user;
        const displayio_protocol_t *protocol = displayio_get_protocol(native);
        if (protocol->get_root_group != NULL && protocol->set_root_group != NULL &&
            protocol->get_root_group(MP_OBJ_TO_PTR(native)) == mp_const_none &&
            !circuitpython_splash.in_group) {
            protocol->set_root_group(MP_OBJ_TO_PTR(native), &circuitpython_splash);
        }
        return;
    }
    mp_raise_TypeError_varg(MP_ERROR_TEXT("%q must be of type %q or %q, not %q"), MP_QSTR_Display, MP_QSTR_AnyDisplay, MP_QSTR_None, mp_obj_get_type(new_primary)->name);
}

bool common_hal_supervisor_runtime_display_set_by_user(void) {
    return primary_display_set_by_user;
}

void displayio_background(void) {
    if (mp_hal_is_interrupted() || autoreload_ready()) {
        return;
    }
    for (mp_obj_t native = displays; native != MP_OBJ_NULL; native = native_link(native)->next) {
        const displayio_protocol_t *protocol = displayio_get_protocol(native);
        if (protocol->background != NULL) {
            protocol->background(MP_OBJ_TO_PTR(native));
        }
    }
}
