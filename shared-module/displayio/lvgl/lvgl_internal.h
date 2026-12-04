// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Scott Shawcroft for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// Internal declarations shared by the files that implement the LVGL-based
// displayio compositing core (shared-module/displayio/lvgl/).

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "py/obj.h"
#include "py/nlr.h"
#include "shared-module/displayio/Group.h"
#include "shared-module/displayio/TileGrid.h"
#include "shared-module/displayio/Bitmap.h"
#include "shared-module/displayio/Palette.h"
#include "shared-module/displayio/OnDiskBitmap.h"
#include "shared-module/displayio/display_core.h"
#include "shared-module/displayio/lvgl/ImageRoot.h"
#include "shared-module/displayio/lvgl/Palette.h"

#if CIRCUITPY_DISPLAYIO_LVGL

// LVGL image scales are Q8 fixed point: 256 means 1x. Use a 64-bit intermediate
// so nested groups and large coordinates cannot overflow the multiplication.
static inline int32_t displayio_lvgl_scale_coordinate(int32_t value, uint32_t scale) {
    return (int32_t)(((int64_t)value * scale + (LV_SCALE_NONE / 2)) >> 8);
}

static inline uint32_t displayio_lvgl_compose_scale(uint32_t parent, uint32_t own) {
    return (uint32_t)(((uint64_t)parent * own + (LV_SCALE_NONE / 2)) >> 8);
}

// LVGL has no RGB332, so 8-bit color displays render RGB565 and pack it in place to L8 strides.
static inline void displayio_lvgl_pack_rgb332(uint8_t *buf, uint32_t width, uint32_t height) {
    size_t src_stride = lv_draw_buf_width_to_stride(width, LV_COLOR_FORMAT_RGB565);
    size_t dest_stride = lv_draw_buf_width_to_stride(width, LV_COLOR_FORMAT_L8);
    for (uint32_t y = 0; y < height; y++) {
        const uint8_t *src = buf + y * src_stride;
        uint8_t *dest = buf + y * dest_stride;
        for (uint32_t x = 0; x < width; x++) {
            uint16_t c = src[2 * x] | (src[2 * x + 1] << 8);
            dest[x] = ((c >> 8) & 0xe0) | ((c >> 6) & 0x1c) | ((c >> 3) & 0x03);
        }
    }
}

// Port hook: initialize LVGL itself and its tick source. Implemented by each port's
// common-hal and safe to call repeatedly.
void displayio_lvgl_port_init(void);

// Port-supplied recursion-safe lock around LVGL. The RTOS renders LVGL on its own
// thread (e.g. a Zephyr workqueue or the ESP32 LVGL task), so CircuitPython-side mirror
// mutations must be excluded from rendering. The lock must be recursive: the shared
// wrappers may nest, and the render thread uses the same lock.
void displayio_lvgl_port_lock(void);
void displayio_lvgl_port_unlock(void);

// Port hook: arrange for BusDisplay refreshes to run on the CircuitPython thread when the port
// renders LVGL on a task. Called once per BusDisplay, after its refresh timer exists. Ports that
// render BusDisplay on their own LVGL thread (Zephyr) do nothing.
void displayio_lvgl_port_install_busdisplay_refresh(lv_display_t *display);

// Port hook: a framebuffer reached a frame boundary. May be called from an interrupt handler, so
// ports that have a render task must defer it safely and render on the task. In task context, the
// ESP port renders synchronously.
void displayio_lvgl_port_frame_boundary(void);

// Shared lock wrappers. All display-side (CP thread) LVGL calls must happen inside these.
void displayio_lvgl_lock(void);
void displayio_lvgl_unlock(void);

// CircuitPython-thread mutations that may raise must register an unlock on exception.
// The caller owns the stack node until unlock_with_cleanup(). Do not use these from
// the render task, which has no active Python exception/cleanup stack.
void displayio_lvgl_lock_with_cleanup(nlr_jump_callback_node_t *cleanup);
void displayio_lvgl_unlock_with_cleanup(void);

// Set up LVGL for displayio. Called by the port's display constructor.
void displayio_lvgl_init(void);

// Register displayio's per-display state: the screen background and the refresh hooks, including
// the compose pass that brings every attached TileGrid's buffer up to date before each refresh
// draws anything. Called once per LVGL display after it is created.
void displayio_lvgl_register_display(lv_display_t *display);

// True when the displays the compositor drives still want automatic repaints
// (display.auto_refresh). A port's render task consults this so turning auto_refresh off stops
// repaints without also stopping the rest of the port's background work.
bool displayio_lvgl_auto_refresh(void);

// Render displays that can't flush from the LVGL task (currently BusDisplay when the port asks
// for it). Called on the CircuitPython thread by the port's proxy, under the LVGL lock.
void displayio_lvgl_refresh_unsafe_displays(void);

// Render the framebuffer displays that pace themselves from a frame boundary. Called on the
// CircuitPython thread (directly or from the render task after an ISR notification), under the
// LVGL lock.
void displayio_lvgl_refresh_paced_displays(void);

// True while an explicit display.refresh() renders on the CircuitPython thread. Long
// render steps (TileGrid compose, display flush) run background tasks when it is set.
extern bool displayio_lvgl_refresh_yield;

// Attach/detach one display core's root group. Implemented in lvgl/Group.c. NULL detaches.
void displayio_lvgl_set_root_group(displayio_display_core_t *core, displayio_group_t *group);

#endif  // CIRCUITPY_DISPLAYIO_LVGL
