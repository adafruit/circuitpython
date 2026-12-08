// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2016 Scott Shawcroft for Adafruit Industries
//
// SPDX-License-Identifier: MIT

#pragma once

#include "py/obj.h"

// CIRCUITPY-CHANGE: MP_TYPE_FLAG_HAS_SPECIAL_ACCESSORS marks classes with
// properties, descriptors, __delattr__ or __setattr___.
// When defining native classes that use properties, you *must* set the
// MP_TYPE_FLAG_HAS_SPECIAL_ACCESSORS flag. Otherwise, the property will be
// ignored.

#if MICROPY_PY_BUILTINS_PROPERTY

typedef struct _mp_obj_property_t {
    mp_obj_base_t base;
    mp_obj_t proxy[3]; // getter, setter, deleter
} mp_obj_property_t;

#if MICROPY_PY_OPTIMIZE_PROPERTY_FLASH_SIZE
typedef struct _mp_obj_property_getter_t {
    mp_obj_base_t base;
    mp_obj_t proxy[1]; // getter
} mp_obj_property_getter_t;

typedef struct _mp_obj_property_getset_t {
    mp_obj_base_t base;
    mp_obj_t proxy[2]; // getter, setter
} mp_obj_property_getset_t;

#define MP_PROPERTY_GETTER(P, G) const mp_obj_property_getter_t P __attribute((section(".property_getter"))) = {.base.type = &mp_type_property, .proxy = {G}}
#define MP_PROPERTY_GETSET(P, G, S) const mp_obj_property_getset_t P __attribute((section(".property_getset"))) = {.base.type = &mp_type_property, .proxy = {G, S}}

#else
typedef struct _mp_obj_property_t mp_obj_property_getter_t;
typedef struct _mp_obj_property_t mp_obj_property_getset_t;

#define MP_PROPERTY_GETTER(P, G) const mp_obj_property_t P = {.base.type = &mp_type_property, .proxy = {G, MP_ROM_NONE, MP_ROM_NONE}}
#define MP_PROPERTY_GETSET(P, G, S) const mp_obj_property_t P = {.base.type = &mp_type_property, .proxy = {G, S, MP_ROM_NONE}}
#endif

// CIRCUITPY-CHANGE: native properties hold C functions instead of function objects.
typedef struct _mp_obj_native_property_t {
    mp_obj_base_t base;
    mp_fun_1_t get;
    mp_fun_2_t set; // only in mp_type_native_property_getset objects
} mp_obj_native_property_t;

typedef struct _mp_obj_native_property_getter_t {
    mp_obj_base_t base;
    mp_fun_1_t get;
} mp_obj_native_property_getter_t;

extern const mp_obj_type_t mp_type_native_property_getter;
extern const mp_obj_type_t mp_type_native_property_getset;

#define MP_PROPERTY_GETTER_FN(P, G) const mp_obj_native_property_getter_t P = {.base.type = &mp_type_native_property_getter, .get = G}
#define MP_PROPERTY_GETSET_FN(P, G, S) const mp_obj_native_property_t P = {.base.type = &mp_type_native_property_getset, .get = G, .set = S}

static inline bool mp_obj_is_property(mp_const_obj_t o) {
    if (!mp_obj_is_obj(o)) {
        return false;
    }
    const mp_obj_type_t *type = ((mp_obj_base_t *)MP_OBJ_TO_PTR(o))->type;
    return type == &mp_type_property || type == &mp_type_native_property_getter || type == &mp_type_native_property_getset;
}

mp_obj_t mp_obj_property_load(mp_obj_t prop, mp_obj_t self);
bool mp_obj_property_store(mp_obj_t prop, mp_obj_t self, mp_obj_t value);

#endif  // MICROPY_PY_BUILTINS_PROPERTY
