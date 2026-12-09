// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

#pragma once

#include <stddef.h>
#include <stdint.h>

#include "api_json.h"
#include "i2c_virtual.h"

// How long a transfer waits for a Python model's answer.
#define I2C_MODEL_ANSWER_MS 2000
// How long POST /api/i2c/serve waits for a transfer before 204.
#define I2C_MODEL_SERVE_MS 5000

// A transfer to a Python model's device, on the VM thread: op 'w' sends out, 'r' fills in.
// 0, -MP_EIO when the model does not acknowledge, -MP_ETIMEDOUT when it does not answer.
int i2c_model_transfer(i2c_virtual_device_t *dev, char op, const uint8_t *out, size_t len, uint8_t *in);

// POST /api/i2c/model's lines (name, address, channel ...), on the VM thread: {"id": slot}.
int i2c_model_register(const char *lines, api_buf_t *out);
// POST /api/i2c/model/detach, on the VM thread.
int i2c_model_detach(int id, api_buf_t *out);
// POST /api/i2c/serve, on a server thread: takes the answer in body, then waits for the next
// transfer; 200 with it, or 204 when none came.
// ids: the slots the client serves ("0,3"); it is handed no other transfer.
int i2c_model_serve(const char *body, const char *ids, api_buf_t *out);

// A board file's "python ADDRESS model=PATH": its process is started with the program
// (i2c_model_start), which turns the control API on for it.
bool i2c_model_plan(const char *name, const char *spec, const char *path, const char **why);
// After the control API has started: false (said on stderr) when Python or cpapi.py is missing.
bool i2c_model_start(void);
