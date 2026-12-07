// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

#include "py/runtime.h"
#include "shared-bindings/microcontroller/Pin.h"
#include "shared-bindings/pwmio/PWMOut.h"

#include "desktop_pins.h"
#include "parts.h"

pwmout_result_t common_hal_pwmio_pwmout_construct(pwmio_pwmout_obj_t *self, const mcu_pin_obj_t *pin,
    uint16_t duty, uint32_t frequency, bool variable_frequency) {
    const desktop_pwm_ops_t *pwm = desktop_pin_backend->pwm;
    if (pwm != NULL) {
        desktop_pin_backend_need(DESKTOP_FEATURE_PWM);
        uint32_t actual = frequency;
        desktop_hw_result_t r = pwm->start(pin->number, frequency, duty, variable_frequency, &actual);
        if (r == DESKTOP_HW_LOST) {
            desktop_hw_raise(r);
        }
        if (r != DESKTOP_HW_OK) {
            return r == DESKTOP_HW_BAD_PIN ? PWMOUT_INVALID_PIN
                   : r == DESKTOP_HW_BAD_ARG ? PWMOUT_INVALID_FREQUENCY : PWMOUT_INTERNAL_RESOURCES_IN_USE;
        }
        common_hal_mcu_pin_claim(pin);
        self->pin = pin;
        self->part = NULL;
        self->duty = duty;
        self->frequency = actual;
        self->variable_frequency = variable_frequency;
        return PWMOUT_OK;
    }
    if (desktop_pin_backend != &desktop_virtual_backend) {
        mp_raise_RuntimeError(MP_ERROR_TEXT("pwmio needs --board pico or virtual"));
    }
    if (!desktop_pin_is_gpio(pin->number)) {
        return PWMOUT_INVALID_PIN;
    }
    if (frequency == 0) {
        return PWMOUT_INVALID_FREQUENCY;
    }
    part_t *part = parts_for_pin(pin->number, PART_PWM);
    if (part == NULL) {
        return PWMOUT_INTERNAL_RESOURCES_IN_USE;
    }
    common_hal_mcu_pin_claim(pin);
    self->pin = pin;
    self->part = part;
    self->duty = duty;
    self->frequency = frequency;
    self->variable_frequency = variable_frequency;
    parts_pwm(part, duty, frequency, true);
    return PWMOUT_OK;
}

bool common_hal_pwmio_pwmout_deinited(pwmio_pwmout_obj_t *self) {
    return self->pin == NULL;
}

bool common_hal_pwmio_pwmout_is_moveable(pwmio_pwmout_obj_t *self) {
    return !common_hal_pwmio_pwmout_deinited(self);
}

bool common_hal_pwmio_pwmout_move(pwmio_pwmout_obj_t *self, pwmio_pwmout_obj_t *destination) {
    if (!common_hal_pwmio_pwmout_is_moveable(self)) {
        return false;
    }
    *destination = *self;
    self->pin = NULL;
    self->part = NULL;
    return true;
}

void common_hal_pwmio_pwmout_deinit(pwmio_pwmout_obj_t *self) {
    if (common_hal_pwmio_pwmout_deinited(self)) {
        return;
    }
    if (self->part != NULL) {
        parts_pwm(self->part, self->duty, self->frequency, false);
    } else {
        // Off on the bridge first: until then the pin is not its GPIO's.
        desktop_pin_backend->pwm->stop(self->pin->number);
    }
    common_hal_reset_pin(self->pin);
    self->pin = NULL;
    self->part = NULL;
}

void common_hal_pwmio_pwmout_set_duty_cycle(pwmio_pwmout_obj_t *self, uint16_t duty) {
    self->duty = duty;
    if (self->part == NULL) {
        desktop_pin_backend->pwm->duty(self->pin->number, duty);
        desktop_pin_backend_raise_if_lost();
        return;
    }
    parts_pwm(self->part, duty, self->frequency, true);
}

uint16_t common_hal_pwmio_pwmout_get_duty_cycle(pwmio_pwmout_obj_t *self) {
    return self->duty;
}

void common_hal_pwmio_pwmout_set_frequency(pwmio_pwmout_obj_t *self, uint32_t frequency) {
    if (self->part == NULL) {
        uint32_t actual = frequency;
        desktop_hw_raise(desktop_pin_backend->pwm->frequency(self->pin->number, frequency, self->duty, &actual));
        self->frequency = actual;
        return;
    }
    self->frequency = frequency;
    parts_pwm(self->part, self->duty, frequency, true);
}

uint32_t common_hal_pwmio_pwmout_get_frequency(pwmio_pwmout_obj_t *self) {
    return self->frequency;
}

bool common_hal_pwmio_pwmout_get_variable_frequency(pwmio_pwmout_obj_t *self) {
    return self->variable_frequency;
}

const mcu_pin_obj_t *common_hal_pwmio_pwmout_get_pin(pwmio_pwmout_obj_t *self) {
    return self->pin;
}
