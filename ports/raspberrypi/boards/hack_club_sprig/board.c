// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2023 ajs256
//
// SPDX-License-Identifier: MIT

#include "supervisor/board.h"
#include "mpconfigboard.h"
#include "shared-bindings/busio/SPI.h"
#include "shared-bindings/fourwire/FourWire.h"
#include "shared-module/displayio/__init__.h"
#include "shared-module/displayio/mipi_constants.h"
#include "shared-bindings/board/__init__.h"


// display init sequence from CircuitPython library https://github.com/adafruit/Adafruit_CircuitPython_ST7735R/blob/dfae353330cf051d1f31db9e4b681c8d70900cc5/adafruit_st7735r.py
uint8_t display_init_sequence[] = {
    // sw reset
    0x01, 0x80, 0x96,
    // sleep out and delay
    0x11, 0x80, 0xFF,
    // _FRMCTR1
    0xB1, 0x03, 0x01, 0x2C, 0x2D,
    // _FRMCTR2
    0xB2, 0x03, 0x01, 0x2C, 0x2D,
    // _FRMCTR3
    0xB3, 0x06, 0x01, 0x2C, 0x2D, 0x01, 0x2C, 0x2D,
    // _INVCTR line inversion
    0xB4, 0x01, 0x07,
    // _PWCTR1 GVDD = 4.7V, 1.0uA
    0xC0, 0x03, 0xA2, 0x02, 0x84,
    // _PWCTR2 VGH=14.7V, VGL=-7.35V
    0xC1, 0x01, 0xC5,
    // _PWCTR3 Opamp current small, Boost frequency
    0xC2, 0x02, 0x0A, 0x00,
    0xC3, 0x02, 0x8A, 0x2A,
    0xC4, 0x02, 0x8A, 0xEE,
    // _VMCTR1 VCOMH = 4V, VOML = -1.1V
    0xC5, 0x01, 0x0E,
    // _INVOFF
    0x20, 0x00,
    // _MADCTL bottom to top refresh
    0x36, 0x01, 0x18,
    // COLMOD - 16 bit color
    0x3A, 0x01, 0x05,
    // _GMCTRP1 Gamma
    0xE0, 0x10, 0x02, 0x1C, 0x07, 0x12, 0x37, 0x32, 0x29, 0x2D, 0x29, 0x25, 0x2B, 0x39, 0x00, 0x01, 0x03, 0x10,
    // _GMCTRN1
    0xE1, 0x10, 0x03, 0x1d, 0x07, 0x06, 0x2E, 0x2C, 0x29, 0x2D, 0x2E, 0x2E, 0x37, 0x3F, 0x00, 0x00, 0x02, 0x10,
    // _NORON
    0x13, 0x80, 0x0A,
    // _DISPON
    0x29, 0x80, 0x64,
    // _MADCTL Default rotation + BGR encoding
    0x36, 0x01, 0xC0,
};


static fourwire_fourwire_obj_t board_display_bus;
busdisplay_busdisplay_obj_t board_display;

void board_init(void) {
    busio_spi_obj_t *spi = common_hal_board_create_spi(0);
    fourwire_fourwire_obj_t *bus = displayio_native_init(&board_display_bus, &fourwire_fourwire_type, 0, MP_OBJ_NULL, true);
    if (bus == NULL) {
        return;
    }
    bus->base.type = &fourwire_fourwire_type;
    common_hal_fourwire_fourwire_construct(bus,
        MP_OBJ_FROM_PTR(spi),
        MP_OBJ_FROM_PTR(CIRCUITPY_BOARD_TFT_DC),
        MP_OBJ_FROM_PTR(CIRCUITPY_BOARD_TFT_CS),
        MP_OBJ_FROM_PTR(CIRCUITPY_BOARD_TFT_RESET),
        30000000,
        0,
        0);

    busdisplay_busdisplay_obj_t *display = displayio_native_init(&board_display, &busdisplay_busdisplay_type, 0, MP_OBJ_FROM_PTR(bus), true);

    if (display == NULL) {
        return;
    }
    display->base.type = &busdisplay_busdisplay_type;
    common_hal_busdisplay_busdisplay_construct(display,
        bus,
        160, // Width
        128, // Height
        0, // column start
        0, // row start
        270, // rotation
        16, // Color depth
        false, // Grayscale
        false, // pixels in a byte share a row. Only valid for depths < 8
        1, // bytes per cell. Only valid for depths < 8
        false, // reverse_pixels_in_byte. Only valid for depths < 8
        true, // reverse_bytes_in_word
        MIPI_COMMAND_SET_COLUMN_ADDRESS, // Set column command
        MIPI_COMMAND_SET_PAGE_ADDRESS, // Set row command
        MIPI_COMMAND_WRITE_MEMORY_START, // Write memory command
        display_init_sequence,
        sizeof(display_init_sequence),
        CIRCUITPY_BOARD_TFT_BACKLIGHT,
        NO_BRIGHTNESS_COMMAND,
        1.0f, // brightness
        false, // single_byte_bounds
        false, // data_as_commands
        true, // auto_refresh
        60, // native_frames_per_second
        true, // backlight_on_high
        false, // SH1107_addressing
        50000); // backlight pwm frequency
    common_hal_supervisor_runtime_set_display(MP_OBJ_FROM_PTR(display), false);
}

void board_deinit(void) {
    common_hal_displayio_release_displays();
}

// Use the MP_WEAK supervisor/shared/board.c versions of routines not defined here.
