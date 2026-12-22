/*
 * This file is part of the MicroPython project, http://micropython.org/
 *
 * The MIT License (MIT)
 *
 * Copyright (c) 2014-2017 Paul Sokolovsky
 * Copyright (c) 2014-2019 Damien P. George
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */

#include <stdint.h>
#include <stdlib.h>
#include <stddef.h>
#include <string.h>
#include <assert.h>

#include "py/binary.h"
#include "py/smallint.h"
#include "py/objint.h"
#include "py/runtime.h"

// Helpers to work with binary-encoded data

#ifndef alignof
#define alignof(type) offsetof(struct { char c; type t; }, t)
#endif

// MicroPython V1.x truncates integers when writing into arrays,
// MicroPython V2 will raise OverflowError in these cases, same as CPython
// CIRCUITPY-CHANGE: CircuitPython raises OverflowError like CPython,
// rather than truncating like MicroPython V1.x.
#define OVERFLOW_CHECKS (1)

size_t mp_binary_get_size(char struct_type, char val_type, size_t *palign) {
    size_t size = 0;
    int align = 1;
    switch (struct_type) {
        case '<':
        case '>':
            switch (val_type) {
                case 'b':
                case 'B':
                // CIRCUITPY-CHANGE: x code: padding
                case 'x':
                    size = 1;
                    break;
                case 'h':
                case 'H':
                    size = 2;
                    break;
                case 'i':
                case 'I':
                    size = 4;
                    break;
                case 'l':
                case 'L':
                    size = 4;
                    break;
                case 'q':
                case 'Q':
                    size = 8;
                    break;
                #if MICROPY_PY_STRUCT_UNSAFE_TYPECODES
                case 'P':
                case 'O':
                case 'S':
                    size = sizeof(void *);
                    break;
                #endif
                case 'e':
                    size = 2;
                    break;
                case 'f':
                    // CIRCUITPY-CHANGE: compiler determines size
                    size = sizeof(float);
                    break;
                    // CIRCUITPY-CHANGE: 'd' is optional
                #if MICROPY_PY_DOUBLE_TYPECODE
                case 'd':
                    // CIRCUITPY-CHANGE: compiler determines size
                    size = sizeof(double);
                    break;
                #endif
            }
            break;
        case '@': {
            // TODO:
            // The simplest heuristic for alignment is to align by value
            // size, but that doesn't work for "bigger than int" types,
            // for example, long long may very well have long alignment
            // So, we introduce separate alignment handling, but having
            // formal support for that is different from actually supporting
            // particular (or any) ABI.
            switch (val_type) {
                case BYTEARRAY_TYPECODE:
                case 'b':
                case 'B':
                // CIRCUITPY-CHANGE: x code: padding
                case 'x':
                    align = size = 1;
                    break;
                case 'h':
                case 'H':
                    align = alignof(short);
                    size = sizeof(short);
                    break;
                case 'i':
                case 'I':
                    align = alignof(int);
                    size = sizeof(int);
                    break;
                case 'l':
                case 'L':
                    align = alignof(long);
                    size = sizeof(long);
                    break;
                case 'q':
                case 'Q':
                    align = alignof(long long);
                    size = sizeof(long long);
                    break;
                #if MICROPY_PY_STRUCT_UNSAFE_TYPECODES
                case 'P':
                case 'O':
                case 'S':
                    align = alignof(void *);
                    size = sizeof(void *);
                    break;
                #endif
                case 'e':
                    align = 2;
                    size = 2;
                    break;
                case 'f':
                    align = alignof(float);
                    size = sizeof(float);
                    break;
                    // CIRCUITPY-CHANGE: 'd' is optional
                #if MICROPY_PY_DOUBLE_TYPECODE
                case 'd':
                    align = alignof(double);
                    size = sizeof(double);
                    break;
                #endif
            }
        }
    }

    if (size == 0) {
        mp_raise_ValueError(MP_ERROR_TEXT("bad typecode"));
    }

    if (palign != NULL) {
        *palign = align;
    }
    return size;
}

#if MICROPY_PY_BUILTINS_FLOAT && MICROPY_FLOAT_USE_NATIVE_FLT16

static inline float mp_decode_half_float(uint16_t hf) {
    union {
        uint16_t i;
        _Float16 f;
    } fpu = { .i = hf };
    return fpu.f;
}

static inline uint16_t mp_encode_half_float(float x) {
    union {
        uint16_t i;
        _Float16 f;
    } fp_sp = { .f = (_Float16)x };
    return fp_sp.i;
}

#elif MICROPY_PY_BUILTINS_FLOAT

static float mp_decode_half_float(uint16_t hf) {
    union {
        uint32_t i;
        float f;
    } fpu;

    uint16_t m = hf & 0x3ff;
    int e = (hf >> 10) & 0x1f;
    if (e == 0x1f) {
        // Half-float is infinity.
        e = 0xff;
    } else if (e) {
        // Half-float is normal.
        e += 127 - 15;
    } else if (m) {
        // Half-float is subnormal, make it normal.
        e = 127 - 15;
        while (!(m & 0x400)) {
            m <<= 1;
            --e;
        }
        m -= 0x400;
        ++e;
    }

    fpu.i = ((hf & 0x8000u) << 16) | (e << 23) | (m << 13);
    return fpu.f;
}

// CIRCUITPY-CHANGE: float -> binary16, rounding to nearest, ties to even; the
// carry runs into the exponent, too large a value becomes infinity, small ones
// subnormals, and a NaN stays a NaN.
static uint16_t half_round(uint32_t mant, int shift) {
    // mant >> shift, rounded to nearest, ties to even.
    uint32_t q = mant >> shift;
    uint32_t r = mant & ((1u << shift) - 1);
    uint32_t half = 1u << (shift - 1);
    if (r > half || (r == half && (q & 1))) {
        q++;
    }
    return (uint16_t)q;
}

static uint16_t mp_encode_half_float(float x) {
    union {
        uint32_t i;
        float f;
    } fpu = { .f = x };

    uint16_t sign = (fpu.i >> 16) & 0x8000;
    int e = (fpu.i >> 23) & 0xff;
    uint32_t m = fpu.i & 0x7fffff;

    if (e == 0xff) {
        // Infinity, or NaN (kept a NaN: a quiet one).
        return sign | 0x7c00 | (m ? 0x200 : 0);
    }
    int he = e - 127 + 15;              // the half-float's biased exponent
    if (he >= 0x1f) {
        return sign | 0x7c00;           // too large: infinity
    }
    if (he <= 0) {
        // A subnormal half-float (or zero): value = q * 2^-24.
        if (e == 0 || he < -10) {
            return sign;                // too small: zero
        }
        // Rounding up to 0x400 gives the smallest normal, which is right.
        return sign | half_round(m | 0x800000, 14 - he);
    }
    // Normal: the rounded mantissa's carry runs into the exponent; past the
    // largest exponent that's infinity (0x7c00), as it should be.
    uint32_t bits = ((uint32_t)he << 10) + half_round(m, 13);
    if (bits >= 0x7c00) {
        return sign | 0x7c00;
    }
    return sign | (uint16_t)bits;
}

#endif

mp_obj_t mp_binary_get_val_array(char typecode, void *p, size_t index) {
    mp_int_t val = 0;
    switch (typecode) {
        case 'b':
            val = ((signed char *)p)[index];
            break;
        case BYTEARRAY_TYPECODE:
        case 'B':
            val = ((unsigned char *)p)[index];
            break;
        case 'h':
            val = ((short *)p)[index];
            break;
        case 'H':
            val = ((unsigned short *)p)[index];
            break;
        case 'i':
            return mp_obj_new_int(((int *)p)[index]);
        case 'I':
            return mp_obj_new_int_from_uint(((unsigned int *)p)[index]);
        case 'l':
            return mp_obj_new_int(((long *)p)[index]);
        case 'L':
            return mp_obj_new_int_from_uint(((unsigned long *)p)[index]);
        #if MICROPY_LONGINT_IMPL != MICROPY_LONGINT_IMPL_NONE
        case 'q':
            return mp_obj_new_int_from_ll(((long long *)p)[index]);
        case 'Q':
            return mp_obj_new_int_from_ull(((unsigned long long *)p)[index]);
        #endif
        #if MICROPY_PY_BUILTINS_FLOAT
        case 'f':
            return mp_obj_new_float_from_f(((float *)p)[index]);
            // CIRCUITPY-CHANGE: 'd' is optional
        #if MICROPY_PY_DOUBLE_TYPECODE
        case 'd':
            return mp_obj_new_float_from_d(((double *)p)[index]);
        #endif
        #endif
            // Extension to CPython: array of objects
        #if MICROPY_PY_STRUCT_UNSAFE_TYPECODES
        case 'O':
            return ((mp_obj_t *)p)[index];
        // Extension to CPython: array of pointers
        case 'P':
            return mp_obj_new_int((mp_int_t)(uintptr_t)((void **)p)[index]);
        #endif
    }
    return MP_OBJ_NEW_SMALL_INT(val);
}

// The long long type is guaranteed to hold at least 64 bits, and size is at
// most 8 (for q and Q), so we will always be able to parse the given data
// and fit it into a long long.
long long mp_binary_get_int(size_t size, bool is_signed, bool big_endian, const byte *src) {
    int delta;
    if (!big_endian) {
        delta = -1;
        src += size - 1;
    } else {
        delta = 1;
    }

    unsigned long long val = 0;
    if (is_signed && *src & 0x80) {
        val = -1;
    }
    for (uint i = 0; i < size; i++) {
        // CIRCUITPY-CHANGE: fix for undefined behavior on left shift
        val *= 256;
        val |= *src;
        src += delta;
    }

    return val;
}

#define is_signed(typecode) (typecode > 'Z')
mp_obj_t mp_binary_get_val(char struct_type, char val_type, byte *p_base, byte **ptr) {
    byte *p = *ptr;
    size_t align;

    size_t size = mp_binary_get_size(struct_type, val_type, &align);
    if (struct_type == '@') {
        // Align p relative to p_base
        p = p_base + (uintptr_t)MP_ALIGN(p - p_base, align);
        #if MP_ENDIANNESS_LITTLE
        struct_type = '<';
        #else
        struct_type = '>';
        #endif
    }
    *ptr = p + size;

    long long val = mp_binary_get_int(size, is_signed(val_type), (struct_type == '>'), p);

    if (MICROPY_PY_STRUCT_UNSAFE_TYPECODES && val_type == 'O') {
        return (mp_obj_t)(mp_uint_t)val;
    } else if (MICROPY_PY_STRUCT_UNSAFE_TYPECODES && val_type == 'S') {
        const char *s_val = (const char *)(uintptr_t)(mp_uint_t)val;
        return mp_obj_new_str_from_cstr(s_val);
    #if MICROPY_PY_BUILTINS_FLOAT
    } else if (val_type == 'e') {
        return mp_obj_new_float_from_f(mp_decode_half_float(val));
    } else if (val_type == 'f') {
        union {
            uint32_t i;
            float f;
        } fpu = {val};
        return mp_obj_new_float_from_f(fpu.f);
        // CIRCUITPY-CHANGE: 'd' is optional
    #if MICROPY_PY_DOUBLE_TYPECODE
    } else if (val_type == 'd') {
        union {
            uint64_t i;
            double f;
        } fpu = {val};
        return mp_obj_new_float_from_d(fpu.f);
    #endif
    #endif
    } else if (is_signed(val_type)) {
        if ((long long)MP_SMALL_INT_MIN <= val && val <= (long long)MP_SMALL_INT_MAX) {
            return mp_obj_new_int((mp_int_t)val);
        } else {
            return mp_obj_new_int_from_ll(val);
        }
    } else {
        if ((unsigned long long)val <= (unsigned long long)MP_SMALL_INT_MAX) {
            return mp_obj_new_int_from_uint((mp_uint_t)val);
        } else {
            return mp_obj_new_int_from_ull(val);
        }
    }
}

void mp_binary_set_int(size_t dest_sz, byte *dest, size_t val_sz, mp_uint_t val, bool big_endian) {
    if (dest_sz > val_sz) {
        // zero/sign extension if needed
        int c = ((mp_int_t)val < 0) ? 0xff : 0x00;
        memset(dest, c, dest_sz);

        // big endian: write val_sz bytes at end of 'dest'
        if (big_endian) {
            dest += dest_sz - val_sz;
        }
    } else if (dest_sz < val_sz) {
        // truncate 'val' into 'dest'
        val_sz = dest_sz;
    }

    if (MP_ENDIANNESS_LITTLE && !big_endian) {
        memcpy(dest, &val, val_sz);
    } else if (MP_ENDIANNESS_BIG && big_endian) {
        // only copy the least-significant val_sz bytes
        memcpy(dest, (byte *)&val + sizeof(mp_uint_t) - val_sz, val_sz);
    } else {
        const byte *src;
        if (MP_ENDIANNESS_LITTLE) {
            src = (const byte *)&val + val_sz;
        } else {
            src = (const byte *)&val + sizeof(mp_uint_t);
        }
        while (val_sz--) {
            *dest++ = *--src;
        }
    }
}

void mp_binary_set_val(char struct_type, char val_type, mp_obj_t val_in, byte *p_base, byte **ptr) {
    byte *p = *ptr;
    size_t align;

    size_t size = mp_binary_get_size(struct_type, val_type, &align);
    if (struct_type == '@') {
        // Align p relative to p_base
        p = p_base + (uintptr_t)MP_ALIGN(p - p_base, align);
        if (MP_ENDIANNESS_LITTLE) {
            struct_type = '<';
        } else {
            struct_type = '>';
        }
    }
    *ptr = p + size;

    mp_uint_t val;
    switch (val_type) {
        #if MICROPY_PY_STRUCT_UNSAFE_TYPECODES
        case 'O':
            val = (mp_uint_t)val_in;
            break;
        #endif
        #if MICROPY_PY_BUILTINS_FLOAT
        case 'e':
            val = mp_encode_half_float(mp_obj_get_float_to_f(val_in));
            break;
        case 'f': {
            union {
                uint32_t i;
                float f;
            } fp_sp;
            fp_sp.f = mp_obj_get_float_to_f(val_in);
            val = fp_sp.i;
            break;
        }
            // CIRCUITPY-CHANGE
        #if MICROPY_PY_DOUBLE_TYPECODE
        case 'd': {
            union {
                uint64_t i64;
                uint32_t i32[2];
                double f;
            } fp_dp;
            fp_dp.f = mp_obj_get_float_to_d(val_in);
            if (MP_BYTES_PER_OBJ_WORD == 8) {
                val = fp_dp.i64;
            } else {
                int be = struct_type == '>';
                mp_binary_set_int(sizeof(uint32_t), p, sizeof(uint32_t), fp_dp.i32[MP_ENDIANNESS_BIG ^ be], be);
                // Now fall through and copy the second word, below
                p += sizeof(uint32_t);
                size = sizeof(uint32_t);
                val = fp_dp.i32[MP_ENDIANNESS_LITTLE ^ be];
            }
            break;
        }
        #endif
        #endif
        default:
            // Typecode is a standard integer
            #if MICROPY_LONGINT_IMPL != MICROPY_LONGINT_IMPL_NONE
            if (mp_obj_is_exact_type(val_in, &mp_type_int)) {
                #if !OVERFLOW_CHECKS
                if (size <= sizeof(mp_uint_t)) {
                    // Aligned store; byte-wise path corrupts word-only registers.
                    val = mp_obj_int_get_truncated(val_in);
                    break;
                }
                #endif
                mp_obj_int_to_bytes(val_in, size, p, struct_type == '>', is_signed(val_type), OVERFLOW_CHECKS);
                return;
            }
            #endif
            val = mp_obj_get_int(val_in);
            #if OVERFLOW_CHECKS
            // CIRCUITPY-CHANGE: small ints are checked too.
            mp_small_int_buffer_overflow_check(val, size, is_signed(val_type));
            #endif
            break; // Fall through to mp_binary_set_int
    }

    mp_binary_set_int(size, p, sizeof(val), val, struct_type == '>');
}

static void mp_binary_set_val_array_from_int(char typecode, void *p, size_t index, mp_int_t val);

void mp_binary_set_val_array(char typecode, void *p, size_t index, mp_obj_t val_in) {
    switch (typecode) {
        #if MICROPY_PY_BUILTINS_FLOAT
        case 'f':
            ((float *)p)[index] = mp_obj_get_float_to_f(val_in);
            break;
            // CIRCUITPY-CHANGE: 'd' is optional
        #if MICROPY_PY_DOUBLE_TYPECODE
        case 'd':
            ((double *)p)[index] = mp_obj_get_float_to_d(val_in);
            break;
        #endif
        #endif
        #if MICROPY_PY_STRUCT_UNSAFE_TYPECODES
        // Extension to CPython: array of objects
        case 'O':
            ((mp_obj_t *)p)[index] = val_in;
            break;
        #endif
        // In all remaining cases the type code is an integer
        default:
            #if MICROPY_LONGINT_IMPL != MICROPY_LONGINT_IMPL_NONE
            if (mp_obj_is_exact_type(val_in, &mp_type_int)) {
                size_t size = mp_binary_get_size('@', typecode, NULL);
                #if !OVERFLOW_CHECKS
                if (size <= sizeof(mp_int_t)) {
                    // Aligned store; byte-wise path corrupts word-only registers.
                    mp_binary_set_val_array_from_int(typecode, p, index,
                        mp_obj_int_get_truncated(val_in));
                    return;
                }
                #endif
                p = (uint8_t *)p + index * size;
                byte *dest;
                #if OVERFLOW_CHECKS
                // If mp_obj_int_to_bytes() might overflow then need to write into a temporary buffer first
                assert(size <= sizeof(uint64_t));
                uint64_t temp_buf;
                dest = (uint8_t *)&temp_buf;
                #else
                dest = p;
                #endif
                mp_obj_int_to_bytes(val_in, size, dest, MP_ENDIANNESS_BIG, is_signed(typecode), OVERFLOW_CHECKS);
                #if OVERFLOW_CHECKS
                memcpy(p, dest, size);
                #endif
                return;
            }
            #endif
            mp_binary_set_val_array_from_int(typecode, p, index, mp_obj_get_int(val_in));
    }
}

#if OVERFLOW_CHECKS
#define SET_VAL_AS(TYPE, IS_SIGNED) do { \
        TYPE tmp = val; \
        if ((mp_int_t)tmp == val && (IS_SIGNED || val >= 0)) { \
            ((TYPE *)p)[index] = tmp; \
        } else { \
            goto raise;  \
        } \
} while (0)
#else
#define SET_VAL_AS(TYPE, _IS_SIGNED) do { \
        ((TYPE *)p)[index] = val; \
} while (0)
#endif

static void mp_binary_set_val_array_from_int(char typecode, void *p, size_t index, mp_int_t val) {
    switch (typecode) {
        case 'b':
            SET_VAL_AS(signed char, true);
            break;
        case BYTEARRAY_TYPECODE:
        case 'B':
            SET_VAL_AS(unsigned char, false);
            break;
        case 'h':
            SET_VAL_AS(short, true);
            break;
        case 'H':
            SET_VAL_AS(unsigned short, false);
            break;
        case 'i':
            SET_VAL_AS(int, true);
            break;
        case 'I':
            SET_VAL_AS(unsigned int, false);
            break;
        case 'l':
            SET_VAL_AS(long, true);
            break;
        case 'L':
            SET_VAL_AS(unsigned long, false);
            break;
        #if MICROPY_LONGINT_IMPL != MICROPY_LONGINT_IMPL_NONE
        case 'q':
            SET_VAL_AS(long long, true);
            break;
        case 'Q':
            SET_VAL_AS(unsigned long long, false);
            break;
        #endif
            // Extension to CPython: array of pointers
        #if MICROPY_PY_STRUCT_UNSAFE_TYPECODES
        case 'P':
            ((void **)p)[index] = (void *)(uintptr_t)val;
            break;
        #endif
    }

    return;

    #if OVERFLOW_CHECKS
raise:
    mp_raise_msg(&mp_type_OverflowError, MP_ERROR_TEXT("integer out of range"));
    #endif
}
