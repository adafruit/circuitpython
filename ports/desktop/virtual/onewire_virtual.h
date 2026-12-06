// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "desktop_pins.h"
#include "parts.h"

// The 1-Wire bus on a virtual pin: the DS18B20 parts attached there answer as real ones do, the
// line a wired AND of them. Bits are whole slots: their timing is the program's business.

// DS18B20s one pin's bus takes, as many as its selection mask has bits.
#define ONEWIRE_VIRTUAL_DEVICES 32

// 1 when nothing answered, as onewireio's reset() returns.
int onewire_virtual_reset(uint8_t pin);
int onewire_virtual_read_bit(uint8_t pin);
int onewire_virtual_write_bit(uint8_t pin, bool bit);
// A new DS18B20: its ROM from its name (the same name, the same ROM) and the power-on scratchpad.
void onewire_virtual_init(part_t *part);
// The virtual board's onewireio.
extern const desktop_onewire_ops_t onewire_virtual_ops;
// Dallas/Maxim CRC-8 (polynomial x^8 + x^5 + x^4 + 1), as the ROM and scratchpad carry it.
uint8_t onewire_virtual_crc8(const uint8_t *data, int len);
