// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Adafruit Industries
//
// SPDX-License-Identifier: MIT

#pragma once

#define MICROPY_HW_BOARD_NAME       "Adafruit Newxie Nine"
#define MICROPY_HW_MCU_NAME         "ESP32S3"

#define MICROPY_HW_NEOPIXEL         (&pin_GPIO42)
#define MICROPY_HW_NEOPIXEL_COUNT   (1)

#define DEFAULT_I2C_BUS_SCL         (&pin_GPIO21)
#define DEFAULT_I2C_BUS_SDA         (&pin_GPIO18)

#define DEFAULT_SPI_BUS_SCK         (&pin_GPIO34)
#define DEFAULT_SPI_BUS_MOSI        (&pin_GPIO33)

// J1-J5 share the first display SPI bus. J6-J9 share the second.
#define CIRCUITPY_BOARD_SPI         (2)
#define CIRCUITPY_BOARD_SPI_PIN     { \
        {.clock = &pin_GPIO34, .mosi = &pin_GPIO33, .miso = NULL}, \
        {.clock = &pin_GPIO16, .mosi = &pin_GPIO17, .miso = NULL}, \
}

#define DEFAULT_UART_BUS_RX         (&pin_GPIO44)
#define DEFAULT_UART_BUS_TX         (&pin_GPIO43)
