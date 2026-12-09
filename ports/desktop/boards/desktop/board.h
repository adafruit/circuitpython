// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

#pragma once

#include "shared-module/epaperdisplay/EPaperDisplay.h"
#include "shared-module/framebufferio/FramebufferDisplay.h"

// board.DISPLAY: the SDL window's framebuffer display (common-hal/sdl/Framebuffer.c), or the
// board file's e-paper display (board.c).
typedef union {
    mp_obj_base_t base;
    framebufferio_framebufferdisplay_obj_t framebuffer;
    epaperdisplay_epaperdisplay_obj_t epaper;
} desktop_board_display_t;

extern desktop_board_display_t board_display;
