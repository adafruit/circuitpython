// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

#include "parts.h"
#include "onewire_virtual.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "py/obj.h"
#include "py/objstr.h"
#include "py/qstr.h"
#include "shared-bindings/board/__init__.h"
#include "shared-bindings/microcontroller/Pin.h"

#include "common-hal/audioio/AudioOut.h"
#include "common-hal/pulseio/PulseIn.h"

#include "bus_trace.h"
#include "gamepad.h"
#include "i2c_virtual.h"
#include "desktop_pins.h"
#include "desktop_port.h"
#include "midi_in.h"
#include "panel.h"

static part_t _parts[PARTS_MAX];
static int _count;

static const struct {
    const char *name;
    uint32_t rgb;
} _colours[] = {
    { "red", 0xff2020 }, { "green", 0x20e020 }, { "blue", 0x3060ff }, { "yellow", 0xffe020 },
    { "orange", 0xff9000 }, { "white", 0xffffff }, { "amber", 0xffb000 },
};

static bool _colour(const char *s, uint32_t *rgb) {
    unsigned v;
    char rest;
    if (*s == '\0') {
        *rgb = 0xff2020;
        return true;
    }
    if (sscanf(s, "#%6x%c", &v, &rest) == 1 && strlen(s) == 7) {
        *rgb = v;
        return true;
    }
    for (size_t i = 0; i < sizeof(_colours) / sizeof(_colours[0]); i++) {
        if (strcasecmp(s, _colours[i].name) == 0) {
            *rgb = _colours[i].rgb;
            return true;
        }
    }
    return false;
}

// A GPIO by the board's name for it, or -1.
static int _board_gpio(const char *name) {
    const mp_map_t *map = &board_module_globals.map;
    for (size_t i = 0; i < map->used; i++) {
        mp_obj_t key = map->table[i].key, value = map->table[i].value;
        if (key == MP_OBJ_NULL || !mp_obj_is_type(value, &mcu_pin_type)) {
            continue;
        }
        size_t n;
        const char *s = mp_obj_is_qstr(key) ? (const char *)qstr_data(MP_OBJ_QSTR_VALUE(key), &n)
            : mp_obj_str_get_data(key, &n);
        uint8_t number = ((const mcu_pin_obj_t *)MP_OBJ_TO_PTR(value))->number;
        if (n == strlen(name) && memcmp(s, name, n) == 0 && desktop_pin_is_gpio(number) && number < DESKTOP_PIN_UART_TX) {
            return number;
        }
    }
    return -1;
}

static bool _options(part_t *p, const char *options, const char **why) {
    p->active_high = false;
    p->colour = 0xff2020;
    p->servo = false;
    switch (p->kind) {
        case PART_BUTTON: {
            // "low", "high", "key=Z", "high key=Left Shift": key= takes the rest, as SDL's names have spaces.
            p->key = 0;
            const char *key = strstr(options, "key=");
            size_t level = key != NULL ? (size_t)(key - options) : strlen(options);
            while (level > 0 && options[level - 1] == ' ') {
                level--;
            }
            if (level == 4 && strncmp(options, "high", 4) == 0) {
                p->active_high = true;
            } else if (level != 0 && !(level == 3 && strncmp(options, "low", 3) == 0)) {
                *why = "bad button (" PARTS_BUTTON_LEVELS ")";
                return false;
            }
            if (key != NULL) {
                p->key = SDL_GetKeyFromName(key + 4);
                if (p->key == SDLK_UNKNOWN) {
                    *why = "unknown key (SDL names: Space, W, Up, Return, ...)";
                    return false;
                }
            }
            return true;
        }
        case PART_LED:
            if (!_colour(options, &p->colour)) {
                *why = "bad colour (" PARTS_COLOURS ")";
                return false;
            }
            return true;
        case PART_MIC: {
            unsigned hz;
            char rest;
            p->source = MIC_TONE;
            p->tone_hz = 440;
            if (strcmp(options, "noise") == 0) {
                p->source = MIC_NOISE;
            } else if (strcmp(options, "mic") == 0) {
                p->source = MIC_HOST;
            } else if (sscanf(options, "tone %u%c", &hz, &rest) == 1 && hz > 0 && hz < 100000) {
                p->tone_hz = hz;
            } else if (*options != '\0' && strcmp(options, "tone") != 0) {
                *why = "bad microphone (" PARTS_MIC_SOURCES ")";
                return false;
            }
            return true;
        }
        case PART_IR:
            // The Adafruit mini remote's 1 unless the board file names another code.
            if (!parts_ir_code(*options != '\0' ? options : "255,2,247,8", p->ir_code)) {
                *why = "bad IR code (" PARTS_IR_CODES ")";
                return false;
            }
            return true;
        case PART_PWM:
            if (strcmp(options, "servo") == 0) {
                p->servo = true;
            } else if (!_colour(options, &p->colour)) {
                *why = "bad PWM part (\"servo\", or a lamp colour)";
                return false;
            }
            return true;
        case PART_ENCODER: {
            static char message[48];
            if (strncmp(options, "pin_b=", 6) != 0) {
                *why = "an encoder needs its second pin: pin_b=PIN";
                return false;
            }
            int b = _board_gpio(options + 6);
            if (b < 0) {
                snprintf(message, sizeof(message), "no pin %.30s", options + 6);
                *why = message;
                return false;
            }
            p->pin_b = (uint8_t)b;
            return true;
        }
        default:
            if (*options != '\0') {
                *why = "this part takes no options";
                return false;
            }
            return true;
    }
}

// What a button or switch makes its pin read.
static void _drive(part_t *p) {
    bool level = p->kind == PART_BUTTON ? (p->on == p->active_high) : p->on;
    desktop_pin_drive(p->pin, level);
}

part_t *parts_encoder(uint8_t a, uint8_t b, int *sign, const char **why) {
    static char message[80];
    *sign = 1;
    for (int i = 0; i < _count; i++) {
        part_t *p = &_parts[i];
        if (p->kind != PART_ENCODER || p->detached) {
            continue;
        }
        if (p->pin == a && p->pin_b == b) {
            return p;
        }
        if (p->pin == b && p->pin_b == a) {
            *sign = -1;
            return p;
        }
        if (p->pin == a || p->pin == b || p->pin_b == a || p->pin_b == b) {
            char pa[24], pb[24];
            parts_pin_name(p->pin, pa, sizeof(pa));
            parts_pin_name(p->pin_b, pb, sizeof(pb));
            snprintf(message, sizeof(message), "%s is on %s and %s", p->name, pa, pb);
            *why = message;
            return NULL;
        }
    }
    part_t *p = parts_for_pin(a, PART_ENCODER);
    if (p == NULL) {
        *why = "too many parts";
        return NULL;
    }
    p->pin_b = b;
    return p;
}

part_t *parts_key_taken(void) {
    for (int i = 0; i < _count; i++) {
        if (_parts[i].kind == PART_BUTTON && !_parts[i].detached && midi_keyboard_takes(_parts[i].key)) {
            return &_parts[i];
        }
    }
    return NULL;
}

part_t *parts_key_button(int32_t key) {
    for (int i = 0; key != 0 && i < _count; i++) {
        if (_parts[i].kind == PART_BUTTON && _parts[i].key == key && !_parts[i].detached) {
            return &_parts[i];
        }
    }
    return NULL;
}

part_t *parts_find(uint8_t pin, part_kind_t kind) {
    for (int i = 0; i < _count; i++) {
        if (_parts[i].pin == pin && _parts[i].kind == kind) {
            return &_parts[i];
        }
    }
    return NULL;
}

part_t *parts_by_name(const char *name) {
    for (int i = 0; i < _count; i++) {
        if (!_parts[i].detached && strcasecmp(_parts[i].name, name) == 0) {
            return &_parts[i];
        }
    }
    return NULL;
}

part_t *parts_at(int i) {
    for (int k = 0; k < _count; k++) {
        if (!_parts[k].detached && i-- == 0) {
            return &_parts[k];
        }
    }
    return NULL;
}

int parts_count(void) {
    int n = 0;
    for (int k = 0; k < _count; k++) {
        n += !_parts[k].detached;
    }
    return n;
}

void parts_detach(part_t *p) {
    if (p->detached) {
        return;
    }
    p->detached = true;
    if (p->kind == PART_BUTTON || p->kind == PART_SWITCH) {
        desktop_pin_release(p->pin);
    }
    if (p->kind == PART_BUTTON || p->kind == PART_TOUCH || p->kind == PART_LED) {
        p->on = false;
    }
    bus_trace_text("PANEL %s detached", p->name);
    panel_changed();
}

// Whether something was at the pin and every part there is pulled out: the place was emptied.
static bool _emptied(uint8_t pin) {
    bool any = false;
    for (int i = 0; i < _count; i++) {
        if (_parts[i].pin == pin) {
            if (!_parts[i].detached) {
                return false;
            }
            any = true;
        }
    }
    return any;
}

// The kinds as lab.parts names them, for the line an automatic part prints.
static const char *_kind_name(part_kind_t kind) {
    static const char *const names[] = {
        [PART_BUTTON] = "Button", [PART_SWITCH] = "Switch", [PART_LED] = "LED", [PART_ANALOG] = "Potentiometer",
        [PART_PWM] = "Lamp", [PART_TOUCH] = "Touch", [PART_SPEAKER] = "Speaker", [PART_MIC] = "Mic",
        [PART_ENCODER] = "Encoder", [PART_SENSOR] = "sensor", [PART_SHIFTREG] = "shift register", [PART_IR] = "IR",
        [PART_CC] = "CC", [PART_DS18B20] = "DS18B20",
    };
    return names[kind];
}

part_t *parts_add(part_kind_t kind, uint8_t pin, const char *name, const char *options, const char **why) {
    part_t check = { .kind = kind };
    if (!_options(&check, options, why)) {
        return NULL;
    }
    bool encoder = kind == PART_ENCODER;
    if (encoder && check.pin_b == pin) {
        *why = "an encoder's two pins are one";
        return NULL;
    }
    part_t *p = parts_find(pin, kind);
    if (p == NULL && _count == PARTS_MAX) {
        *why = "too many parts";
        return NULL;
    }
    for (int i = 0; i < _count; i++) {
        part_t *other = &_parts[i];
        bool shares = other->pin == pin || (encoder && other->pin == check.pin_b)
            || (other->kind == PART_ENCODER && (other->pin_b == pin || (encoder && other->pin_b == check.pin_b)));
        if (other != p && other->kind != PART_SENSOR && (shares || strcasecmp(other->name, name) == 0)) {
            // Said, as the part pulled out may be one the user still counts on.
            if (!other->detached) {
                fprintf(stderr, "virtual: %s %s detached: %s %s takes its %s\r\n", _kind_name(other->kind), other->name,
                    _kind_name(kind), name, shares ? "pin" : "name");
            }
            parts_detach(other);
        }
    }
    bool fresh = p == NULL;
    bool added = fresh || p->detached;
    if (fresh) {
        p = &_parts[_count++];
        memset(p, 0, sizeof(*p));
    }
    p->kind = kind;
    p->pin = pin;
    p->detached = false;
    p->automatic = false;
    snprintf(p->name, sizeof(p->name), "%s", name);
    _options(p, options, why);
    if (fresh && (kind == PART_ANALOG || kind == PART_MIC)) {
        p->value = 32768;
    }
    if (kind == PART_BUTTON || kind == PART_SWITCH) {
        _drive(p);
    }
    // An LED shows what the program already drives on its pin.
    if (kind == PART_LED) {
        parts_pin_changed(pin);
    }
    if (added) {
        panel_part_added();
    }
    panel_changed();
    return p;
}

void parts_pin_name(uint8_t pin, char *name, size_t len) {
    // The board's first name for the pin other than its number (a board file's LED), else GPIOn.
    char number[8];
    snprintf(number, sizeof(number), "GPIO%u", (unsigned)pin);
    const mcu_pin_obj_t *obj = desktop_pin_obj(pin);
    const mp_map_t *map = &board_module_globals.map;
    for (size_t i = 0; obj != NULL && i < map->used; i++) {
        if (map->table[i].value == MP_OBJ_FROM_PTR(obj)) {
            size_t n;
            mp_obj_t key = map->table[i].key;
            const char *s = mp_obj_is_qstr(key) ? (const char *)qstr_data(MP_OBJ_QSTR_VALUE(key), &n)
                : mp_obj_str_get_data(key, &n);
            if (n == strlen(number) && memcmp(s, number, n) == 0) {
                continue;
            }
            snprintf(name, len, "%.*s", (int)n, s);
            return;
        }
    }
    snprintf(name, len, "%s", number);
}

bool parts_pin_number(const char *name, uint8_t *pin) {
    const mp_map_t *map = &board_module_globals.map;
    for (size_t i = 0; i < map->used; i++) {
        mp_obj_t key = map->table[i].key, value = map->table[i].value;
        if (key == MP_OBJ_NULL || !mp_obj_is_type(value, &mcu_pin_type)) {
            continue;
        }
        size_t n;
        const char *s = mp_obj_is_qstr(key) ? (const char *)qstr_data(MP_OBJ_QSTR_VALUE(key), &n)
            : mp_obj_str_get_data(key, &n);
        if (n == strlen(name) && strncasecmp(s, name, n) == 0) {
            *pin = ((const mcu_pin_obj_t *)MP_OBJ_TO_PTR(value))->number;
            return true;
        }
    }
    unsigned number;
    char end;
    if (sscanf(name, "GPIO%u%c", &number, &end) == 1 && desktop_pin_obj(number) != NULL) {
        *pin = (uint8_t)number;
        return true;
    }
    return false;
}

part_t *parts_for_pin(uint8_t pin, part_kind_t kind) {
    part_t *p = parts_find(pin, kind);
    if (p == NULL) {
        bool emptied = _emptied(pin);
        char name[24];
        const char *why;
        parts_pin_name(pin, name, sizeof(name));
        if (emptied) {
            // A slot for common-hal to hold; the place stays empty.
            if (_count == PARTS_MAX) {
                return NULL;
            }
            p = &_parts[_count++];
            memset(p, 0, sizeof(*p));
            p->kind = kind;
            p->pin = pin;
            p->detached = true;
            snprintf(p->name, sizeof(p->name), "%s", name);
            _options(p, "", &why);
            p->value = kind == PART_ANALOG || kind == PART_MIC ? 32768 : 0;
            return p;
        }
        // Not parts_add: another kind's part at the pin stays, as it always has.
        if (_count == PARTS_MAX) {
            return NULL;
        }
        p = &_parts[_count++];
        memset(p, 0, sizeof(*p));
        p->kind = kind;
        p->pin = pin;
        p->automatic = true;
        snprintf(p->name, sizeof(p->name), "%s", name);
        _options(p, "", &why);
        if (kind == PART_ANALOG || kind == PART_MIC) {
            p->value = 32768;
        }
        fprintf(stderr, "virtual: %s %s attached at %s (automatic)\r\n", _kind_name(kind), name, name);
        panel_part_added();
    }
    return p;
}

void parts_press(part_t *p, bool down) {
    switch (p->kind) {
        case PART_BUTTON:
            if (p->on != down) {
                p->on = down;
                _drive(p);
                bus_trace_text("BUTTON %s %s", p->name, down ? "pressed" : "released");
            }
            break;
        case PART_TOUCH:
            if (p->on != down) {
                p->on = down;
                bus_trace_text("TOUCH %s %s", p->name, down ? "on" : "off");
            }
            break;
        case PART_SWITCH:
            if (down) {
                parts_set(p, !p->on);
            }
            break;
        default:
            return;
    }
    panel_changed();
}

void parts_set(part_t *p, uint32_t value) {
    switch (p->kind) {
        case PART_SWITCH:
            p->on = value != 0;
            _drive(p);
            bus_trace_text("SWITCH %s %s", p->name, p->on ? "on" : "off");
            break;
        case PART_BUTTON:
        case PART_TOUCH:
            parts_press(p, value != 0);
            return;
        case PART_ANALOG: {
            p->value = (uint16_t)(value > 65535 ? 65535 : value);
            unsigned mv = (unsigned)((uint32_t)p->value * 3300 / 65535);
            bus_trace_text("ANALOG %s = %u (%u.%03u V)", p->name, (unsigned)p->value, mv / 1000, mv % 1000);
            break;
        }
        case PART_MIC:
            p->value = (uint16_t)(value > 65535 ? 65535 : value);
            bus_trace_text("PANEL %s = %u (%u%%)", p->name, (unsigned)p->value, (unsigned)((uint32_t)p->value * 100 / 65535));
            break;
        case PART_CC: {
            // Sent only when the value changes, so a drag does not flood the queue.
            uint16_t v = (uint16_t)(value > 127 ? 127 : value);
            if (v == p->value) {
                return;
            }
            p->value = v;
            uint8_t msg[3] = { (uint8_t)(0xb0 | (p->midi_channel - 1)), p->cc, (uint8_t)v };
            midi_in_put(msg, sizeof(msg));
            break;
        }
        default:
            return;
    }
    panel_changed();
}

part_t *parts_add_cc(const char *name, const char *options, const char **why) {
    int cc = -1, value = 64, channel = 1, numbers = 0;
    char copy[64];
    snprintf(copy, sizeof(copy), "%s", options);
    for (char *word = strtok(copy, " "); word != NULL; word = strtok(NULL, " ")) {
        char *end;
        if (strncmp(word, "channel=", 8) == 0) {
            channel = (int)strtol(word + 8, &end, 10);
            if (*end != '\0' || channel < 1 || channel > 16) {
                *why = "bad channel (1-16)";
                return NULL;
            }
            continue;
        }
        long n = strtol(word, &end, 10);
        if (*end != '\0' || n < 0 || n > 127 || numbers == 2) {
            *why = "bad CC slider (\"cc 74\", \"cc 74 100\", \"cc 74 channel=2\")";
            return NULL;
        }
        *(numbers++ == 0 ? &cc : &value) = (int)n;
    }
    if (cc < 0) {
        *why = "a CC slider needs its controller number (\"cc 74\")";
        return NULL;
    }
    part_t *p = NULL;
    int sliders = 0;
    for (int i = 0; i < _count; i++) {
        if (_parts[i].kind == PART_CC && strcasecmp(_parts[i].name, name) == 0) {
            p = &_parts[i];
        } else if (_parts[i].kind == PART_CC && !_parts[i].detached) {
            sliders++;
        }
    }
    if (sliders >= PARTS_CC_MAX) {
        *why = "at most 8 CC sliders";
        return NULL;
    }
    // The last wins: another part of the name is pulled out.
    for (int i = 0; i < _count; i++) {
        if (&_parts[i] != p && _parts[i].kind != PART_SENSOR && strcasecmp(_parts[i].name, name) == 0) {
            parts_detach(&_parts[i]);
        }
    }
    if (p == NULL) {
        if (_count == PARTS_MAX) {
            *why = "too many parts";
            return NULL;
        }
        p = &_parts[_count++];
    }
    bool added = p->kind != PART_CC || p->detached;
    memset(p, 0, sizeof(*p));
    p->kind = PART_CC;
    p->pin = PARTS_NO_PIN;
    p->cc = (uint8_t)cc;
    p->midi_channel = (uint8_t)channel;
    p->value = (uint16_t)value;
    snprintf(p->name, sizeof(p->name), "%s", name);
    if (added) {
        panel_part_added();
    }
    panel_changed();
    return p;
}

void parts_cc_send_all(void) {
    for (int i = 0; i < _count; i++) {
        part_t *p = &_parts[i];
        if (p->kind == PART_CC && !p->detached) {
            uint8_t msg[3] = { (uint8_t)(0xb0 | (p->midi_channel - 1)), p->cc, (uint8_t)p->value };
            midi_in_put(msg, sizeof(msg));
        }
    }
}

part_t *parts_add_sensor(void *device, int channel) {
    i2c_virtual_device_t *dev = device;
    part_t *p = NULL;
    for (int i = 0; i < _count && p == NULL; i++) {
        if (_parts[i].kind == PART_SENSOR && _parts[i].device == device && _parts[i].channel == channel) {
            p = &_parts[i];
        }
    }
    bool added = p == NULL || p->detached;
    if (p == NULL) {
        if (_count == PARTS_MAX) {
            return NULL;
        }
        p = &_parts[_count++];
    }
    memset(p, 0, sizeof(*p));
    p->kind = PART_SENSOR;
    p->pin = PARTS_NO_PIN;
    p->device = device;
    p->channel = (uint8_t)channel;
    snprintf(p->name, sizeof(p->name), "%s.%s", dev->name, dev->model->channels[channel].name);
    if (added) {
        panel_part_added();
    }
    panel_changed();
    return p;
}

void parts_detach_device(void *device) {
    for (int i = 0; i < _count; i++) {
        if (_parts[i].kind == PART_SENSOR && _parts[i].device == device) {
            parts_detach(&_parts[i]);
        }
    }
}

void parts_set_sensor(part_t *p, double value) {
    if (p->kind == PART_SENSOR) {
        i2c_virtual_set(p->device, p->channel, value);
        panel_changed();
    } else if (p->kind == PART_DS18B20 && isfinite(value)) {
        p->celsius = value < PARTS_DS18B20_MIN ? PARTS_DS18B20_MIN : value > PARTS_DS18B20_MAX ? PARTS_DS18B20_MAX : value;
        bus_trace_text("PANEL %s = %.2f C", p->name, p->celsius);
        panel_changed();
    }
}

part_t *parts_add_ds18b20(uint8_t pin, const char *name, double celsius, const char **why) {
    part_t *p = NULL;
    for (int i = 0; i < _count; i++) {
        if (_parts[i].kind == PART_DS18B20 && strcasecmp(_parts[i].name, name) == 0) {
            p = &_parts[i];
        }
    }
    if (p == NULL && _count == PARTS_MAX) {
        *why = "too many parts";
        return NULL;
    }
    if (!isfinite(celsius)) {
        *why = "the temperature is not a number";
        return NULL;
    }
    int on_pin = 0;
    for (int i = 0; i < _count; i++) {
        on_pin += _parts[i].kind == PART_DS18B20 && !_parts[i].detached && _parts[i].pin == pin && &_parts[i] != p;
    }
    if (on_pin >= ONEWIRE_VIRTUAL_DEVICES) {
        *why = "at most 32 DS18B20 on one pin";
        return NULL;
    }
    // The last wins: a part of the name, or of another kind on the pin, is pulled out.
    for (int i = 0; i < _count; i++) {
        part_t *other = &_parts[i];
        bool shares = other->pin == pin && other->kind != PART_DS18B20;
        if (other != p && other->kind != PART_SENSOR && !other->detached
            && (shares || strcasecmp(other->name, name) == 0)) {
            fprintf(stderr, "virtual: %s %s detached: DS18B20 %s takes its %s\r\n", _kind_name(other->kind), other->name,
                name, shares ? "pin" : "name");
            parts_detach(other);
        }
    }
    bool added = p == NULL || p->detached;
    if (p == NULL) {
        p = &_parts[_count++];
        memset(p, 0, sizeof(*p));
        p->kind = PART_DS18B20;
        snprintf(p->name, sizeof(p->name), "%s", name);
        onewire_virtual_init(p);
    }
    p->pin = pin;
    p->detached = false;
    p->automatic = false;
    p->celsius = celsius < PARTS_DS18B20_MIN ? PARTS_DS18B20_MIN : celsius > PARTS_DS18B20_MAX ? PARTS_DS18B20_MAX : celsius;
    if (added) {
        panel_part_added();
    }
    panel_changed();
    return p;
}

void parts_turn(part_t *p, int detents) {
    if (p->kind != PART_ENCODER || detents == 0) {
        return;
    }
    p->steps += detents * 4;
    bus_trace_text("ENCODER %s %ld", p->name, (long)(p->steps / 4));
    panel_changed();
}

part_t *parts_add_shiftreg(uint8_t data, uint8_t clock, uint8_t latch, const char *name, const char *keys, const char **why) {
    static char message[64];
    if (_count == PARTS_MAX) {
        *why = "too many parts";
        return NULL;
    }
    part_t *p = &_parts[_count];
    memset(p, 0, sizeof(*p));
    p->kind = PART_SHIFTREG;
    p->pin = data;
    p->clock_pin = clock;
    p->latch_pin = latch;
    snprintf(p->name, sizeof(p->name), "%s", name);
    char list[128];
    snprintf(list, sizeof(list), "%s", keys);
    for (char *key = strtok(list, ","); key != NULL && p->key_count < 16; key = strtok(NULL, ",")) {
        int button = gamepad_button(key);
        if (button < 0) {
            snprintf(message, sizeof(message), "no gamepad button %s", key);
            *why = message;
            return NULL;
        }
        gamepad_use(button);
        p->keys[p->key_count++] = (int8_t)button;
    }
    _count++;
    return p;
}

bool parts_pin_level(uint8_t pin, bool *level) {
    part_t *p = parts_find(pin, PART_SHIFTREG);
    if (p == NULL || p->detached) {
        return false;
    }
    *level = p->bit < p->key_count && ((p->latched >> p->bit) & 1);
    return true;
}

bool parts_ir_code(const char *text, uint8_t code[4]) {
    char *end;
    for (int i = 0; i < 4; i++) {
        long value = strtol(text, &end, 0);
        if (end == text || value < 0 || value > 255 || *end != (i < 3 ? ',' : '\0')) {
            return false;
        }
        code[i] = (uint8_t)value;
        text = end + 1;
    }
    return true;
}

void parts_ir_send(part_t *p, const uint8_t code[4]) {
    if (p->kind != PART_IR) {
        return;
    }
    if (code != NULL) {
        memcpy(p->ir_code, code, 4);
    }
    // NEC: a 9 ms mark and 4.5 ms space, a 560 us mark before each bit's space (1690 us a one,
    // 560 us a zero), a closing mark.
    uint16_t pulses[67];
    int n = 0;
    pulses[n++] = 9000;
    pulses[n++] = 4500;
    for (int i = 0; i < 32; i++) {
        pulses[n++] = 560;
        pulses[n++] = (p->ir_code[i / 8] >> (7 - i % 8)) & 1 ? 1690 : 560;
    }
    pulses[n++] = 560;
    if (p->pulsein != NULL) {
        desktop_pulsein_push(p->pulsein, pulses, n);
    }
    p->ir_sent = true;
    bus_trace_text("IR %s %u,%u,%u,%u", p->name, p->ir_code[0], p->ir_code[1], p->ir_code[2], p->ir_code[3]);
    panel_changed();
}

bool parts_pulses(const char *name, const char *list, char *err, size_t errlen) {
    part_t *p = parts_by_name(name);
    uint8_t pin;
    if ((p == NULL || p->kind != PART_IR) && parts_pin_number(name, &pin)) {
        p = parts_find(pin, PART_IR);
    }
    if (p == NULL || p->kind != PART_IR || p->pulsein == NULL) {
        snprintf(err, errlen, "no PulseIn on %s", name);
        return false;
    }
    uint16_t pulses[128];
    size_t n = 0;
    const char *at = list;
    while (*at != '\0' && *at != '\r' && *at != '\n') {
        char *end;
        unsigned long us = strtoul(at, &end, 0);
        if (end == at || us == 0 || us > 65535 || n == MP_ARRAY_SIZE(pulses) || (*end != ',' && *end != '\0'
                                                                                 && *end != '\r' && *end != '\n')) {
            snprintf(err, errlen, "pulses needs up to %u durations of 1 to 65535 us, as 9000,4500,560",
                (unsigned)MP_ARRAY_SIZE(pulses));
            return false;
        }
        pulses[n++] = (uint16_t)us;
        at = *end == ',' ? end + 1 : end;
    }
    if (n == 0) {
        snprintf(err, errlen, "pulses %s needs durations, as 9000,4500,560", name);
        return false;
    }
    desktop_pulsein_push(p->pulsein, pulses, n);
    bus_trace_text("PULSES %s %u", p->name, (unsigned)n);
    return true;
}

// A shift register sees its latch and clock: an edge of the latch loads the buttons and starts
// over, a rising clock shifts the next one out.
static void _shift(uint8_t pin) {
    bool output, level;
    if (!desktop_virtual_pin(pin, &output, &level)) {
        return;
    }
    for (int i = 0; i < _count; i++) {
        part_t *p = &_parts[i];
        if (p->kind != PART_SHIFTREG) {
            continue;
        }
        if (pin == p->latch_pin && level != p->latch_level) {
            p->latch_level = level;
            p->latched = 0;
            for (int k = 0; k < p->key_count; k++) {
                p->latched |= (uint16_t)(gamepad_pressed(p->keys[k]) ? 1u << k : 0);
            }
            p->bit = 0;
        } else if (pin == p->clock_pin && level != p->clock_level) {
            p->clock_level = level;
            if (level) {
                p->bit++;
            }
        }
    }
}

void parts_pin_changed(uint8_t pin) {
    _shift(pin);
    part_t *p = parts_find(pin, PART_LED);
    bool output, level;
    if (p == NULL || p->detached || !desktop_virtual_pin(pin, &output, &level)) {
        return;
    }
    bool on = output && level;
    if (on != p->on) {
        p->on = on;
        bus_trace_text("LED %s %s", p->name, on ? "on" : "off");
        panel_changed();
    }
}

uint32_t parts_pulse_us(uint16_t duty, uint32_t frequency) {
    if (frequency == 0) {
        return 0;
    }
    uint64_t period = (uint64_t)65535 * frequency;
    return (uint32_t)(((uint64_t)duty * 1000000 + period / 2) / period);
}

int parts_servo_angle(uint32_t pulse_us) {
    int angle = ((int)pulse_us - 750) * 180 / 1500;
    return angle < 0 ? 0 : angle > 180 ? 180 : angle;
}

void parts_pwm(part_t *p, uint16_t duty, uint32_t frequency, bool active) {
    if (p->pwm_active == active && p->duty == duty && p->frequency == frequency) {
        return;
    }
    p->duty = duty;
    p->frequency = frequency;
    p->pwm_active = active;
    if (!active) {
        bus_trace_text("PWM %s off", p->name);
    } else {
        unsigned tenths = (unsigned)(((uint32_t)duty * 1000 + 32767) / 65535);
        uint32_t pulse = parts_pulse_us(duty, frequency);
        if (p->servo) {
            bus_trace_text("PWM %s duty %u (%u.%u%%) %lu Hz %lu us %d deg", p->name, (unsigned)duty, tenths / 10,
                tenths % 10, (unsigned long)frequency, (unsigned long)pulse, parts_servo_angle(pulse));
        } else {
            bus_trace_text("PWM %s duty %u (%u.%u%%) %lu Hz %lu us", p->name, (unsigned)duty, tenths / 10,
                tenths % 10, (unsigned long)frequency, (unsigned long)pulse);
        }
    }
    panel_changed();
}

void parts_speaker(part_t *p, bool playing, uint32_t sample_rate, uint8_t bits, uint8_t channels) {
    if (playing) {
        p->sample_rate = sample_rate;
        p->bits = bits;
        p->channels = channels;
        bus_trace_text("%s %s play %lu Hz %u-bit %s", p->label ? p->label : "I2S", p->name, (unsigned long)sample_rate,
            (unsigned)bits, channels == 1 ? "mono" : "stereo");
    } else if (p->on) {
        bus_trace_text("%s %s stop", p->label ? p->label : "I2S", p->name);
    }
    p->on = playing;
    p->peak = 0;
    panel_changed();
}

void parts_poll(void) {
    for (int i = 0; i < _count; i++) {
        part_t *p = &_parts[i];
        if (p->kind != PART_SPEAKER || p->out == NULL) {
            continue;
        }
        audioio_audioout_obj_t *out = p->out;
        if (p->on && !out->playing) {
            parts_speaker(p, false, 0, 0, 0);
        } else if (p->on && out->peak != p->peak) {
            p->peak = out->peak;
            panel_changed();
        }
    }
}

void parts_reset(void) {
    for (int i = 0; i < _count; i++) {
        part_t *p = &_parts[i];
        if (p->kind == PART_SPEAKER) {
            p->out = NULL;
            p->on = false;
            p->peak = 0;
        } else if (p->kind == PART_PWM) {
            p->pwm_active = false;
        } else if (p->kind == PART_IR) {
            p->pulsein = NULL;
        }
    }
    panel_changed();
}
