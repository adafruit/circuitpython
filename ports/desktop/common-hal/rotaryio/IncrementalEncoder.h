// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

#pragma once

#include "common-hal/microcontroller/Pin.h"
#include "py/obj.h"

// An encoder on virtual pins: the board panel's part on pin_a and pin_b counts the quadrature steps
// the user turned; the position is those since the last set, over the divisor, negated when the
// pins are the part's swapped.
typedef struct {
    mp_obj_base_t base;
    const mcu_pin_obj_t *pin_a;
    const mcu_pin_obj_t *pin_b;
    void *part;
    int sign;
    int32_t base_steps;     // the steps when the position was last worked out
    mp_int_t base_position; // the position then
    int32_t sub_count;      // quarter steps toward the next position change
    mp_int_t divisor;
} rotaryio_incrementalencoder_obj_t;
