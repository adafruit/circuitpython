// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "api_json.h"

// --api: a local HTTP interface to the running program for editors, tests and agents: the
// console, the REPL, the board panel, the displays and the trace (docs/automation.md, "Controlling
// the program"). The server runs on threads of its own; what needs the VM is queued for it.

// Opens the port and starts the server; false: the reason is printed.
bool control_api_start(void);
// Closes the listening socket, so a process started by a reset can take the port.
void control_api_stop(void);
// Before the process ends: up to 300 ms for a reader of the console to have its last bytes.
void control_api_linger(void);
// The requests that need the VM (the panel, the state, the displays), run on the VM thread from
// the background task; returns at once when there are none.
void control_api_vm_task(void);
// The port it listens on (0 when off) and its token.
int control_api_port(void);
const char *control_api_token(void);
// This process's boot id (new after a reset).
const char *control_api_boot(void);
// The value of key in a flat JSON object: a string (malloc'd) or a number; false when absent.
bool control_api_json_field(const char *json, const char *key, char **str, double *num);
// The control API's version, in /api/info and the MCP server's serverInfo: raised when an endpoint,
// a parameter or a field changes or goes.
#define CONTROL_API_VERSION 1

// /api/info's answer, for lab.info too: the version, the board, its profile and limits, fast
// time, the process.
void control_api_info_json(api_buf_t *b);
// What the console prints, kept for the API's readers; nothing when the API is off.
void control_api_console(const char *text, size_t len);

// The console's input, as if typed (supervisor/serial.c); waits while the input buffer is full.
// Returns how much went in (less when the VM stopped reading for 10 s).
size_t desktop_serial_inject(const uint8_t *buf, size_t n);
