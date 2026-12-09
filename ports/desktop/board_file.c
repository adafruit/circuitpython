// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

// --board-file FILE: names added to the chosen board, NeoPixel layouts and the board panel's
// parts; --neopixel NAME=SPEC lays NeoPixels out from the command line. A TOML subset, as settings.toml:
//
//     [pins]
//     NEOPIXEL = "GPIO14"     # a pin number, 0-27
//     BUTTON = "GPIO4"        # or a name the board has
//     [neopixel]
//     NEOPIXEL = "8x8 serpentine"
//     [gamepad]               # a handheld's buttons on the panel (gamepad.c)
//     A = "pin=BUTTON keys=Space, Z"
//     [i2c]                   # devices on the virtual I2C bus (i2c_virtual.c)
//     ACCEL = "lis3dh 0x19"
//
// It runs at start-up, before the VM: a new name is a string object outside the heap, so the
// board's table keeps it from one VM to the next.

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "py/obj.h"
#include "py/objstr.h"
#include "py/qstr.h"
#include "shared-bindings/board/__init__.h"
#include "shared-bindings/microcontroller/Pin.h"

#include "gamepad.h"
#include "i2c_virtual.h"
#include "i2c_model.h"
#include "midi_in.h"
#include "spi_virtual.h"
#include "desktop_pins.h"
#include "ble_host.h"
#include "desktop_port.h"
#include "mdns_host.h"
#include "neopixel_emu.h"
#include "parts.h"
#include "touch.h"

#define MAX_NAMES 128

static mp_map_elem_t *_table;
static size_t _used;
// The file each name came from, by its index in _table; -1 for the board's own.
static int8_t _file_of[MAX_NAMES];
static int _file;

static bool _key_is(mp_obj_t key, const char *name) {
    size_t len;
    const char *str = mp_obj_is_qstr(key) ? (const char *)qstr_data(MP_OBJ_QSTR_VALUE(key), &len)
        : mp_obj_str_get_data(key, &len);
    return len == strlen(name) && memcmp(str, name, len) == 0;
}

static mp_map_elem_t *_find(const char *name) {
    for (size_t i = 0; i < _used; i++) {
        if (_key_is(_table[i].key, name)) {
            return &_table[i];
        }
    }
    return NULL;
}

// "GPIO14", or a name the board has (or got earlier in the file), that is a pin.
static const mcu_pin_obj_t *_pin(const char *target) {
    unsigned n;
    char rest;
    if (sscanf(target, "GPIO%u%c", &n, &rest) == 1) {
        return desktop_pin_obj((uint8_t)(n < 256 ? n : 255));
    }
    mp_map_elem_t *e = _find(target);
    return e != NULL && mp_obj_is_type(e->value, &mcu_pin_type) ? MP_OBJ_TO_PTR(e->value) : NULL;
}

// A key that outlives the VM: a static qstr when there is one, else a string outside the heap.
static mp_obj_t _key(const char *name) {
    qstr q = qstr_find_strn(name, strlen(name));
    if (q != MP_QSTRnull) {
        return MP_OBJ_NEW_QSTR(q);
    }
    mp_obj_str_t *s = malloc(sizeof(mp_obj_str_t));
    char *data = strdup(name);
    if (s == NULL || data == NULL) {
        return MP_OBJ_NULL;
    }
    s->base.type = &mp_type_str;
    s->len = strlen(name);
    s->hash = qstr_compute_hash((const byte *)data, s->len);
    s->data = (const byte *)data;
    return MP_OBJ_FROM_PTR(s);
}

static bool _add_pin(const char *where, const char *name, const char *target) {
    const mcu_pin_obj_t *pin = _pin(target);
    if (pin == NULL) {
        fprintf(stderr, "circuitpython: %s: no pin %s\n", where, target);
        return false;
    }
    mp_map_elem_t *e = _find(name);
    // A name an earlier board file gave, moved: the layering is meant, the move is still said.
    if (e != NULL && _file_of[e - _table] >= 0 && _file_of[e - _table] != _file && e->value != MP_OBJ_FROM_PTR(pin)) {
        fprintf(stderr, "circuitpython: %s: %s is now GPIO%u, over an earlier board file's GPIO%u\n", where, name,
            (unsigned)pin->number, (unsigned)((const mcu_pin_obj_t *)MP_OBJ_TO_PTR(e->value))->number);
    }
    if (e == NULL) {
        if (_used == MAX_NAMES) {
            fprintf(stderr, "circuitpython: %s: more than %d names on the board\n", where, MAX_NAMES);
            return false;
        }
        _file_of[_used] = (int8_t)_file;
        e = &_table[_used++];
        e->key = _key(name);
        if (e->key == MP_OBJ_NULL) {
            return false;
        }
    }
    e->value = MP_OBJ_FROM_PTR(pin);
    return true;
}

static bool _add_neopixel(const char *where, const char *name, const char *spec) {
    const mcu_pin_obj_t *pin = _pin(name);
    uint16_t cols, rows;
    bool serpentine;
    char order[5];
    if (pin == NULL) {
        fprintf(stderr, "circuitpython: %s: no pin %s\n", where, name);
        return false;
    }
    if (!neopixel_emu_parse(spec, &cols, &rows, &serpentine, order)) {
        fprintf(stderr, "circuitpython: %s: bad NeoPixel layout \"%s\" (\"10\", \"8x8\", \"16x16 serpentine GRBW\")\n", where, spec);
        return false;
    }
    if (!neopixel_emu_add(pin->number, cols, rows, serpentine, order)) {
        fprintf(stderr, "circuitpython: %s: more than %d NeoPixel pins\n", where, NEOPIXEL_EMU_STRIPS);
        return false;
    }
    return true;
}

// A key or a value: spaces around it gone, and its double quotes; NULL when it is empty or a
// quote is not closed.
static char *_unquote(char *s) {
    while (isspace((unsigned char)*s)) {
        s++;
    }
    char *end = s + strlen(s);
    while (end > s && isspace((unsigned char)end[-1])) {
        *--end = '\0';
    }
    if (*s == '"') {
        if (end - s < 2 || end[-1] != '"') {
            return NULL;
        }
        end[-1] = '\0';
        return s + 1;               // "" is a value: a part with no options
    }
    return *s != '\0' ? s : NULL;
}

// The sections, by their index: names, NeoPixels, the gamepad's keys, I2C and SPI devices, then parts.
#define NONE -1
#define PINS 0
#define NEOPIXEL 1
#define GAMEPAD 2
#define I2C 3
#define SPI 4
#define BOARD 5
#define SHIFTREG 6
#define MIDI 17
#define TOUCHSCREEN 18
#define DS18B20 19
static const char *const _sections[] = { "[pins]", "[neopixel]", "[gamepad]", "[i2c]", "[spi]", "[board]", "[shiftreg]", "[button]", "[switch]", "[led]", "[analog]", "[pwm]", "[touch]", "[speaker]", "[mic]", "[encoder]", "[ir]", "[midi]", "[touchscreen]", "[ds18b20]" };
static const part_kind_t _kinds[] = { 0, 0, 0, 0, 0, 0, 0, PART_BUTTON, PART_SWITCH, PART_LED, PART_ANALOG, PART_PWM, PART_TOUCH, PART_SPEAKER, PART_MIC, PART_ENCODER, PART_IR, 0, 0, 0 };

// [ds18b20] NAME = "PIN" or "PIN CELSIUS": a thermometer on the pin's 1-Wire bus, 22 C unless given.
static bool _add_ds18b20(const char *where, const char *name, const char *value) {
    char pin_name[24];
    double celsius = 22;
    int n = sscanf(value, "%23s %lf", pin_name, &celsius);
    const mcu_pin_obj_t *pin = n >= 1 ? _pin(pin_name) : NULL;
    if (pin == NULL || !desktop_pin_is_gpio(pin->number)) {
        fprintf(stderr, "circuitpython: %s: %s: no pin %s\n", where, name, n >= 1 ? pin_name : "given");
        return false;
    }
    const char *why = NULL;
    if (parts_add_ds18b20(pin->number, name, celsius, &why) == NULL) {
        fprintf(stderr, "circuitpython: %s: %s: %s\n", where, name, why);
        return false;
    }
    return true;
}

static bool _add_part(const char *where, part_kind_t kind, const char *name, const char *options) {
    const mcu_pin_obj_t *pin = _pin(name);
    const char *why = NULL;
    if (pin == NULL || !desktop_pin_is_gpio(pin->number)) {
        fprintf(stderr, "circuitpython: %s: no pin %s\n", where, name);
        return false;
    }
    // An encoder's pin_b=NAME as its GPIO number: the file's names reach the board only after it is read.
    char resolved[16];
    if (kind == PART_ENCODER && strncmp(options, "pin_b=", 6) == 0) {
        const mcu_pin_obj_t *b = _pin(options + 6);
        if (b == NULL) {
            fprintf(stderr, "circuitpython: %s: %s: no pin %s\n", where, name, options + 6);
            return false;
        }
        snprintf(resolved, sizeof(resolved), "pin_b=GPIO%u", (unsigned)b->number);
        options = resolved;
    }
    if (parts_add(kind, pin->number, name, options, &why) == NULL) {
        fprintf(stderr, "circuitpython: %s: %s: %s\n", where, name, why);
        return false;
    }
    return true;
}

// "MODEL WxH cs=PIN dc=PIN", "airlift cs=PIN busy=PIN reset=PIN [gpio0=PIN]": the pins looked
// up as [pins] names are; an AirLift's others passed on as GPIO numbers.
static bool _add_spi(const char *where, const char *name, const char *spec) {
    char copy[128], rest[128] = "";
    int cs = -1, dc = -1;
    snprintf(copy, sizeof(copy), "%s", spec);
    for (char *word = strtok(copy, " "); word != NULL; word = strtok(NULL, " ")) {
        bool is_cs = strncmp(word, "cs=", 3) == 0, is_dc = strncmp(word, "dc=", 3) == 0;
        char *eq = strchr(word, '=');
        bool other = eq != NULL && (strncmp(word, "busy=", 5) == 0 || strncmp(word, "reset=", 6) == 0
            || strncmp(word, "gpio0=", 6) == 0);
        if (is_cs || is_dc || other) {
            const mcu_pin_obj_t *pin = _pin(eq + 1);
            if (pin == NULL || !desktop_pin_is_gpio(pin->number)) {
                fprintf(stderr, "circuitpython: %s: no pin %s\n", where, eq + 1);
                return false;
            }
            if (other) {
                char number[24];
                snprintf(number, sizeof(number), "%.*s%u ", (int)(eq + 1 - word), word, (unsigned)pin->number);
                strncat(rest, number, sizeof(rest) - strlen(rest) - 1);
                continue;
            }
            *(is_cs ? &cs : &dc) = pin->number;
        } else {
            strncat(rest, word, sizeof(rest) - strlen(rest) - 2);
            strcat(rest, " ");
        }
    }
    const char *why = NULL;
    if (!spi_virtual_add(name, rest, cs, dc, &why)) {
        fprintf(stderr, "circuitpython: %s: %s\n", where, why);
        return false;
    }
    return true;
}

// [board] display = "epaper sck=PIN mosi=PIN cs=PIN dc=PIN reset=PIN busy=PIN [gray]
// [rotation=N] [seconds_per_frame=S]": board.DISPLAY an e-paper of display_size (board.c).
static bool _set_board_display(const char *where, const char *spec) {
    char copy[160];
    desktop_board_epaper_t e = { .on = true, .rotation = 270, .seconds_per_frame = 5.0f };
    int pins = 0;
    snprintf(copy, sizeof(copy), "%s", spec);
    char *word = strtok(copy, " ");
    int w, h;
    if (word != NULL && sscanf(word, "%dx%d", &w, &h) == 2) {
        fprintf(stderr, "circuitpython: %s: [board] display %s: the size is display_size; display = \"epaper ...\" an e-paper\n", where, word);
        return false;
    }
    if (word == NULL || strcmp(word, "epaper") != 0) {
        fprintf(stderr, "circuitpython: %s: [board] display: expected \"epaper sck=PIN mosi=PIN cs=PIN dc=PIN reset=PIN busy=PIN\"\n", where);
        return false;
    }
    static const char *const names[] = { "sck", "mosi", "cs", "dc", "reset", "busy" };
    uint8_t *slots[] = { &e.sck, &e.mosi, &e.cs, &e.dc, &e.reset, &e.busy };
    while ((word = strtok(NULL, " ")) != NULL) {
        char *eq = strchr(word, '=');
        bool known = false;
        if (strcmp(word, "gray") == 0 || strcmp(word, "grey") == 0) {
            e.grayscale = known = true;
        } else if (eq != NULL && strncmp(word, "rotation=", 9) == 0) {
            int r = atoi(eq + 1);
            known = r == 0 || r == 90 || r == 180 || r == 270;
            e.rotation = (uint16_t)r;
        } else if (eq != NULL && strncmp(word, "seconds_per_frame=", 18) == 0) {
            e.seconds_per_frame = (float)atof(eq + 1);
            known = e.seconds_per_frame >= 0;
        } else if (eq != NULL) {
            for (size_t i = 0; i < MP_ARRAY_SIZE(names); i++) {
                if ((size_t)(eq - word) == strlen(names[i]) && strncmp(word, names[i], eq - word) == 0) {
                    const mcu_pin_obj_t *pin = _pin(eq + 1);
                    if (pin == NULL || !desktop_pin_is_gpio(pin->number)) {
                        fprintf(stderr, "circuitpython: %s: [board] display: no pin %s\n", where, eq + 1);
                        return false;
                    }
                    *slots[i] = pin->number;
                    pins |= 1 << i;
                    known = true;
                }
            }
        }
        if (!known) {
            fprintf(stderr, "circuitpython: %s: [board] display: %s?\n", where, word);
            return false;
        }
    }
    if (pins != (1 << MP_ARRAY_SIZE(names)) - 1) {
        fprintf(stderr, "circuitpython: %s: [board] display: give sck, mosi, cs, dc, reset and busy\n", where);
        return false;
    }
    desktop_board_epaper = e;
    return true;
}

// NAME = "resistive X1 X2 Y1 Y2 [options]": a resistive panel on four pins (touch.c).
static bool _add_touchscreen(const char *where, const char *name, const char *spec) {
    char kind[16], names[4][32];
    int used = 0;
    if (sscanf(spec, "%15s %31s %31s %31s %31s%n", kind, names[0], names[1], names[2], names[3], &used) != 5
        || strcmp(kind, "resistive") != 0) {
        fprintf(stderr, "circuitpython: %s: %s: a [touchscreen] is \"resistive X1 X2 Y1 Y2\"\n", where, name);
        return false;
    }
    uint8_t pins[4];
    for (int i = 0; i < 4; i++) {
        const mcu_pin_obj_t *pin = _pin(names[i]);
        if (pin == NULL || !desktop_pin_is_gpio(pin->number)) {
            fprintf(stderr, "circuitpython: %s: %s: no pin %s\n", where, name, names[i]);
            return false;
        }
        pins[i] = pin->number;
    }
    const char *why = NULL;
    if (!touch_add_resistive(name, pins, spec + used, &why)) {
        fprintf(stderr, "circuitpython: %s: %s: %s\n", where, name, why);
        return false;
    }
    return true;
}

// NAME = "keyboard [LOW] [channel=N]": the MIDI keyboard; NAME = "cc N [VALUE] [channel=N]": a
// CC slider.
static bool _add_midi(const char *where, const char *name, const char *spec) {
    const char *why = NULL;
    bool ok = false;
    if (strncmp(spec, "keyboard", 8) == 0 && (spec[8] == '\0' || spec[8] == ' ')) {
        ok = midi_keyboard_add(name, spec + 8 + (spec[8] == ' '), &why);
    } else if (strncmp(spec, "cc ", 3) == 0) {
        ok = parts_add_cc(name, spec + 3, &why) != NULL;
    } else {
        why = "a [midi] part is \"keyboard\" or \"cc N\"";
    }
    if (!ok) {
        fprintf(stderr, "circuitpython: %s: %s: %s\n", where, name, why);
    }
    return ok;
}

// BUTTON = "pin=PIN keys=KEY, KEY": a gamepad button on a pin, with its keys; either may be left
// out (no pin: a shift register reads it; no keys: its default ones). keys= takes the rest of the
// line, as SDL's key names have spaces (Left Shift).
static bool _add_gamepad(const char *where, const char *name, const char *spec) {
    int button = gamepad_button(name);
    if (button < 0) {
        fprintf(stderr, "circuitpython: %s: no gamepad button %s (UP, DOWN, LEFT, RIGHT, A, B, X, Y, START, SELECT, L, R, MENU)\n",
            where, name);
        return false;
    }
    char pin_name[64] = "";
    const char *keys = NULL;
    const char *s = spec;
    if (strncmp(s, "pin=", 4) == 0) {
        size_t n = strcspn(s + 4, " ");
        snprintf(pin_name, sizeof(pin_name), "%.*s", (int)n, s + 4);
        s += 4 + n;
        while (*s == ' ') {
            s++;
        }
    }
    if (strncmp(s, "keys=", 5) == 0) {
        keys = s + 5;
    } else if (*s != '\0') {
        fprintf(stderr, "circuitpython: %s: a [gamepad] button is \"pin=PIN keys=KEY, KEY\" (either may be left out)\n", where);
        return false;
    }
    int pin = -1;
    if (pin_name[0] != '\0') {
        const mcu_pin_obj_t *obj = _pin(pin_name);
        if (obj == NULL || !desktop_pin_is_gpio(obj->number)) {
            fprintf(stderr, "circuitpython: %s: no pin %s\n", where, pin_name);
            return false;
        }
        pin = obj->number;
    }
    const char *why = NULL;
    if (!gamepad_add(button, pin, keys, &why)) {
        fprintf(stderr, "circuitpython: %s: %s\n", where, why);
        return false;
    }
    return true;
}

// DATA = "clock=PIN latch=PIN buttons=B,A,START,...": the gamepad's buttons behind a shift register.
static bool _add_shiftreg(const char *where, const char *name, const char *spec) {
    const mcu_pin_obj_t *data = _pin(name);
    const mcu_pin_obj_t *clock = NULL, *latch = NULL;
    const char *keys = "";
    char copy[160];
    snprintf(copy, sizeof(copy), "%s", spec);
    for (char *word = strtok(copy, " "); word != NULL; word = strtok(NULL, " ")) {
        if (strncmp(word, "clock=", 6) == 0) {
            clock = _pin(word + 6);
        } else if (strncmp(word, "latch=", 6) == 0) {
            latch = _pin(word + 6);
        } else if (strncmp(word, "buttons=", 8) == 0) {
            keys = word + 8;
        } else {
            fprintf(stderr, "circuitpython: %s: a shift register is \"clock=PIN latch=PIN buttons=B,A,...\", not %s\n", where, word);
            return false;
        }
    }
    if (data == NULL || clock == NULL || latch == NULL || !desktop_pin_is_gpio(data->number)
        || !desktop_pin_is_gpio(clock->number) || !desktop_pin_is_gpio(latch->number)) {
        fprintf(stderr, "circuitpython: %s: a shift register needs its data, clock= and latch= pins\n", where);
        return false;
    }
    const char *why = NULL;
    if (parts_add_shiftreg(data->number, clock->number, latch->number, name, keys, &why) == NULL) {
        fprintf(stderr, "circuitpython: %s: %s\n", where, why);
        return false;
    }
    return true;
}

static bool _load(const char *path) {
    FILE *f = fopen(path, "r");
    if (f == NULL) {
        perror(path);
        return false;
    }
    char line[256];
    char where[300];
    int section = NONE;
    bool ok = true;
    for (int n = 1; ok && fgets(line, sizeof(line), f) != NULL; n++) {
        snprintf(where, sizeof(where), "%s:%d", path, n);
        // A comment starts at a # outside quotes.
        bool quoted = false;
        for (char *c = line; *c != '\0'; c++) {
            if (*c == '"') {
                quoted = !quoted;
            } else if (*c == '#' && !quoted) {
                *c = '\0';
                break;
            }
        }
        char *s = line;
        while (isspace((unsigned char)*s)) {
            s++;
        }
        char *end = s + strlen(s);
        while (end > s && isspace((unsigned char)end[-1])) {
            *--end = '\0';
        }
        if (*s == '\0') {
            continue;
        }
        if (*s == '[') {
            section = NONE;
            for (size_t i = 0; i < sizeof(_sections) / sizeof(_sections[0]); i++) {
                if (strcmp(s, _sections[i]) == 0) {
                    section = (int)i;
                }
            }
            if (section == NONE) {
                fprintf(stderr, "circuitpython: %s: unknown section %s ([pins], [neopixel], [gamepad], [i2c], [spi], [board], [shiftreg], [button], "
                    "[switch], [led], [analog], [pwm], [touch], [speaker], [mic], [encoder], [ir], [midi], [touchscreen] or [ds18b20])\n", where, s);
                ok = false;
            } else if (section == GAMEPAD) {
                gamepad_show();
            }
            continue;
        }
        char *eq = strchr(s, '=');
        char *key = NULL;
        char *value = NULL;
        if (eq != NULL) {
            *eq = '\0';
            key = _unquote(s);
            value = _unquote(eq + 1);
        }
        if (key == NULL || value == NULL || section == NONE) {
            fprintf(stderr, "circuitpython: %s: expected NAME = \"VALUE\" in a section\n", where);
            ok = false;
        } else if (section == PINS) {
            ok = _add_pin(where, key, value);
        } else if (section == NEOPIXEL) {
            ok = _add_neopixel(where, key, value);
        } else if (section == SHIFTREG) {
            ok = _add_shiftreg(where, key, value);
        } else if (section == BOARD) {
            // platform: sys.platform as the real board names it.
            // machine: os.uname().machine as the real board names it.
            // display_size: the size of the real board's display.
            // display: "epaper ...", board.DISPLAY the real board's e-paper.
            // ble: off for a board without Bluetooth.
            // ble_workflow: on, discover or off, as --ble-workflow (which wins).
            // mdns: on or off, as --mdns (which wins).
            // onewire: standard, or internal-pullup (a Pico's own pull-up, out of spec).
            if (strcmp(key, "platform") == 0) {
                ok = desktop_set_platform(value);
            } else if (strcmp(key, "machine") == 0) {
                ok = desktop_set_machine(value);
            } else if (strcmp(key, "display_size") == 0) {
                ok = desktop_set_display(value);
            } else if (strcmp(key, "display") == 0) {
                ok = _set_board_display(where, value);
            } else if (strcmp(key, "ble") == 0) {
                ok = ble_host_board_setting(value);
            } else if (strcmp(key, "ble_workflow") == 0) {
                ok = ble_host_board_workflow(value);
            } else if (strcmp(key, "mdns") == 0) {
                ok = mdns_host_board_setting(value);
            } else if (strcmp(key, "onewire") == 0) {
                ok = desktop_set_onewire(value);
            } else {
                fprintf(stderr, "circuitpython: %s: unknown [board] setting %s (platform, machine, display_size, display, ble, ble_workflow, mdns or onewire)\n", where, key);
                ok = false;
            }
        } else if (section == SPI) {
            ok = _add_spi(where, key, value);
        } else if (section == MIDI) {
            ok = _add_midi(where, key, value);
        } else if (section == TOUCHSCREEN) {
            ok = _add_touchscreen(where, key, value);
        } else if (section == DS18B20) {
            ok = _add_ds18b20(where, key, value);
        } else if (section == GAMEPAD) {
            ok = _add_gamepad(where, key, value);
        } else if (section == I2C) {
            const char *why = NULL;
            // "python 0x53 model=chips/acc.py": the model's file, beside the board file.
            char spec[160], model[512] = "";
            snprintf(spec, sizeof(spec), "%s", value);
            char *at = strstr(spec, "model=");
            const char *off = getenv("CIRCUITPY_NO_MODEL_PROCESSES");
            if (at != NULL && off != NULL && off[0] != '\0') {
                fprintf(stderr, "circuitpython: %s: model processes are off (CIRCUITPY_NO_MODEL_PROCESSES): model= refused\n", where);
                ok = false;
                continue;
            }
            if (at != NULL && (strncasecmp(spec, "python", 6) != 0 || (spec[6] != ' ' && spec[6] != '\t'))) {
                fprintf(stderr, "circuitpython: %s: model= is for a python device (python 0x53 model=FILE)\n", where);
                ok = false;
                continue;
            }
            if (at != NULL) {
                size_t len = strcspn(at + 6, " \t");
                const char *slash = strrchr(path, '/');
                #ifdef _WIN32
                const char *back = strrchr(path, '\\');
                slash = back > slash ? back : slash;
                #endif
                bool absolute = at[6] == '/' || (len > 1 && at[7] == ':');
                if (slash != NULL && !absolute) {
                    snprintf(model, sizeof(model), "%.*s/%.*s", (int)(slash - path), path, (int)len, at + 6);
                } else {
                    snprintf(model, sizeof(model), "%.*s", (int)len, at + 6);
                }
                memmove(at, at + 6 + len, strlen(at + 6 + len) + 1);
            }
            ok = i2c_virtual_add(key, spec, &why);
            if (ok && model[0] != '\0') {
                ok = i2c_model_plan(key, spec, model, &why);
            }
            if (!ok) {
                fprintf(stderr, "circuitpython: %s: %s\n", where, why);
            }
        } else {
            ok = _add_part(where, _kinds[section], key, value);
        }
    }
    fclose(f);
    return ok;
}

bool board_file_apply(void) {
    if (desktop_options.board_file_count == 0 && desktop_options.neopixel_count == 0) {
        return true;
    }
    // The static qstrs, to read the board's names before the VM starts; mp_init does it again.
    qstr_init();
    mp_map_t *map = &board_module_globals.map;
    _table = calloc(MAX_NAMES, sizeof(mp_map_elem_t));
    if (_table == NULL || map->used > MAX_NAMES) {
        return false;
    }
    memcpy(_table, map->table, map->used * sizeof(mp_map_elem_t));
    _used = map->used;
    memset(_file_of, -1, sizeof(_file_of));
    for (int i = 0; i < desktop_options.board_file_count; i++) {
        _file = i;
        if (!_load(desktop_options.board_files[i])) {
            return false;
        }
    }
    // Keys the [midi] keyboard plays reach no button: refused once every file is read, in any order.
    const char *why = NULL;
    part_t *taken = parts_key_taken();
    if (!gamepad_check_keys(&why)) {
        fprintf(stderr, "circuitpython: %s\n", why);
        return false;
    }
    if (taken != NULL) {
        fprintf(stderr, "circuitpython: [button] %s: %s plays the [midi] keyboard\n", taken->name, SDL_GetKeyName(taken->key));
        return false;
    }
    for (int i = 0; i < desktop_options.neopixel_count; i++) {
        char spec[128];
        snprintf(spec, sizeof(spec), "%s", desktop_options.neopixel[i]);
        char *eq = strchr(spec, '=');
        if (eq == NULL) {
            fprintf(stderr, "circuitpython: --neopixel %s: expected NAME=LAYOUT, such as NEOPIXEL=8x8\n", spec);
            return false;
        }
        *eq = '\0';
        if (!_add_neopixel("--neopixel", spec, eq + 1)) {
            return false;
        }
    }
    bool all_qstrs = true;
    for (size_t i = 0; i < _used; i++) {
        all_qstrs = all_qstrs && mp_obj_is_qstr(_table[i].key);
    }
    map->table = _table;
    map->used = _used;
    map->alloc = _used;
    map->all_keys_are_qstrs = all_qstrs;
    return true;
}

void board_file_intern_names(void) {
    for (size_t i = 0; i < _used; i++) {
        if (!mp_obj_is_qstr(_table[i].key)) {
            size_t len;
            const char *name = mp_obj_str_get_data(_table[i].key, &len);
            qstr_from_strn(name, len);
        }
    }
}
