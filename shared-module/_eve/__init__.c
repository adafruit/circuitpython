// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2020 James Bowman for Excamera Labs
//
// SPDX-License-Identifier: MIT

#include <stddef.h>
#include <stdint.h>
#include "py/runtime.h"
#include "shared-bindings/_eve/__init__.h"
#include "shared-module/_eve/__init__.h"

static void write(common_hal__eve_t *eve, size_t len, void *buf) {
    eve->dest[2] = mp_obj_new_bytearray_by_ref(len, buf);
    mp_call_method_n_kw(1, 0, eve->dest);
}

void common_hal__eve_flush(common_hal__eve_t *eve) {
    if (eve->n != 0) {
        write(eve, eve->n, eve->buf);
        eve->n = 0;
    }
}

static void *append(common_hal__eve_t *eve, size_t m) {
    if ((eve->n + m) > sizeof(eve->buf)) {
        common_hal__eve_flush(eve);
    }
    uint8_t *r = eve->buf + eve->n;
    eve->n += m;
    return (void *)r;
}

void common_hal__eve_add(common_hal__eve_t *eve, size_t len, void *buf) {
    if (len <= sizeof(eve->buf)) {
        uint8_t *p = (uint8_t *)append(eve, len);
        // memcpy(p, buffer_info.buf, buffer_info.len);
        uint8_t *s = buf;
        for (size_t i = 0; i < len; i++) { *p++ = *s++;
        }
    } else {
        common_hal__eve_flush(eve);
        write(eve, len, buf);
    }
}

#define C4(eve, u) (*(uint32_t *)append((eve), sizeof(uint32_t)) = (u))

void common_hal__eve_word(common_hal__eve_t *eve, uint32_t word) {
    C4(eve, word);
}

void common_hal__eve_Vertex2f(common_hal__eve_t *eve, mp_float_t x, mp_float_t y) {
    int16_t ix = (int)(eve->vscale * x);
    int16_t iy = (int)(eve->vscale * y);
    C4(eve, (1 << 30) | ((ix & 32767) << 15) | (iy & 32767));
}

void common_hal__eve_VertexFormat(common_hal__eve_t *eve, uint32_t frac) {
    C4(eve, ((39 << 24) | ((frac & 7))));
    eve->vscale = 1 << frac;
}














void common_hal__eve_BitmapTransformA(common_hal__eve_t *eve, uint32_t p, uint32_t v) {
    C4(eve, ((21 << 24) | ((p & 1) << 17) | ((v & 131071))));
}


void common_hal__eve_BitmapTransformB(common_hal__eve_t *eve, uint32_t p, uint32_t v) {
    C4(eve, ((22 << 24) | ((p & 1) << 17) | ((v & 131071))));
}


void common_hal__eve_BitmapTransformC(common_hal__eve_t *eve, uint32_t v) {
    C4(eve, ((23 << 24) | ((v & 16777215))));
}


void common_hal__eve_BitmapTransformD(common_hal__eve_t *eve, uint32_t p, uint32_t v) {
    C4(eve, ((24 << 24) | ((p & 1) << 17) | ((v & 131071))));
}


void common_hal__eve_BitmapTransformE(common_hal__eve_t *eve, uint32_t p, uint32_t v) {
    C4(eve, ((25 << 24) | ((p & 1) << 17) | ((v & 131071))));
}


void common_hal__eve_BitmapTransformF(common_hal__eve_t *eve, uint32_t v) {
    C4(eve, ((26 << 24) | ((v & 16777215))));
}
















void common_hal__eve_LineWidth(common_hal__eve_t *eve, mp_float_t width) {
    int16_t iw = (int)(8 * width);
    C4(eve, ((14 << 24) | ((iw & 4095))));
}






void common_hal__eve_PointSize(common_hal__eve_t *eve, mp_float_t size) {
    int16_t is = (int)(8 * size);
    C4(eve, ((13 << 24) | ((is & 8191))));
}













void common_hal__eve_VertexTranslateX(common_hal__eve_t *eve, mp_float_t x) {
    int16_t ix = (int)(16 * x);
    C4(eve, ((43 << 24) | (ix & 131071)));
}


void common_hal__eve_VertexTranslateY(common_hal__eve_t *eve, mp_float_t y) {
    int16_t iy = (int)(16 * y);
    C4(eve, ((44 << 24) | (iy & 131071)));
}
