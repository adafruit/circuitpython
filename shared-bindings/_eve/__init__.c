// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2020 James Bowman for Excamera Labs
//
// SPDX-License-Identifier: MIT

#include <stdio.h>
#include <assert.h>
#include <string.h>

#include "py/runtime.h"
#include "py/binary.h"

#if CIRCUITPY_ULAB
#include "extmod/ulab/code/ulab.h"
#include "extmod/ulab/code/ndarray.h"
#endif

#include "shared-module/_eve/__init__.h"
#include "shared-bindings/_eve/__init__.h"

//| """Low-level BridgeTek EVE bindings
//|
//| The `_eve` module provides a class _EVE which
//| contains methods for constructing EVE command
//| buffers and appending basic graphics commands."""
//|
//|
//| class _EVE:
//|     def __init__(self) -> None:
//|         """Create an _EVE object"""
//|
typedef struct _mp_obj__EVE_t {
    mp_obj_base_t base;
    common_hal__eve_t _eve;
} mp_obj__EVE_t;

static const mp_obj_type_t _EVE_type;

#define EVEHAL(s) \
    (&((mp_obj__EVE_t *)mp_obj_cast_to_native_base((s), &_EVE_type))->_eve)

//|     def register(self, o: object) -> None:
//|         """Register an object's ``write()`` function"""
//|         ...
//|
static mp_obj_t _register(mp_obj_t self, mp_obj_t o) {
    common_hal__eve_t *eve = EVEHAL(self);
    mp_load_method(o, MP_QSTR_write, eve->dest);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_2(register_obj, _register);

//|
//|     def setmodel(self, m: int) -> None:
//|         """Set the model number of the EVE chip"""
//|         ...
//|
static mp_obj_t _setmodel(mp_obj_t self, mp_obj_t m) {
    common_hal__eve_t *eve = EVEHAL(self);
    eve->model = mp_obj_get_int_truncated(m);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_2(setmodel_obj, _setmodel);

//|
//|     def flush(self) -> None:
//|         """Send any queued drawing commands directly to the hardware.
//|
//|         :param int width: The width of the grid in tiles, or 1 for sprites."""
//|         ...
//|
static mp_obj_t _flush(mp_obj_t self) {
    common_hal__eve_flush(EVEHAL(self));
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_1(flush_obj, _flush);

//|     def cc(self, b: ReadableBuffer) -> None:
//|         """Append bytes to the command FIFO.
//|
//|         :param ~circuitpython_typing.ReadableBuffer b: The bytes to add"""
//|         ...
//|
static mp_obj_t _cc(mp_obj_t self, mp_obj_t b) {
    mp_buffer_info_t buffer_info;
    mp_get_buffer_raise(b, &buffer_info, MP_BUFFER_READ);
    common_hal__eve_add(EVEHAL(self), buffer_info.len, buffer_info.buf);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_2(cc_obj, _cc);

// {

//|     def AlphaFunc(self, func: int, ref: int) -> None:
//|         """Set the alpha test function
//|
//|         :param int func: specifies the test function, one of ``NEVER``, ``LESS``, ``LEQUAL``, ``GREATER``, ``GEQUAL``, ``EQUAL``, ``NOTEQUAL``, or ``ALWAYS``. Range 0-7. The initial value is ALWAYS(7)
//|         :param int ref: specifies the reference value for the alpha test. Range 0-255. The initial value is 0
//|
//|         These values are part of the graphics context and are saved and restored by :meth:`SaveContext` and :meth:`RestoreContext`.
//|         """
//|         ...
//|


//|     def Begin(self, prim: int) -> None:
//|         """Begin drawing a graphics primitive
//|
//|         :param int prim: graphics primitive.
//|
//|         Valid primitives are ``BITMAPS``, ``POINTS``, ``LINES``, ``LINE_STRIP``, ``EDGE_STRIP_R``, ``EDGE_STRIP_L``, ``EDGE_STRIP_A``, ``EDGE_STRIP_B`` and ``RECTS``.
//|         """
//|         ...
//|


//|     def BitmapExtFormat(self, format: int) -> None:
//|         """Set the bitmap format
//|
//|         :param int format: bitmap pixel format."""
//|         ...
//|


//|     def BitmapHandle(self, handle: int) -> None:
//|         """Set the bitmap handle
//|
//|         :param int handle: bitmap handle. Range 0-31. The initial value is 0
//|
//|         This value is part of the graphics context and is saved and restored by :meth:`SaveContext` and :meth:`RestoreContext`.
//|         """
//|         ...
//|


//|     def BitmapLayoutH(self, linestride: int, height: int) -> None:
//|         """Set the source bitmap memory format and layout for the current handle. high bits for large bitmaps
//|
//|         :param int linestride: high part of bitmap line stride, in bytes. Range 0-7
//|         :param int height: high part of bitmap height, in lines. Range 0-3"""
//|         ...
//|


//|     def BitmapLayout(self, format: int, linestride: int, height: int) -> None:
//|         """Set the source bitmap memory format and layout for the current handle
//|
//|         :param int format: bitmap pixel format, or GLFORMAT to use BITMAP_EXT_FORMAT instead. Range 0-31
//|         :param int linestride: bitmap line stride, in bytes. Range 0-1023
//|         :param int height: bitmap height, in lines. Range 0-511"""
//|         ...
//|


//|     def BitmapSizeH(self, width: int, height: int) -> None:
//|         """Set the screen drawing of bitmaps for the current handle. high bits for large bitmaps
//|
//|         :param int width: high part of drawn bitmap width, in pixels. Range 0-3
//|         :param int height: high part of drawn bitmap height, in pixels. Range 0-3"""
//|         ...
//|


//|     def BitmapSize(self, filter: int, wrapx: int, wrapy: int, width: int, height: int) -> None:
//|         """Set the screen drawing of bitmaps for the current handle
//|
//|         :param int filter: bitmap filtering mode, one of ``NEAREST`` or ``BILINEAR``. Range 0-1
//|         :param int wrapx: bitmap :math:`x` wrap mode, one of ``REPEAT`` or ``BORDER``. Range 0-1
//|         :param int wrapy: bitmap :math:`y` wrap mode, one of ``REPEAT`` or ``BORDER``. Range 0-1
//|         :param int width: drawn bitmap width, in pixels. Range 0-511
//|         :param int height: drawn bitmap height, in pixels. Range 0-511"""
//|         ...
//|


//|     def BitmapSource(self, addr: int) -> None:
//|         """Set the source address for bitmap graphics
//|
//|         :param int addr: Bitmap start address, pixel-aligned, low part.
//|         """
//|         ...
//|


//|     def BitmapSourceH(self, addr: int) -> None:
//|         """Set the high source address for bitmap graphics
//|
//|         :param int addr: Bitmap start address, pixel-aligned, high part.
//|         """
//|         ...
//|


//|     def BitmapSwizzle(self, r: int, g: int, b: int, a: int) -> None:
//|         """Set the source for the r,g,b and a channels of a bitmap
//|
//|         :param int r: red component source channel. Range 0-7
//|         :param int g: green component source channel. Range 0-7
//|         :param int b: blue component source channel. Range 0-7
//|         :param int a: alpha component source channel. Range 0-7"""
//|         ...
//|


//|     def BitmapTransformA(self, v: float) -> None:
//|         """Set the :math:`a` component of the bitmap transform matrix
//|
//|         :param float v: The :math:`a` component of the bitmap transform matrix
//|
//|         The initial value 1.0.
//|
//|         These values are part of the graphics context and are saved and restored by :meth:`SaveContext` and :meth:`RestoreContext`.
//|         """
//|         ...
//|

static void _transform1(uint32_t *p, uint32_t *v, size_t n_args, const mp_obj_t *args) {
    common_hal__eve_t *eve = EVEHAL(args[0]);
    mp_float_t a;

    if (eve->model == 0) {
        // Backwards-compatible case for legacy code
        if (n_args != 3) {
            mp_raise_TypeError_varg(MP_ERROR_TEXT("function takes %d positional arguments but %d were given"), 2, n_args - 1);
        }
        *p = mp_obj_get_int_truncated(args[1]);
        *v = mp_obj_get_int_truncated(args[2]);
    } else {
        if (n_args != 2) {
            mp_raise_TypeError_varg(MP_ERROR_TEXT("function takes %d positional arguments but %d were given"), 1, n_args - 1);
        }
        a = mp_obj_get_float(args[1]);
        if ((eve->model > 810) && (-2.0 <= a) && (a < 2.0)) {
            *p = 1;
            *v = (int)(32768.0 * a);
        } else {
            *p = 0;
            *v = (int)(256.0 * a);
        }
    }
}

static mp_obj_t _bitmaptransforma(size_t n_args, const mp_obj_t *args) {
    uint32_t p, v;
    _transform1(&p, &v, n_args, args);
    common_hal__eve_BitmapTransformA(EVEHAL(args[0]), p, v);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(bitmaptransforma_obj, 2, 3, _bitmaptransforma);

//|     def BitmapTransformB(self, v: float) -> None:
//|         """Set the :math:`b` component of the bitmap transform matrix
//|
//|         :param float v: The :math:`b` component of the bitmap transform matrix
//|
//|         The initial value 0.0.
//|
//|         These values are part of the graphics context and are saved and restored by :meth:`SaveContext` and :meth:`RestoreContext`.
//|         """
//|         ...
//|

static mp_obj_t _bitmaptransformb(size_t n_args, const mp_obj_t *args) {
    uint32_t p, v;
    _transform1(&p, &v, n_args, args);
    common_hal__eve_BitmapTransformB(EVEHAL(args[0]), p, v);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(bitmaptransformb_obj, 2, 3, _bitmaptransformb);

//|     def BitmapTransformC(self, v: float) -> None:
//|         """Set the :math:`c` component of the bitmap transform matrix
//|
//|         :param int v: The :math:`c` component of the bitmap transform matrix
//|
//|         The initial value 0.0.
//|
//|         This value is part of the graphics context and is saved and restored by :meth:`SaveContext` and :meth:`RestoreContext`.
//|         """
//|         ...
//|

static mp_obj_t _bitmaptransformc(mp_obj_t self, mp_obj_t a0) {
    common_hal__eve_t *eve = EVEHAL(self);
    int v;

    if (eve->model == 0) {
        v = mp_obj_get_int_truncated(a0);
    } else {
        v = (int)(256.0 * mp_obj_get_float(a0));
    }
    common_hal__eve_BitmapTransformC(EVEHAL(self), v);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_2(bitmaptransformc_obj, _bitmaptransformc);

//|     def BitmapTransformD(self, v: float) -> None:
//|         """Set the :math:`d` component of the bitmap transform matrix
//|
//|         :param float v: The :math:`d` component of the bitmap transform matrix
//|
//|         The initial value 0.0.
//|
//|         These values are part of the graphics context and are saved and restored by :meth:`SaveContext` and :meth:`RestoreContext`.
//|         """
//|         ...
//|

static mp_obj_t _bitmaptransformd(size_t n_args, const mp_obj_t *args) {
    uint32_t p, v;
    _transform1(&p, &v, n_args, args);
    common_hal__eve_BitmapTransformD(EVEHAL(args[0]), p, v);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(bitmaptransformd_obj, 2, 3, _bitmaptransformd);

//|     def BitmapTransformE(self, v: float) -> None:
//|         """Set the :math:`e` component of the bitmap transform matrix
//|
//|         :param float v: The :math:`e` component of the bitmap transform matrix
//|
//|         The initial value 1.0.
//|
//|         These values are part of the graphics context and are saved and restored by :meth:`SaveContext` and :meth:`RestoreContext`.
//|         """
//|         ...
//|

static mp_obj_t _bitmaptransforme(size_t n_args, const mp_obj_t *args) {
    uint32_t p, v;
    _transform1(&p, &v, n_args, args);
    common_hal__eve_BitmapTransformE(EVEHAL(args[0]), p, v);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(bitmaptransforme_obj, 2, 3, _bitmaptransforme);

//|     def BitmapTransformF(self, v: int) -> None:
//|         """Set the :math:`f` component of the bitmap transform matrix
//|
//|         :param int v: The :math:`f` component of the bitmap transform matrix
//|
//|         The initial value 0.0.
//|
//|         This value is part of the graphics context and is saved and restored by :meth:`SaveContext` and :meth:`RestoreContext`.
//|         """
//|         ...
//|

static mp_obj_t _bitmaptransformf(mp_obj_t self, mp_obj_t a0) {
    common_hal__eve_t *eve = EVEHAL(self);
    int v;

    if (eve->model == 0) {
        v = mp_obj_get_int_truncated(a0);
    } else {
        v = (int)(256.0 * mp_obj_get_float(a0));
    }
    common_hal__eve_BitmapTransformF(EVEHAL(self), v);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_2(bitmaptransformf_obj, _bitmaptransformf);

//|     def BlendFunc(self, src: int, dst: int) -> None:
//|         """Set pixel arithmetic
//|
//|         :param int src: specifies how the source blending factor is computed.  One of ``ZERO``, ``ONE``, ``SRC_ALPHA``, ``DST_ALPHA``, ``ONE_MINUS_SRC_ALPHA`` or ``ONE_MINUS_DST_ALPHA``. Range 0-7. The initial value is SRC_ALPHA(2)
//|         :param int dst: specifies how the destination blending factor is computed, one of the same constants as **src**. Range 0-7. The initial value is ONE_MINUS_SRC_ALPHA(4)
//|
//|         These values are part of the graphics context and are saved and restored by :meth:`SaveContext` and :meth:`RestoreContext`.
//|         """
//|         ...
//|


//|     def Call(self, dest: int) -> None:
//|         """Execute a sequence of commands at another location in the display list
//|
//|         :param int dest: display list address. Range 0-65535"""
//|         ...
//|


//|     def Cell(self, cell: int) -> None:
//|         """Set the bitmap cell number for the vertex2f command
//|
//|         :param int cell: bitmap cell number. Range 0-127. The initial value is 0
//|
//|         This value is part of the graphics context and is saved and restored by :meth:`SaveContext` and :meth:`RestoreContext`.
//|         """
//|         ...
//|


//|     def ClearColorA(self, alpha: int) -> None:
//|         """Set clear value for the alpha channel
//|
//|         :param int alpha: alpha value used when the color buffer is cleared. Range 0-255. The initial value is 0
//|
//|         This value is part of the graphics context and is saved and restored by :meth:`SaveContext` and :meth:`RestoreContext`.
//|         """
//|         ...
//|


//|     def ClearColorRGB(self, red: int, green: int, blue: int) -> None:
//|         """Set clear values for red, green and blue channels
//|
//|         :param int red: red value used when the color buffer is cleared. Range 0-255. The initial value is 0
//|         :param int green: green value used when the color buffer is cleared. Range 0-255. The initial value is 0
//|         :param int blue: blue value used when the color buffer is cleared. Range 0-255. The initial value is 0
//|
//|         These values are part of the graphics context and are saved and restored by :meth:`SaveContext` and :meth:`RestoreContext`.
//|         """
//|         ...
//|


//|     def Clear(self, c: int, s: int, t: int) -> None:
//|         """Clear buffers to preset values
//|
//|         :param int c: clear color buffer. Range 0-1
//|         :param int s: clear stencil buffer. Range 0-1
//|         :param int t: clear tag buffer. Range 0-1"""
//|         ...
//|


//|     def ClearStencil(self, s: int) -> None:
//|         """Set clear value for the stencil buffer
//|
//|         :param int s: value used when the stencil buffer is cleared. Range 0-255. The initial value is 0
//|
//|         This value is part of the graphics context and is saved and restored by :meth:`SaveContext` and :meth:`RestoreContext`.
//|         """
//|         ...
//|


//|     def ClearTag(self, s: int) -> None:
//|         """Set clear value for the tag buffer
//|
//|         :param int s: value used when the tag buffer is cleared. Range 0-255. The initial value is 0
//|
//|         This value is part of the graphics context and is saved and restored by :meth:`SaveContext` and :meth:`RestoreContext`.
//|         """
//|


//|     def ColorA(self, alpha: int) -> None:
//|         """Set the current color alpha
//|
//|         :param int alpha: alpha for the current color. Range 0-255. The initial value is 255
//|
//|         This value is part of the graphics context and is saved and restored by :meth:`SaveContext` and :meth:`RestoreContext`.
//|         """
//|         ...
//|


//|     def ColorMask(self, r: int, g: int, b: int, a: int) -> None:
//|         """Enable and disable writing of frame buffer color components
//|
//|         :param int r: allow updates to the frame buffer red component. Range 0-1. The initial value is 1
//|         :param int g: allow updates to the frame buffer green component. Range 0-1. The initial value is 1
//|         :param int b: allow updates to the frame buffer blue component. Range 0-1. The initial value is 1
//|         :param int a: allow updates to the frame buffer alpha component. Range 0-1. The initial value is 1
//|
//|         These values are part of the graphics context and are saved and restored by :meth:`SaveContext` and :meth:`RestoreContext`.
//|         """
//|         ...
//|


//|     def ColorRGB(self, red: int, green: int, blue: int) -> None:
//|         """Set the drawing color
//|
//|         :param int red: red value for the current color. Range 0-255. The initial value is 255
//|         :param int green: green for the current color. Range 0-255. The initial value is 255
//|         :param int blue: blue for the current color. Range 0-255. The initial value is 255
//|
//|         These values are part of the graphics context and are saved and restored by :meth:`SaveContext` and :meth:`RestoreContext`.
//|         """
//|         ...
//|


//|     def Display(self) -> None:
//|         """End the display list"""
//|         ...
//|


//|     def End(self) -> None:
//|         """End drawing a graphics primitive
//|
//|         :meth:`Vertex2ii` and :meth:`Vertex2f` calls are ignored until the next :meth:`Begin`.
//|         """
//|         ...
//|


//|     def Jump(self, dest: int) -> None:
//|         """Execute commands at another location in the display list
//|
//|         :param int dest: display list address. Range 0-65535"""
//|         ...
//|


//|     def Macro(self, m: int) -> None:
//|         """Execute a single command from a macro register
//|
//|         :param int m: macro register to read. Range 0-1"""
//|         ...
//|


//|     def Nop(self) -> None:
//|         """No operation"""
//|         ...
//|


//|     def PaletteSource(self, addr: int) -> None:
//|         """Set the base address of the palette
//|
//|         :param int addr: Address in graphics RAM, 2-byte aligned, low part.
//|
//|         This value is part of the graphics context and is saved and restored by :meth:`SaveContext` and :meth:`RestoreContext`.
//|         """
//|         ...
//|


//|     def PaletteSourceH(self, addr: int) -> None:
//|         """Set the base address of the palette
//|
//|         :param int addr: Address in graphics RAM, 2-byte aligned, high part.
//|
//|         This value is part of the graphics context and is saved and restored by :meth:`SaveContext` and :meth:`RestoreContext`.
//|         """
//|         ...
//|


//|     def RestoreContext(self) -> None:
//|         """Restore the current graphics context from the context stack"""
//|         ...
//|


//|     def Return(self) -> None:
//|         """Return from a previous call command"""
//|         ...
//|


//|     def SaveContext(self) -> None:
//|         """Push the current graphics context on the context stack"""
//|         ...
//|


//|     def ScissorSize(self, width: int, height: int) -> None:
//|         """Set the size of the scissor clip rectangle
//|
//|         :param int width: The width of the scissor clip rectangle, in pixels. Range 0-4095. The initial value is hsize
//|         :param int height: The height of the scissor clip rectangle, in pixels. Range 0-4095. The initial value is 2048
//|
//|         These values are part of the graphics context and are saved and restored by :meth:`SaveContext` and :meth:`RestoreContext`.
//|         """
//|         ...
//|


//|     def ScissorXY(self, x: int, y: int) -> None:
//|         """Set the top left corner of the scissor clip rectangle
//|
//|         :param int x: The :math:`x` coordinate of the scissor clip rectangle, in pixels. Range 0-2047. The initial value is 0
//|         :param int y: The :math:`y` coordinate of the scissor clip rectangle, in pixels. Range 0-2047. The initial value is 0
//|
//|         These values are part of the graphics context and are saved and restored by :meth:`SaveContext` and :meth:`RestoreContext`.
//|         """
//|         ...
//|


//|     def StencilFunc(self, func: int, ref: int, mask: int) -> None:
//|         """Set function and reference value for stencil testing
//|
//|         :param int func: specifies the test function, one of ``NEVER``, ``LESS``, ``LEQUAL``, ``GREATER``, ``GEQUAL``, ``EQUAL``, ``NOTEQUAL``, or ``ALWAYS``. Range 0-7. The initial value is ALWAYS(7)
//|         :param int ref: specifies the reference value for the stencil test. Range 0-255. The initial value is 0
//|         :param int mask: specifies a mask that is ANDed with the reference value and the stored stencil value. Range 0-255. The initial value is 255
//|
//|         These values are part of the graphics context and are saved and restored by :meth:`SaveContext` and :meth:`RestoreContext`.
//|         """
//|         ...
//|


//|     def StencilMask(self, mask: int) -> None:
//|         """Control the writing of individual bits in the stencil planes
//|
//|         :param int mask: the mask used to enable writing stencil bits. Range 0-255. The initial value is 255
//|
//|         This value is part of the graphics context and is saved and restored by :meth:`SaveContext` and :meth:`RestoreContext`.
//|         """
//|         ...
//|


//|     def StencilOp(self, sfail: int, spass: int) -> None:
//|         """Set stencil test actions
//|
//|         :param int sfail: specifies the action to take when the stencil test fails, one of ``KEEP``, ``ZERO``, ``REPLACE``, ``INCR``, ``INCR_WRAP``, ``DECR``, ``DECR_WRAP``, and ``INVERT``. Range 0-7. The initial value is KEEP(1)
//|         :param int spass: specifies the action to take when the stencil test passes, one of the same constants as **sfail**. Range 0-7. The initial value is KEEP(1)
//|
//|         These values are part of the graphics context and are saved and restored by :meth:`SaveContext` and :meth:`RestoreContext`.
//|         """
//|         ...
//|


//|     def TagMask(self, mask: int) -> None:
//|         """Control the writing of the tag buffer
//|
//|         :param int mask: allow updates to the tag buffer. Range 0-1. The initial value is 1
//|
//|         This value is part of the graphics context and is saved and restored by :meth:`SaveContext` and :meth:`RestoreContext`.
//|         """
//|         ...
//|


//|     def Tag(self, s: int) -> None:
//|         """Set the current tag value
//|
//|         :param int s: tag value. Range 0-255. The initial value is 255
//|
//|         This value is part of the graphics context and is saved and restored by :meth:`SaveContext` and :meth:`RestoreContext`.
//|         """
//|         ...
//|


static mp_obj_t _vertexformat(mp_obj_t self, mp_obj_t a0) {
    uint32_t frac = mp_obj_get_int_truncated(a0);
    common_hal__eve_VertexFormat(EVEHAL(self), frac);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_2(vertexformat_obj, _vertexformat);

//|     def Vertex2ii(self, x: int, y: int, handle: int, cell: int) -> None:
//|         """:param int x: x-coordinate in pixels. Range 0-511
//|         :param int y: y-coordinate in pixels. Range 0-511
//|         :param int handle: bitmap handle. Range 0-31
//|         :param int cell: cell number. Range 0-127
//|
//|         This method is an alternative to :meth:`Vertex2f`."""
//|         ...
//|


// Most display list commands only pack integer arguments into one 32-bit word:
// an opcode in the top bits, then one bit field per argument. Instead of a
// function for each of them, each such command is an eve_cmd_obj_t that
// describes its word, and eve_cmd_call() builds the word from that description.
// Commands that take floats or need extra logic keep their own functions above.
typedef struct {
    mp_obj_base_t base;
    uint8_t op;         // bits 24-31 of the word
    uint8_t n_min;      // number of arguments, not counting self
    uint8_t n_max;
    uint8_t dflt;       // value of an argument that is not given
    uint8_t top;        // the first field ends below this bit
    uint8_t shift[5];   // where each field starts; it ends where the one before starts
} eve_cmd_obj_t;

// Called as a bound method: args[0] is the _EVE object, args[1..] are the
// command arguments. Fields are filled from the top down. Each field runs from
// its shift up to the start of the field before it (or to top for the first one),
// and an argument is masked to that width. Arguments not given use dflt.
// For example ColorRGB(r, g, b) has top 24 and shifts 16, 8, 0:
// r goes to bits 16-23, g to bits 8-15, b to bits 0-7.
static mp_obj_t eve_cmd_call(mp_obj_t self_in, size_t n_args, size_t n_kw, const mp_obj_t *args) {
    const eve_cmd_obj_t *cmd = MP_OBJ_TO_PTR(self_in);
    mp_arg_check_num(n_args, n_kw, cmd->n_min + 1, cmd->n_max + 1, false);
    mp_obj__EVE_t *self = MP_OBJ_TO_PTR(mp_obj_cast_to_native_base(args[0], &_EVE_type));
    if (self == NULL) {
        mp_raise_TypeError_varg(MP_ERROR_TEXT("%q must be of type %q, not %q"),
            MP_QSTR_self, MP_QSTR__EVE, mp_obj_get_type(args[0])->name);
    }
    uint32_t word = (uint32_t)cmd->op << 24;
    unsigned top = cmd->top;
    for (size_t i = 0; i < cmd->n_max; i++) {
        unsigned shift = cmd->shift[i];
        uint32_t v = (i + 1 < n_args) ? mp_obj_get_int_truncated(args[i + 1]) : cmd->dflt;
        word |= (v & ((1u << (top - shift)) - 1)) << shift;
        top = shift;
    }
    common_hal__eve_word(&self->_eve, word);
    return mp_const_none;
}

// MP_TYPE_FLAG_BINDS_SELF makes eve.Begin(...) pass eve as args[0], like a method.
static MP_DEFINE_CONST_OBJ_TYPE(
    eve_cmd_type,
    MP_QSTR_function,
    MP_TYPE_FLAG_BINDS_SELF,
    call, eve_cmd_call
    );

// EVE_CMD(name, opcode, min args, max args, default, top, shifts...)
// The opcode goes to bits 24-31; Vertex2ii uses 128 because its opcode is 2 << 30.
// The table below matches the EVE programming guide: e.g. BlendFunc has
// src in bits 3-5 and dst in bits 0-2, so top is 6 and the shifts are 3, 0.
#define EVE_CMD(name, op, n_min, n_max, dflt, top, ...) \
    static const eve_cmd_obj_t name##_obj = { { &eve_cmd_type }, op, n_min, n_max, dflt, top, { __VA_ARGS__ } }

EVE_CMD(alphafunc, 9, 2, 2, 0, 11, 8, 0);
EVE_CMD(begin, 31, 1, 1, 0, 4, 0);
EVE_CMD(bitmapextformat, 46, 1, 1, 0, 16, 0);
EVE_CMD(bitmaphandle, 5, 1, 1, 0, 6, 0);
EVE_CMD(bitmaplayouth, 40, 2, 2, 0, 4, 2, 0);
EVE_CMD(bitmaplayout, 7, 3, 3, 0, 24, 19, 9, 0);
EVE_CMD(bitmapsizeh, 41, 2, 2, 0, 4, 2, 0);
EVE_CMD(bitmapsize, 8, 5, 5, 0, 21, 20, 19, 18, 9, 0);
EVE_CMD(bitmapsource, 1, 1, 1, 0, 24, 0);
EVE_CMD(bitmapsourceh, 49, 1, 1, 0, 8, 0);
EVE_CMD(bitmapswizzle, 47, 4, 4, 0, 12, 9, 6, 3, 0);
EVE_CMD(blendfunc, 11, 2, 2, 0, 6, 3, 0);
EVE_CMD(call, 29, 1, 1, 0, 16, 0);
EVE_CMD(cell, 6, 1, 1, 0, 7, 0);
EVE_CMD(clearcolora, 15, 1, 1, 0, 8, 0);
EVE_CMD(clearcolorrgb, 2, 3, 3, 0, 24, 16, 8, 0);
EVE_CMD(clear, 38, 0, 3, 1, 3, 2, 1, 0);
EVE_CMD(clearstencil, 17, 1, 1, 0, 8, 0);
EVE_CMD(cleartag, 18, 1, 1, 0, 24, 0);
EVE_CMD(colora, 16, 1, 1, 0, 8, 0);
EVE_CMD(colormask, 32, 4, 4, 0, 4, 3, 2, 1, 0);
EVE_CMD(colorrgb, 4, 3, 3, 0, 24, 16, 8, 0);
EVE_CMD(display, 0, 0, 0, 0, 0, 0);
EVE_CMD(end, 33, 0, 0, 0, 0, 0);
EVE_CMD(jump, 30, 1, 1, 0, 16, 0);
EVE_CMD(macro, 37, 1, 1, 0, 1, 0);
EVE_CMD(nop, 45, 0, 0, 0, 0, 0);
EVE_CMD(palettesource, 42, 1, 1, 0, 24, 0);
EVE_CMD(palettesourceh, 50, 1, 1, 0, 8, 0);
EVE_CMD(region, 52, 3, 3, 0, 24, 18, 12, 0);
EVE_CMD(restorecontext, 35, 0, 0, 0, 0, 0);
EVE_CMD(return , 36, 0, 0, 0, 0, 0);
EVE_CMD(savecontext, 34, 0, 0, 0, 0, 0);
EVE_CMD(scissorsize, 28, 2, 2, 0, 24, 12, 0);
EVE_CMD(scissorxy, 27, 2, 2, 0, 22, 11, 0);
EVE_CMD(stencilfunc, 10, 3, 3, 0, 19, 16, 8, 0);
EVE_CMD(stencilmask, 19, 1, 1, 0, 8, 0);
EVE_CMD(stencilop, 12, 2, 2, 0, 6, 3, 0);
EVE_CMD(tagmask, 20, 1, 1, 0, 1, 0);
EVE_CMD(tag, 3, 1, 1, 0, 24, 0);
EVE_CMD(vertex2ii, 128, 2, 4, 0, 30, 21, 12, 7, 0);

#define ROM_DECLS \
    { MP_ROM_QSTR(MP_QSTR_AlphaFunc), MP_ROM_PTR(&alphafunc_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_Begin), MP_ROM_PTR(&begin_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_BitmapExtFormat), MP_ROM_PTR(&bitmapextformat_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_BitmapHandle), MP_ROM_PTR(&bitmaphandle_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_BitmapLayoutH), MP_ROM_PTR(&bitmaplayouth_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_BitmapLayout), MP_ROM_PTR(&bitmaplayout_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_BitmapSizeH), MP_ROM_PTR(&bitmapsizeh_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_BitmapSize), MP_ROM_PTR(&bitmapsize_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_BitmapSource), MP_ROM_PTR(&bitmapsource_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_BitmapSourceH), MP_ROM_PTR(&bitmapsourceh_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_BitmapSwizzle), MP_ROM_PTR(&bitmapswizzle_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_BitmapTransformA), MP_ROM_PTR(&bitmaptransforma_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_BitmapTransformB), MP_ROM_PTR(&bitmaptransformb_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_BitmapTransformC), MP_ROM_PTR(&bitmaptransformc_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_BitmapTransformD), MP_ROM_PTR(&bitmaptransformd_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_BitmapTransformE), MP_ROM_PTR(&bitmaptransforme_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_BitmapTransformF), MP_ROM_PTR(&bitmaptransformf_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_BlendFunc), MP_ROM_PTR(&blendfunc_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_Call), MP_ROM_PTR(&call_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_Cell), MP_ROM_PTR(&cell_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_ClearColorA), MP_ROM_PTR(&clearcolora_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_ClearColorRGB), MP_ROM_PTR(&clearcolorrgb_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_Clear), MP_ROM_PTR(&clear_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_ClearStencil), MP_ROM_PTR(&clearstencil_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_ClearTag), MP_ROM_PTR(&cleartag_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_ColorA), MP_ROM_PTR(&colora_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_ColorMask), MP_ROM_PTR(&colormask_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_ColorRGB), MP_ROM_PTR(&colorrgb_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_Display), MP_ROM_PTR(&display_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_End), MP_ROM_PTR(&end_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_Jump), MP_ROM_PTR(&jump_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_LineWidth), MP_ROM_PTR(&linewidth_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_Macro), MP_ROM_PTR(&macro_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_Nop), MP_ROM_PTR(&nop_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_PaletteSource), MP_ROM_PTR(&palettesource_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_PaletteSourceH), MP_ROM_PTR(&palettesourceh_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_PointSize), MP_ROM_PTR(&pointsize_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_Region), MP_ROM_PTR(&region_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_RestoreContext), MP_ROM_PTR(&restorecontext_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_Return), MP_ROM_PTR(&return_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_SaveContext), MP_ROM_PTR(&savecontext_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_ScissorSize), MP_ROM_PTR(&scissorsize_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_ScissorXY), MP_ROM_PTR(&scissorxy_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_StencilFunc), MP_ROM_PTR(&stencilfunc_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_StencilMask), MP_ROM_PTR(&stencilmask_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_StencilOp), MP_ROM_PTR(&stencilop_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_TagMask), MP_ROM_PTR(&tagmask_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_Tag), MP_ROM_PTR(&tag_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_VertexTranslateX), MP_ROM_PTR(&vertextranslatex_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_VertexTranslateY), MP_ROM_PTR(&vertextranslatey_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_VertexFormat), MP_ROM_PTR(&vertexformat_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_Vertex2ii), MP_ROM_PTR(&vertex2ii_obj) }

// }

#if CIRCUITPY_ULAB
static bool is_vector(mp_obj_t a) {
    if (!mp_obj_is_type(a, &ulab_ndarray_type)) {
        return false;
    }
    ndarray_obj_t *ndarray = MP_OBJ_TO_PTR(a);
    if (!ndarray_is_dense(ndarray)) {
        mp_raise_TypeError(MP_ERROR_TEXT("input must be an ndarray"));
    }
    return true;
}
#endif

// Hand-written functions {

//|     def Vertex2f(self, b: float) -> None:
//|         """Draw a point.
//|
//|         :param float x: pixel x-coordinate
//|         :param float y: pixel y-coordinate"""
//|         ...
//|
static mp_obj_t _vertex2f(mp_obj_t self, mp_obj_t a0, mp_obj_t a1) {
    #if CIRCUITPY_ULAB
    if (is_vector(a0) && is_vector(a1)) {
        ndarray_obj_t *v0 = MP_OBJ_TO_PTR(a0);
        ndarray_obj_t *v1 = MP_OBJ_TO_PTR(a1);
        mp_float_t *p0 = (mp_float_t *)v0->array;
        mp_float_t *p1 = (mp_float_t *)v1->array;
        for (size_t i = 0; i < v0->len; i++, p0++, p1++) {
            common_hal__eve_Vertex2f(EVEHAL(self), *p0, *p1);
        }
        return mp_const_none;
    }
    #endif
    mp_float_t x = mp_obj_get_float(a0);
    mp_float_t y = mp_obj_get_float(a1);
    common_hal__eve_Vertex2f(EVEHAL(self), x, y);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_3(vertex2f_obj, _vertex2f);

//|     def LineWidth(self, width: float) -> None:
//|         """Set the width of rasterized lines
//|
//|         :param float width: line width in pixels. Range 0-511. The initial value is 1
//|
//|         This value is part of the graphics context and is saved and restored by :meth:`SaveContext` and :meth:`RestoreContext`.
//|         """
//|         ...
//|

static mp_obj_t _linewidth(mp_obj_t self, mp_obj_t a0) {
    mp_float_t width = mp_obj_get_float(a0);
    common_hal__eve_LineWidth(EVEHAL(self), width);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_2(linewidth_obj, _linewidth);

//|     def PointSize(self, size: float) -> None:
//|         """Set the diameter of rasterized points
//|
//|         :param float size: point diameter in pixels. Range 0-1023. The initial value is 1
//|
//|         This value is part of the graphics context and is saved and restored by :meth:`SaveContext` and :meth:`RestoreContext`.
//|         """
//|         ...
//|

static mp_obj_t _pointsize(mp_obj_t self, mp_obj_t a0) {
    mp_float_t size = mp_obj_get_float(a0);
    common_hal__eve_PointSize(EVEHAL(self), size);
    return mp_const_none;
}

static MP_DEFINE_CONST_FUN_OBJ_2(pointsize_obj, _pointsize);

//|     def Region(self, y: int, h: int, dest: int) -> None:
//|         """Specify a cull region in the display list
//|
//|         :param int y: Starting Y band in the render buffer. Range 0-63
//|         :param int h: Y height in the render buffer. Range 0-63
//|         :param int dest: destination address in the display list if the raster is outside the region
//|
//|         """
//|         ...
//|


//|     def VertexTranslateX(self, x: float) -> None:
//|         """Set the vertex transformation's x translation component
//|
//|         :param float x: signed x-coordinate in pixels. Range ±4095. The initial value is 0
//|
//|         This value is part of the graphics context and is saved and restored by :meth:`SaveContext` and :meth:`RestoreContext`.
//|         """
//|         ...
//|

static mp_obj_t _vertextranslatex(mp_obj_t self, mp_obj_t a0) {
    mp_float_t x = mp_obj_get_float(a0);
    common_hal__eve_VertexTranslateX(EVEHAL(self), x);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_2(vertextranslatex_obj, _vertextranslatex);

//|     def VertexTranslateY(self, y: float) -> None:
//|         """Set the vertex transformation's y translation component
//|
//|         :param float y: signed y-coordinate in pixels. Range ±4095. The initial value is 0
//|
//|         This value is part of the graphics context and is saved and restored by :meth:`SaveContext` and :meth:`RestoreContext`.
//|         """
//|         ...
//|


static mp_obj_t _vertextranslatey(mp_obj_t self, mp_obj_t a0) {
    mp_float_t y = mp_obj_get_float(a0);
    common_hal__eve_VertexTranslateY(EVEHAL(self), y);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_2(vertextranslatey_obj, _vertextranslatey);

//|     def VertexFormat(self, frac: int) -> None:
//|         """Set the precision of vertex2f coordinates
//|
//|         :param int frac: Number of fractional bits in X,Y coordinates, 0-4. Range 0-7. The initial value is 4
//|
//|         This value is part of the graphics context and is saved and restored by :meth:`SaveContext` and :meth:`RestoreContext`.
//|         """
//|         ...
//|

// }

// Append an object x to the FIFO
#define ADD_X(self, x) \
    common_hal__eve_add(EVEHAL(self), sizeof(x), &(x));

//|     def cmd0(self, n: int) -> None:
//|         """Append the command word n to the FIFO
//|
//|         :param int n: The command code
//|
//|         This method is used by the ``eve`` module to efficiently add
//|         commands to the FIFO."""
//|         ...
//|

static mp_obj_t _cmd0(mp_obj_t self, mp_obj_t n) {
    uint32_t code = 0xffffff00 | mp_obj_get_int_truncated(n);
    ADD_X(self, code);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_2(cmd0_obj, _cmd0);

//|     def cmd(self, n: int, fmt: str, args: Tuple[str, ...]) -> None:
//|         """Append a command packet to the FIFO.
//|
//|         :param int n: The command code
//|         :param str fmt: The command format `struct` layout
//|         :param args: The command's arguments
//|         :type args: tuple(str, ...)
//|
//|         Supported format codes: h, H, i, I.
//|
//|         This method is used by the ``eve`` module to efficiently add
//|         commands to the FIFO."""
//|         ...
//|
//|
static mp_obj_t _cmd(size_t n_args, const mp_obj_t *args) {
    mp_obj_t self = args[0];
    mp_obj_t num = args[1];
    mp_buffer_info_t fmt;
    mp_get_buffer_raise(args[2], &fmt, MP_BUFFER_READ);
    size_t len;
    mp_obj_t *items;
    mp_obj_tuple_get(args[3], &len, &items);

    // Count how many 32-bit words required
    size_t n = 0;
    for (size_t i = 0; i < fmt.len; n++) {
        switch (((char *)fmt.buf)[i]) {
            case 'I':
            case 'i':
                i += 1;
                break;
            case 'H':
            case 'h':
                i += 2;
                break;
            default:
                break;
        }
    }

    uint32_t buf[16];
    uint32_t *p = buf;
    *p++ = 0xffffff00 | mp_obj_get_int_truncated(num);
    mp_obj_t *a = items;
    uint32_t lo;

    for (size_t i = 0; i < fmt.len;) {
        switch (((char *)fmt.buf)[i]) {
            case 'I':
            case 'i':
                *p++ = mp_obj_get_int_truncated(*a++);
                i += 1;
                break;
            case 'H':
            case 'h':
                lo = mp_obj_get_int_truncated(*a++) & 0xffff;
                *p++ = lo | (mp_obj_get_int_truncated(*a++) << 16);
                i += 2;
                break;
            default:
                break;
        }
    }

    common_hal__eve_add(EVEHAL(self), sizeof(uint32_t) * (1 + n), buf);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(cmd_obj, 4, 4, _cmd);

static const mp_rom_map_elem_t _EVE_locals_dict_table[] = {
    { MP_ROM_QSTR(MP_QSTR_register), MP_ROM_PTR(&register_obj) },
    { MP_ROM_QSTR(MP_QSTR_setmodel), MP_ROM_PTR(&setmodel_obj) },
    { MP_ROM_QSTR(MP_QSTR_cc), MP_ROM_PTR(&cc_obj) },
    { MP_ROM_QSTR(MP_QSTR_flush), MP_ROM_PTR(&flush_obj) },
    { MP_ROM_QSTR(MP_QSTR_Vertex2f), MP_ROM_PTR(&vertex2f_obj) },
    { MP_ROM_QSTR(MP_QSTR_cmd), MP_ROM_PTR(&cmd_obj) },
    { MP_ROM_QSTR(MP_QSTR_cmd0), MP_ROM_PTR(&cmd0_obj) },
    ROM_DECLS
};
static MP_DEFINE_CONST_DICT(_EVE_locals_dict, _EVE_locals_dict_table);

static mp_obj_t _EVE_make_new(const mp_obj_type_t *type, size_t n_args, size_t n_kw, const mp_obj_t *args) {
    // mp_arg_check_num(n_args, kw_args, 1, 1, false);
    mp_obj__EVE_t *o = mp_obj_malloc(mp_obj__EVE_t, &_EVE_type);
    o->_eve.n = 0;
    o->_eve.vscale = 16;
    o->_eve.model = 0;  // default is legacy behavior
    return MP_OBJ_FROM_PTR(o);
}

static MP_DEFINE_CONST_OBJ_TYPE(
    _EVE_type,
    MP_QSTR__EVE,
    MP_TYPE_FLAG_NONE,
    make_new, _EVE_make_new,
    locals_dict, &_EVE_locals_dict
    );

static const mp_rom_map_elem_t mp_module__eve_globals_table[] = {
    { MP_ROM_QSTR(MP_QSTR___name__), MP_ROM_QSTR(MP_QSTR__eve) },
    { MP_ROM_QSTR(MP_QSTR__EVE), MP_OBJ_FROM_PTR(&_EVE_type) },
};

static MP_DEFINE_CONST_DICT(mp_module__eve_globals, mp_module__eve_globals_table);

const mp_obj_module_t _eve_module = {
    .base = { &mp_type_module },
    .globals = (mp_obj_dict_t *)&mp_module__eve_globals,
};

MP_REGISTER_MODULE(MP_QSTR__eve, _eve_module);
