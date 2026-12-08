// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

#include "panel.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "common-hal/_bleio/Adapter.h"
#include "shared-bindings/_bleio/__init__.h"
#include "shared-bindings/displayio/Bitmap.h"
#include "shared-module/fontio/BuiltinFont.h"
#include "supervisor/shared/tick.h"

#include "api_json.h"
#include "ble_host.h"
#include "gamepad.h"
#include "i2c_virtual.h"
#include "desktop_pins.h"
#include "midi_in.h"
#include "desktop_port.h"
#include "neopixel_emu.h"
#include "parts.h"
#include "sdl_host.h"
#include "touch.h"
#include "vdisplay.h"

extern const fontio_builtinfont_t supervisor_terminal_font;

#define FRAME_MS 16
#define WIDTH 760
#define PAD 10
#define ROW 32
#define SCALE 2                     // the terminal font's 6x12 glyphs, twice as large
#define CTRL_X 150                  // the controls' column, wider for a long name
#define CTRL_W 260
#define CTRL_X_MAX (WIDTH - PAD - CTRL_W - 14 - 180)
#define VALUE_X (_ctrl_x + CTRL_W + 14)
#define COMMAND 0x50414e            // an SDL user event carrying a key script line
#define GAMEPAD_H 176
#define DPAD 48                     // a D-pad arm's side
#define FACE_R 26                   // a face button's radius
#define KEYBOARD_H 130              // the MIDI keyboard: its title, then its keys
#define KEYS_TOP 26                 // the keys under the title
#define KEYS_H 100
#define WHITE_KEYS 15               // two octaves, C to C

static SDL_Window *_window;
static SDL_Renderer *_renderer;
static bool _failed;                // no window here (a headless run): the trace still works
static bool _hidden;                // the user closed it
static bool _dirty;
static uint64_t _last_frame_ms;
static part_t *_held;               // a button or touch pad the mouse holds
static int _ctrl_x = CTRL_X;
static part_t *_drag;               // a slider the mouse drags
static int _displays_top;           // where the virtual displays start, under the NeoPixels
static SDL_Texture *_display_textures[VDISPLAYS_MAX];
static int _gamepad_top;            // where the gamepad starts, under the displays
static int _parts_top;              // where the rows start, under the gamepad
static int _held_button = -1;       // a gamepad button the mouse holds
static int _keyboard_top;           // where the MIDI keyboard starts, under the gamepad
static bool _playing;               // the mouse went down on the keyboard and is still down
static char _touching[16];          // the display the mouse touches, or ""
static int _held_note = -1;         // the note it holds, -1 while it is off the keys

void panel_changed(void) {
    _dirty = true;
}

void panel_part_added(void) {
    if (_hidden) {
        _hidden = false;
        if (_window != NULL) {
            SDL_ShowWindow(_window);
        }
    }
    _dirty = true;
}

// What the window's close button does: hidden until a part is added.
void panel_close(void) {
    if (_window != NULL) {
        SDL_HideWindow(_window);
    }
    _hidden = true;
}

bool panel_open(void) {
    return _window != NULL && !_hidden;
}

// ---- drawing ----

static void _colour(uint32_t rgb) {
    SDL_SetRenderDrawColor(_renderer, (rgb >> 16) & 0xff, (rgb >> 8) & 0xff, rgb & 0xff, 255);
}

static void _fill(int x, int y, int w, int h, uint32_t rgb) {
    SDL_Rect r = { x, y, w, h };
    _colour(rgb);
    SDL_RenderFillRect(_renderer, &r);
}

static void _frame(int x, int y, int w, int h, uint32_t rgb) {
    SDL_Rect r = { x, y, w, h };
    _colour(rgb);
    SDL_RenderDrawRect(_renderer, &r);
}

static void _text_scaled(int x, int y, const char *s, uint32_t rgb, int scale) {
    const fontio_builtinfont_t *font = &supervisor_terminal_font;
    int per_row = font->bitmap->width / font->width;
    _colour(rgb);
    for (; *s != '\0'; s++, x += font->width * scale) {
        uint8_t glyph = fontio_builtinfont_get_glyph_index(font, (unsigned char)*s);
        int gx = (glyph % per_row) * font->width;
        int gy = (glyph / per_row) * font->height;
        for (int py = 0; py < font->height; py++) {
            for (int px = 0; px < font->width; px++) {
                if (common_hal_displayio_bitmap_get_pixel((displayio_bitmap_t *)font->bitmap, gx + px, gy + py)) {
                    SDL_Rect dot = { x + px * scale, y + py * scale, scale, scale };
                    SDL_RenderFillRect(_renderer, &dot);
                }
            }
        }
    }
}

static void _text(int x, int y, const char *s, uint32_t rgb) {
    _text_scaled(x, y, s, rgb, SCALE);
}

// Centred on x, at most max characters.
static void _text_centred(int x, int y, const char *s, uint32_t rgb, int scale, int max) {
    char clipped[16];
    snprintf(clipped, sizeof(clipped), "%.*s", max < 15 ? max : 15, s);
    _text_scaled(x - (int)strlen(clipped) * supervisor_terminal_font.width * scale / 2, y, clipped, rgb, scale);
}

static void _disc(int cx, int cy, int r, uint32_t rgb) {
    _colour(rgb);
    for (int dy = -r; dy <= r; dy++) {
        int dx = (int)SDL_sqrt((double)(r * r - dy * dy));
        SDL_RenderDrawLine(_renderer, cx - dx, cy + dy, cx + dx, cy + dy);
    }
}

// A virtual I2C device's channel behind a sensor part, and its value now.
static const i2c_virtual_channel_t _ds18b20_channel;

static const i2c_virtual_channel_t *_channel(const part_t *p) {
    if (p->kind == PART_DS18B20) {
        return &_ds18b20_channel;
    }
    return &((const i2c_virtual_device_t *)p->device)->model->channels[p->channel];
}

static double _sensor_value(const part_t *p) {
    if (p->kind == PART_DS18B20) {
        return p->celsius;
    }
    return ((const i2c_virtual_device_t *)p->device)->value[p->channel];
}

// A slider of a value in a unit: a sensor's channel, a DS18B20's temperature.
static const i2c_virtual_channel_t _ds18b20_channel = { "temperature", "C", PARTS_DS18B20_MIN, PARTS_DS18B20_MAX, 22, 2 };

static bool _is_sensor(const part_t *p) {
    return p->kind == PART_SENSOR || p->kind == PART_DS18B20;
}

// A LED's light looks to the eye much brighter than its value on a screen: 1/2.2 gamma.
static uint8_t _shade(int v) {
    static uint8_t table[256];
    static bool made;
    if (!made) {
        for (int i = 0; i < 256; i++) {
            // Doubles spelled out: gcc builds the port with single-precision constants.
            table[i] = (uint8_t)(SDL_pow((double)i / (double)255, (double)1 / (double)2.2) * (double)255 + (double)0.5);
        }
        made = true;
    }
    return table[v > 255 ? 255 : v < 0 ? 0 : v];
}

static uint32_t _dim(uint32_t rgb, uint32_t level) {   // level 0-65535
    uint32_t r = ((rgb >> 16) & 0xff) * level / 65535, g = ((rgb >> 8) & 0xff) * level / 65535, b = (rgb & 0xff) * level / 65535;
    return ((uint32_t)_shade(r) << 16) | ((uint32_t)_shade(g) << 8) | _shade(b);
}

static int _cell(uint16_t cols) {
    int c = (WIDTH - 2 * PAD) / (cols > 0 ? cols : 1);
    return c > 24 ? 24 : c < 3 ? 3 : c;
}

// A display as large as the panel's width and a third of a screen's height allow, 1-3 times.
static int _display_scale(const vdisplay_t *d) {
    int s = (WIDTH - 2 * PAD) / d->width;
    if (360 / d->height < s) {
        s = 360 / d->height;
    }
    return s < 1 ? 1 : s > 3 ? 3 : s;
}

static void _draw_displays(void) {
    int y = _displays_top;
    for (int i = 0; i < vdisplay_count(); i++) {
        vdisplay_t *d = vdisplay_at(i);
        int s = _display_scale(d);
        char title[48];
        snprintf(title, sizeof(title), "%s %ux%u%s", d->name, (unsigned)d->width, (unsigned)d->height, d->on ? "" : " off");
        _text(PAD, y + 4, title, 0xd0d0d0);
        y += ROW;
        int tw = 0, th = 0;
        if (_display_textures[i] != NULL && SDL_QueryTexture(_display_textures[i], NULL, NULL, &tw, &th) == 0
            && (tw != d->width || th != d->height)) {
            // The display was resized.
            SDL_DestroyTexture(_display_textures[i]);
            _display_textures[i] = NULL;
        }
        if (_display_textures[i] == NULL) {
            _display_textures[i] = SDL_CreateTexture(_renderer, SDL_PIXELFORMAT_RGB565, SDL_TEXTUREACCESS_STREAMING, d->width, d->height);
            d->dirty = true;
        }
        SDL_Rect r = { PAD, y, d->width * s, d->height * s };
        if (d->on && _display_textures[i] != NULL) {
            if (d->dirty) {
                SDL_UpdateTexture(_display_textures[i], NULL, d->pixels, d->width * 2);
                d->dirty = false;
            }
            SDL_RenderCopy(_renderer, _display_textures[i], NULL, &r);
        } else {
            _fill(r.x, r.y, r.w, r.h, 0x000000);
        }
        _frame(r.x - 1, r.y - 1, r.w + 2, r.h + 2, 0x505050);
        y += d->height * s + PAD;
    }
}

// The panel's x, y in a display's pixels: the display under it, or (dragging) the one being
// touched with the point kept on it; NULL when neither.
static vdisplay_t *_display_at(int x, int y, bool dragging, int *dx, int *dy) {
    int top = _displays_top;
    for (int i = 0; i < vdisplay_count(); i++) {
        vdisplay_t *d = vdisplay_at(i);
        int s = _display_scale(d);
        top += ROW;
        int px = x >= PAD ? (x - PAD) / s : -1, py = y >= top ? (y - top) / s : -1;
        bool inside = px >= 0 && py >= 0 && px < d->width && py < d->height;
        if (dragging ? strcmp(d->name, _touching) == 0 : inside) {
            *dx = px < 0 ? 0 : px >= d->width ? d->width - 1 : px;
            *dy = py < 0 ? 0 : py >= d->height ? d->height - 1 : py;
            return d;
        }
        top += d->height * s + PAD;
    }
    return NULL;
}

// The BLE row: while the program has the adapter on.
static bool _ble_row(void) {
    return strcmp(ble_host_controller(), "off") != 0 && common_hal_bleio_adapter_obj.enabled;
}

// "advertising", "scanning", "connected" or "on"; "off" with no adapter on.
static const char *_ble_status(ble_host_state_t *s) {
    ble_host_state(s);
    return !_ble_row() ? "off" : s->connected ? "connected" : s->advertising ? "advertising"
           : s->scanning ? "scanning" : "on";
}

// Whether the program is the central of one of its connections.
static bool _ble_central(const ble_host_state_t *s) {
    for (uint8_t i = 0; i < s->link_count; i++) {
        if (s->links[i].central) {
            return true;
        }
    }
    return false;
}

// Whether a link is encrypted.
static bool _ble_encrypted(const ble_host_state_t *s) {
    for (uint8_t i = 0; i < s->link_count; i++) {
        if (s->links[i].encrypted) {
            return true;
        }
    }
    return false;
}

// The BLE workflow's Discover button, at the row's right while the workflow is on.
#define DISCOVER_X (WIDTH - PAD - 110)
#define DISCOVER_W 110

static bool _workflow_on(void) {
    return strcmp(ble_host_workflow_state(), "off") != 0;
}

static void _draw_ble(int y) {
    ble_host_state_t s;
    const char *status = _ble_status(&s);
    const char *workflow = ble_host_workflow_state();
    char value[96], bonds[16] = "";
    if (s.bonds > 0) {
        snprintf(bonds, sizeof(bonds), "  bonds: %u", s.bonds);
    }
    if (strcmp(workflow, "off") != 0) {
        // The workflow's state, and the name while it advertises it.
        if (s.advertising && s.name[0] != '\0') {
            snprintf(value, sizeof(value), "workflow: %s \"%s\"%s", workflow, s.name, bonds);
        } else {
            snprintf(value, sizeof(value), "workflow: %s%s%s", workflow, _ble_encrypted(&s) ? ", encrypted" : "", bonds);
        }
    } else if (s.connected && _ble_central(&s)) {
        snprintf(value, sizeof(value), "connected to %s%s%s", s.central_name, _ble_encrypted(&s) ? ", encrypted" : "", bonds);
    } else if (s.advertising) {
        snprintf(value, sizeof(value), "%s \"%s\"%s", status, s.name, bonds);
    } else {
        snprintf(value, sizeof(value), "%s%s%s", status, _ble_encrypted(&s) ? ", encrypted" : "", bonds);
    }
    _text(PAD, y + 4, "BLE", 0xd0d0d0);
    _fill(_ctrl_x, y + 4, 24, 24, s.connected ? 0x3080e0 : s.advertising ? 0x205090 : 0x303030);
    _text(_ctrl_x + 36, y + 8, value, 0xd0d0d0);
    if (strcmp(workflow, "off") != 0) {
        _fill(DISCOVER_X, y + 4, DISCOVER_W, 24, 0x404040);
        _text(DISCOVER_X + 8, y + 8, "Discover", 0xd0d0d0);
    }
}

static int _height(void) {
    int h = PAD;
    uint16_t cols, rows;
    bool serpentine;
    size_t count;
    const uint8_t(*rgbw)[4];
    for (size_t i = 0; neopixel_emu_strip(i, &cols, &rows, &serpentine, &count, &rgbw); i++) {
        h += rows * _cell(cols) + PAD;
    }
    _displays_top = h;
    for (int i = 0; i < vdisplay_count(); i++) {
        h += ROW + vdisplay_at(i)->height * _display_scale(vdisplay_at(i)) + PAD;
    }
    _gamepad_top = h;
    if (gamepad_shown()) {
        h += GAMEPAD_H + PAD;
    }
    _keyboard_top = h;
    if (midi_keyboard_present()) {
        h += KEYBOARD_H + PAD;
    }
    _parts_top = h;
    return h + (parts_count() + (_ble_row() ? 1 : 0)) * ROW + PAD;
}

static void _draw_neopixels(void) {
    int y0 = PAD;
    uint16_t cols, rows;
    bool serpentine;
    size_t count;
    const uint8_t(*rgbw)[4];
    for (size_t i = 0; neopixel_emu_strip(i, &cols, &rows, &serpentine, &count, &rgbw); i++) {
        int c = _cell(cols);
        int gap = c >= 8 ? c / 6 : 0;
        for (size_t p = 0; p < count; p++) {
            int row = (int)(p / cols);
            int col = (int)(p % cols);
            if (serpentine && (row & 1)) {
                col = cols - 1 - col;
            }
            int x = PAD + col * c + gap / 2, y = y0 + row * c + gap / 2;
            _frame(x, y, c - gap, c - gap, 0x303030);
            uint32_t rgb = ((uint32_t)_shade(rgbw[p][0] + rgbw[p][3]) << 16)
                | ((uint32_t)_shade(rgbw[p][1] + rgbw[p][3]) << 8) | _shade(rgbw[p][2] + rgbw[p][3]);
            _fill(x + 1, y + 1, c - gap - 2, c - gap - 2, rgb);
        }
        y0 += rows * c + PAD;
    }
}

static void _draw_part(const part_t *p, int y) {
    char value[48] = "";
    bool output = false, level = false;
    desktop_virtual_pin(p->pin, &output, &level);
    _text(PAD, y + 4, p->name, 0xd0d0d0);
    int x = _ctrl_x, cy = y + 4;
    switch (p->kind) {
        case PART_BUTTON:
            _fill(x, cy, 80, 24, p->on ? 0x909090 : 0x303030);
            _frame(x, cy, 80, 24, 0xa0a0a0);
            snprintf(value, sizeof(value), "%s  %s", p->on ? "pressed" : "released", level ? "high" : "low");
            break;
        case PART_SWITCH:
            _frame(x, cy, 60, 24, 0xa0a0a0);
            _fill(p->on ? x + 30 : x + 2, cy + 2, 28, 20, p->on ? 0x30c030 : 0x606060);
            snprintf(value, sizeof(value), "%s  %s", p->on ? "on" : "off", level ? "high" : "low");
            break;
        case PART_LED:
            _fill(x, cy, 24, 24, _dim(p->colour, p->on ? 65535 : 8000));
            snprintf(value, sizeof(value), "%s", output ? (p->on ? "on" : "off") : "input");
            break;
        case PART_TOUCH:
            _fill(x, cy, 80, 24, p->on ? 0xc0a040 : 0x303030);
            _frame(x, cy, 80, 24, 0xa0a0a0);
            snprintf(value, sizeof(value), "%s", p->on ? "touched" : "not touched");
            break;
        case PART_ANALOG: {
            unsigned mv = (unsigned)((uint32_t)p->value * 3300 / 65535);
            if (p->output) {
                _frame(x, cy, CTRL_W, 24, 0xa0a0a0);
                _fill(x + 1, cy + 1, (int)((uint32_t)(CTRL_W - 2) * p->value / 65535), 22, 0x3070d0);
            } else {
                _fill(x, cy + 10, CTRL_W, 4, 0x606060);
                _fill(x + (int)((uint32_t)(CTRL_W - 10) * p->value / 65535), cy, 10, 24, 0xd0d0d0);
            }
            snprintf(value, sizeof(value), "%5u %u.%03u V %s", (unsigned)p->value, mv / 1000, mv % 1000, p->output ? "out" : "in");
            break;
        }
        case PART_SPEAKER:
            _frame(x, cy, CTRL_W, 24, 0xa0a0a0);
            _fill(x + 1, cy + 1, (int)((uint32_t)(CTRL_W - 2) * (p->on ? p->peak : 0) / 32767), 22, 0x30c060);
            if (p->on) {
                snprintf(value, sizeof(value), "%lu Hz %u-bit %s", (unsigned long)p->sample_rate, (unsigned)p->bits,
                    p->channels == 1 ? "mono" : "stereo");
            } else {
                snprintf(value, sizeof(value), "stopped");
            }
            break;
        case PART_SHIFTREG: {
            // The gamepad's buttons it shifts out, those held lit.
            int n = 0;
            for (int k = 0; k < p->key_count && n < (int)sizeof(value) - 10; k++) {
                if (gamepad_pressed(p->keys[k])) {
                    n += snprintf(value + n, sizeof(value) - n, "%s ", gamepad_name(p->keys[k]));
                }
            }
            if (n == 0) {
                snprintf(value, sizeof(value), "%u buttons, none held", (unsigned)p->key_count);
            }
            break;
        }
        case PART_SENSOR:
        case PART_DS18B20: {
            const i2c_virtual_channel_t *ch = _channel(p);
            double v = _sensor_value(p);
            _fill(x, cy + 10, CTRL_W, 4, 0x606060);
            _fill(x + (int)((CTRL_W - 10) * (v - ch->min) / (ch->max - ch->min)), cy, 10, 24, 0xd0d0d0);
            snprintf(value, sizeof(value), "%.*f %s", ch->decimals, v, ch->unit);
            break;
        }
        case PART_IR:
            // A click sends the code; it shows as sent until the next.
            _fill(x, cy, 80, 24, 0x303030);
            _frame(x, cy, 80, 24, 0xa0a0a0);
            _text(x + 16, cy, "send", 0xffffff);
            snprintf(value, sizeof(value), "%s%u,%u,%u,%u", p->ir_sent ? "sent " : "", p->ir_code[0], p->ir_code[1],
                p->ir_code[2], p->ir_code[3]);
            break;
        case PART_ENCODER:
            _fill(x, cy, 40, 24, 0x303030);
            _frame(x, cy, 40, 24, 0xa0a0a0);
            _text(x + 14, cy, "-", 0xffffff);
            _fill(x + 50, cy, 40, 24, 0x303030);
            _frame(x + 50, cy, 40, 24, 0xa0a0a0);
            _text(x + 64, cy, "+", 0xffffff);
            snprintf(value, sizeof(value), "%ld detents", (long)(p->steps / 4));
            break;
        case PART_CC:
            _fill(x, cy + 10, CTRL_W, 4, 0x606060);
            _fill(x + (int)((uint32_t)(CTRL_W - 10) * p->value / 127), cy, 10, 24, 0xd0d0d0);
            snprintf(value, sizeof(value), "cc %u = %u  ch %u", (unsigned)p->cc, (unsigned)p->value, (unsigned)p->midi_channel);
            break;
        case PART_MIC:
            if (p->source == MIC_HOST) {
                snprintf(value, sizeof(value), "the computer's microphone");
            } else {
                _fill(x, cy + 10, CTRL_W, 4, 0x606060);
                _fill(x + (int)((uint32_t)(CTRL_W - 10) * p->value / 65535), cy, 10, 24, 0xd0d0d0);
                unsigned pct = (unsigned)((uint32_t)p->value * 100 / 65535);
                if (p->source == MIC_NOISE) {
                    snprintf(value, sizeof(value), "noise %u%%", pct);
                } else {
                    snprintf(value, sizeof(value), "tone %lu Hz %u%%", (unsigned long)p->tone_hz, pct);
                }
            }
            break;
        case PART_PWM: {
            uint32_t pulse_us = parts_pulse_us(p->duty, p->frequency);
            int angle = parts_servo_angle(pulse_us);
            if (p->servo) {
                _fill(x, cy + 10, CTRL_W, 4, 0x606060);
                if (p->pwm_active) {
                    _fill(x + angle * (CTRL_W - 6) / 180, cy, 6, 24, 0xd0d0d0);
                }
            } else {
                _fill(x, cy, 24, 24, _dim(p->colour, p->pwm_active ? p->duty : 0));
            }
            if (!p->pwm_active) {
                snprintf(value, sizeof(value), "off");
            } else if (p->servo) {
                snprintf(value, sizeof(value), "%lu us %d deg %lu Hz", (unsigned long)pulse_us, angle,
                    (unsigned long)p->frequency);
            } else {
                unsigned tenths = (unsigned)(((uint32_t)p->duty * 1000 + 32767) / 65535);
                snprintf(value, sizeof(value), "%u.%u%% %lu Hz %lu us", tenths / 10, tenths % 10,
                    (unsigned long)p->frequency, (unsigned long)pulse_us);
            }
            break;
        }
    }
    _text(VALUE_X, y + 4, value, 0xffffff);
}

// A handheld's face, PicoPad's: the D-pad left, SELECT and START between, Y X over B A right.
// L, R and MENU are keys only. False for a button not drawn, or one the board file has not.
static bool _gamepad_rect(int button, SDL_Rect *r, bool *round) {
    int cy = _gamepad_top + 88, dx = PAD + 110, fx = WIDTH - PAD - 100;
    *round = false;
    if (!gamepad_used(button)) {
        return false;
    }
    switch (button) {
        case DESKTOP_BUTTON_UP:
            *r = (SDL_Rect) { dx - DPAD / 2, cy - DPAD * 3 / 2, DPAD, DPAD };
            return true;
        case DESKTOP_BUTTON_DOWN:
            *r = (SDL_Rect) { dx - DPAD / 2, cy + DPAD / 2, DPAD, DPAD };
            return true;
        case DESKTOP_BUTTON_LEFT:
            *r = (SDL_Rect) { dx - DPAD * 3 / 2, cy - DPAD / 2, DPAD, DPAD };
            return true;
        case DESKTOP_BUTTON_RIGHT:
            *r = (SDL_Rect) { dx + DPAD / 2, cy - DPAD / 2, DPAD, DPAD };
            return true;
        case DESKTOP_BUTTON_SELECT:
            *r = (SDL_Rect) { WIDTH / 2 - 108, cy + 14, 96, 30 };
            return true;
        case DESKTOP_BUTTON_START:
            *r = (SDL_Rect) { WIDTH / 2 + 12, cy + 14, 96, 30 };
            return true;
        case DESKTOP_BUTTON_Y:
        case DESKTOP_BUTTON_X:
        case DESKTOP_BUTTON_B:
        case DESKTOP_BUTTON_A: {
            int x = button == DESKTOP_BUTTON_Y || button == DESKTOP_BUTTON_B ? fx - 80 : fx;
            int y = button == DESKTOP_BUTTON_Y || button == DESKTOP_BUTTON_X ? cy - 38 : cy + 38;
            *r = (SDL_Rect) { x - FACE_R, y - FACE_R, 2 * FACE_R, 2 * FACE_R };
            *round = true;
            return true;
        }
        default:
            return false;
    }
}

static int _gamepad_at(int x, int y) {
    SDL_Point point = { x, y };
    SDL_Rect r;
    bool round;
    for (int b = 0; gamepad_shown() && b < DESKTOP_BUTTON_COUNT; b++) {
        if (_gamepad_rect(b, &r, &round) && SDL_PointInRect(&point, &r)) {
            return b;
        }
    }
    return -1;
}

static void _draw_gamepad(void) {
    static const char *const arrows[] = { "^", "v", "<", ">" };
    int cy = _gamepad_top + 88;
    _fill(PAD + 110 - DPAD / 2, cy - DPAD / 2, DPAD, DPAD, 0x303030);
    for (int b = 0; b < DESKTOP_BUTTON_COUNT; b++) {
        SDL_Rect r;
        bool round;
        if (!_gamepad_rect(b, &r, &round)) {
            continue;
        }
        uint32_t fill = gamepad_pressed(b) ? 0x909090 : 0x303030;
        int mx = r.x + r.w / 2;
        const char *key = gamepad_key_name(b);
        if (round) {
            _disc(mx, r.y + r.h / 2, FACE_R, 0xa0a0a0);
            _disc(mx, r.y + r.h / 2, FACE_R - 2, fill);
            _text_centred(mx, r.y + r.h / 2 - 12, gamepad_name(b), 0xffffff, SCALE, 1);
            _text_centred(mx, r.y + r.h + 3, key, 0x909090, 1, 12);
        } else if (b <= DESKTOP_BUTTON_RIGHT) {
            _fill(r.x, r.y, r.w, r.h, fill);
            _frame(r.x, r.y, r.w, r.h, 0xa0a0a0);
            _text_centred(mx, r.y + 4, arrows[b], 0xffffff, SCALE, 1);
            _text_centred(mx, r.y + r.h - 15, key, 0x909090, 1, 8);
        } else {
            _fill(r.x, r.y, r.w, r.h, fill);
            _frame(r.x, r.y, r.w, r.h, 0xa0a0a0);
            _text_centred(mx, r.y + 3, gamepad_name(b), 0xffffff, SCALE, 7);
            _text_centred(mx, r.y + r.h + 3, key, 0x909090, 1, 15);
        }
    }
}

// ---- the MIDI keyboard ----

static bool _black(int offset) {
    int k = offset % 12;
    return k == 1 || k == 3 || k == 6 || k == 8 || k == 10;
}

// A key's place, by its semitone above the keyboard's lowest note (0-24).
static SDL_Rect _key_rect(int offset) {
    int white_w = (WIDTH - 2 * PAD) / WHITE_KEYS, top = _keyboard_top + KEYS_TOP;
    int whites = 0;     // white keys left of it
    for (int k = 0; k < offset; k++) {
        whites += !_black(k);
    }
    if (_black(offset)) {
        int w = white_w * 6 / 10;
        return (SDL_Rect) { PAD + whites * white_w - w / 2, top, w, KEYS_H * 6 / 10 };
    }
    return (SDL_Rect) { PAD + whites * white_w, top, white_w, KEYS_H };
}

// The key under a point, black keys first as they lie on top, and how hard a click there plays
// it: the lower on the key, the louder. -1 for none.
static int _key_at(int x, int y, int *velocity) {
    SDL_Point point = { x, y };
    for (int pass = 0; midi_keyboard_present() && pass < 2; pass++) {
        for (int offset = 0; offset < 25; offset++) {
            SDL_Rect r = _key_rect(offset);
            if (_black(offset) == (pass == 0) && SDL_PointInRect(&point, &r)) {
                *velocity = 40 + 87 * (y - r.y) / r.h;
                return offset;
            }
        }
    }
    return -1;
}

static void _draw_keyboard(void) {
    int low = midi_keyboard_low();
    char title[64], from[8], to[8];
    midi_note_name(low, from, sizeof(from));
    midi_note_name(low + 24, to, sizeof(to));
    snprintf(title, sizeof(title), "%s  %s-%s  ch %d  PgUp/PgDn octave", midi_keyboard_name(), from, to,
        midi_keyboard_channel());
    _text(PAD, _keyboard_top + 2, title, 0xd0d0d0);
    for (int pass = 0; pass < 2; pass++) {
        for (int offset = 0; offset < 25; offset++) {
            bool black = _black(offset);
            if (black != (pass == 1)) {
                continue;
            }
            SDL_Rect r = _key_rect(offset);
            bool held = midi_keyboard_held(low + offset);
            _fill(r.x, r.y, r.w, r.h, black ? (held ? 0x606060 : 0x202020) : (held ? 0x909090 : 0xe8e8e8));
            _frame(r.x, r.y, r.w, r.h, 0x404040);
            int key = midi_keyboard_scancode(offset);
            if (key != 0) {
                const char *name = SDL_GetKeyName(SDL_GetKeyFromScancode((SDL_Scancode)key));
                _text_centred(r.x + r.w / 2, r.y + r.h - 16, name, black ? 0xa0a0a0 : 0x606060, 1, 3);
            }
        }
    }
}

static void _draw(void) {
    int h = _height(), w, oh;
    SDL_GetWindowSize(_window, &w, &oh);
    if (w != WIDTH || oh != h) {
        SDL_SetWindowSize(_window, WIDTH, h);
    }
    size_t longest = 0;
    for (int i = 0; i < parts_count(); i++) {
        size_t n = strlen(parts_at(i)->name);
        longest = n > longest ? n : longest;
    }
    int x = PAD + (int)longest * 6 * SCALE + 12;
    _ctrl_x = x < CTRL_X ? CTRL_X : x > CTRL_X_MAX ? CTRL_X_MAX : x;
    _colour(0x181818);
    SDL_RenderClear(_renderer);
    _draw_neopixels();
    _draw_displays();
    if (gamepad_shown()) {
        _draw_gamepad();
    }
    if (midi_keyboard_present()) {
        _draw_keyboard();
    }
    for (int i = 0; i < parts_count(); i++) {
        _draw_part(parts_at(i), _parts_top + i * ROW);
    }
    if (_ble_row()) {
        _draw_ble(_parts_top + parts_count() * ROW);
    }
    SDL_RenderPresent(_renderer);
    _last_frame_ms = desktop_host_ms();
    _dirty = false;
}

static bool _open(void) {
    if (!desktop_sdl_init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
        _failed = true;
        return false;
    }
    _window = SDL_CreateWindow("CircuitPython board", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED,
        WIDTH, _height(), 0);
    _renderer = _window != NULL ? SDL_CreateRenderer(_window, -1, SDL_RENDERER_SOFTWARE) : NULL;
    if (_renderer == NULL) {
        if (_window != NULL) {
            SDL_DestroyWindow(_window);
            _window = NULL;
        }
        _failed = true;
        return false;
    }
    // The background task, which draws and pumps the window's events, runs with the tick.
    supervisor_enable_tick();
    desktop_sdl_start_script();
    _dirty = true;
    return true;
}

void panel_task(void) {
    parts_poll();
    if (_failed || _hidden || (parts_count() == 0 && neopixel_emu_strips() == 0 && !gamepad_shown()
                               && vdisplay_count() == 0 && !midi_keyboard_present())) {
        return;
    }
    if (_window == NULL && !_open()) {
        return;
    }
    if (_dirty && desktop_host_ms() - _last_frame_ms >= FRAME_MS) {
        _draw();
    }
}

// ---- input ----

static part_t *_part_at(int y) {
    return y >= _parts_top ? parts_at((y - _parts_top) / ROW) : NULL;
}

// A sensor's value from the mouse, at the precision the panel shows, so the reading matches it.
static void _set_sensor_shown(part_t *p, double value) {
    const i2c_virtual_channel_t *ch = _channel(p);
    double scale = pow(10, ch->decimals);
    value = round(value * scale) / scale;
    parts_set_sensor(p, value < ch->min ? ch->min : value > ch->max ? ch->max : value);
}

static void _slide(part_t *p, int x) {
    int v = (x - _ctrl_x - 5) * 65535 / (CTRL_W - 10);
    v = v < 0 ? 0 : v > 65535 ? 65535 : v;
    if (_is_sensor(p)) {
        const i2c_virtual_channel_t *ch = _channel(p);
        _set_sensor_shown(p, ch->min + (ch->max - ch->min) * v / 65535);
    } else if (p->kind == PART_CC) {
        parts_set(p, (uint32_t)((v * 127 + 32767) / 65535));
    } else {
        parts_set(p, (uint32_t)v);
    }
}

static bool _ours(uint32_t window_id) {
    return _window != NULL && window_id == SDL_GetWindowID(_window);
}

static void _command(char *line) {
    char err[96];
    if (!panel_apply(line, err, sizeof(err))) {
        fprintf(stderr, "circuitpython: panel: %s\r\n", err);
    }
    free(line);
}

// A display's touch, when something reads it, and the object's end.
static void _touch_json(api_buf_t *b, const char *display) {
    bool down;
    int x, y;
    if (touch_state(display, &down, &x, &y)) {
        api_buf_printf(b, ", \"touch\": {\"down\": %s, \"x\": %d, \"y\": %d}", down ? "true" : "false", x, y);
    }
    api_buf_add(b, "}", 1);
}

static const char *_kind_name(part_kind_t kind) {
    static const char *const names[] = {
        [PART_BUTTON] = "button", [PART_SWITCH] = "switch", [PART_LED] = "led", [PART_ANALOG] = "analog",
        [PART_PWM] = "pwm", [PART_TOUCH] = "touch", [PART_SPEAKER] = "speaker", [PART_MIC] = "mic",
        [PART_ENCODER] = "encoder", [PART_SENSOR] = "sensor", [PART_SHIFTREG] = "shiftreg", [PART_IR] = "ir",
        [PART_CC] = "cc", [PART_DS18B20] = "ds18b20",
    };
    return names[kind];
}

static void _json_name(api_buf_t *b, const char *key, const char *s) {
    api_buf_printf(b, ", \"%s\": ", key);
    api_buf_json_string(b, s, strlen(s));
}

static void _part_json(api_buf_t *b, const part_t *p) {
    bool output = false, level = false;
    api_buf_add(b, "{\"name\": ", 9);
    api_buf_json_string(b, p->name, strlen(p->name));
    _json_name(b, "kind", _kind_name(p->kind));
    if (parts_on_pin(p)) {
        char pin_name[24];
        parts_pin_name(p->pin, pin_name, sizeof(pin_name));
        api_buf_printf(b, ", \"pin\": \"GPIO%u\"", (unsigned)p->pin);
        _json_name(b, "pin_name", pin_name);
        desktop_virtual_pin(p->pin, &output, &level);
    }
    switch (p->kind) {
        case PART_BUTTON:
        case PART_SWITCH:
        case PART_TOUCH:
            // As lab names them: Button.pressed, Switch.on, Touch.touched.
            api_buf_printf(b, ", \"%s\": %s, \"level\": %s",
                p->kind == PART_BUTTON ? "pressed" : p->kind == PART_TOUCH ? "touched" : "on", p->on ? "true" : "false",
                level ? "true" : "false");
            break;
        case PART_LED:
            api_buf_printf(b, ", \"value\": %s, \"output\": %s, \"color\": \"%06lx\"", output && p->on ? "true" : "false",
                output ? "true" : "false", (unsigned long)p->colour);
            break;
        case PART_ANALOG:
            api_buf_printf(b, ", \"value\": %u, \"output\": %s", (unsigned)p->value, p->output ? "true" : "false");
            break;
        case PART_PWM: {
            uint32_t pulse_us = parts_pulse_us(p->duty, p->frequency);
            api_buf_printf(b, ", \"active\": %s, \"duty\": %u, \"frequency\": %lu, \"pulse_us\": %lu, \"color\": \"%06lx\"",
                p->pwm_active ? "true" : "false", (unsigned)p->duty, (unsigned long)p->frequency,
                (unsigned long)pulse_us, (unsigned long)p->colour);
            if (p->servo) {
                api_buf_printf(b, ", \"angle\": %d", parts_servo_angle(pulse_us));
            }
            break;
        }
        case PART_SPEAKER:
            api_buf_printf(b, ", \"playing\": %s, \"rate\": %lu, \"bits\": %u, \"channels\": %u, \"peak\": %u",
                p->on ? "true" : "false", (unsigned long)p->sample_rate, (unsigned)p->bits, (unsigned)p->channels,
                (unsigned)p->peak);
            break;
        case PART_MIC:
            _json_name(b, "source", p->source == MIC_HOST ? "mic" : p->source == MIC_NOISE ? "noise" : "tone");
            api_buf_printf(b, ", \"level\": %u, \"tone_hz\": %lu", (unsigned)p->value, (unsigned long)p->tone_hz);
            break;
        case PART_ENCODER:
            api_buf_printf(b, ", \"position\": %ld", (long)(p->steps / 4));
            break;
        case PART_SENSOR:
        case PART_DS18B20: {
            const i2c_virtual_channel_t *ch = _channel(p);
            api_buf_printf(b, ", \"value\": %.*f", ch->decimals + 2, _sensor_value(p));
            _json_name(b, "unit", ch->unit);
            api_buf_printf(b, ", \"min\": %g, \"max\": %g", ch->min, ch->max);
            if (p->kind == PART_DS18B20) {
                api_buf_printf(b, ", \"rom\": \"%02x%02x%02x%02x%02x%02x%02x%02x\"", p->rom[0], p->rom[1], p->rom[2],
                    p->rom[3], p->rom[4], p->rom[5], p->rom[6], p->rom[7]);
            }
            break;
        }
        case PART_SHIFTREG:
            api_buf_printf(b, ", \"latched\": %u", (unsigned)p->latched);
            break;
        case PART_IR:
            api_buf_printf(b, ", \"code\": \"%u,%u,%u,%u\", \"sent\": %s", p->ir_code[0], p->ir_code[1], p->ir_code[2],
                p->ir_code[3], p->ir_sent ? "true" : "false");
            break;
        case PART_CC:
            api_buf_printf(b, ", \"number\": %u, \"channel\": %u, \"value\": %u", (unsigned)p->cc, (unsigned)p->midi_channel,
                (unsigned)p->value);
            break;
    }
    api_buf_add(b, "}", 1);
}

void panel_state_json(api_buf_t *b) {
    // The window: shown, closed by the user, or none (not opened yet, or no video here).
    api_buf_printf(b, "{\"panel\": \"%s\", ", _hidden ? "hidden" : _window != NULL ? "shown" : "none");
    ble_host_state_t ble;
    const char *ble_status = _ble_status(&ble);
    api_buf_printf(b, "\"ble\": {\"state\": \"%s\", \"workflow\": \"%s\", \"encrypted\": %s, \"bonds\": %u, \"name\": ",
        ble_status, ble_host_workflow_state(), _ble_encrypted(&ble) ? "true" : "false", ble.bonds);
    api_buf_json_string(b, ble.name, strlen(ble.name));
    if (ble.connected && _ble_central(&ble)) {
        // The peer the program connected to, as the row shows it: "connected to HRM".
        api_buf_add(b, ", \"central_to\": ", 16);
        api_buf_json_string(b, ble.central_name, strlen(ble.central_name));
    }
    api_buf_add(b, "}, ", 3);
    api_buf_add(b, "\"parts\": [", 10);
    for (int i = 0; i < parts_count(); i++) {
        api_buf_add(b, i ? ", " : "", i ? 2 : 0);
        _part_json(b, parts_at(i));
    }
    api_buf_add(b, "], \"neopixels\": [", 17);
    for (size_t i = 0; i < neopixel_emu_strips(); i++) {
        uint16_t cols, rows;
        bool serpentine;
        size_t count;
        const uint8_t(*rgbw)[4];
        if (!neopixel_emu_strip(i, &cols, &rows, &serpentine, &count, &rgbw) || count == 0) {
            continue;
        }
        api_buf_printf(b, "%s{\"index\": %u, \"cols\": %u, \"rows\": %u, \"pixels\": [", i ? ", " : "",
            (unsigned)i, (unsigned)cols, (unsigned)rows);
        for (size_t k = 0; k < count; k++) {
            if (rgbw[k][3]) {
                api_buf_printf(b, "%s\"%02x%02x%02x%02x\"", k ? ", " : "", rgbw[k][0], rgbw[k][1], rgbw[k][2], rgbw[k][3]);
            } else {
                api_buf_printf(b, "%s\"%02x%02x%02x\"", k ? ", " : "", rgbw[k][0], rgbw[k][1], rgbw[k][2]);
            }
        }
        api_buf_add(b, "]}", 2);
    }
    api_buf_add(b, "], \"displays\": [", 16);
    uint16_t w, h;
    const uint16_t *pixels;
    bool first = true;
    if (desktop_sdl_frame(&w, &h, &pixels)) {
        api_buf_printf(b, "{\"name\": \"DISPLAY\", \"width\": %u, \"height\": %u", (unsigned)w, (unsigned)h);
        _touch_json(b, TOUCH_MAIN_DISPLAY);
        first = false;
    }
    for (int i = 0; i < vdisplay_count(); i++) {
        const vdisplay_t *d = vdisplay_at(i);
        api_buf_printf(b, "%s{\"name\": ", first ? "" : ", ");
        api_buf_json_string(b, d->name, strlen(d->name));
        api_buf_printf(b, ", \"width\": %u, \"height\": %u, \"on\": %s", (unsigned)d->width, (unsigned)d->height,
            d->on ? "true" : "false");
        if (d->epaper) {
            api_buf_printf(b, ", \"epaper\": true, \"busy\": %s, \"refreshes\": %lu", d->busy ? "true" : "false",
                (unsigned long)d->refreshes);
        }
        _touch_json(b, d->name);
        first = false;
    }
    api_buf_add(b, "], \"gamepad\": {\"pressed\": [", 27);
    first = true;
    for (int i = 0; i < DESKTOP_BUTTON_COUNT; i++) {
        if (gamepad_pressed(i)) {
            api_buf_printf(b, "%s\"%s\"", first ? "" : ", ", gamepad_name(i));
            first = false;
        }
    }
    api_buf_add(b, "]}, \"midi\": ", 12);
    if (!midi_keyboard_present()) {
        api_buf_add(b, "null}", 5);
        return;
    }
    char from[8], to[8];
    midi_note_name(midi_keyboard_low(), from, sizeof(from));
    midi_note_name(midi_keyboard_low() + 24, to, sizeof(to));
    api_buf_add(b, "{\"keyboard\": ", 13);
    api_buf_json_string(b, midi_keyboard_name(), strlen(midi_keyboard_name()));
    api_buf_printf(b, ", \"low\": \"%s\", \"high\": \"%s\", \"channel\": %d, \"held\": [", from, to,
        midi_keyboard_channel());
    first = true;
    for (int note = 0; note < 128; note++) {
        if (midi_keyboard_held(note)) {
            char name[8];
            midi_note_name(note, name, sizeof(name));
            api_buf_printf(b, "%s\"%s\"", first ? "" : ", ", name);
            first = false;
        }
    }
    api_buf_add(b, "]}}", 3);
}

bool panel_event(const SDL_Event *e) {
    switch (e->type) {
        case SDL_USEREVENT:
            if (e->user.code != COMMAND) {
                return false;
            }
            _command(e->user.data1);
            return true;
        case SDL_MOUSEBUTTONDOWN: {
            if (!_ours(e->button.windowID)) {
                return false;
            }
            int dx, dy;
            vdisplay_t *d = e->button.button == SDL_BUTTON_LEFT ? _display_at(e->button.x, e->button.y, false, &dx, &dy) : NULL;
            if (d != NULL && touch_set(d->name, true, dx, dy)) {
                snprintf(_touching, sizeof(_touching), "%s", d->name);
                return true;
            }
            int velocity;
            int key = _key_at(e->button.x, e->button.y, &velocity);
            if (key >= 0) {
                _playing = true;
                _held_note = midi_keyboard_low() + key;
                midi_keyboard_note(_held_note, true, velocity);
                return true;
            }
            int button = _gamepad_at(e->button.x, e->button.y);
            if (button >= 0) {
                _held_button = button;
                gamepad_press(button, true);
                return true;
            }
            // The BLE row's Discover: the lab resets into discovery mode, as with the boot button.
            int ble_y = _parts_top + parts_count() * ROW;
            if (_ble_row() && _workflow_on() && e->button.y >= ble_y + 4 && e->button.y < ble_y + 28
                && e->button.x >= DISCOVER_X && e->button.x < DISCOVER_X + DISCOVER_W) {
                ble_host_request_discovery();
                return true;
            }
            part_t *p = _part_at(e->button.y);
            if (p == NULL || e->button.x < _ctrl_x || e->button.x > _ctrl_x + CTRL_W) {
                return true;
            }
            if (p->kind == PART_BUTTON || p->kind == PART_TOUCH) {
                _held = p;
                parts_press(p, true);
            } else if (p->kind == PART_SWITCH) {
                parts_press(p, true);
            } else if (p->kind == PART_IR) {
                parts_ir_send(p, NULL);
            } else if (p->kind == PART_ENCODER) {
                // The - and + keys: a detent counter-clockwise or clockwise.
                parts_turn(p, e->button.x < _ctrl_x + 45 ? -1 : 1);
            } else if ((p->kind == PART_ANALOG && !p->output) || (p->kind == PART_MIC && p->source != MIC_HOST)
                       || _is_sensor(p) || p->kind == PART_CC) {
                _drag = p;
                _slide(p, e->button.x);
            }
            return true;
        }
        case SDL_MOUSEMOTION:
            if (!_ours(e->motion.windowID)) {
                return false;
            }
            if (_drag != NULL) {
                _slide(_drag, e->motion.x);
            }
            if (_touching[0] != '\0') {
                int dx, dy;
                if (_display_at(e->motion.x, e->motion.y, true, &dx, &dy) != NULL) {
                    touch_set(_touching, true, dx, dy);
                }
            }
            if (_playing) {
                // Dragged across the keys: each one under the mouse plays in turn.
                int velocity;
                int key = _key_at(e->motion.x, e->motion.y, &velocity);
                int note = key >= 0 ? midi_keyboard_low() + key : -1;
                if (note != _held_note) {
                    midi_keyboard_note(_held_note, false, 0);
                    midi_keyboard_note(note, true, velocity);
                    _held_note = note;
                }
            }
            return true;
        case SDL_MOUSEBUTTONUP:
            if (!_ours(e->button.windowID)) {
                return false;
            }
            if (_held != NULL) {
                parts_press(_held, false);
            }
            if (_held_button >= 0) {
                gamepad_press(_held_button, false);
            }
            if (_touching[0] != '\0') {
                touch_set(_touching, false, 0, 0);
                _touching[0] = '\0';
            }
            midi_keyboard_note(_held_note, false, 0);
            _playing = false;
            _held_note = -1;
            _held = NULL;
            _held_button = -1;
            _drag = NULL;
            return true;
        case SDL_MOUSEWHEEL: {
            if (!_ours(e->wheel.windowID)) {
                return false;
            }
            int x, y;
            SDL_GetMouseState(&x, &y);
            part_t *p = _part_at(y);
            if (p != NULL && p->kind == PART_ENCODER) {
                parts_turn(p, e->wheel.y);
            } else if (p != NULL && p->kind == PART_CC) {
                // 8 a notch, Shift 1.
                int v = p->value + e->wheel.y * ((SDL_GetModState() & KMOD_SHIFT) ? 1 : 8);
                parts_set(p, (uint32_t)(v < 0 ? 0 : v > 127 ? 127 : v));
            } else if (p != NULL && _is_sensor(p)) {
                // A hundredth of the range, Shift a thousandth.
                const i2c_virtual_channel_t *ch = _channel(p);
                double step = (ch->max - ch->min) / ((SDL_GetModState() & KMOD_SHIFT) ? 1000 : 100);
                _set_sensor_shown(p, _sensor_value(p) + e->wheel.y * step);
            } else if (p != NULL && ((p->kind == PART_ANALOG && !p->output) || (p->kind == PART_MIC && p->source != MIC_HOST))) {
                int step = (SDL_GetModState() & KMOD_SHIFT) ? 1 : 1024;
                int v = p->value + e->wheel.y * step;
                parts_set(p, (uint32_t)(v < 0 ? 0 : v > 65535 ? 65535 : v));
            }
            return true;
        }
        case SDL_WINDOWEVENT:
            if (!_ours(e->window.windowID)) {
                return false;
            }
            if (e->window.event == SDL_WINDOWEVENT_ENTER) {
                // The display hides the cursor (SDL has one for all windows); the panel needs it.
                SDL_ShowCursor(SDL_ENABLE);
            } else if (e->window.event == SDL_WINDOWEVENT_CLOSE) {
                panel_close();
            } else if (e->window.event == SDL_WINDOWEVENT_EXPOSED) {
                _dirty = true;
            }
            return true;
        default:
            return false;
    }
}

bool panel_command(const char *line) {
    if (!panel_accepts(line)) {
        return false;
    }
    SDL_Event event = { 0 };
    event.type = SDL_USEREVENT;
    event.user.code = COMMAND;
    event.user.data1 = strdup(line);
    SDL_PushEvent(&event);
    desktop_wake_vm();
    return true;
}
