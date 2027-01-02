// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-License-Identifier: MIT

#pragma once

#define MICROPY_HW_BOARD_NAME       "Waveshare ESP32-S3-RS485-CAN"
#define MICROPY_HW_MCU_NAME         "ESP32S3"

// RTC PCF85063A
#define DEFAULT_I2C_BUS_SCL (&pin_GPIO38)
#define DEFAULT_I2C_BUS_SDA (&pin_GPIO39)

// board.UART() is the RS485 port
#define DEFAULT_UART_BUS_TX (&pin_GPIO17)
#define DEFAULT_UART_BUS_RX (&pin_GPIO18)
