// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

// LVGL for the LVGL=1 build (experimental): espressif's lv_conf.h without the PPA.
#ifndef LV_CONF_H
#define LV_CONF_H

#define LV_USE_OS LV_OS_NONE

// Each display sets its own format when it is created.
#define LV_COLOR_FORMAT_DEFAULT LV_COLOR_FORMAT_RGB565

// From the port heap (supervisor/lvgl_port.c): displays outlive the VM.
#define LV_USE_STDLIB_MALLOC LV_STDLIB_CUSTOM
#define LV_USE_STDLIB_STRING LV_STDLIB_CLIB
#define LV_USE_STDLIB_SPRINTF LV_STDLIB_CLIB

#define LV_USE_DRAW_SW 1
#define LV_USE_IMAGE 1
#define LV_USE_LABEL 1
#define LV_USE_OBJ 1

#define LV_DRAW_SW_CIRCLE_CACHE_SIZE 8
// The port heap is malloc's; MICROPY_BYTES_PER_GC_BLOCK (8 on i386) must be a multiple.
#define LV_DRAW_BUF_ALIGN 4

// Indexed bitmaps are decoded whole and cached, as on espressif.
#define LV_BIN_DECODER_RAM_LOAD 1
#define LV_CACHE_DEF_SIZE (4 * 1024 * 1024)
#define LV_INV_BUF_SIZE 64

#define LV_FONT_MONTSERRAT_14 1

#define LV_USE_LOG 0

#define LV_USE_THEME_DEFAULT 0
#define LV_USE_THEME_SIMPLE 0
#define LV_USE_THEME_MONO 0

#define LV_USE_ANIMIMG 0
#define LV_USE_ARC 0
#define LV_USE_ARCLABEL 0
#define LV_USE_BAR 0
#define LV_USE_BUTTON 0
#define LV_USE_BUTTONMATRIX 0
#define LV_USE_CALENDAR 0
#define LV_USE_CANVAS 1
#define LV_USE_CHART 0
#define LV_USE_CHECKBOX 0
#define LV_USE_DROPDOWN 0
#define LV_USE_IMAGEBUTTON 0
#define LV_USE_KEYBOARD 0
#define LV_USE_LED 0
#define LV_USE_LINE 0
#define LV_USE_LIST 0
#define LV_USE_MENU 0
#define LV_USE_MSGBOX 0
#define LV_USE_ROLLER 0
#define LV_USE_SCALE 0
#define LV_USE_SLIDER 0
#define LV_USE_SPAN 0
#define LV_USE_SPINBOX 0
#define LV_USE_SPINNER 0
#define LV_USE_SWITCH 0
#define LV_USE_TABLE 0
#define LV_USE_TABVIEW 0
#define LV_USE_TEXTAREA 0
#define LV_USE_TILEVIEW 0
#define LV_USE_WIN 0

#endif
