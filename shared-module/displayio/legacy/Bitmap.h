// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2018 Scott Shawcroft for Adafruit Industries
//
// SPDX-License-Identifier: MIT

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "py/obj.h"
#include "shared-module/displayio/area.h"

// Opaque record of a bitmap's state when a user last drew it.
typedef uint16_t displayio_bitmap_state_t;

typedef struct {
    mp_obj_base_t base;
    uint16_t width;
    uint16_t height;
    uint32_t *data;
    uint16_t stride; // uint32_t's
    uint8_t bits_per_value;
    uint8_t x_shift;
    size_t x_mask;
    displayio_area_t dirty_area; // Union of the changes made since dirty_since.
    uint16_t change_count; // Incremented when a new dirty_area starts.
    uint16_t dirty_since; // change_count when dirty_area was last emptied.
    uint16_t bitmask;
    bool read_only;
    bool data_alloc; // did bitmap allocate data or someone else
    bool refreshed; // A user finished a refresh, so the next change starts a new dirty_area.
} displayio_bitmap_t;

// Returns true if the bitmap changed since last_state was returned by
// displayio_bitmap_finish_refresh, and sets *area to the bitmap area to redraw: the
// changed area, or the whole bitmap if the changes since last_state are no longer
// tracked. Returns false and leaves *area untouched otherwise, and always for a
// read-only bitmap. Does not modify the bitmap.
bool displayio_bitmap_needs_refresh(displayio_bitmap_t *self, displayio_bitmap_state_t last_state, displayio_area_t *area);

// Returns the bitmap's current state, to be stored by the caller and passed to the
// next displayio_bitmap_needs_refresh call.
displayio_bitmap_state_t displayio_bitmap_finish_refresh(displayio_bitmap_t *self);
void displayio_bitmap_write_pixel(displayio_bitmap_t *self, int16_t x, int16_t y, uint32_t value);
void displayio_bitmap_set_dirty(displayio_bitmap_t *self, int16_t x1, int16_t y1, int16_t x2, int16_t y2);
// Compatibility for callers that still pass an area.
void displayio_bitmap_set_dirty_area(displayio_bitmap_t *self, const displayio_area_t *area);
