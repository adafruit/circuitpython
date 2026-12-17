// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-License-Identifier: MIT

#pragma once

#include "py/obj.h"
#include "py/proto.h"
#include "shared-bindings/displayio/Group.h"

// Every display and bus shares this protocol. Display-only methods are NULL
// for buses; background also identifies a native object as a display.
typedef struct {
    MP_PROTOCOL_HEAD // MP_QSTR_protocol_displayio, or protocol_framebuffer when embedded

    // The lifecycle hooks run in native code. Only on_vm_start may allocate on the
    // GC heap. deinit, on_vm_stop and background must not run Python or trigger collection.
    // Permanently release the hardware, including from a GC finalizer. It
    // may wait for hardware, but must not raise. The gc_heap_pointers must
    // not be used after deinit.
    void (*deinit)(void *self);
    // Return the object's own teardown state. Does not raise.
    bool (*is_deinited)(void *self);
    // Allocate VM-owned references for a new VM and return a pointer to them.
    void *(*on_vm_start)(void *self);
    // Stop the current VM for an object that survives: detach VM-owned
    // references (root groups become None, or the console for the primary).
    // Drop any cached pointers into the VM reference block before returning
    // true. Return false to deinitialize instead.
    bool (*on_vm_stop)(void *self);
    // Get and set the root group on a display. Both are NULL for buses. Primary selection uses
    // these to attach the splash only when the display returns mp_const_none for its current root.
    mp_obj_t (*get_root_group)(void *self);
    bool (*set_root_group)(void *self, displayio_group_t *root_group);
    // Background refresh work. NULL for buses.
    void (*background)(void *self);
} displayio_protocol_t;

// Displays with no legacy background work still set background to this so the
// protocol can distinguish displays from buses.
void displayio_display_background_noop(void *self);

// This link follows mp_obj_base_t in each native object. The registry heads
// are not GC roots.
typedef struct {
    mp_obj_t next;
    // The static object's VM references, or the dynamic object's proxy.
    mp_obj_t vm_root;
    // Storage supplied by the board, rather than allocated here. The port
    // heap API has no ownership query (and the VM heap may live inside it).
    bool static_allocation;
} displayio_native_link_t;

typedef struct {
    displayio_native_link_t native;
    mp_obj_t bus;
    bool board;
    // True after `supervisor.runtime.display = None` cleared this board display
    // as the primary display. displayio_on_vm_stop() then releases the display,
    // unless code assigned it back to `supervisor.runtime.display` afterward.
    bool release_at_vm_stop;
} displayio_display_link_t;

typedef displayio_native_link_t displayio_bus_lifetime_t;

// Access the lifetime link of a native object and the protocol of either a
// native object or its proxy.
displayio_native_link_t *displayio_native_get_link(mp_obj_t native);
const displayio_protocol_t *displayio_get_protocol(mp_obj_t obj);

// Prepare a native object and its lifetime link. The displayio protocol comes
// from type, directly or embedded in its framebuffer protocol. If native is
// NULL, allocate size bytes from the GC heap in simple mode or the port heap
// otherwise. Full mode also allocates dynamic objects' proxies now so failed
// construction is finalized safely. Displays pass their bus; buses pass MP_OBJ_NULL.
// Constructors call displayio_register() as their last step. It is idempotent
// so bindings can use it to retrieve the Python proxy.
void *displayio_native_init(void *native, const mp_obj_type_t *type,
    size_t size, mp_obj_t bus, bool board);

// Allocate and prepare a native object explicitly. Set internal to force the
// native allocation into internal RAM in either allocation mode.
void *displayio_native_malloc(const mp_obj_type_t *type,
    size_t size, mp_obj_t bus, bool internal);
#if !CIRCUITPY_PERSIST_DISPLAY
// A board display must outlive the VM, so fail the build if a board creates
// one while CIRCUITPY_BOARD_DISPLAY is 0.
#define displayio_native_init(native, type, size, bus, board) ({ \
        _Static_assert(!(board), \
    "board display needs CIRCUITPY_BOARD_DISPLAY = 1"); \
        displayio_native_init(native, type, size, bus, board); \
    })
#endif
mp_obj_t displayio_register(mp_obj_t native);
// At teardown release non-survivors and detach the surviving VM proxies.
void displayio_on_vm_start(void);
void displayio_on_vm_stop(void);

// Look up a bus or framebuffer managed by displayio and return its native
// object. A framebuffer owned elsewhere (e.g., usb_video's singleton) has
// no displayio lifetime link and is not in the registry.
mp_obj_t displayio_find_registered_bus(mp_obj_t obj);

// Native lifetime operations.
void displayio_display_deinit(mp_obj_t native);
// Finalize the native object.
void displayio_display_finalise(void *obj);
void displayio_bus_deinit(mp_obj_t native_bus);
void displayio_bus_deinit_obj(mp_obj_t obj, const mp_obj_type_t *type);
void displayio_bus_finalise(void *obj);

bool displayio_is_primary_display(const void *native);
mp_obj_t displayio_primary_display_native(void);
mp_obj_t displayio_display_bus_native(mp_obj_t native);
// Iterate registered bus/framebuffer objects. Pass MP_OBJ_NULL to start.
mp_obj_t displayio_bus_next(mp_obj_t bus);

void displayio_background(void);
void displayio_gc_collect(void);
