// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2018 Scott Shawcroft for Adafruit Industries
//
// SPDX-License-Identifier: MIT

#pragma once

#include "shared-module/displayio/lifetime.h"

#include <stdbool.h>

#include "common-hal/busio/SPI.h"
#include "common-hal/digitalio/DigitalInOut.h"
#include "shared-module/displayio/Group.h"

typedef struct fourwire_fourwire_gc_heap_pointers fourwire_fourwire_gc_heap_pointers_t;

typedef struct {
    mp_obj_base_t base;
    displayio_bus_lifetime_t bus_lifetime;
    busio_spi_obj_t inline_bus;
    #if CIRCUITPY_FOURWIRE_MULTI
    size_t bus_count;
    #else
    busio_spi_obj_t *bus;
    mp_obj_t chip_select;
    bool own_chip_select;
    #endif
    size_t chip_select_count;
    #if CIRCUITPY_FOURWIRE_MULTI
    // Also keeps static objects connected to their VM-owned arrays.
    fourwire_fourwire_gc_heap_pointers_t *gc_pointers;
    #endif
    mp_obj_t command;
    mp_obj_t reset;
    uint32_t frequency;
    uint8_t polarity;
    uint8_t phase;
    bool own_command;
    bool own_reset;
    bool deinited;
    #if CIRCUITPY_BUSIO_SPI_ASYNC && !CIRCUITPY_FOURWIRE_MULTI
    circuitpy_async_flag_t sent;   // set once the last send_async has been sent
    #endif
} fourwire_fourwire_obj_t;

struct fourwire_fourwire_gc_heap_pointers {
    #if CIRCUITPY_FOURWIRE_MULTI
    mp_obj_t *buses;
    mp_obj_t *chip_selects;
    bool *own_chip_selects;
    #if CIRCUITPY_BUSIO_SPI_ASYNC
    circuitpy_async_flag_t *sent;
    #endif
    #else
    mp_obj_t bus;
    mp_obj_t chip_select;
    #endif
    mp_obj_t command;
    mp_obj_t reset;
};

fourwire_fourwire_gc_heap_pointers_t *fourwire_fourwire_on_vm_start(fourwire_fourwire_obj_t *self);
