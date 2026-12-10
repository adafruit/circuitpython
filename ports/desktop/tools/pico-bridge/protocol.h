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

// Versions: the host takes a bridge of PB_VERSION_OLDEST or newer and uses what HELLO's
// capabilities say it has; a feature the bridge lacks raises an error asking for newer firmware.
// A newer bridge only adds commands and capability bits, and never changes an existing one.
#define PB_VERSION 3                    // what this firmware speaks
#define PB_VERSION_OLDEST 3             // the oldest the host talks to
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
#define PB_I2C_STOP 0x23              // -> status
#define PB_SPI_CONFIG 0x30              // sck, mosi, miso (0xff none), u32 hz, mode, bits -> status, u32 actual hz
#define PB_SPI_WRITE 0x31               // data... -> status
#define PB_SPI_TRANSFER 0x32            // fill, u16 len, out... (empty: fill goes out) -> status, data in
#define PB_SPI_STOP 0x33              // -> status (also an earlier SPI_WRITE_Z's error)
#define PB_SPI_WRITE_Z 0x34            // u16 len, raw deflate of len (<= 4096) bytes -> status (an earlier one's error)
#define PB_ADC_READ 0x40                // pin (GP26-28) -> status, u16 (12 bits)
#define PB_PWM_START 0x50               // pin, u32 hz, u16 duty, variable -> status, u32 actual hz
#define PB_PWM_DUTY 0x51                // pin, u16 duty -> status
#define PB_PWM_FREQ 0x52                // pin, u32 hz -> status, u32 actual hz
#define PB_PWM_STOP 0x53                // pin -> status
#define PB_NEOPIXEL 0x60                // pin, bytes... -> status
// UART: the first byte is the UART, 0 or 1 ((pin + 4) / 8 % 2 of its pins).
#define PB_UART_START 0x70              // uart, tx, rx (0xff none), u32 baud, bits, parity, stop -> status, u32 actual baud
#define PB_UART_WRITE 0x71              // uart, bytes... -> status
#define PB_UART_READ 0x72               // uart, u16 most -> status, the bytes that have arrived
#define PB_UART_STOP 0x73               // uart -> status
#define PB_ENCODER_START 0x80               // pin a, pin b -> status
#define PB_ENCODER_READ 0x81                // pin a -> status, i32 quarter steps
#define PB_ENCODER_STOP 0x82                // pin a -> status
#define PB_PULSE_IN_START 0x90           // pin, idle level, u16 trigger us -> status
#define PB_PULSE_IN_READ 0x91            // u16 most -> status, u16 durations in us
#define PB_PULSE_IN_STOP 0x92            // -> status
#define PB_PULSE_OUT 0x93                // pin (running PWM), u16 durations in us... -> status
// 1-Wire: the last byte is flags, PB_ONEWIRE_INTERNAL_PULLUP or 0.
#define PB_ONEWIRE_RESET 0xA0                // pin, flags -> status, 1 when nothing answered, 1 when the line stayed low
#define PB_ONEWIRE_READ_BIT 0xA1             // pin, flags -> status, bit
#define PB_ONEWIRE_WRITE_BIT 0xA2            // pin, bit, flags -> status
#define PB_COUNT_START 0xB0             // pin (PWM channel B), edge (0 rise, 1 fall), pull -> status
#define PB_COUNT_READ 0xB1              // pin -> status, u32 edges since the start
#define PB_COUNT_STOP 0xB2              // pin -> status

// GPIO_CONFIG flags.
#define PB_GPIO_OUTPUT 0x01
#define PB_GPIO_OPEN_DRAIN 0x02
#define PB_GPIO_PULL_SHIFT 2            // two bits: 0 none, 1 up, 2 down
#define PB_PULL_NONE 0
#define PB_PULL_UP 1
#define PB_PULL_DOWN 2

#define PB_NO_PIN 0xff

// 1-Wire flags: the Pico's own pull-up and a read sampled at 25 us, out of spec, for a line
// without its 4.7 kOhm pull-up.
#define PB_ONEWIRE_INTERNAL_PULLUP 0x01

// UART_START parity.
#define PB_PARITY_NONE 0
#define PB_PARITY_EVEN 1
#define PB_PARITY_ODD 2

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
#define PB_CAP_ADC (1u << 4)
#define PB_CAP_PWM (1u << 5)
#define PB_CAP_NEOPIXEL (1u << 6)
#define PB_CAP_UART (1u << 7)
#define PB_CAP_ENCODER (1u << 8)
#define PB_CAP_PULSE (1u << 9)
#define PB_CAP_ONEWIRE (1u << 10)
#define PB_CAP_COUNT (1u << 11)
#define PB_CAP_SPI_Z (1u << 12)         // PB_SPI_WRITE_Z
