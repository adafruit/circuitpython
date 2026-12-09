// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2019 Scott Shawcroft for Adafruit Industries
//
// SPDX-License-Identifier: MIT

#pragma once

#include "shared-bindings/displayio/__init__.h"
#include "shared-bindings/displayio/Group.h"

#if !CIRCUITPY_DISPLAYIO_LVGL
#include "shared-module/displayio/area.h"
#endif

#define NO_COMMAND 0x100

// The display driver embeds this in its VM reference block.
typedef struct {
    displayio_group_t *root_group;
} displayio_display_core_gc_heap_pointers_t;

typedef struct {
    displayio_group_t *current_group;
    displayio_display_core_gc_heap_pointers_t *vm;
    uint64_t last_refresh;
    uint16_t width;
    uint16_t height;
    uint16_t rotation;
    _displayio_colorspace_t colorspace;
    bool deinited;

    #if CIRCUITPY_DISPLAYIO_LVGL
    // LVGL display mirrored by set_root_group(). Kept in sync by the display implementation.
    lv_display_t *lv_display;
    #else
    // Scanline-compositor refresh state. LVGL invalidates its own objects.
    displayio_buffer_transform_t transform;
    displayio_area_t area;
    bool full_refresh; // New group means we need to refresh the whole display.
    bool refresh_in_progress;
    #endif
} displayio_display_core_t;

void displayio_display_core_construct(displayio_display_core_t *self,
    uint16_t width, uint16_t height, uint16_t rotation,
    uint16_t color_depth, bool grayscale, bool pixels_in_byte_share_row, uint8_t bytes_per_cell, bool reverse_pixels_in_byte, bool reverse_bytes_in_word);

// The caller owns and roots the block until on_vm_stop or release.
void displayio_display_core_on_vm_start(displayio_display_core_t *self, displayio_display_core_gc_heap_pointers_t *vm);
void displayio_display_core_on_vm_stop(displayio_display_core_t *self);

bool displayio_display_core_set_root_group(displayio_display_core_t *self, displayio_group_t *root_group);

uint16_t displayio_display_core_get_width(displayio_display_core_t *self);
uint16_t displayio_display_core_get_height(displayio_display_core_t *self);

void displayio_display_core_set_dither(displayio_display_core_t *self, bool dither);
bool displayio_display_core_get_dither(displayio_display_core_t *self);

void displayio_display_core_set_rotation(displayio_display_core_t *self, int rotation);

void displayio_display_core_deinit(displayio_display_core_t *self);

#if !CIRCUITPY_DISPLAYIO_LVGL
void displayio_display_core_set_rotation_and_update(displayio_display_core_t *self, int rotation,
    mp_obj_base_t *display);

bool displayio_display_core_start_refresh(displayio_display_core_t *self);
void displayio_display_core_finish_refresh(displayio_display_core_t *self);

bool displayio_display_core_fill_area(displayio_display_core_t *self, displayio_area_t *area, uint32_t *mask, uint32_t *buffer);

bool displayio_display_core_clip_area(displayio_display_core_t *self, const displayio_area_t *area, displayio_area_t *clipped);
#endif
