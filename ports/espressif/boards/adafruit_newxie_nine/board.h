// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Adafruit Industries
//
// SPDX-License-Identifier: MIT

#pragma once

#include "shared-bindings/digitalio/DigitalInOut.h"
#include "shared-module/busdisplay/BusDisplay.h"

#define NEWXIE_DISPLAY_COUNT 9

extern digitalio_digitalinout_obj_t board_tft_dc;
extern digitalio_digitalinout_obj_t display_backlight_dio[NEWXIE_DISPLAY_COUNT];
extern busdisplay_busdisplay_obj_t board_displays[NEWXIE_DISPLAY_COUNT];
