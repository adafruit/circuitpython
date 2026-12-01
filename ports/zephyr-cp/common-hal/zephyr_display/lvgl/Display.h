// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Scott Shawcroft for Adafruit Industries
//
// SPDX-License-Identifier: MIT

#pragma once

#include "shared-module/displayio/lifetime.h"

#include <zephyr/device.h>
#include <zephyr/drivers/display.h>

#include "py/obj.h"
#include "lvgl.h"
#include "shared-module/displayio/display_core.h"

typedef struct {
    mp_obj_base_t base;
    displayio_display_link_t link;
    displayio_display_core_t core;
    lv_display_t *lv_display;
    const struct device *device;
    struct display_capabilities capabilities;
    enum display_pixel_format pixel_format;
    uint64_t last_refresh_call;
    uint16_t native_frames_per_second;
    uint16_t native_ms_per_frame;
    bool auto_refresh;
    bool first_manual_refresh;
} zephyr_display_display_obj_t;

typedef struct {
    mp_obj_t root_group;
} zephyr_display_display_vm_t;

void zephyr_display_display_background(zephyr_display_display_obj_t *self);
zephyr_display_display_vm_t *zephyr_display_display_start_vm(zephyr_display_display_obj_t *self);
void zephyr_display_display_reset(zephyr_display_display_obj_t *self);
void release_zephyr_display(zephyr_display_display_obj_t *self);
