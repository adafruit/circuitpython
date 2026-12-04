// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

#pragma once

// The LVGL=1 build's pump: LVGL's timers and refreshes, once a tick.
void desktop_lvgl_tick(void);
