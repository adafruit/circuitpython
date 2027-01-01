// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Mikey Sklar for Adafruit Industries
//
// SPDX-License-Identifier: MIT

#pragma once

// Peripherals whose clocks stop in light sleep, and whose IDF driver doesn't hold
// a power management lock itself, call these around their use. Calls nest: light
// sleep is allowed once every block has a matching unblock.
void light_sleep_block(void);
void light_sleep_unblock(void);
