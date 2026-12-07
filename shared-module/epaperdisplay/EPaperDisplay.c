// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2019 Scott Shawcroft for Adafruit Industries
//
// SPDX-License-Identifier: MIT

#include "shared-bindings/epaperdisplay/EPaperDisplay.h"

#include "shared-module/displayio/__init__.h"
#include "supervisor/shared/display.h"

bool common_hal_epaperdisplay_epaperdisplay_is_deinited(epaperdisplay_epaperdisplay_obj_t *self) {
    return self->epaper.core.deinited;
}

#if CIRCUITPY_EPAPERDISPLAY_FAST
bool common_hal_epaperdisplay_epaperdisplay_has_lag_frames(epaperdisplay_epaperdisplay_obj_t *self) {
    return self->epaper.lag.frames > 0;
}
#endif

size_t maybe_refresh_epaperdisplay(void) {
    mp_obj_t native = displayio_primary_display_native();
    if (native != MP_OBJ_NULL && mp_obj_get_type(native) == &epaperdisplay_epaperdisplay_type) {
        epaperdisplay_epaperdisplay_obj_t *display = MP_OBJ_TO_PTR(native);
        if (display->epaper.core.current_group == &circuitpython_splash) {
            size_t time_to_refresh = common_hal_epaperdisplay_epaperdisplay_get_time_to_refresh(display);
            if (time_to_refresh > 0) {
                return time_to_refresh;
            }
            if (common_hal_epaperdisplay_epaperdisplay_refresh(display)) {
                return 0;
            }
            // If we could refresh but it failed, then we want to retry.
            return 1;
        }
    }
    // Return 0 if no primary ePaper display is available to pretend it was updated.
    return 0;
}

epaperdisplay_epaperdisplay_gc_heap_pointers_t *epaperdisplay_epaperdisplay_on_vm_start(epaperdisplay_epaperdisplay_obj_t *self) {
    epaperdisplay_epaperdisplay_gc_heap_pointers_t *vm = m_new_obj(epaperdisplay_epaperdisplay_gc_heap_pointers_t);
    #if CIRCUITPY_EPAPERDISPLAY_FAST
    vm->held_exception = self->epaper.lag.held_exception;
    #endif
    vm->bus = displayio_proxy(self->link.bus);
    displayio_display_core_on_vm_start(&self->epaper.core, &vm->core);
    return vm;
}

static bool epaper_protocol_is_deinited(void *self) {
    return common_hal_epaperdisplay_epaperdisplay_is_deinited(self);
}

static void epaper_protocol_deinit(void *self) {
    #if CIRCUITPY_EPAPERDISPLAY_FAST
    // The VM is ending, so whatever holds the bus can never let it go.
    epaperdisplay_epaperdisplay_end_held_bus(self);
    #endif
    release_epaperdisplay(self);
}

#if CIRCUITPY_PERSIST_DISPLAY
static void *epaper_protocol_on_vm_start(void *self) {
    return epaperdisplay_epaperdisplay_on_vm_start(self);
}
#endif

static void epaper_protocol_background(void *self) {
    epaperdisplay_epaperdisplay_background(self);
}

#if CIRCUITPY_PERSIST_DISPLAY
static bool epaper_protocol_on_vm_stop(void *self_in) {
    epaperdisplay_epaperdisplay_obj_t *self = self_in;
    #if CIRCUITPY_EPAPERDISPLAY_FAST
    epaperdisplay_epaperdisplay_end_held_bus(self);
    if (self->epaper.lag.frames > 0) {
        // Lag mode must finish and release its waveform on reload.
        return false;
    }
    #endif
    epaperdisplay_epaperdisplay_reset(self);
    displayio_display_core_on_vm_stop(&self->epaper.core);
    return true;
}
#endif

static mp_obj_t epaper_protocol_get_root_group(void *self) {
    return common_hal_epaperdisplay_epaperdisplay_get_root_group(self);
}

static bool epaper_protocol_set_root_group(void *self, displayio_group_t *root_group) {
    return common_hal_epaperdisplay_epaperdisplay_set_root_group(self, root_group);
}

const displayio_protocol_t epaperdisplay_epaperdisplay_protocol = {
    MP_PROTO_IMPLEMENT(MP_QSTR_protocol_displayio)
    .deinit = epaper_protocol_deinit,
    .is_deinited = epaper_protocol_is_deinited,
    #if CIRCUITPY_PERSIST_DISPLAY
    .on_vm_start = epaper_protocol_on_vm_start,
    .on_vm_stop = epaper_protocol_on_vm_stop,
    #endif
    .get_root_group = epaper_protocol_get_root_group,
    .set_root_group = epaper_protocol_set_root_group,
    .background = epaper_protocol_background,
};
