// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 foamyguy
//
// SPDX-License-Identifier: MIT

#include <math.h>

#include "models.h"

// ADXL375: a +/-200 g accelerometer, x, y and z in g; 16-bit little-endian counts of 49 mg.
// Plain registers that auto-increment. OFSX/OFSY/OFSZ (0x1e-0x20) add 0.196 g a count, four
// of the data's; a sample is always ready (INT_SOURCE DATA_READY). Its DEVID is the ADXL345's,
// 0xe5, and adafruit_adxl37x makes its I2CDevice through adafruit_adxl34x, so the two chips'
// drivers cannot be told apart: a board file names this one.

static void _adxl375_read(i2c_virtual_device_t *dev, uint8_t *data, size_t len) {
    for (size_t i = 0; i < len; i++) {
        uint8_t reg = dev->pointer;
        if (reg == 0x00) {
            data[i] = 0xe5;             // DEVID
        } else if (reg >= 0x32 && reg <= 0x37) {
            int axis = (reg - 0x32) / 2;
            double v = round(dev->value[axis] / 0.049) + 4 * (int8_t)dev->regs[0x1e + axis];
            int16_t raw = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
            data[i] = (reg & 1) ? (uint8_t)((uint16_t)raw >> 8) : (uint8_t)raw;
        } else if (reg == 0x30) {
            data[i] = 0x82;             // INT_SOURCE: DATA_READY and WATERMARK
        } else {
            data[i] = dev->regs[reg];
        }
        dev->pointer = (dev->pointer + 1) & 0x3f;
    }
}

const i2c_virtual_model_t i2c_model_adxl375 = {
    "adxl375", 0x53, 3, {
        { "x", "g", -200, 200, 0, 2 }, { "y", "g", -200, 200, 0, 2 }, { "z", "g", -200, 200, 1, 2 }
    },
    i2c_model_plain_write, _adxl375_read
};
