// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2019 Scott Shawcroft for Adafruit Industries
//
// SPDX-License-Identifier: MIT

#pragma once

// Micropython setup

#define MICROPY_HW_BOARD_NAME       "FeatherS31[D]"
#define MICROPY_HW_MCU_NAME         "ESP32S31"

#define MICROPY_HW_NEOPIXEL (&pin_GPIO45)
#define CIRCUITPY_STATUS_LED_POWER (&pin_GPIO44)

#define MICROPY_HW_LED_STATUS (&pin_GPIO13)

#define CIRCUITPY_BOARD_I2C         (2)
#define CIRCUITPY_BOARD_I2C_PIN     {{.scl = &pin_GPIO6, .sda = &pin_GPIO7}, \
                                     {.scl = &pin_GPIO15, .sda = &pin_GPIO16}}

#define DEFAULT_SPI_BUS_SCK (&pin_GPIO2)
#define DEFAULT_SPI_BUS_MOSI (&pin_GPIO4)
#define DEFAULT_SPI_BUS_MISO (&pin_GPIO5)

#define DEFAULT_UART_BUS_RX (&pin_GPIO59)
#define DEFAULT_UART_BUS_TX (&pin_GPIO58)

// Reduce wifi.radio.tx_power due to the antenna design of this board
#define CIRCUITPY_WIFI_DEFAULT_TX_POWER   (15)
