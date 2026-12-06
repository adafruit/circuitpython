// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

#include "py/gc.h"
#include "py/runtime.h"
#include "shared-bindings/microcontroller/Pin.h"
#include "shared-bindings/pulseio/PulseIn.h"

#include "desktop_pins.h"
#include "parts.h"

void common_hal_pulseio_pulsein_construct(pulseio_pulsein_obj_t *self,
    const mcu_pin_obj_t *pin, uint16_t maxlen, bool idle_state) {
    const desktop_pulsein_ops_t *ops = desktop_pin_backend->pulsein;
    if (ops != NULL) {
        desktop_pin_backend_need(DESKTOP_FEATURE_PULSE);
        // Timed on the device; what it has measured is fetched when the program looks.
        desktop_hw_raise(ops->start(pin->number, idle_state, 0));
        self->buffer = m_malloc(maxlen * sizeof(uint16_t));
        common_hal_mcu_pin_claim(pin);
        self->pin = pin;
        self->part = NULL;
        self->maxlen = maxlen;
        self->start = 0;
        self->len = 0;
        self->idle_state = idle_state;
        self->paused = false;
        return;
    }
    bool output, level;
    if (!desktop_pin_is_gpio(pin->number) || !desktop_virtual_pin(pin->number, &output, &level)) {
        mp_raise_ValueError(MP_ERROR_TEXT("pulseio needs the virtual board's pins"));
    }
    part_t *part = parts_for_pin(pin->number, PART_IR);
    if (part == NULL) {
        mp_raise_RuntimeError(MP_ERROR_TEXT("too many parts"));
    }
    self->buffer = m_malloc(maxlen * sizeof(uint16_t));
    common_hal_mcu_pin_claim(pin);
    self->pin = pin;
    self->part = part;
    self->maxlen = maxlen;
    self->start = 0;
    self->len = 0;
    self->idle_state = idle_state;
    self->paused = false;
    part->pulsein = self;
}

bool common_hal_pulseio_pulsein_deinited(pulseio_pulsein_obj_t *self) {
    return self->pin == NULL;
}

void common_hal_pulseio_pulsein_deinit(pulseio_pulsein_obj_t *self) {
    if (common_hal_pulseio_pulsein_deinited(self)) {
        return;
    }
    part_t *part = self->part;
    if (part == NULL) {
        // Off on the device first: until then the pin is not its GPIO's.
        if (!self->paused) {
            desktop_pin_backend->pulsein->stop();
        }
    } else if (part->pulsein == self) {
        part->pulsein = NULL;
    }
    common_hal_reset_pin(self->pin);
    self->pin = NULL;
    self->part = NULL;
    self->buffer = NULL;
}

void desktop_pulsein_push(pulseio_pulsein_obj_t *self, const uint16_t *pulses, size_t count) {
    if (self->paused) {
        return;
    }
    for (size_t i = 0; i < count; i++) {
        if (self->len < self->maxlen) {
            self->len++;
        } else {
            self->start = (self->start + 1) % self->maxlen;
        }
        self->buffer[(self->start + self->len - 1) % self->maxlen] = pulses[i];
    }
}

// The pulses the device has measured since the last look, into the buffer.
static void _fetch(pulseio_pulsein_obj_t *self) {
    if (self->part != NULL || self->paused) {
        return;
    }
    uint16_t got[256];
    // A short read means the bridge is empty; a fast signal never empties it, so the rounds are limited.
    for (int round = 0; round < 8; round++) {
        int n = desktop_pin_backend->pulsein->read(got, MP_ARRAY_SIZE(got));
        if (n > 0) {
            desktop_pulsein_push(self, got, (size_t)n);
        }
        if (n < (int)MP_ARRAY_SIZE(got)) {
            break;
        }
    }
    desktop_pin_backend_raise_if_lost();
}

void common_hal_pulseio_pulsein_pause(pulseio_pulsein_obj_t *self) {
    if (self->part == NULL && !self->paused) {
        _fetch(self);
        desktop_pin_backend->pulsein->stop();
    }
    self->paused = true;
}

void common_hal_pulseio_pulsein_resume(pulseio_pulsein_obj_t *self, uint16_t trigger_duration) {
    if (self->part == NULL && self->paused) {
        desktop_hw_raise(desktop_pin_backend->pulsein->start(self->pin->number, self->idle_state, trigger_duration));
    }
    // On the virtual board a trigger pulse is the program's own output: nobody is there to answer it.
    self->paused = false;
}

void common_hal_pulseio_pulsein_clear(pulseio_pulsein_obj_t *self) {
    _fetch(self);
    self->start = 0;
    self->len = 0;
}

uint16_t common_hal_pulseio_pulsein_popleft(pulseio_pulsein_obj_t *self) {
    _fetch(self);
    if (self->len == 0) {
        mp_raise_IndexError_varg(MP_ERROR_TEXT("pop from empty %q"), MP_QSTR_PulseIn);
    }
    uint16_t value = self->buffer[self->start];
    self->start = (self->start + 1) % self->maxlen;
    self->len--;
    return value;
}

uint16_t common_hal_pulseio_pulsein_get_maxlen(pulseio_pulsein_obj_t *self) {
    return self->maxlen;
}

bool common_hal_pulseio_pulsein_get_paused(pulseio_pulsein_obj_t *self) {
    return self->paused;
}

uint16_t common_hal_pulseio_pulsein_get_len(pulseio_pulsein_obj_t *self) {
    _fetch(self);
    return self->len;
}

uint16_t common_hal_pulseio_pulsein_get_item(pulseio_pulsein_obj_t *self, int16_t index) {
    _fetch(self);
    if (index < 0) {
        index += self->len;
    }
    if (index < 0 || index >= self->len) {
        mp_raise_IndexError_varg(MP_ERROR_TEXT("%q out of range"), MP_QSTR_index);
    }
    return self->buffer[(self->start + index) % self->maxlen];
}
