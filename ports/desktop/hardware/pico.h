// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "desktop_pins.h"

// A Pico running tools/pico-bridge, on its CDC 0: --board pico.
extern const desktop_pin_backend_t desktop_pico_backend;

// --board pico=SERIAL: the bridge with this USB serial number.
void pico_bridge_choose(const char *serial);

// Sends a request and waits for its reply (the replies of earlier unwaited ones first): the
// reply's payload, status first, into reply. False = the bridge is lost.
bool pico_bridge_request(uint8_t cmd, const uint8_t *payload, size_t len, uint8_t *reply, size_t cap, size_t *got);
// Sends without waiting; a status other than OK in its reply, read later, makes the bridge lost.
bool pico_bridge_send(uint8_t cmd, const uint8_t *payload, size_t len);

// HELLO's board (PB_BOARD_*), and CDC 1's serial port on a W board (else NULL).
uint8_t pico_bridge_board(void);
const char *pico_bridge_ble_path(void);
