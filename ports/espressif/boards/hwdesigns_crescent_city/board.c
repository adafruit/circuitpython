// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Bob
//
// SPDX-License-Identifier: MIT

#include "supervisor/board.h"
#include "mpconfigboard.h"
#include "shared-bindings/board/__init__.h"
#include "shared-bindings/busio/SPI.h"
#include "shared-bindings/fourwire/FourWire.h"
#include "shared-bindings/microcontroller/Pin.h"
#include "shared-module/displayio/__init__.h"

// Built-in 0.96" 128x64 SSD1306 OLED, raw panel on a 30-pin FPC with
// BS0-2 grounded = 4-wire SPI. Pins are internal only (not on the headers):
//   SCK GPIO12, MOSI GPIO11, CS GPIO10, DC GPIO9, RST GPIO14
//
// This is the u8g2 "ssd1306_128x64_noname" init sequence (what the HW Designs
// Weather Clock uses via U8G2_SSD1306_128X64_NONAME_F_4W_SW_SPI) with
// U8G2_R0's flip settings (0xA1 / 0xC8), except horizontal addressing mode,
// which displayio needs for its column/page window writes.
// Format: command, number of argument bytes, argument bytes...
uint8_t display_init_sequence[] = {
    0xAE, 0,        // display off
    0xD5, 1, 0x80,  // clock divide ratio / oscillator frequency
    0xA8, 1, 0x3F,  // multiplex ratio 1/64
    0xD3, 1, 0x00,  // display offset 0
    0x40, 0,        // display start line 0
    0x8D, 1, 0x14,  // charge pump on (panel has no external VCC)
    0x20, 1, 0x00,  // horizontal addressing mode
    0xA1, 0,        // segment remap: column 127 -> SEG0   (U8G2_R0)
    0xC8, 0,        // COM scan direction remapped          (U8G2_R0)
    0xDA, 1, 0x12,  // COM pins: alternative, no left/right remap (128x64)
    0x81, 1, 0xCF,  // contrast
    0xD9, 1, 0xF1,  // pre-charge period
    0xDB, 1, 0x40,  // VCOMH deselect level
    0x2E, 0,        // deactivate scroll
    0xA4, 0,        // display follows RAM
    0xA6, 0,        // normal (not inverted)
    0xAF, 0,        // display on
};

static fourwire_fourwire_obj_t board_display_bus;
busdisplay_busdisplay_obj_t board_display;
static fourwire_fourwire_obj_t *oled_bus = NULL;

void board_init(void) {
    fourwire_fourwire_obj_t *bus = displayio_native_init(&board_display_bus, &fourwire_fourwire_type, 0, MP_OBJ_NULL, true);
    if (bus == NULL) {
        return;
    }
    bus->base.type = &fourwire_fourwire_type;

    // The OLED has its own SPI pins that aren't brought out, so give it a
    // private SPI bus instead of using board.SPI(). Write-only (no MISO).
    busio_spi_obj_t *spi = &bus->inline_bus;
    common_hal_busio_spi_construct(spi,
        &pin_GPIO12,    // OLED_SCK
        &pin_GPIO11,    // OLED_MOSI
        NULL,           // no MISO
        false);         // not half duplex

    common_hal_fourwire_fourwire_construct(bus,
        MP_OBJ_FROM_PTR(spi),
        MP_OBJ_FROM_PTR(&pin_GPIO9),    // OLED_DC
        MP_OBJ_FROM_PTR(&pin_GPIO10),   // OLED_CS
        MP_OBJ_FROM_PTR(&pin_GPIO14),   // OLED_RESET
        8000000,        // 8 MHz; SSD1306 SPI max is 10 MHz
        0,              // polarity
        0);             // phase
    oled_bus = bus;

    busdisplay_busdisplay_obj_t *display = displayio_native_init(&board_display, &busdisplay_busdisplay_type, 0, MP_OBJ_FROM_PTR(bus), true);
    if (display == NULL) {
        return;
    }
    display->base.type = &busdisplay_busdisplay_type;
    common_hal_busdisplay_busdisplay_construct(display,
        bus,
        128,            // width
        64,             // height
        0,              // column start
        0,              // row start
        0,              // rotation (matches U8G2_R0)
        1,              // color depth
        true,           // grayscale
        false,          // pixels in a byte share a row (SSD1306: vertical bytes)
        1,              // bytes per cell
        false,          // reverse_pixels_in_byte
        true,           // reverse_pixels_in_word
        0x21,           // set column command
        0x22,           // set row (page) command
        0x2C,           // write RAM command (unused: SSD1306 writes RAM via DC=1 data)
        display_init_sequence,
        sizeof(display_init_sequence),
        NULL,           // no backlight pin
        0x81,           // brightness command = contrast
        1.0f,           // brightness
        true,           // single_byte_bounds
        true,           // data_as_commands (SSD1306 SPI: arguments go with DC low)
        true,           // auto_refresh
        60,             // native frames per second
        true,           // backlight_on_high
        false,          // SH1107_addressing
        0);             // backlight PWM frequency
    common_hal_supervisor_runtime_set_display(MP_OBJ_FROM_PTR(display), false);
}

void board_deinit(void) {
    // Called before deep sleep. Turn the OLED panel off so it doesn't sit lit
    // (and drawing current) while the chip sleeps on battery. Only touch the
    // bus if it's still the one board_init() made (the user may have called
    // displayio.release_displays() and deinitialized it).
    if (oled_bus != NULL &&
        oled_bus->base.type == &fourwire_fourwire_type &&
        #if CIRCUITPY_FOURWIRE_MULTI
        oled_bus->bus_count > 0 &&
        MP_OBJ_TO_PTR(oled_bus->gc_pointers->buses[0]) == &oled_bus->inline_bus) {
        #else
        oled_bus->bus == &oled_bus->inline_bus) {
        #endif
        mp_obj_t bus = MP_OBJ_FROM_PTR(oled_bus);
        uint8_t display_off = 0xAE;
        // Single attempt: never hold up deep sleep if the bus is busy.
        if (common_hal_fourwire_fourwire_begin_transaction(bus)) {
            common_hal_fourwire_fourwire_send(bus, DISPLAY_COMMAND, CHIP_SELECT_UNTOUCHED, &display_off, 1);
            common_hal_fourwire_fourwire_end_transaction(bus);
        }
    }
}

// Use the MP_WEAK supervisor/shared/board.c versions of routines not defined here.
