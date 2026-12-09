// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

// The board is chosen at run time (--board): the board module's dictionary is mutable and points
// at the chosen table, and the pin backend behind the pins is chosen with it.

#include <stdio.h>
#include <string.h>

#include "py/objstr.h"
#include "py/qstr.h"
#include "py/runtime.h"
#include "shared-bindings/board/__init__.h"
#include "supervisor/port.h"

#include "desktop_pins.h"
#include "desktop_port.h"
#include "pico.h"
#include "protocol.h"
#include "serial_host.h"

extern mp_map_elem_t virtual_board_table[];
extern const size_t virtual_board_table_count;
extern mp_map_elem_t ft232h_board_table[];
extern const size_t ft232h_board_table_count;
extern mp_map_elem_t mcp2221_board_table[];
extern const size_t mcp2221_board_table_count;
extern const desktop_pin_backend_t desktop_ft232h_backend;
extern const desktop_pin_backend_t desktop_mcp2221_backend;
extern mp_map_elem_t mcp2222_board_table[];
extern const size_t mcp2222_board_table_count;
extern const desktop_pin_backend_t desktop_mcp2222_backend;
extern mp_map_elem_t gpiochip_board_table[];
extern const size_t gpiochip_board_table_count;
extern const desktop_pin_backend_t gpiochip_backend;
extern mp_map_elem_t pico_board_table[];
extern const size_t pico_board_table_count;

typedef struct {
    const char *name;
    mp_map_elem_t *table;
    const size_t *count;
    const desktop_pin_backend_t *backend;
} desktop_board_t;

static const desktop_board_t _boards[] = {
    { "virtual", virtual_board_table, &virtual_board_table_count, &desktop_virtual_backend },
    { "ft232h", ft232h_board_table, &ft232h_board_table_count, &desktop_ft232h_backend },
    { "mcp2221", mcp2221_board_table, &mcp2221_board_table_count, &desktop_mcp2221_backend },
    { "mcp2222", mcp2222_board_table, &mcp2222_board_table_count, &desktop_mcp2222_backend },
    { "gpiochip", gpiochip_board_table, &gpiochip_board_table_count, &gpiochip_backend },
    { "pico", pico_board_table, &pico_board_table_count, &desktop_pico_backend },
};

// sys.platform: the host's, as CPython names it, or the real board's a board file names.
mp_obj_str_t desktop_sys_platform = {
    { &mp_type_str }, 0, sizeof(MICROPY_PY_SYS_PLATFORM) - 1, (const byte *)MICROPY_PY_SYS_PLATFORM
};

// os.uname().machine: the build's, or the real board's.
mp_obj_str_t desktop_os_machine = {
    { &mp_type_str }, 0, sizeof(MICROPY_HW_BOARD_NAME " with " MICROPY_HW_MCU_NAME) - 1,
    (const byte *)MICROPY_HW_BOARD_NAME " with " MICROPY_HW_MCU_NAME
};

static bool _set(mp_obj_str_t *str, const char *text) {
    char *copy = strdup(text);
    if (copy == NULL) {
        return false;
    }
    str->data = (const byte *)copy;
    str->len = strlen(copy);
    str->hash = qstr_compute_hash(str->data, str->len);
    return true;
}

bool desktop_set_platform(const char *name) {
    return _set(&desktop_sys_platform, name);
}

bool desktop_set_machine(const char *name) {
    return _set(&desktop_os_machine, name);
}

int desktop_display_width = 320;
int desktop_display_height = 240;
bool desktop_display_sized;
desktop_board_epaper_t desktop_board_epaper;

bool desktop_set_display(const char *size) {
    int width, height;
    char end;
    if (sscanf(size, "%dx%d%c", &width, &height, &end) != 2
        || width < 16 || height < 16 || width > 4096 || height > 4096) {
        fprintf(stderr, "circuitpython: [board] display_size %s: expected WIDTHxHEIGHT, 16 to 4096 each\n", size);
        return false;
    }
    desktop_display_width = width;
    desktop_display_height = height;
    desktop_display_sized = true;
    return true;
}

static const char *_board_id = "virtual";

// The banner and the web workflow name the board --board chose.
const char *port_board_id(void) {
    return _board_id;
}

bool desktop_board_select(const char *name) {
    // pico=SERIAL: the Pico bridge with that USB serial number.
    const char *serial = strchr(name, '=');
    size_t len = serial != NULL ? (size_t)(serial - name) : strlen(name);
    if (serial != NULL) {
        if (len != 4 || strncmp(name, "pico", 4) != 0 || serial[1] == '\0') {
            return false;
        }
        pico_bridge_choose(serial + 1);
    }
    for (size_t i = 0; i < MP_ARRAY_SIZE(_boards); i++) {
        if (strlen(_boards[i].name) == len && strncmp(_boards[i].name, name, len) == 0) {
            _board_id = _boards[i].name;
            board_module_globals.map.table = _boards[i].table;
            board_module_globals.map.used = *_boards[i].count;
            board_module_globals.map.alloc = *_boards[i].count;
            desktop_pin_backend = _boards[i].backend;
            return true;
        }
    }
    return false;
}

void desktop_board_list(void) {
    for (size_t i = 0; i < MP_ARRAY_SIZE(_boards); i++) {
        const desktop_pin_backend_t *backend = _boards[i].backend;
        const char *state = backend->present == NULL ? "always" : backend->present() ? "connected" : "not connected";
        printf("%s\t%s\n", _boards[i].name, state);
        if (backend == &desktop_pico_backend) {
            // Each bridge, for --board pico=SERIAL.
            serial_host_usb_t found[8];
            int n = serial_host_list_usb(PB_VID, PB_PID, 0, found, 8);
            for (int j = 0; j < n; j++) {
                printf("pico=%s\t%s\n", found[j].serial[0] ? found[j].serial : "-", found[j].path);
            }
        }
    }
}

int desktop_list_usb(const char *spec) {
    unsigned vid, pid, iface;
    char end;
    if (sscanf(spec, "%x:%x:%u%c", &vid, &pid, &iface, &end) != 3 || vid > 0xffff || pid > 0xffff || iface > 255) {
        fprintf(stderr, "circuitpython: --list-usb %s: expected VID:PID:INTERFACE, as CAFE:4005:0\n", spec);
        return 2;
    }
    serial_host_usb_t found[16];
    int n = serial_host_list_usb(vid, pid, iface, found, 16);
    for (int i = 0; i < n; i++) {
        printf("%s %s\n", found[i].path, found[i].serial[0] ? found[i].serial : "-");
    }
    return 0;
}

const char *desktop_uart_path(void) {
    if (desktop_options.uart_path != NULL) {
        return desktop_options.uart_path;
    }
    if (desktop_pin_backend == &gpiochip_backend) {
        return "/dev/serial0";              // a Raspberry Pi's header UART
    }
    static char path[64];
    if (desktop_pin_backend == &desktop_mcp2221_backend && serial_host_find_usb(0x04D8, 0x00DD, path, sizeof(path))) {
        return path;
    }
    if (desktop_pin_backend == &desktop_mcp2222_backend && serial_host_find_usb(0x04D8, 0x0B15, path, sizeof(path))) {
        return path;
    }
    return NULL;
}

const char *desktop_board_names(void) {
    static char names[64];
    if (names[0] == '\0') {
        for (size_t i = 0; i < MP_ARRAY_SIZE(_boards); i++) {
            snprintf(names + strlen(names), sizeof(names) - strlen(names), "%s%s", i > 0 ? ", " : "", _boards[i].name);
        }
    }
    return names;
}
