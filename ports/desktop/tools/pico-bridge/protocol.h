// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

#pragma once

// The Pico bridge's fast protocol on CDC 0, shared by the firmware and the desktop port.
// A frame: length (u16 LE, the bytes after it), sequence (u8), command (u8), payload. Every
// request gets one reply with its sequence, in order; a reply's payload starts with a status.

#define PB_VID 0xCAFE
#define PB_PID 0x4005
#define PB_PRODUCT "CircuitPython desktop bridge"

#define PB_VERSION 1
#define PB_PAYLOAD_MAX 4096
#define PB_HEADER 4                     // length, sequence, command

// Commands.
#define PB_HELLO 0x00                   // -> status, version, board, u32 capabilities
#define PB_RESET 0x01                   // u32 keep_mask -> status
#define PB_GPIO_CONFIG 0x10             // pin, flags -> status
#define PB_GPIO_WRITE 0x11              // pin, level -> status
#define PB_GPIO_READ 0x12               // pin -> status, level
#define PB_GPIO_READ_ALL 0x13           // -> status, u32 levels of GP0-GP29
#define PB_I2C_CONFIG 0x20              // scl, sda, u32 hz -> status, u32 actual hz
#define PB_I2C_WRITE 0x21               // addr, stop, data... -> status
#define PB_I2C_READ 0x22                // addr, u16 len -> status, data
#define PB_I2C_DEINIT 0x23              // -> status
#define PB_SPI_CONFIG 0x30              // sck, mosi, miso (0xff none), u32 hz, mode, bits -> status, u32 actual hz
#define PB_SPI_WRITE 0x31               // data... -> status
#define PB_SPI_TRANSFER 0x32            // fill, u16 len, out... (empty: fill goes out) -> status, data in
#define PB_SPI_DEINIT 0x33              // -> status

// GPIO_CONFIG flags.
#define PB_GPIO_OUTPUT 0x01
#define PB_GPIO_OPEN_DRAIN 0x02
#define PB_GPIO_PULL_SHIFT 2            // two bits: 0 none, 1 up, 2 down
#define PB_PULL_NONE 0
#define PB_PULL_UP 1
#define PB_PULL_DOWN 2

#define PB_NO_PIN 0xff

// CDC 1's interface number (Bluetooth H4, W boards only), as usb_descriptors.c lays it out.
#define PB_BLE_INTERFACE 2

// Statuses.
#define PB_OK 0
#define PB_BAD_COMMAND 1
#define PB_BAD_PIN 2
#define PB_NACK 3
#define PB_TIMEOUT 4
#define PB_BAD_ARG 5
#define PB_TOO_LONG 6
#define PB_PIN_IN_USE 7

// HELLO's board.
#define PB_BOARD_PICO 0
#define PB_BOARD_PICO_W 1
#define PB_BOARD_PICO2 2
#define PB_BOARD_PICO2_W 3

// HELLO's capabilities.
#define PB_CAP_GPIO (1u << 0)
#define PB_CAP_I2C (1u << 1)
#define PB_CAP_SPI (1u << 2)
#define PB_CAP_BLE (1u << 3)
