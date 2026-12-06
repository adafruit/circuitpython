// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2019 Scott Shawcroft for Adafruit Industries
//
// SPDX-License-Identifier: MIT

#pragma once

#include "shared-module/displayio/lifetime.h"

#include "lvgl.h"

#include "shared-bindings/digitalio/DigitalInOut.h"
#include "shared-bindings/displayio/Group.h"
#include "shared-module/displayio/bus_core.h"
#include "shared-module/displayio/display_core.h"
#if CIRCUITPY_PWMIO
#include "shared-bindings/pwmio/PWMOut.h"
#endif

// LVGL-backed BusDisplay. The display owns an lv_display_t and keeps the display bus
// as an mp_obj_t so the GC can see it.
typedef struct {
    mp_obj_base_t base;
    displayio_display_link_t link;
    displayio_display_core_t core;
    // Bus the display is attached to (fourwire, etc.).
    displayio_display_bus_t bus;
    // LVGL display state lives in core.
    lv_color_format_t lv_color_format;
    void *lv_buf1;
    void *lv_buf2;
    size_t lv_buf_size;
    void *lv_rotation_buf;
    size_t lv_rotation_buf_size;
    // Display commands retained for flush
    uint16_t color_depth;
    bool grayscale;
    bool pixels_in_byte_share_row;
    uint8_t bytes_per_cell;
    bool reverse_pixels_in_byte;
    bool reverse_bytes_in_word;
    uint8_t write_ram_command;
    busdisplay_backlight_t backlight;
    uint64_t last_refresh_call;
    mp_float_t current_brightness;
    uint16_t brightness_command;
    uint16_t native_frames_per_second;
    uint16_t native_ms_per_frame;
    bool auto_refresh;
    bool first_manual_refresh;
    bool backlight_on_high;
    bool deinited;
} busdisplay_busdisplay_obj_t;

typedef struct {
    displayio_display_core_gc_heap_pointers_t core;
    mp_obj_t bus;
    mp_obj_t backlight;
} busdisplay_busdisplay_gc_heap_pointers_t;

void busdisplay_busdisplay_background(busdisplay_busdisplay_obj_t *self);
void release_busdisplay(busdisplay_busdisplay_obj_t *self);
void reset_busdisplay(busdisplay_busdisplay_obj_t *self);
busdisplay_busdisplay_gc_heap_pointers_t *busdisplay_busdisplay_on_vm_start(busdisplay_busdisplay_obj_t *self);
bool busdisplay_busdisplay_on_vm_stop(busdisplay_busdisplay_obj_t *self);
