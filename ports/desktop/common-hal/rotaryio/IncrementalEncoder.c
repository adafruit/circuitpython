// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

#include "py/runtime.h"
#include "shared-bindings/microcontroller/Pin.h"
#include "shared-bindings/rotaryio/IncrementalEncoder.h"

#include "desktop_pins.h"
#include "parts.h"

void common_hal_rotaryio_incrementalencoder_construct(rotaryio_incrementalencoder_obj_t *self,
    const mcu_pin_obj_t *pin_a, const mcu_pin_obj_t *pin_b) {
    const desktop_encoder_ops_t *ops = desktop_pin_backend->encoder;
    if (ops != NULL) {
        desktop_pin_backend_need(DESKTOP_FEATURE_ENCODER);
        // Counted on the device; the pins' rules and limits are its own.
        desktop_hw_raise(ops->start(pin_a->number, pin_b->number));
        common_hal_mcu_pin_claim(pin_a);
        common_hal_mcu_pin_claim(pin_b);
        self->pin_a = pin_a;
        self->pin_b = pin_b;
        self->part = NULL;
        self->sign = 1;
        self->base_steps = 0;
        self->base_position = 0;
        self->sub_count = 0;
        self->divisor = 4;
        return;
    }
    bool output, level;
    if (!desktop_pin_is_gpio(pin_a->number) || !desktop_virtual_pin(pin_a->number, &output, &level)) {
        mp_raise_ValueError(MP_ERROR_TEXT("rotaryio needs the virtual board's pins"));
    }
    if (!desktop_pin_is_gpio(pin_b->number) || pin_b->number == pin_a->number) {
        mp_raise_ValueError(MP_ERROR_TEXT("rotaryio needs two of the virtual board's pins"));
    }
    int sign;
    const char *why = NULL;
    part_t *part = parts_encoder(pin_a->number, pin_b->number, &sign, &why);
    if (part == NULL) {
        mp_raise_ValueError_varg(MP_ERROR_TEXT("%s"), why);
    }
    common_hal_mcu_pin_claim(pin_a);
    common_hal_mcu_pin_claim(pin_b);
    self->pin_a = pin_a;
    self->pin_b = pin_b;
    self->part = part;
    self->sign = sign;
    self->base_steps = part->steps;
    self->base_position = 0;
    self->sub_count = 0;
    self->divisor = 4;
}

bool common_hal_rotaryio_incrementalencoder_deinited(rotaryio_incrementalencoder_obj_t *self) {
    return self->pin_a == NULL;
}

void common_hal_rotaryio_incrementalencoder_mark_deinit(rotaryio_incrementalencoder_obj_t *self) {
    self->pin_a = NULL;
}

void common_hal_rotaryio_incrementalencoder_deinit(rotaryio_incrementalencoder_obj_t *self) {
    if (common_hal_rotaryio_incrementalencoder_deinited(self)) {
        return;
    }
    if (self->part == NULL) {
        // Off on the device first: until then the pins are not its GPIO's.
        desktop_pin_backend->encoder->stop(self->pin_a->number);
    }
    common_hal_reset_pin(self->pin_a);
    common_hal_reset_pin(self->pin_b);
    self->part = NULL;
    common_hal_rotaryio_incrementalencoder_mark_deinit(self);
}

// Quarter steps so far: the panel's part, or the device's count.
static int32_t _steps(rotaryio_incrementalencoder_obj_t *self) {
    if (self->part != NULL) {
        return ((part_t *)self->part)->steps;
    }
    int32_t count = 0;
    desktop_pin_backend->encoder->read(self->pin_a->number, &count);
    desktop_pin_backend_raise_if_lost();
    return count;
}

// The quarter steps since the last look, counted as shared-module/rotaryio does: a whole
// divisor's worth in one direction moves the position, and the partial count starts again.
mp_int_t common_hal_rotaryio_incrementalencoder_get_position(rotaryio_incrementalencoder_obj_t *self) {
    int32_t now = _steps(self);
    int32_t delta = (now - self->base_steps) * self->sign;
    self->base_steps = now;
    int step = delta > 0 ? 1 : -1;
    for (int32_t i = 0; i != delta; i += step) {
        self->sub_count += step;
        if (self->sub_count >= self->divisor) {
            self->base_position++;
            self->sub_count = 0;
        } else if (self->sub_count <= -self->divisor) {
            self->base_position--;
            self->sub_count = 0;
        }
    }
    return self->base_position;
}

void common_hal_rotaryio_incrementalencoder_set_position(rotaryio_incrementalencoder_obj_t *self, mp_int_t new_position) {
    common_hal_rotaryio_incrementalencoder_get_position(self);
    self->base_position = new_position;
}

mp_int_t common_hal_rotaryio_incrementalencoder_get_divisor(rotaryio_incrementalencoder_obj_t *self) {
    return self->divisor;
}

void common_hal_rotaryio_incrementalencoder_set_divisor(rotaryio_incrementalencoder_obj_t *self, mp_int_t new_divisor) {
    // Counted from here on with the new divisor.
    common_hal_rotaryio_incrementalencoder_get_position(self);
    self->divisor = new_divisor;
}
