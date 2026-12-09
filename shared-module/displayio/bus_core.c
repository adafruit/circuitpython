// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2018 Scott Shawcroft for Adafruit Industries
//
// SPDX-License-Identifier: MIT

#include "shared-module/displayio/bus_core.h"

#include "py/gc.h"
#include "py/mphal.h"
#include "py/runtime.h"
#include "shared/runtime/interrupt_char.h"
#if CIRCUITPY_FOURWIRE
#include "shared-bindings/fourwire/FourWire.h"
#endif
#if CIRCUITPY_I2CDISPLAYBUS
#include "shared-bindings/i2cdisplaybus/I2CDisplayBus.h"
#endif
#if CIRCUITPY_PARALLELDISPLAYBUS
#include "shared-bindings/paralleldisplaybus/ParallelBus.h"
#endif
#if CIRCUITPY_QSPIBUS
#include "shared-bindings/qspibus/QSPIBus.h"
#endif
#include "shared-bindings/microcontroller/Pin.h"
#include "shared-bindings/time/__init__.h"
#include "shared-module/displayio/__init__.h"
#include "shared-module/displayio/display_core.h"
#include "supervisor/shared/display.h"
#include "supervisor/shared/tick.h"

#include <stdint.h>
#include <string.h>

#define DELAY 0x80

#define DISPLAYIO_CORE_DEBUG(...) (void)0
// #define DISPLAYIO_CORE_DEBUG(...) mp_printf(&mp_plat_print __VA_OPT__(,) __VA_ARGS__)

#if CIRCUITPY_PARALLELDISPLAYBUS
static const displayio_bus_ops_t parallelbus_ops = {
    .bus_reset = common_hal_paralleldisplaybus_parallelbus_reset,
    .bus_free = common_hal_paralleldisplaybus_parallelbus_bus_free,
    .begin_transaction = common_hal_paralleldisplaybus_parallelbus_begin_transaction,
    .send = common_hal_paralleldisplaybus_parallelbus_send,
    .end_transaction = common_hal_paralleldisplaybus_parallelbus_end_transaction,
};
#endif

#if CIRCUITPY_FOURWIRE
static const displayio_bus_ops_t fourwire_ops = {
    .bus_reset = common_hal_fourwire_fourwire_reset,
    .bus_free = common_hal_fourwire_fourwire_bus_free,
    .begin_transaction = common_hal_fourwire_fourwire_begin_transaction,
    .send = common_hal_fourwire_fourwire_send,
    .end_transaction = common_hal_fourwire_fourwire_end_transaction,
    #if CIRCUITPY_BUSIO_SPI_ASYNC
    .send_async = common_hal_fourwire_fourwire_send_async,
    .flush = common_hal_fourwire_fourwire_flush,
    #endif
};
#endif

#if CIRCUITPY_I2CDISPLAYBUS
static const displayio_bus_ops_t i2cdisplaybus_ops = {
    .bus_reset = common_hal_i2cdisplaybus_i2cdisplaybus_reset,
    .bus_free = common_hal_i2cdisplaybus_i2cdisplaybus_bus_free,
    .begin_transaction = common_hal_i2cdisplaybus_i2cdisplaybus_begin_transaction,
    .send = common_hal_i2cdisplaybus_i2cdisplaybus_send,
    .end_transaction = common_hal_i2cdisplaybus_i2cdisplaybus_end_transaction,
};
#endif

#if CIRCUITPY_QSPIBUS
static const displayio_bus_ops_t qspibus_ops = {
    .bus_reset = common_hal_qspibus_qspibus_reset,
    .bus_free = common_hal_qspibus_qspibus_bus_free,
    .begin_transaction = common_hal_qspibus_qspibus_begin_transaction,
    .send = common_hal_qspibus_qspibus_send,
    .end_transaction = common_hal_qspibus_qspibus_end_transaction,
    .flush = common_hal_qspibus_qspibus_flush,
};
#endif

// Share the type dispatch between validation and construction. Accepts a
// Python subclass and the proxy of a bus that survives a soft reload, and
// returns the bus's native object with its ops. Raises for anything else.
static MP_NOINLINE mp_obj_t get_bus(mp_obj_t bus, const displayio_bus_ops_t **ops) {
    if (bus == MP_OBJ_NULL || !mp_obj_is_obj(bus)) {
        mp_raise_ValueError(MP_ERROR_TEXT("Unsupported display bus type"));
    }
    #define MATCH_BUS(type_name, ops_name) \
    { \
        mp_obj_t base = mp_obj_cast_to_native_base(bus, MP_OBJ_FROM_PTR(&type_name)); \
        /* A subclass that skipped super().__init__ still holds the init wrapper. */ \
        if (base != MP_OBJ_NULL && mp_obj_is_type(base, &type_name)) { \
            *ops = &ops_name; \
            return displayio_proxy_native(bus, &type_name); \
        } \
    }
    (void)ops; // A build may have no command buses.
    #if CIRCUITPY_PARALLELDISPLAYBUS
    MATCH_BUS(paralleldisplaybus_parallelbus_type, parallelbus_ops)
    #endif
    #if CIRCUITPY_FOURWIRE
    MATCH_BUS(fourwire_fourwire_type, fourwire_ops)
    #endif
    #if CIRCUITPY_I2CDISPLAYBUS
    MATCH_BUS(i2cdisplaybus_i2cdisplaybus_type, i2cdisplaybus_ops)
    #endif
    #if CIRCUITPY_QSPIBUS
    MATCH_BUS(qspibus_qspibus_type, qspibus_ops)
    #endif
#undef MATCH_BUS
    mp_raise_ValueError(MP_ERROR_TEXT("Unsupported display bus type"));
}

mp_obj_t displayio_display_bus_validate(mp_obj_t bus) {
    const displayio_bus_ops_t *ops;
    return get_bus(bus, &ops);
}

void displayio_display_bus_construct(displayio_display_bus_t *self,
    mp_obj_t bus, uint16_t ram_width, uint16_t ram_height, int16_t colstart, int16_t rowstart,
    uint16_t column_command, uint16_t row_command, uint16_t set_current_column_command, uint16_t set_current_row_command,
    bool data_as_commands, bool always_toggle_chip_select, bool SH1107_addressing, bool address_little_endian) {

    self->ram_width = ram_width;
    self->ram_height = ram_height;
    self->colstart = colstart;
    self->rowstart = rowstart;

    self->column_command = column_command;
    self->row_command = row_command;
    self->set_current_column_command = set_current_column_command;
    self->set_current_row_command = set_current_row_command;
    self->data_as_commands = data_as_commands;
    self->always_toggle_chip_select = always_toggle_chip_select;
    self->SH1107_addressing = SH1107_addressing;
    self->address_little_endian = address_little_endian;

    self->bus = get_bus(bus, &self->ops);
}

// This is just a hint, and is not a reliable result, since the bus could be grabbed in between this called
// and the attempt to use the bus. Use displayio_display_bus_begin_transaction(), which is atomic.
bool displayio_display_bus_is_free(displayio_display_bus_t *self) {
    return !self->bus || self->ops->bus_free(self->bus);
}

MP_WARN_UNUSED_RESULT bool displayio_display_bus_begin_transaction(displayio_display_bus_t *self) {
    if (!self->bus) {
        return false;
    }
    mp_obj_base_t *bus_base = MP_OBJ_TO_PTR(self->bus);
    if (bus_base->type == &mp_type_NoneType) {
        return false;
    }
    return self->ops->begin_transaction(self->bus);
}

void displayio_display_bus_end_transaction(displayio_display_bus_t *self) {
    self->ops->end_transaction(self->bus);
}

void displayio_display_bus_send_init_sequence(displayio_display_bus_t *self,
    const uint8_t *init_sequence, uint16_t init_sequence_len) {
    uint32_t i = 0;
    while (i < init_sequence_len) {
        const uint8_t *cmd = init_sequence + i;
        uint8_t data_size = *(cmd + 1);
        bool delay = (data_size & DELAY) != 0;
        data_size &= ~DELAY;
        const uint8_t *data = cmd + 2;
        while (!displayio_display_bus_begin_transaction(self)) {
            RUN_BACKGROUND_TASKS;
            if (mp_hal_is_interrupted()) {
                mp_raise_RuntimeError_varg(MP_ERROR_TEXT("%q init failed"), MP_QSTR_display);
            }
        }
        if (self->data_as_commands) {
            uint8_t full_command[data_size + 1];
            full_command[0] = cmd[0];
            memcpy(full_command + 1, data, data_size);
            self->ops->send(self->bus, DISPLAY_COMMAND, CHIP_SELECT_TOGGLE_EVERY_BYTE, full_command, data_size + 1);
        } else {
            self->ops->send(self->bus, DISPLAY_COMMAND, data_size > 0 ? CHIP_SELECT_TOGGLE_EVERY_BYTE : CHIP_SELECT_UNTOUCHED, cmd, 1);
            self->ops->send(self->bus, DISPLAY_DATA, CHIP_SELECT_UNTOUCHED, data, data_size);
        }
        displayio_display_bus_end_transaction(self);
        uint16_t delay_length_ms = 10;
        if (delay) {
            data_size++;
            delay_length_ms = *(cmd + 1 + data_size);
            if (delay_length_ms == 255) {
                delay_length_ms = 500;
            }
        }
        common_hal_time_delay_ms(delay_length_ms);
        i += 2 + data_size;
    }
}

// Send one axis of the address window. Keep a single copy of this code for both axes.
static MP_NOINLINE bool send_window_axis(displayio_display_bus_t *self, uint16_t first, uint16_t last, bool is_column) {
    if (!displayio_display_bus_begin_transaction(self)) {
        return false;
    }
    const uint16_t ram_size = is_column ? self->ram_width : self->ram_height;
    const uint16_t current_command = is_column ? self->set_current_column_command : self->set_current_row_command;
    const display_chip_select_behavior_t chip_select = self->always_toggle_chip_select || self->data_as_commands
        ? CHIP_SELECT_TOGGLE_EVERY_BYTE : CHIP_SELECT_UNTOUCHED;

    uint8_t data[5];
    data[0] = is_column ? self->column_command : self->row_command;
    uint8_t data_length = 1;
    display_byte_type_t data_type = DISPLAY_COMMAND;
    if (!self->data_as_commands) {
        self->ops->send(self->bus, DISPLAY_COMMAND, CHIP_SELECT_UNTOUCHED, data, 1);
        data_length = 0;
        data_type = DISPLAY_DATA;
    }

    if (ram_size < 0x100) {
        data[data_length++] = first;
        data[data_length++] = last;
    } else {
        if (self->address_little_endian) {
            first = __builtin_bswap16(first);
            last = __builtin_bswap16(last);
        }
        data[data_length++] = first >> 8;
        data[data_length++] = first;
        data[data_length++] = last >> 8;
        data[data_length++] = last;
    }

    if (self->SH1107_addressing) {
        if (is_column) {
            // Column upper command (0x10) and column lower command (0x00).
            data[0] = ((first >> 4) & 0x0f) | 0x10;
            data[1] = first & 0x0f;
            data_length = 2;
        } else {
            // Page address command.
            data[0] = 0xb0 | first;
            data_length = 1;
        }
    }

    self->ops->send(self->bus, data_type, chip_select, data, data_length);
    displayio_display_bus_end_transaction(self);

    if (current_command != NO_COMMAND) {
        if (!displayio_display_bus_begin_transaction(self)) {
            return false;
        }
        uint8_t current = current_command;
        self->ops->send(self->bus, DISPLAY_COMMAND, chip_select, &current, 1);
        // Only send the first half of data because it is the first coordinate.
        self->ops->send(self->bus, DISPLAY_DATA, chip_select, data, data_length / 2);
        displayio_display_bus_end_transaction(self);
    }
    return true;
}

void displayio_display_bus_set_region_to_update(displayio_display_bus_t *self, const _displayio_colorspace_t *colorspace, displayio_area_t *area) {
    uint16_t x1 = area->x1 + self->colstart;
    uint16_t x2 = area->x2 + self->colstart;
    uint16_t y1 = area->y1 + self->rowstart;
    uint16_t y2 = area->y2 + self->rowstart;

    // Collapse down the dimension where multiple pixels are in a byte.
    if (colorspace->depth < 8) {
        uint8_t pixels_per_byte = 8 / colorspace->depth;
        if (colorspace->pixels_in_byte_share_row) {
            x1 /= pixels_per_byte * colorspace->bytes_per_cell;
            x2 /= pixels_per_byte * colorspace->bytes_per_cell;
        } else {
            y1 /= pixels_per_byte * colorspace->bytes_per_cell;
            y2 /= pixels_per_byte * colorspace->bytes_per_cell;
        }
    }

    x2 -= 1;
    y2 -= 1;

    if (send_window_axis(self, x1, x2, true)) {
        send_window_axis(self, y1, y2, false);
    }
}

void displayio_display_bus_flush(displayio_display_bus_t *self) {
    if (self->ops != NULL && self->ops->flush != NULL) {
        self->ops->flush(self->bus);
    }
}
