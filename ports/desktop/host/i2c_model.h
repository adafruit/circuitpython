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

// A transfer to a Python model's device, on the VM thread: op 'w' sends out, 'r' fills in.
// 0, -MP_EIO when the model does not acknowledge, -MP_ETIMEDOUT when it does not answer.
int i2c_model_transfer(i2c_virtual_device_t *dev, char op, const uint8_t *out, size_t len, uint8_t *in);
