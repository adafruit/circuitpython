// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2017 Scott Shawcroft for Adafruit Industries
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

// shared-module/onewireio, with the timing left to a backend that has it: over USB a bit timed
// here would be milliseconds late.

#include "py/runtime.h"
#include "common-hal/microcontroller/Pin.h"
#include "shared-bindings/onewireio/OneWire.h"
#include "shared-bindings/microcontroller/__init__.h"
#include "shared-bindings/digitalio/DigitalInOut.h"

#include "desktop_pins.h"

void common_hal_onewireio_onewire_construct(onewireio_onewire_obj_t *self,
    const mcu_pin_obj_t *pin) {
    self->pin.base.type = &digitalio_digitalinout_type;
    common_hal_digitalio_digitalinout_construct(&self->pin, pin);
}

bool common_hal_onewireio_onewire_deinited(onewireio_onewire_obj_t *self) {
    return common_hal_digitalio_digitalinout_deinited(&self->pin);
}

void common_hal_onewireio_onewire_deinit(onewireio_onewire_obj_t *self) {
    if (common_hal_onewireio_onewire_deinited(self)) {
        return;
    }
    common_hal_digitalio_digitalinout_deinit(&self->pin);
}

static const desktop_onewire_ops_t *_ops(void) {
    return desktop_pin_backend->onewire;
}

static bool _checked(int r) {
    if (r == -2) {
        mp_raise_ValueError_varg(MP_ERROR_TEXT("%q in use"), MP_QSTR_pin);
    }
    if (r < 0) {
        desktop_pin_backend_raise_if_lost();
    }
    return r > 0;
}

bool common_hal_onewireio_onewire_reset(onewireio_onewire_obj_t *self) {
    if (_ops() != NULL) {
        return _checked(_ops()->reset(self->pin.pin->number));
    }
    common_hal_mcu_disable_interrupts();
    common_hal_digitalio_digitalinout_switch_to_output(&self->pin, false, DRIVE_MODE_OPEN_DRAIN);
    common_hal_mcu_delay_us(480);
    common_hal_digitalio_digitalinout_switch_to_input(&self->pin, PULL_NONE);
    common_hal_mcu_delay_us(70);
    bool value = common_hal_digitalio_digitalinout_get_value(&self->pin);
    common_hal_mcu_delay_us(410);
    bool idle = common_hal_digitalio_digitalinout_get_value(&self->pin);
    common_hal_mcu_enable_interrupts();
    return value || !idle;
}

bool common_hal_onewireio_onewire_read_bit(onewireio_onewire_obj_t *self) {
    if (_ops() != NULL) {
        return _checked(_ops()->read_bit(self->pin.pin->number));
    }
    common_hal_mcu_disable_interrupts();
    common_hal_digitalio_digitalinout_switch_to_output(&self->pin, false, DRIVE_MODE_OPEN_DRAIN);
    common_hal_mcu_delay_us(6);
    common_hal_digitalio_digitalinout_switch_to_input(&self->pin, PULL_NONE);
    common_hal_mcu_delay_us(6);
    bool value = common_hal_digitalio_digitalinout_get_value(&self->pin);
    common_hal_mcu_delay_us(55);
    common_hal_mcu_enable_interrupts();
    return value;
}

void common_hal_onewireio_onewire_write_bit(onewireio_onewire_obj_t *self, bool bit) {
    if (_ops() != NULL) {
        _checked(_ops()->write_bit(self->pin.pin->number, bit));
        return;
    }
    common_hal_mcu_disable_interrupts();
    common_hal_digitalio_digitalinout_switch_to_output(&self->pin, false, DRIVE_MODE_OPEN_DRAIN);
    common_hal_mcu_delay_us(bit ? 6 : 60);
    common_hal_digitalio_digitalinout_switch_to_input(&self->pin, PULL_NONE);
    common_hal_mcu_delay_us(bit ? 64 : 10);
    common_hal_mcu_enable_interrupts();
}
