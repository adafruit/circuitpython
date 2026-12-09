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
#include "vdisplay.h"

// The virtual board's I2C: a virtual bus on any pins with device models from the board file's
// [i2c] section (NAME = "MODEL [ADDRESS]"). Each model's values are sliders on the board panel.
// The bus runs on the VM thread; the panel sets values there too.

#define I2C_VIRTUAL_CHANNELS 4

typedef struct {
    const char *name;           // after the device's: ACCEL.x
    const char *unit;
    double min, max, initial;
    int decimals;
} i2c_virtual_channel_t;

struct i2c_virtual_device;

// A touch controller's channels 0-2 follow a touch on its display (touch.c): x, y and
// pressure over 0-4095, or x, y in the display's pixels and touched.
#define I2C_TOUCH_NONE 0
#define I2C_TOUCH_RAW12 1
#define I2C_TOUCH_PIXELS 2

typedef struct {
    const char *name;
    uint8_t address;            // the default
    uint8_t channel_count;
    i2c_virtual_channel_t channels[I2C_VIRTUAL_CHANNELS];
    // A write: the register pointer, then data; a read: from the pointer on.
    void (*write)(struct i2c_virtual_device *dev, const uint8_t *data, size_t len);
    void (*read)(struct i2c_virtual_device *dev, uint8_t *data, size_t len);
    // A display sets itself up at the board file's size (0 when none was given); a driver's
    // scan of an empty address never attaches one.
    bool (*attach)(struct i2c_virtual_device *dev, unsigned width, unsigned height, const char **why);
    // The library that drives the chip (adafruit_mcp9808, its submodules too): of the models at
    // an address, a driver's scan attaches the one whose library it is.
    const char *driver;
    // The library whose I2CDevice the driver's is (adafruit_adxl34x for adafruit_adxl37x): this
    // model when the driver is loaded.
    const char *through;
    uint8_t touch;              // I2C_TOUCH_*
} i2c_virtual_model_t;

typedef struct i2c_virtual_device {
    const i2c_virtual_model_t *model;
    char name[12];
    uint8_t address;
    // Pulled out (lab.detach, or replaced at its address): it answers nothing, the slot stays.
    bool present;
    bool automatic;             // added by i2c_virtual_attach_default
    bool nack;                  // the write just made is not acknowledged (a chip resetting)
    uint8_t pointer;
    uint8_t regs[256];
    uint16_t words[256];        // a model with 16-bit registers
    double value[I2C_VIRTUAL_CHANNELS];
    long long clock_offset;     // a real-time clock: seconds from the computer's time
    int weekday_shift;          // and days from the weekday its date has
    // a display: what it shows, its memory a byte per eight pixels in a column, and the cursor
    // (page: also an IS31FL3741's register page, gram its LEDs)
    vdisplay_t *display;
    uint8_t gram[128 * 64 / 8];
    uint8_t command, params_left, params[6];
    uint8_t mode, col0, col1, page0, page1, col, page;
    bool inverted;
    // a seesaw: the command a read answers, its GPIO (port A bits 0-31, B 32-63) and PWM outputs
    uint8_t seesaw_base, seesaw_function;
    uint64_t gpio_output, gpio_level, gpio_pull;
    uint16_t pwm[16], pwm_hz[16];
    int32_t encoder_read;       // a seesaw encoder's position when last read
    // a touch controller: the display it reads (empty: the default) and its panel's swap/flips
    char touch_display[16];
    uint8_t touch_flags;
    uint8_t touch_event;        // what its last read said (a capacitive controller's press/contact)
} i2c_virtual_device_t;

extern const desktop_i2c_ops_t i2c_virtual_ops;

// A board file line or lab.attach: false with *why set when the model is unknown. The last
// wins: another model at the address, or a device of the same name, is detached; the same model
// at the address is attached again with its values.
bool i2c_virtual_add(const char *name, const char *spec, const char **why);
// A Python model's device (board file "python ADDRESS", or a client's registration): its slot,
// or -1 with *why. count -1 keeps the channels it has. VM thread only.
int i2c_virtual_python_register(const char *name, unsigned address, const i2c_virtual_channel_t *channels, int count, const char **why);
bool i2c_virtual_is_python(const i2c_virtual_device_t *dev);
// Its slot, as i2c_virtual_device(i) gives it back.
int i2c_virtual_device_index(const i2c_virtual_device_t *dev);
// Pulled out, its channels left out of the panel.
void i2c_virtual_detach(i2c_virtual_device_t *dev);
// An attached device by its name, or NULL.
i2c_virtual_device_t *i2c_virtual_by_name(const char *name);
// The devices, attached or not, by index; NULL past the last.
i2c_virtual_device_t *i2c_virtual_device(int i);
// The device that is or was at the address, attached or not, or NULL.
i2c_virtual_device_t *i2c_virtual_slot(uint16_t address);
// A channel's value from the panel or the key script: kept within its range and traced.
void i2c_virtual_set(i2c_virtual_device_t *dev, int channel, double value);
// A model by its name ("bme280"), or NULL.
const i2c_virtual_model_t *i2c_virtual_model(const char *name);
// The attached device at the address, or NULL.
i2c_virtual_device_t *i2c_virtual_at(uint16_t address);
// A driver looks for a device at an empty address: the model whose own address it is appears
// there (named after it, BME280), the one the driver module (its __name__, or NULL) is the
// library of, else the first. False when none is, or something is or was there.
bool i2c_virtual_attach_default(uint8_t address, const char *driver);
