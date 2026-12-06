// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2020 Jeff Epler for Adafruit Industries
//
// SPDX-License-Identifier: MIT

#pragma once

#include "shared-module/displayio/lifetime.h"

#include "py/obj.h"
#include "lib/protomatter/src/core.h"
#include "shared-bindings/digitalio/DigitalInOut.h"

extern const mp_obj_type_t rgbmatrix_RGBMatrix_type;
typedef struct {
    mp_obj_base_t base;
    displayio_bus_lifetime_t bus_lifetime;
    mp_obj_t framebuffer;
    mp_buffer_info_t bufinfo;
    Protomatter_core protomatter;
    void *timer;
    uint32_t bufsize;
    uint16_t width;
    uint8_t rgb_pins[30];
    uint8_t addr_pins[10];
    uint8_t clock_pin, latch_pin, oe_pin;
    uint8_t rgb_count, addr_count, row_addr_count;
    uint8_t bit_depth;
    bool core_is_initialized;
    bool paused;
    bool doublebuffer;
    bool serpentine;
    int8_t tile;
    // DigitalInOut objects that own each of the pins. They claim the pins and
    // release them when they are deinitialized.
    digitalio_digitalinout_obj_t *pin_digitalinouts[30 + 10 + 3];
    uint8_t pin_digitalinout_count;
    bool deinited;
} rgbmatrix_rgbmatrix_obj_t;

typedef struct {
    mp_obj_t framebuffer;
} rgbmatrix_rgbmatrix_gc_heap_pointers_t;

rgbmatrix_rgbmatrix_gc_heap_pointers_t *rgbmatrix_rgbmatrix_on_vm_start(rgbmatrix_rgbmatrix_obj_t *self);
