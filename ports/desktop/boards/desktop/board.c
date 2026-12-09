// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

#include <stdio.h>
#include <string.h>

#include "supervisor/board.h"
#include "supervisor/filesystem.h"
#include "supervisor/port.h"
#include "supervisor/shared/reload.h"
#include "supervisor/shared/tick.h"
#include "common-hal/sdl/Framebuffer.h"
#include "shared-bindings/busio/SPI.h"
#include "shared-bindings/epaperdisplay/EPaperDisplay.h"
#include "shared-bindings/fourwire/FourWire.h"
#include "shared-bindings/supervisor/__init__.h"
#include "shared-bindings/supervisor/Runtime.h"
#include "shared-module/displayio/__init__.h"

#include "board.h"
#include "ble_host.h"
#include "desktop_pins.h"
#include "desktop_port.h"
#include "gamepad.h"

// --code FILE: the supervisor's next code file (as supervisor.set_next_code_file sets it), kept
// for every run, from the file's directory. A file that is not on the drive stops the start.
static void _code_file(void) {
    static bool done;
    if (desktop_options.code == NULL || done) {
        return;
    }
    done = true;
    const char *code = desktop_options.code;
    size_t len = strlen(code) + (code[0] != '/');
    bool is_dir = true;
    char path[256];
    if (len >= sizeof(path) || snprintf(path, sizeof(path), "%s%s", code[0] == '/' ? "" : "/", code) < 0
        || supervisor_vfs_stat(filesystem_circuitpy(), path, &is_dir, NULL, NULL) != SUPERVISOR_FS_OK || is_dir) {
        fprintf(stderr, "circuitpython: --code %s: no such file on the drive\n", code);
        desktop_power_off(2);
    }
    size_t dir = (size_t)(strrchr(path, '/') - path);
    supervisor_next_code_info_t *info = port_malloc(sizeof(*info) + 2 * (len + 1), false);
    if (info == NULL) {
        return;
    }
    char *filename = (char *)(info + 1);
    char *directory = filename + len + 1;
    memcpy(filename, path, len + 1);
    memcpy(directory, path, dir == 0 ? 1 : dir);
    directory[dir == 0 ? 1 : dir] = '\0';
    info->filename = filename;
    info->working_directory = directory;
    info->options = SUPERVISOR_NEXT_CODE_OPT_STICKY_ON_SUCCESS | SUPERVISOR_NEXT_CODE_OPT_STICKY_ON_ERROR
        | SUPERVISOR_NEXT_CODE_OPT_STICKY_ON_RELOAD | SUPERVISOR_NEXT_CODE_OPT_NEWLY_SET;
    next_code_configuration = info;
}

// An IL0373's commands (as the MagTag's board.c gives them, without the LUTs the virtual panel
// does not model): the resolution is filled in for the board file's size.
static uint8_t _epaper_start[] = {
    0x01, 5, 0x03, 0x00, 0x2b, 0x2b, 0x13, // power setting
    0x06, 3, 0x17, 0x17, 0x17, // booster soft start
    0x04, 0, // power on
    0x00, 1, 0x7f, // panel setting
    0x50, 1, 0x97, // CDI setting
    0x61, 3, 0, 0, 0, // resolution
};
static const uint8_t _epaper_stop[] = { 0x50, 1, 0x17, 0x02, 0 };
static const uint8_t _epaper_refresh[] = { 0x12, 0 };
static fourwire_fourwire_obj_t _epaper_bus;

static void _epaper_display(void) {
    const desktop_board_epaper_t *e = &desktop_board_epaper;
    fourwire_fourwire_obj_t *bus = displayio_native_init(&_epaper_bus, &fourwire_fourwire_type, 0, MP_OBJ_NULL, true);
    if (bus == NULL) {
        return;
    }
    busio_spi_obj_t *spi = &bus->inline_bus;
    // FourWire hands the inline bus to the VM as a busio.SPI, and asserts that it is one.
    spi->base.type = &busio_spi_type;
    common_hal_busio_spi_construct(spi, desktop_pin_obj(e->sck), desktop_pin_obj(e->mosi), NULL, false);
    common_hal_fourwire_fourwire_construct(bus, spi, MP_OBJ_FROM_PTR(desktop_pin_obj(e->dc)),
        MP_OBJ_FROM_PTR(desktop_pin_obj(e->cs)), MP_OBJ_FROM_PTR(desktop_pin_obj(e->reset)), 4000000, 0, 0);
    epaperdisplay_epaperdisplay_obj_t *display = displayio_native_init(&board_display.epaper,
        &epaperdisplay_epaperdisplay_type, 0, MP_OBJ_FROM_PTR(bus), true);
    if (display == NULL) {
        return;
    }
    // The panel's own rows and columns: the picture turned back by the rotation.
    bool turned = e->rotation == 90 || e->rotation == 270;
    uint16_t ram_width = (uint16_t)(turned ? desktop_display_height : desktop_display_width);
    uint16_t ram_height = (uint16_t)(turned ? desktop_display_width : desktop_display_height);
    ram_width = (ram_width + 7) & ~7;
    size_t res = sizeof(_epaper_start) - 3;
    _epaper_start[res] = (uint8_t)ram_width;
    _epaper_start[res + 1] = (uint8_t)(ram_height >> 8);
    _epaper_start[res + 2] = (uint8_t)ram_height;
    epaperdisplay_construct_args_t args = EPAPERDISPLAY_CONSTRUCT_ARGS_DEFAULTS;
    args.bus = bus;
    args.start_sequence = _epaper_start;
    args.start_sequence_len = sizeof(_epaper_start);
    args.stop_sequence = _epaper_stop;
    args.stop_sequence_len = sizeof(_epaper_stop);
    args.width = (uint16_t)desktop_display_width;
    args.height = (uint16_t)desktop_display_height;
    args.ram_width = ram_width;
    args.ram_height = ram_height;
    args.rotation = e->rotation;
    args.write_black_ram_command = 0x10;
    args.write_color_ram_command = 0x13;
    args.refresh_sequence = _epaper_refresh;
    args.refresh_sequence_len = sizeof(_epaper_refresh);
    args.refresh_time = 1.0;
    args.busy_pin = desktop_pin_obj(e->busy);
    args.busy_state = false;
    args.seconds_per_frame = e->seconds_per_frame;
    args.grayscale = e->grayscale;
    common_hal_epaperdisplay_epaperdisplay_construct(display, &args);
    common_hal_supervisor_runtime_set_display(MP_OBJ_FROM_PTR(display), false);
    // The tick the window would keep on: the panel that shows the e-paper opens and takes keys in it.
    supervisor_enable_tick();
}

void board_init(void) {
    if (desktop_pin_backend->accepts_drive) {
        gamepad_release_all();
    }
    // Only the virtual board has the pins and the panel; elsewhere the window, as without it.
    desktop_board_epaper.on = desktop_board_epaper.on && desktop_pin_backend == &desktop_virtual_backend;
    if (desktop_board_epaper.on) {
        _epaper_display();
    } else {
        // A 320x240 picture, or the board file's, in a window twice its size.
        sdl_framebuffer_autoconstruct(desktop_display_width, desktop_display_height, 2, false);
    }
    ble_host_board_init();
    _code_file();
}
