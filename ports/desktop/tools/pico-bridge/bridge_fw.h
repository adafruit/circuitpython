// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "protocol.h"

#define PB_PIN_COUNT 30

// A request's handler: writes the reply's payload (status first) to out, returns its length.
// out has room for PB_PAYLOAD_MAX bytes.
typedef size_t (*pb_handler_t)(uint8_t cmd, const uint8_t *in, size_t len, uint8_t *out);

size_t pb_handle_gpio(uint8_t cmd, const uint8_t *in, size_t len, uint8_t *out);
size_t pb_handle_i2c(uint8_t cmd, const uint8_t *in, size_t len, uint8_t *out);
size_t pb_handle_spi(uint8_t cmd, const uint8_t *in, size_t len, uint8_t *out);
// A bus off, its pins back to inputs.
void pb_i2c_off(void);
void pb_spi_off(void);

// Bluetooth on CDC 1 (W boards): start the CYW43 (false = it did not), then serve it in the loop.
bool pb_ble_init(void);
void pb_ble_task(void);

// A pin a program may use: under 30, and on a W board not one the CYW43 holds (23, 24, 25, 29).
bool pb_pin_ok(uint8_t pin);
// The pins the buses hold, one bit each: GPIO refuses them.
extern uint32_t pb_bus_pins;
// Every pin outside keep_mask back to an input with no pull.
void pb_gpio_reset(uint32_t keep_mask);
