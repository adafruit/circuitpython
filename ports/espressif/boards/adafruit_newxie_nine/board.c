// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Adafruit Industries
//
// SPDX-License-Identifier: MIT

#include "supervisor/board.h"
#include "mpconfigboard.h"
#include "board.h"
#include "shared-bindings/board/__init__.h"
#include "shared-bindings/busio/SPI.h"
#include "shared-bindings/digitalio/DigitalInOut.h"
#include "shared-bindings/fourwire/FourWire.h"
#include "shared-bindings/microcontroller/Pin.h"
#include "shared-module/displayio/__init__.h"
#include "shared-module/displayio/mipi_constants.h"

#define DELAY 0x80

// ST7789 sequence from Adafruit_CircuitPython_ST7789. The final MADCTL sets
// the Newxie's native orientation; displayio applies the requested 180 degrees.
static uint8_t display_init_sequence[] = {
    0x01, DELAY, 150,             // SWRESET
    0x11, DELAY, 255,             // SLPOUT, then delay 500ms
    0x3A, DELAY | 1, 0x55, 10,    // COLMOD: 16-bit color
    0x36, 1, 0x08,                // MADCTL
    0x13, DELAY, 10,              // NORON
    0x36, 1, 0xC0,                // MADCTL: MX | MY
    0x21, 0,                      // INVON
    0x29, DELAY, 255,             // DISPON, then delay 500ms
};

static const mcu_pin_obj_t *const display_cs[NEWXIE_DISPLAY_COUNT] = {
    &pin_GPIO41, &pin_GPIO48, &pin_GPIO13, &pin_GPIO12, &pin_GPIO10,
    &pin_GPIO8, &pin_GPIO6, &pin_GPIO4, &pin_GPIO2,
};

static const mcu_pin_obj_t *const display_backlight[NEWXIE_DISPLAY_COUNT] = {
    &pin_GPIO46, &pin_GPIO45, &pin_GPIO14, &pin_GPIO11, &pin_GPIO9,
    &pin_GPIO7, &pin_GPIO5, &pin_GPIO3, &pin_GPIO1,
};

static fourwire_fourwire_obj_t board_display_buses[NEWXIE_DISPLAY_COUNT];
digitalio_digitalinout_obj_t display_backlight_dio[NEWXIE_DISPLAY_COUNT];
busdisplay_busdisplay_obj_t board_displays[NEWXIE_DISPLAY_COUNT];
digitalio_digitalinout_obj_t board_tft_dc;

static void display_init(size_t index) {
    busio_spi_obj_t *spi = common_hal_board_create_spi(index < 5 ? 0 : 1);
    fourwire_fourwire_obj_t *bus = displayio_native_init(
        &board_display_buses[index], &fourwire_fourwire_type, 0, MP_OBJ_NULL, true);
    if (bus == NULL) {
        return;
    }
    bus->base.type = &fourwire_fourwire_type;

    common_hal_fourwire_fourwire_construct(
        bus,
        MP_OBJ_FROM_PTR(spi),
        MP_OBJ_FROM_PTR(&board_tft_dc),
        MP_OBJ_FROM_PTR(display_cs[index]),
        mp_const_none,                  // no reset pin
        40000000,
        0,                              // polarity
        0);                             // phase

    busdisplay_busdisplay_obj_t *display = displayio_native_init(
        &board_displays[index], &busdisplay_busdisplay_type, 0, MP_OBJ_FROM_PTR(bus), true);
    if (display == NULL) {
        return;
    }
    display->base.type = &busdisplay_busdisplay_type;

    common_hal_busdisplay_busdisplay_construct(
        display,
        bus,
        135,                            // width (after rotation)
        240,                            // height (after rotation)
        53,                             // column start
        40,                             // row start
        180,                            // rotation
        16,                             // color depth
        false,                          // grayscale
        false,                          // pixels in a byte share a row
        1,                              // bytes per cell
        false,                          // reverse pixels in byte
        true,                           // reverse pixels in word
        MIPI_COMMAND_SET_COLUMN_ADDRESS,
        MIPI_COMMAND_SET_PAGE_ADDRESS,
        MIPI_COMMAND_WRITE_MEMORY_START,
        display_init_sequence,
        sizeof(display_init_sequence),
        MP_OBJ_FROM_PTR(&display_backlight_dio[index]),
        NO_BRIGHTNESS_COMMAND,
        1.0f,                           // brightness
        false,                          // single-byte bounds
        false,                          // data as commands
        true,                           // auto refresh
        60,                             // native frames per second
        true,                           // backlight on high
        false,                          // SH1107 addressing
        50000);                         // backlight PWM frequency
}

void board_init(void) {
    // Deselect every display and keep the backlights off until initialization.
    // Use digital backlights because the ESP32-S3 only has eight LEDC channels.
    for (size_t i = 0; i < NEWXIE_DISPLAY_COUNT; i++) {
        config_pin_as_output_with_level(display_cs[i]->number, true);
        display_backlight_dio[i].base.type = &digitalio_digitalinout_type;
        common_hal_digitalio_digitalinout_construct(&display_backlight_dio[i], display_backlight[i]);
        common_hal_digitalio_digitalinout_switch_to_output(
            &display_backlight_dio[i], false, DRIVE_MODE_PUSH_PULL);
    }

    // All nine FourWire instances borrow this D/C object so they do not claim
    // or deinitialize the shared pin independently.
    board_tft_dc.base.type = &digitalio_digitalinout_type;
    common_hal_digitalio_digitalinout_construct(&board_tft_dc, &pin_GPIO15);

    for (size_t i = 0; i < NEWXIE_DISPLAY_COUNT; i++) {
        display_init(i);
    }

    common_hal_supervisor_runtime_set_display(MP_OBJ_FROM_PTR(&board_displays[0]), false);
}

bool espressif_board_reset_pin_number(gpio_num_t pin_number) {
    for (size_t i = 0; i < NEWXIE_DISPLAY_COUNT; i++) {
        if (pin_number == display_cs[i]->number) {
            config_pin_as_output_with_level(pin_number, true);
            return true;
        }
        if (pin_number == display_backlight[i]->number) {
            config_pin_as_output_with_level(pin_number, false);
            return true;
        }
    }
    return false;
}

// Use the MP_WEAK supervisor/shared/board.c versions of routines not defined here.
