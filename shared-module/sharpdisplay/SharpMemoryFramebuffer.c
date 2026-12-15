// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2020 Jeff Epler for Adafruit Industries
//
// SPDX-License-Identifier: MIT

#include <string.h>

#include "py/gc.h"

#include "shared-bindings/board/__init__.h"
#include "shared-bindings/microcontroller/Pin.h"
#include "shared-bindings/sharpdisplay/SharpMemoryFramebuffer.h"
#include "shared-module/sharpdisplay/SharpMemoryFramebuffer.h"
#include "supervisor/port.h"

#define SHARPMEM_BIT_WRITECMD_LSB (0x80)
#define JDI_BIT_WRITECMD_LSB      (0x90)
#define SHARPMEM_BIT_VCOM_LSB (0x40)

static uint8_t bitrev(uint8_t n) {
    uint8_t r = 0;
    for (int i = 0; i < 8; i++) {r |= ((n >> i) & 1) << (7 - i);
    }
    return r;
}

bool common_hal_sharpdisplay_framebuffer_is_deinited(sharpdisplay_framebuffer_obj_t *self) {
    return self->bufinfo.buf == NULL;
}

int common_hal_sharpdisplay_framebuffer_get_width(sharpdisplay_framebuffer_obj_t *self) {
    return self->width;
}

int common_hal_sharpdisplay_framebuffer_get_height(sharpdisplay_framebuffer_obj_t *self) {
    return self->height;
}

static int common_hal_sharpdisplay_framebuffer_get_row_stride(sharpdisplay_framebuffer_obj_t *self) {
    if (self->jdi_display) {
        return (self->width + 1) / 2 + 2;
    } else {
        return (self->width + 7) / 8 + 2;
    }
}

static int common_hal_sharpdisplay_framebuffer_get_first_pixel_offset(sharpdisplay_framebuffer_obj_t *self) {
    return 2;
}

static bool common_hal_sharpdisplay_framebuffer_get_reverse_pixels_in_byte(sharpdisplay_framebuffer_obj_t *self) {
    return true;
}

static bool common_hal_sharpdisplay_framebuffer_get_pixels_in_byte_share_row(sharpdisplay_framebuffer_obj_t *self) {
    return true;
}

bool common_hal_sharpdisplay_framebuffer_on_vm_stop(sharpdisplay_framebuffer_obj_t *self) {
    if (self->bus != &self->inline_bus && gc_ptr_on_heap(self->bus)) {
        if (!common_hal_busio_spi_move(self->bus, &self->inline_bus)) {
            common_hal_busio_spi_deinit(self->bus);
            return false;
        }
        self->bus = &self->inline_bus;
    }
    return true;
}

void common_hal_sharpdisplay_framebuffer_reconstruct(sharpdisplay_framebuffer_obj_t *self) {
}

void common_hal_sharpdisplay_framebuffer_get_bufinfo(sharpdisplay_framebuffer_obj_t *self, mp_buffer_info_t *bufinfo) {
    if (!self->bufinfo.buf) {
        int row_stride = common_hal_sharpdisplay_framebuffer_get_row_stride(self);
        int height = common_hal_sharpdisplay_framebuffer_get_height(self);
        self->bufinfo.len = row_stride * height + 2;
        self->bufinfo.buf = port_malloc(self->bufinfo.len, false);
        if (self->bufinfo.buf == NULL) {
            m_malloc_fail(self->bufinfo.len);
        }
        memset(self->bufinfo.buf, 0, self->bufinfo.len);

        uint8_t *data = self->bufinfo.buf;
        if (self->jdi_display) {
            *data++ = JDI_BIT_WRITECMD_LSB;
        } else {
            *data++ = SHARPMEM_BIT_WRITECMD_LSB;
        }

        for (int y = 0; y < height; y++) {
            if (self->jdi_display) {
                *data = y + 1;
            } else {
                *data = bitrev(y + 1);
            }
            data += row_stride;
        }
        self->full_refresh = true;
    }
    if (bufinfo) {
        *bufinfo = self->bufinfo;
    }
}

void common_hal_sharpdisplay_framebuffer_deinit(sharpdisplay_framebuffer_obj_t *self) {
    if (self->bufinfo.buf == NULL) {
        return;
    }

    if (self->bus == &self->inline_bus) {
        common_hal_busio_spi_deinit(self->bus);
    }

    common_hal_digitalio_digitalinout_deinit(&self->chip_select);

    port_free(self->bufinfo.buf);

    self->bufinfo.buf = NULL;
    self->bufinfo.len = 0;
}

void common_hal_sharpdisplay_framebuffer_construct(
    sharpdisplay_framebuffer_obj_t *self,
    busio_spi_obj_t *spi,
    const mcu_pin_obj_t *chip_select,
    int baudrate,
    int width,
    int height,
    bool jdi_display) {
    common_hal_digitalio_digitalinout_construct(&self->chip_select, chip_select);
    common_hal_digitalio_digitalinout_switch_to_output(&self->chip_select, true, DRIVE_MODE_PUSH_PULL);

    // board.c constructs inline_bus without its type.
    self->inline_bus.base.type = &busio_spi_type;
    self->bus = spi;

    self->width = width;
    self->height = height;
    self->baudrate = baudrate;
    self->jdi_display = jdi_display;

    common_hal_sharpdisplay_framebuffer_get_bufinfo(self, NULL);

    displayio_register(MP_OBJ_FROM_PTR(self));
}

static void common_hal_sharpdisplay_framebuffer_swapbuffers(sharpdisplay_framebuffer_obj_t *self, uint8_t *dirty_row_bitmask) {
    // claim SPI bus
    if (!common_hal_busio_spi_try_lock(self->bus)) {
        return;
    }
    common_hal_busio_spi_configure(self->bus, self->baudrate, 0, 0, 8);

    // set chip select high
    common_hal_digitalio_digitalinout_set_value(&self->chip_select, true);

    // output the toggling signal
    uint8_t *data = self->bufinfo.buf;
    data[0] ^= SHARPMEM_BIT_VCOM_LSB;

    common_hal_busio_spi_write(self->bus, data++, 1);

    // output each changed row
    size_t row_stride = common_hal_sharpdisplay_framebuffer_get_row_stride(self);
    for (int y = 0; y < self->height; y++) {
        if (self->full_refresh || (dirty_row_bitmask[y / 8] & (1 << (y & 7)))) {
            common_hal_busio_spi_write(self->bus, data, row_stride);
        }
        data += row_stride;
    }

    // output a trailing zero
    uint8_t zero[2] = {0, 0};
    common_hal_busio_spi_write(self->bus, zero, self->jdi_display ? 2 : 1);

    // set chip select low
    common_hal_digitalio_digitalinout_set_value(&self->chip_select, false);

    // release SPI bus
    common_hal_busio_spi_unlock(self->bus);

    self->full_refresh = false;
}

static void sharpdisplay_framebuffer_deinit(mp_obj_t self_in) {
    sharpdisplay_framebuffer_obj_t *self = MP_OBJ_TO_PTR(self_in);
    common_hal_sharpdisplay_framebuffer_deinit(self);
}

static void sharpdisplay_framebuffer_get_bufinfo(mp_obj_t self_in, mp_buffer_info_t *bufinfo) {
    sharpdisplay_framebuffer_obj_t *self = MP_OBJ_TO_PTR(self_in);
    common_hal_sharpdisplay_framebuffer_get_bufinfo(self, bufinfo);
}

static int sharpdisplay_framebuffer_get_color_depth(mp_obj_t self_in) {
    sharpdisplay_framebuffer_obj_t *self = MP_OBJ_TO_PTR(self_in);
    return self->jdi_display ? 4 : 1;
}

static bool sharpdisplay_framebuffer_get_grayscale(mp_obj_t self_in) {
    sharpdisplay_framebuffer_obj_t *self = MP_OBJ_TO_PTR(self_in);
    return !self->jdi_display;
}

static int sharpdisplay_framebuffer_get_height(mp_obj_t self_in) {
    sharpdisplay_framebuffer_obj_t *self = MP_OBJ_TO_PTR(self_in);
    return common_hal_sharpdisplay_framebuffer_get_height(self);
}

static int sharpdisplay_framebuffer_get_width(mp_obj_t self_in) {
    sharpdisplay_framebuffer_obj_t *self = MP_OBJ_TO_PTR(self_in);
    return common_hal_sharpdisplay_framebuffer_get_width(self);
}

static int sharpdisplay_framebuffer_get_first_pixel_offset(mp_obj_t self_in) {
    sharpdisplay_framebuffer_obj_t *self = MP_OBJ_TO_PTR(self_in);
    return common_hal_sharpdisplay_framebuffer_get_first_pixel_offset(self);
}

static bool sharpdisplay_framebuffer_get_pixels_in_byte_share_row(mp_obj_t self_in) {
    sharpdisplay_framebuffer_obj_t *self = MP_OBJ_TO_PTR(self_in);
    return common_hal_sharpdisplay_framebuffer_get_pixels_in_byte_share_row(self);
}

static bool sharpdisplay_framebuffer_get_reverse_pixels_in_byte(mp_obj_t self_in) {
    sharpdisplay_framebuffer_obj_t *self = MP_OBJ_TO_PTR(self_in);
    return common_hal_sharpdisplay_framebuffer_get_reverse_pixels_in_byte(self);
}

static int sharpdisplay_framebuffer_get_row_stride(mp_obj_t self_in) {
    sharpdisplay_framebuffer_obj_t *self = MP_OBJ_TO_PTR(self_in);
    return common_hal_sharpdisplay_framebuffer_get_row_stride(self);
}

static void sharpdisplay_framebuffer_swapbuffers(mp_obj_t self_in, uint8_t *dirty_row_bitmask) {
    sharpdisplay_framebuffer_obj_t *self = MP_OBJ_TO_PTR(self_in);
    common_hal_sharpdisplay_framebuffer_swapbuffers(self, dirty_row_bitmask);
}

static void sharpdisplay_protocol_deinit(void *self);
static bool sharpdisplay_protocol_is_deinited(void *self) {
    return common_hal_sharpdisplay_framebuffer_is_deinited(self);
}
static void *sharpdisplay_protocol_on_vm_start(void *self);
#if CIRCUITPY_PERSIST_USER_DISPLAY
static bool sharpdisplay_protocol_on_vm_stop(void *self);
#endif

const framebuffer_p_t sharpdisplay_framebuffer_proto = {
    .displayio = {
        MP_PROTO_IMPLEMENT(MP_QSTR_protocol_framebuffer)
        .deinit = sharpdisplay_protocol_deinit,
        .is_deinited = sharpdisplay_protocol_is_deinited,
        .on_vm_start = sharpdisplay_protocol_on_vm_start,
        #if CIRCUITPY_PERSIST_USER_DISPLAY
        .on_vm_stop = sharpdisplay_protocol_on_vm_stop,
        #endif
    },
    .deinit = sharpdisplay_framebuffer_deinit,
    .get_bufinfo = sharpdisplay_framebuffer_get_bufinfo,
    .get_color_depth = sharpdisplay_framebuffer_get_color_depth,
    .get_grayscale = sharpdisplay_framebuffer_get_grayscale,
    .get_height = sharpdisplay_framebuffer_get_height,
    .get_width = sharpdisplay_framebuffer_get_width,
    .swapbuffers = sharpdisplay_framebuffer_swapbuffers,

    .get_first_pixel_offset = sharpdisplay_framebuffer_get_first_pixel_offset,
    .get_pixels_in_byte_share_row = sharpdisplay_framebuffer_get_pixels_in_byte_share_row,
    .get_reverse_pixels_in_byte = sharpdisplay_framebuffer_get_reverse_pixels_in_byte,
    .get_row_stride = sharpdisplay_framebuffer_get_row_stride,
};

void common_hal_sharpdisplay_framebuffer_collect_ptrs(sharpdisplay_framebuffer_obj_t *self) {
    gc_collect_ptr(self->bus);
}

sharpdisplay_framebuffer_gc_heap_pointers_t *sharpdisplay_framebuffer_on_vm_start(sharpdisplay_framebuffer_obj_t *self) {
    if (self->bus == &self->inline_bus) {
        assert(self->bus->base.type == &busio_spi_type);
        busio_spi_obj_t *heap_bus = mp_obj_malloc_with_finaliser(busio_spi_obj_t, &busio_spi_type);
        if (!common_hal_busio_spi_move(self->bus, heap_bus)) {
            m_free(heap_bus);
            common_hal_sharpdisplay_framebuffer_deinit(self);
            return NULL;
        }
        self->bus = heap_bus;
    }
    sharpdisplay_framebuffer_gc_heap_pointers_t *vm = m_new_obj(sharpdisplay_framebuffer_gc_heap_pointers_t);
    vm->bus = MP_OBJ_FROM_PTR(self->bus);
    return vm;
}

static void sharpdisplay_protocol_deinit(void *self) {
    common_hal_sharpdisplay_framebuffer_deinit(self);
}

static void *sharpdisplay_protocol_on_vm_start(void *self) {
    return sharpdisplay_framebuffer_on_vm_start(self);
}

#if CIRCUITPY_PERSIST_USER_DISPLAY
static bool sharpdisplay_protocol_on_vm_stop(void *self) {
    return common_hal_sharpdisplay_framebuffer_on_vm_stop(self);
}
#endif
