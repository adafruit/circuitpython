// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Bob
//
// SPDX-License-Identifier: MIT

#pragma once

// Micropython setup

#define MICROPY_HW_BOARD_NAME       "HW Designs Crescent City"
#define MICROPY_HW_MCU_NAME         "ESP32S3"

// SK6812 RGB LED (GRB order, the NeoPixel default)
#define MICROPY_HW_NEOPIXEL         (&pin_GPIO48)

// Qwiic / STEMMA QT connector (4.7k pull-ups on board)
#define DEFAULT_I2C_BUS_SCL         (&pin_GPIO18)
#define DEFAULT_I2C_BUS_SDA         (&pin_GPIO8)

// TX / RX on the J4 header
#define DEFAULT_UART_BUS_RX         (&pin_GPIO44)
#define DEFAULT_UART_BUS_TX         (&pin_GPIO43)
