// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "desktop_pins.h"

// An MCP2222 over its vendor interface (libusb): six GPIO (pins 2-7 = IO0-IO5), the I2C engine
// (pins 0-1 = SCL, SDA) and the SPI engine (pins 8-10 = SCK, MOSI, MISO). The UART is the chip's
// CDC serial port.

#define MCP2222_VID 0x04D8
#define MCP2222_PID 0x0B15

#define MCP2222_PIN_SCL 0
#define MCP2222_PIN_SDA 1
#define MCP2222_PIN_IO0 2
#define MCP2222_PIN_SCK 8
#define MCP2222_PIN_MOSI 9
#define MCP2222_PIN_MISO 10
#define MCP2222_IO_COUNT 6

extern const desktop_pin_backend_t desktop_mcp2222_backend;

bool mcp2222_lost(void);
