// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2021 Dan Halbert for Adafruit Industries
//
// SPDX-License-Identifier: MIT

#include "shared/runtime/interrupt_char.h"
#include "shared-bindings/usb_cdc/Serial.h"
#include "shared-module/usb_cdc/Serial.h"
#include "supervisor/shared/tick.h"

#include "tusb.h"

static uint32_t usb_cdc_serial_xfer(usb_cdc_serial_obj_t *self, uint8_t *data, size_t len, bool write) {
    if (!write) {
        return tud_cdc_n_read(self->idx, data, len);
    }
    uint32_t num_written = tud_cdc_n_write(self->idx, data, len);
    tud_cdc_n_write_flush(self->idx);
    return num_written;
}

// Read or write up to len bytes, waiting up to the read or write timeout for the rest.
static size_t usb_cdc_serial_transfer(usb_cdc_serial_obj_t *self, uint8_t *data, size_t len, bool write) {
    const mp_float_t timeout = write ? self->write_timeout : self->timeout;
    const bool wait_forever = timeout < 0.0f;
    const bool wait_for_timeout = timeout > 0.0f;

    // Transfer as many bytes as possible immediately.
    // This is limited by what is already in, or fits in, the TinyUSB FIFO.
    size_t total = usb_cdc_serial_xfer(self, data, len, write);

    // Use special routine to avoid pulling in uint64-float-compatible math routines.
    uint64_t timeout_ms = float_to_uint64(timeout * 1000);  // Junk value if timeout < 0.
    uint64_t start_ticks = supervisor_ticks_ms64();

    while (total < len &&
           (wait_forever || (wait_for_timeout && supervisor_ticks_ms64() - start_ticks <= timeout_ms))) {
        // Wait for a bit, and check for ctrl-C.
        RUN_BACKGROUND_TASKS;
        if (mp_hal_is_interrupted()) {
            return 0;
        }
        total += usb_cdc_serial_xfer(self, data + total, len - total, write);
    }

    return total;
}

size_t common_hal_usb_cdc_serial_read(usb_cdc_serial_obj_t *self, uint8_t *data, size_t len, int *errcode) {
    return usb_cdc_serial_transfer(self, data, len, false);
}

size_t common_hal_usb_cdc_serial_write(usb_cdc_serial_obj_t *self, const uint8_t *data, size_t len, int *errcode) {
    return usb_cdc_serial_transfer(self, (uint8_t *)data, len, true);
}

uint32_t common_hal_usb_cdc_serial_get_in_waiting(usb_cdc_serial_obj_t *self) {
    return tud_cdc_n_available(self->idx);
}

uint32_t common_hal_usb_cdc_serial_get_out_waiting(usb_cdc_serial_obj_t *self) {
    // Return number of FIFO bytes currently occupied.
    return CFG_TUD_CDC_TX_BUFSIZE - tud_cdc_n_write_available(self->idx);
}

void common_hal_usb_cdc_serial_reset_input_buffer(usb_cdc_serial_obj_t *self) {
    tud_cdc_n_read_flush(self->idx);
}

uint32_t common_hal_usb_cdc_serial_reset_output_buffer(usb_cdc_serial_obj_t *self) {
    return tud_cdc_n_write_clear(self->idx);
}

uint32_t common_hal_usb_cdc_serial_flush(usb_cdc_serial_obj_t *self) {
    return tud_cdc_n_write_flush(self->idx);
}

bool common_hal_usb_cdc_serial_get_connected(usb_cdc_serial_obj_t *self) {
    return tud_cdc_n_connected(self->idx);
}

mp_float_t common_hal_usb_cdc_serial_get_timeout(usb_cdc_serial_obj_t *self) {
    return self->timeout;
}

void common_hal_usb_cdc_serial_set_timeout(usb_cdc_serial_obj_t *self, mp_float_t timeout) {
    self->timeout = timeout;
}

mp_float_t common_hal_usb_cdc_serial_get_write_timeout(usb_cdc_serial_obj_t *self) {
    return self->write_timeout;
}

void common_hal_usb_cdc_serial_set_write_timeout(usb_cdc_serial_obj_t *self, mp_float_t write_timeout) {
    self->write_timeout = write_timeout;
}
