// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2024 Adafruit Industries LLC
//
// SPDX-License-Identifier: MIT

#include "shared-bindings/framebufferio/FramebufferDisplay.h"

bool common_hal_framebufferio_framebufferdisplay_is_deinited(framebufferio_framebufferdisplay_obj_t *self) {
    return self->core.deinited;
}
