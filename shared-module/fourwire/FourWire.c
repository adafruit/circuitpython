// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2018 Scott Shawcroft for Adafruit Industries
//
// SPDX-License-Identifier: MIT

#include "shared-bindings/fourwire/FourWire.h"

#include "py/gc.h"
#include <string.h>
#include "shared-bindings/busio/SPI.h"
#include "shared-bindings/digitalio/DigitalInOut.h"
#include "shared-bindings/digitalio/DigitalInOutProtocol.h"
#include "shared-bindings/microcontroller/Pin.h"
#include "shared-bindings/microcontroller/__init__.h"
#include "shared-bindings/time/__init__.h"
#include "supervisor/port.h"
#include "supervisor/port_heap.h"

// Access every bus and chip select uniformly. Multi mode stores the mp_obj_t arrays
// in gc_heap_pointers so that the GC traces the actual objects, including DigitalInOuts
// constructed internally from pins.
static size_t bus_count(fourwire_fourwire_obj_t *self) {
    #if CIRCUITPY_FOURWIRE_MULTI
    return self->bus_count;
    #else
    (void)self;
    return 1;
    #endif
}

static busio_spi_obj_t *bus_at(fourwire_fourwire_obj_t *self, size_t index) {
    #if CIRCUITPY_FOURWIRE_MULTI
    return MP_OBJ_TO_PTR(self->gc_pointers->buses[index]);
    #else
    (void)index;
    return self->bus;
    #endif
}

#if CIRCUITPY_BUSIO_SPI_ASYNC
static circuitpy_async_flag_t *sent_at(fourwire_fourwire_obj_t *self, size_t index) {
    #if CIRCUITPY_FOURWIRE_MULTI
    return &self->gc_pointers->sent[index];
    #else
    (void)index;
    return &self->sent;
    #endif
}
#endif

static size_t chip_select_count(fourwire_fourwire_obj_t *self) {
    return self->chip_select_count;
}

static mp_obj_t *chip_select_array(fourwire_fourwire_obj_t *self) {
    #if CIRCUITPY_FOURWIRE_MULTI
    return self->gc_pointers->chip_selects;
    #else
    return &self->chip_select;
    #endif
}

static bool *own_chip_select_array(fourwire_fourwire_obj_t *self) {
    #if CIRCUITPY_FOURWIRE_MULTI
    return self->gc_pointers->own_chip_selects;
    #else
    return &self->own_chip_select;
    #endif
}

// The chip select at index, or None.
static mp_obj_t chip_select_at(fourwire_fourwire_obj_t *self, size_t index) {
    return chip_select_array(self)[index];
}

static bool has_chip_select(fourwire_fourwire_obj_t *self) {
    for (size_t i = 0; i < chip_select_count(self); i++) {
        if (chip_select_at(self, i) != mp_const_none) {
            return true;
        }
    }
    return false;
}

// Lock every bus, or none of them: a busy bus releases the ones locked before it.
static bool lock_buses(fourwire_fourwire_obj_t *self) {
    for (size_t i = 0; i < bus_count(self); i++) {
        if (!common_hal_busio_spi_try_lock(bus_at(self, i))) {
            while (i > 0) {
                common_hal_busio_spi_unlock(bus_at(self, --i));
            }
            return false;
        }
    }
    return true;
}

static void unlock_buses(fourwire_fourwire_obj_t *self) {
    for (size_t i = 0; i < bus_count(self); i++) {
        common_hal_busio_spi_unlock(bus_at(self, i));
    }
}

// Set every chip select together. Returns the first error, after trying them all, so that
// none is left asserted when an IO expander fails.
static mp_negative_errno_t set_chip_selects(fourwire_fourwire_obj_t *self, bool value) {
    mp_negative_errno_t error = 0;
    for (size_t i = 0; i < chip_select_count(self); i++) {
        mp_obj_t chip_select = chip_select_at(self, i);
        if (chip_select != mp_const_none) {
            mp_negative_errno_t result = digitalinout_protocol_set_value(chip_select, value);
            if (result != 0) {
                error = result;
            }
        }
    }
    return error;
}

// Send data on every bus. Asynchronous transfers are started on all of the buses before
// any of them is waited for, so they transmit at the same time.
static void write_buses(fourwire_fourwire_obj_t *self, const uint8_t *data, uint32_t data_length) {
    #if CIRCUITPY_BUSIO_SPI_ASYNC
    if (bus_count(self) > 1) {
        for (size_t i = 0; i < bus_count(self); i++) {
            common_hal_busio_spi_write_start(bus_at(self, i), data, data_length, sent_at(self, i));
        }
        for (size_t i = 0; i < bus_count(self); i++) {
            common_hal_busio_spi_end(bus_at(self, i));
        }
        return;
    }
    #endif
    for (size_t i = 0; i < bus_count(self); i++) {
        common_hal_busio_spi_write(bus_at(self, i), data, data_length);
    }
}

#if CIRCUITPY_FOURWIRE_MULTI
static fourwire_fourwire_gc_heap_pointers_t *allocate_gc_pointers(size_t n_buses,
    size_t n_chip_selects, bool vm_heap) {
    fourwire_fourwire_gc_heap_pointers_t *volatile gc_pointers;
    if (vm_heap) {
        gc_pointers = m_new_obj(fourwire_fourwire_gc_heap_pointers_t);
        gc_pointers->buses = NULL;
        gc_pointers->chip_selects = NULL;
        gc_pointers->own_chip_selects = NULL;
        #if CIRCUITPY_BUSIO_SPI_ASYNC
        gc_pointers->sent = NULL;
        #endif
        gc_pointers->command = MP_OBJ_NULL;
        gc_pointers->reset = MP_OBJ_NULL;
        gc_pointers->buses = m_new(mp_obj_t, n_buses);
        gc_pointers->chip_selects = m_new(mp_obj_t, n_chip_selects);
        gc_pointers->own_chip_selects = m_new(bool, n_chip_selects);
        #if CIRCUITPY_BUSIO_SPI_ASYNC
        gc_pointers->sent = m_new(circuitpy_async_flag_t, n_buses);
        #endif
    } else {
        gc_pointers = port_malloc_zero(sizeof(*gc_pointers), false);
        if (gc_pointers != NULL) {
            gc_pointers->buses = port_malloc_zero(n_buses * sizeof(mp_obj_t), false);
            gc_pointers->chip_selects = port_malloc_zero(n_chip_selects * sizeof(mp_obj_t), false);
            gc_pointers->own_chip_selects = port_malloc_zero(n_chip_selects * sizeof(bool), false);
            #if CIRCUITPY_BUSIO_SPI_ASYNC
            gc_pointers->sent = port_malloc_zero(n_buses * sizeof(circuitpy_async_flag_t), false);
            #endif
            if (gc_pointers->buses == NULL || gc_pointers->chip_selects == NULL || gc_pointers->own_chip_selects == NULL
                #if CIRCUITPY_BUSIO_SPI_ASYNC
                || gc_pointers->sent == NULL
                #endif
                ) {
                port_free(gc_pointers->buses);
                port_free(gc_pointers->chip_selects);
                port_free(gc_pointers->own_chip_selects);
                #if CIRCUITPY_BUSIO_SPI_ASYNC
                port_free((void *)gc_pointers->sent);
                #endif
                port_free(gc_pointers);
                gc_pointers = NULL;
            }
        }
    }
    return gc_pointers;
}

#if CIRCUITPY_PERSIST_USER_DISPLAY
static void copy_gc_pointers(fourwire_fourwire_obj_t *self,
    fourwire_fourwire_gc_heap_pointers_t *dest,
    const fourwire_fourwire_gc_heap_pointers_t *src) {
    memcpy(dest->buses, src->buses, self->bus_count * sizeof(mp_obj_t));
    memcpy(dest->chip_selects, src->chip_selects, self->chip_select_count * sizeof(mp_obj_t));
    memcpy(dest->own_chip_selects, src->own_chip_selects, self->chip_select_count * sizeof(bool));
    dest->command = src->command;
    dest->reset = src->reset;
}
#endif

static void free_port_gc_pointers(fourwire_fourwire_gc_heap_pointers_t *gc_pointers) {
    if (gc_pointers == NULL || gc_ptr_on_heap(gc_pointers)) {
        return;
    }
    port_free(gc_pointers->buses);
    port_free(gc_pointers->chip_selects);
    port_free(gc_pointers->own_chip_selects);
    #if CIRCUITPY_BUSIO_SPI_ASYNC
    port_free((void *)gc_pointers->sent);
    #endif
    port_free(gc_pointers);
}
#endif

void common_hal_fourwire_fourwire_construct(fourwire_fourwire_obj_t *self,
    mp_obj_t spi, mp_obj_t command,
    mp_obj_t chip_select, mp_obj_t reset, uint32_t baudrate,
    uint8_t polarity, uint8_t phase) {

    self->deinited = false;
    // board.c constructs inline_bus without its type.
    self->inline_bus.base.type = &busio_spi_type;
    mp_obj_t single_chip_select = chip_select;
    mp_obj_t *chip_selects = &single_chip_select;
    #if CIRCUITPY_FOURWIRE_MULTI
    self->bus_count = 0;
    self->chip_select_count = 0;
    self->gc_pointers = NULL;

    mp_obj_t single_bus = spi;
    mp_obj_t *buses = &single_bus;
    size_t n_buses = 1;
    size_t n_chip_selects = 1;
    if (mp_obj_is_type(spi, &mp_type_tuple) || mp_obj_is_type(spi, &mp_type_list)) {
        mp_obj_get_array(spi, &n_buses, &buses);
        if (n_buses == 0) {
            mp_raise_ValueError_varg(MP_ERROR_TEXT("%q must not be empty"), MP_QSTR_spi_bus);
        }
    }
    if (chip_select != mp_const_none &&
        (mp_obj_is_type(chip_select, &mp_type_tuple) || mp_obj_is_type(chip_select, &mp_type_list))) {
        mp_obj_get_array(chip_select, &n_chip_selects, &chip_selects);
        if (n_chip_selects == 0) {
            chip_selects = &single_chip_select;
            single_chip_select = mp_const_none;
            n_chip_selects = 1;
        }
    }

    for (size_t i = 0; i < n_buses; i++) {
        busio_spi_obj_t *bus = validate_obj_is_spi_bus(buses[i], MP_QSTR_spi_bus);
        for (size_t j = 0; j < i; j++) {
            if (bus == MP_OBJ_TO_PTR(buses[j])) {
                mp_raise_ValueError_varg(MP_ERROR_TEXT("Invalid %q"), MP_QSTR_spi_bus);
            }
        }
    }

    // A board constructs its static object before the VM heap exists. In that case use
    // temporary port-heap storage; on_vm_start moves the arrays to the VM heap.
    fourwire_fourwire_gc_heap_pointers_t *volatile gc_pointers =
        allocate_gc_pointers(n_buses, n_chip_selects, gc_alloc_possible());
    if (gc_pointers == NULL) {
        mp_raise_msg(&mp_type_MemoryError, NULL);
    }
    self->gc_pointers = gc_pointers;
    for (size_t i = 0; i < n_buses; i++) {
        gc_pointers->buses[i] = buses[i];
    }
    for (size_t i = 0; i < n_chip_selects; i++) {
        gc_pointers->chip_selects[i] = mp_const_none;
        gc_pointers->own_chip_selects[i] = false;
    }
    self->bus_count = n_buses;
    self->chip_select_count = n_chip_selects;
    #else
    self->bus = validate_obj_is_spi_bus(spi, MP_QSTR_spi_bus);
    self->chip_select_count = 1;
    self->chip_select = mp_const_none;
    self->own_chip_select = false;
    #endif

    self->frequency = baudrate;
    self->polarity = polarity;
    self->phase = phase;

    // Allocate the pins in the same place as self.
    bool use_port_allocation = !gc_alloc_possible() || !gc_ptr_on_heap(self);

    self->command = digitalinout_protocol_from_pin(command, MP_QSTR_command, true, use_port_allocation, &self->own_command);
    if (self->command != mp_const_none) {
        digitalinout_protocol_switch_to_output(self->command, true, DRIVE_MODE_PUSH_PULL);
    }

    self->reset = digitalinout_protocol_from_pin(reset, MP_QSTR_reset, true, use_port_allocation, &self->own_reset);
    if (self->reset != mp_const_none) {
        digitalinout_protocol_switch_to_output(self->reset, true, DRIVE_MODE_PUSH_PULL);
        common_hal_fourwire_fourwire_reset(self);
    }

    mp_obj_t *converted_chip_selects = chip_select_array(self);
    bool *own_chip_selects = own_chip_select_array(self);
    for (size_t i = 0; i < self->chip_select_count; i++) {
        converted_chip_selects[i] = digitalinout_protocol_from_pin(chip_selects[i], MP_QSTR_chip_select,
            true, use_port_allocation, &own_chip_selects[i]);
        if (converted_chip_selects[i] != mp_const_none) {
            digitalinout_protocol_switch_to_output(converted_chip_selects[i], true, DRIVE_MODE_PUSH_PULL);
        }
    }

    displayio_register(MP_OBJ_FROM_PTR(self));
}

bool common_hal_fourwire_fourwire_is_deinited(fourwire_fourwire_obj_t *self) {
    return self->deinited;
}

void common_hal_fourwire_fourwire_deinit(fourwire_fourwire_obj_t *self) {
    if (common_hal_fourwire_fourwire_is_deinited(self)) {
        return;
    }
    #if CIRCUITPY_FOURWIRE_MULTI
    if (self->bus_count > 0 && bus_at(self, 0) == &self->inline_bus) {
        common_hal_busio_spi_deinit(bus_at(self, 0));
    }
    #else
    if (self->bus == &self->inline_bus) {
        common_hal_busio_spi_deinit(self->bus);
    }
    #endif

    // Only deinit and free the pins if we own them.
    if (self->command != mp_const_none && self->own_command) {
        digitalinout_protocol_deinit(self->command);
        circuitpy_free_obj(self->command);
    }
    mp_obj_t *chip_selects = self->chip_select_count > 0 ? chip_select_array(self) : NULL;
    bool *own_chip_selects = self->chip_select_count > 0 ? own_chip_select_array(self) : NULL;
    for (size_t i = 0; i < self->chip_select_count; i++) {
        if (chip_selects[i] != mp_const_none && own_chip_selects[i]) {
            digitalinout_protocol_deinit(chip_selects[i]);
            circuitpy_free_obj(chip_selects[i]);
        }
        chip_selects[i] = mp_const_none;
        own_chip_selects[i] = false;
    }
    #if CIRCUITPY_FOURWIRE_MULTI
    for (size_t i = 0; i < self->bus_count; i++) {
        self->gc_pointers->buses[i] = mp_const_none;
    }
    #endif
    if (self->reset != mp_const_none && self->own_reset) {
        digitalinout_protocol_deinit(self->reset);
        circuitpy_free_obj(self->reset);
    }
    self->command = mp_const_none;
    self->reset = mp_const_none;
    #if CIRCUITPY_FOURWIRE_MULTI
    self->bus_count = 0;
    self->chip_select_count = 0;
    if (self->gc_pointers != NULL) {
        self->gc_pointers->command = mp_const_none;
        self->gc_pointers->reset = mp_const_none;
        free_port_gc_pointers(self->gc_pointers);
    }
    self->gc_pointers = NULL;
    #endif
    self->deinited = true;
}

static void fourwire_protocol_deinit(void *self) {
    common_hal_fourwire_fourwire_deinit(self);
}

static bool fourwire_protocol_is_deinited(void *self) {
    return common_hal_fourwire_fourwire_is_deinited(self);
}

#if CIRCUITPY_PERSIST_USER_DISPLAY
static void *fourwire_protocol_on_vm_start(void *self) {
    return fourwire_fourwire_on_vm_start(self);
}

static bool fourwire_can_move(void *self_in) {
    fourwire_fourwire_obj_t *self = self_in;
    // Protocol objects borrowed from the VM cannot be used between runs.
    if (gc_ptr_on_heap(MP_OBJ_TO_PTR(self->command)) ||
        gc_ptr_on_heap(MP_OBJ_TO_PTR(self->reset))) {
        return false;
    }
    #if CIRCUITPY_FOURWIRE_MULTI
    for (size_t i = 0; i < self->bus_count; i++) {
        busio_spi_obj_t *bus = bus_at(self, i);
        if (gc_ptr_on_heap(bus) && (i > 0 || !common_hal_busio_spi_is_moveable(bus))) {
            return false;
        }
    }
    #endif
    for (size_t i = 0; i < self->chip_select_count; i++) {
        mp_obj_t chip_select = chip_select_at(self, i);
        if (chip_select != mp_const_none && gc_ptr_on_heap(MP_OBJ_TO_PTR(chip_select))) {
            return false;
        }
    }
    #if CIRCUITPY_FOURWIRE_MULTI
    return true;
    #else
    return !gc_ptr_on_heap(self->bus) || common_hal_busio_spi_is_moveable(self->bus);
    #endif
}

static bool fourwire_protocol_on_vm_stop(void *self_in) {
    fourwire_fourwire_obj_t *self = self_in;
    #if CIRCUITPY_FOURWIRE_MULTI
    busio_spi_obj_t *first_bus = bus_at(self, 0);
    if (!fourwire_can_move(self)) {
        if (gc_ptr_on_heap(first_bus)) {
            common_hal_busio_spi_deinit(first_bus);
        }
        return false;
    }

    // Keep the converted chip-select objects and non-heap buses available for the next
    // VM without leaving pointers into the old VM heap in this native object.
    fourwire_fourwire_gc_heap_pointers_t *persistent = NULL;
    if (gc_ptr_on_heap(self->gc_pointers)) {
        persistent = allocate_gc_pointers(self->bus_count, self->chip_select_count, false);
        if (persistent == NULL) {
            if (gc_ptr_on_heap(first_bus)) {
                common_hal_busio_spi_deinit(first_bus);
            }
            return false;
        }
    }
    if (gc_ptr_on_heap(first_bus)) {
        if (!common_hal_busio_spi_move(first_bus, &self->inline_bus)) {
            if (persistent != NULL) {
                free_port_gc_pointers(persistent);
            }
            common_hal_busio_spi_deinit(first_bus);
            return false;
        }
        self->gc_pointers->buses[0] = MP_OBJ_FROM_PTR(&self->inline_bus);
    }
    if (persistent != NULL) {
        copy_gc_pointers(self, persistent, self->gc_pointers);
        self->gc_pointers = persistent;
    }
    return true;
    #else
    if (!fourwire_can_move(self)) {
        if (gc_ptr_on_heap(self->bus)) {
            common_hal_busio_spi_deinit(self->bus);
        }
        return false;
    }
    if (gc_ptr_on_heap(self->bus)) {
        if (!common_hal_busio_spi_move(self->bus, &self->inline_bus)) {
            common_hal_busio_spi_deinit(self->bus);
            return false;
        }
        self->bus = &self->inline_bus;
    }
    return true;
    #endif
}
#endif

const displayio_protocol_t fourwire_fourwire_protocol = {
    MP_PROTO_IMPLEMENT(MP_QSTR_protocol_displayio)
    .deinit = fourwire_protocol_deinit,
    .is_deinited = fourwire_protocol_is_deinited,
    #if CIRCUITPY_PERSIST_USER_DISPLAY
    .on_vm_start = fourwire_protocol_on_vm_start,
    .on_vm_stop = fourwire_protocol_on_vm_stop,
    #endif
};

bool common_hal_fourwire_fourwire_reset(mp_obj_t obj) {
    fourwire_fourwire_obj_t *self = MP_OBJ_TO_PTR(obj);
    if (self->reset == mp_const_none) {
        return false;
    }
    if (digitalinout_protocol_set_value(self->reset, false) != 0) {
        return false;
    }
    common_hal_mcu_delay_us(1000);
    if (digitalinout_protocol_set_value(self->reset, true) != 0) {
        return false;
    }
    common_hal_mcu_delay_us(1000);
    return true;
}

bool common_hal_fourwire_fourwire_bus_free(mp_obj_t obj) {
    fourwire_fourwire_obj_t *self = MP_OBJ_TO_PTR(obj);
    if (!lock_buses(self)) {
        return false;
    }
    unlock_buses(self);
    return true;
}

bool common_hal_fourwire_fourwire_begin_transaction(mp_obj_t obj) {
    fourwire_fourwire_obj_t *self = MP_OBJ_TO_PTR(obj);
    if (!lock_buses(self)) {
        return false;
    }
    for (size_t i = 0; i < bus_count(self); i++) {
        common_hal_busio_spi_configure(bus_at(self, i), self->frequency, self->polarity, self->phase, 8);
    }
    // IO Expander CS can fail due to an I2C lock.
    if (set_chip_selects(self, false) != 0) {
        unlock_buses(self);
        return false;
    }
    return true;
}

void common_hal_fourwire_fourwire_send(mp_obj_t obj, display_byte_type_t data_type,
    display_chip_select_behavior_t chip_select, const uint8_t *data, uint32_t data_length) {
    if (data_length == 0) {
        return;
    }
    fourwire_fourwire_obj_t *self = MP_OBJ_TO_PTR(obj);
    if (self->command == mp_const_none) {
        // When the data/command pin is not specified, we simulate a 9-bit SPI mode, by
        // adding a data/command bit to every byte, and then splitting the resulting data back
        // into 8-bit chunks for transmission. If the length of the data being transmitted
        // is not a multiple of 8, there will be additional bits at the end of the
        // transmission. We toggle the CS pin to make the receiver discard them.
        uint8_t buffer = 0;
        uint8_t bits = 0;
        uint8_t dc = (data_type == DISPLAY_DATA);

        for (size_t i = 0; i < data_length; i++) {
            bits = (bits + 1) % 8;

            if (bits == 0) {
                // send the previous byte and the dc bit
                // we will send the current byte later
                buffer = (buffer << 1) | dc;
                write_buses(self, &buffer, 1);
                // send the current byte, because previous byte already filled all bits
                write_buses(self, &data[i], 1);
            } else {
                // send remaining bits from previous byte, dc and beginning of current byte
                buffer = (buffer << (9 - bits)) | (dc << (8 - bits)) | (data[i] >> bits);
                write_buses(self, &buffer, 1);
            }
            // save the current byte
            buffer = data[i];
        }
        // send any remaining bits
        if (bits > 0) {
            buffer = buffer << (8 - bits);
            write_buses(self, &buffer, 1);
            if (has_chip_select(self)) {
                // toggle CS to discard superfluous bits
                set_chip_selects(self, true);
                common_hal_mcu_delay_us(1);
                set_chip_selects(self, false);
            }
        }
    } else {
        digitalinout_protocol_set_value(self->command, data_type == DISPLAY_DATA);
        if (chip_select == CHIP_SELECT_TOGGLE_EVERY_BYTE) {
            // Toggle chip select after each command byte in case the display driver
            // IC latches commands based on it.
            for (size_t i = 0; i < data_length; i++) {
                write_buses(self, &data[i], 1);
                if (has_chip_select(self)) {
                    set_chip_selects(self, true);
                    common_hal_mcu_delay_us(1);
                    set_chip_selects(self, false);
                }
            }
        } else {
            write_buses(self, data, data_length);
        }
    }
}

#if CIRCUITPY_BUSIO_SPI_ASYNC
void common_hal_fourwire_fourwire_send_async(mp_obj_t obj, display_byte_type_t data_type,
    display_chip_select_behavior_t chip_select, const uint8_t *data, uint32_t data_length) {
    fourwire_fourwire_obj_t *self = MP_OBJ_TO_PTR(obj);
    // Without a DC pin every byte carries a DC bit, and the toggling mode pulses CS per byte:
    // both are sent byte by byte, so they stay synchronous.
    if (self->command == mp_const_none || chip_select == CHIP_SELECT_TOGGLE_EVERY_BYTE) {
        common_hal_fourwire_fourwire_send(obj, data_type, chip_select, data, data_length);
        return;
    }
    if (data_length == 0) {
        return;
    }
    digitalinout_protocol_set_value(self->command, data_type == DISPLAY_DATA);
    // Each bus has its own completion flag; flush() waits for every bus.
    for (size_t i = 0; i < bus_count(self); i++) {
        common_hal_busio_spi_write_start(bus_at(self, i), data, data_length, sent_at(self, i));
    }
}

void common_hal_fourwire_fourwire_flush(mp_obj_t obj) {
    fourwire_fourwire_obj_t *self = MP_OBJ_TO_PTR(obj);
    for (size_t i = 0; i < bus_count(self); i++) {
        common_hal_busio_spi_end(bus_at(self, i));
    }
}
#endif

void common_hal_fourwire_fourwire_end_transaction(mp_obj_t obj) {
    fourwire_fourwire_obj_t *self = MP_OBJ_TO_PTR(obj);
    set_chip_selects(self, true);
    unlock_buses(self);
}

#if CIRCUITPY_PERSIST_USER_DISPLAY
fourwire_fourwire_gc_heap_pointers_t *fourwire_fourwire_on_vm_start(fourwire_fourwire_obj_t *self) {
    #if CIRCUITPY_FOURWIRE_MULTI
    fourwire_fourwire_gc_heap_pointers_t *volatile vm = self->gc_pointers;
    if (!gc_ptr_on_heap(vm)) {
        fourwire_fourwire_gc_heap_pointers_t *persistent = vm;
        vm = allocate_gc_pointers(self->bus_count, self->chip_select_count, true);
        copy_gc_pointers(self, vm, persistent);
        self->gc_pointers = vm;
        free_port_gc_pointers(persistent);
    }
    busio_spi_obj_t *first_bus = bus_at(self, 0);
    if (first_bus == &self->inline_bus) {
        assert(first_bus->base.type == &busio_spi_type);
        busio_spi_obj_t *heap_bus = mp_obj_malloc_with_finaliser(busio_spi_obj_t, &busio_spi_type);
        if (!common_hal_busio_spi_move(first_bus, heap_bus)) {
            m_free(heap_bus);
            common_hal_fourwire_fourwire_deinit(self);
            return NULL;
        }
        self->gc_pointers->buses[0] = MP_OBJ_FROM_PTR(heap_bus);
    }
    #else
    if (self->bus == &self->inline_bus) {
        assert(self->bus->base.type == &busio_spi_type);
        busio_spi_obj_t *heap_bus = mp_obj_malloc_with_finaliser(busio_spi_obj_t, &busio_spi_type);
        if (!common_hal_busio_spi_move(self->bus, heap_bus)) {
            m_free(heap_bus);
            common_hal_fourwire_fourwire_deinit(self);
            return NULL;
        }
        self->bus = heap_bus;
    }
    fourwire_fourwire_gc_heap_pointers_t *vm = m_new_obj(fourwire_fourwire_gc_heap_pointers_t);
    vm->bus = MP_OBJ_FROM_PTR(self->bus);
    vm->chip_select = self->chip_select;
    #endif
    vm->command = self->command;
    vm->reset = self->reset;
    return vm;
}
#endif
