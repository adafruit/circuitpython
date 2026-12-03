// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2024 Adafruit Industries LLC
//
// SPDX-License-Identifier: MIT

#include "shared-bindings/rgbmatrix/RGBMatrix.h"

bool common_hal_rgbmatrix_rgbmatrix_is_deinited(rgbmatrix_rgbmatrix_obj_t *self) {
    return !self->protomatter.rgbPins;
}
