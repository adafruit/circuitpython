// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

#pragma once

#include "shared-module/framebufferio/FramebufferDisplay.h"

// board.DISPLAY: the SDL window's framebuffer display (common-hal/sdl/Framebuffer.c).
extern framebufferio_framebufferdisplay_obj_t board_display;
