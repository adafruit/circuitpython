// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2019 Scott Shawcroft for Adafruit Industries
//
// SPDX-License-Identifier: MIT

#include "shared-bindings/epaperdisplay/EPaperDisplay.h"

#include <stdint.h>

#include "shared/runtime/context_manager_helpers.h"
#include "py/binary.h"
#include "py/objproperty.h"
#include "py/objtype.h"
#include "py/runtime.h"
#include "shared-bindings/displayio/__init__.h"
#include "shared-bindings/displayio/Group.h"
#include "shared-bindings/microcontroller/Pin.h"
#include "shared-bindings/util.h"
#include "shared-module/displayio/__init__.h"
#include "shared-module/displayio/bus_core.h"

//| from busdisplay import _DisplayBus
//|
//|
//| class EPaperDisplay:
//|     """Manage updating an epaper display over a display bus
//|
//|     This initializes an epaper display and connects it into CircuitPython. Unlike other
//|     objects in CircuitPython, an EPaperDisplay stays active after your code finishes if it is
//|     `supervisor.runtime.display <supervisor.Runtime.display>`, so that CircuitPython can use it. Otherwise, it is released
//|     when your code finishes.
//|
//|     Most people should not use this class directly. Use a specific display driver instead that will
//|     contain the startup and shutdown sequences at minimum.
//|     """
//|
//|     def __init__(
//|         self,
//|         display_bus: _DisplayBus,
//|         start_sequence: ReadableBuffer,
//|         stop_sequence: ReadableBuffer,
//|         *,
//|         width: int,
//|         height: int,
//|         ram_width: int,
//|         ram_height: int,
//|         colstart: int = 0,
//|         rowstart: int = 0,
//|         rotation: int = 0,
//|         set_column_window_command: Optional[int] = None,
//|         set_row_window_command: Optional[int] = None,
//|         set_current_column_command: Optional[int] = None,
//|         set_current_row_command: Optional[int] = None,
//|         write_black_ram_command: int,
//|         black_bits_inverted: bool = False,
//|         write_color_ram_command: Optional[int] = None,
//|         color_bits_inverted: bool = False,
//|         write_previous_ram_command: Optional[int] = None,
//|         highlight_color: int = 0x000000,
//|         highlight_color2: int = 0x000000,
//|         refresh_display_command: Union[int, circuitpython_typing.ReadableBuffer],
//|         refresh_time: float = 40,
//|         busy_pin: Optional[microcontroller.Pin] = None,
//|         busy_state: bool = True,
//|         seconds_per_frame: float = 180,
//|         always_toggle_chip_select: bool = False,
//|         grayscale: bool = False,
//|         advanced_color_epaper: bool = False,
//|         spectra6: bool = False,
//|         two_byte_sequence_length: bool = False,
//|         start_up_time: float = 0,
//|         address_little_endian: bool = False,
//|         lag_frames: int = 0,
//|         clean_sequence: Optional[ReadableBuffer] = None,
//|     ) -> None:
//|         """Create an EPaperDisplay object on the given display bus (`fourwire.FourWire` or `paralleldisplaybus.ParallelBus`).
//|
//|         The ``start_sequence`` and ``stop_sequence`` are bitpacked to minimize the ram impact. Every
//|         command begins with a command byte followed by a byte to determine the parameter count and
//|         delay. When the top bit of the second byte is 1 (0x80), a delay will occur after the command
//|         parameters are sent. The remaining 7 bits are the parameter count excluding any delay
//|         byte. The bytes following are the parameters. When the delay bit is set, a single byte after
//|         the parameters specifies the delay duration in milliseconds. The value 0xff will lead to an
//|         extra long 500 ms delay instead of 255 ms. The next byte will begin a new command definition.
//|
//|         Command sequence buffers may be used directly. Do not modify or resize them
//|         while the display is using them.
//|
//|         To drive the display fast, set ``lag_frames`` to at least 1. Each frame is then compared
//|         against a reference frame ``lag_frames`` refreshes back, kept in the RAM that
//|         ``write_previous_ram_command`` writes, and only pixels that differ are driven. The
//|         ``start_sequence`` must load a LUT with a short period that nudges a pixel one step toward
//|         its current value when the two RAMs differ and doesn't drive it when they match. The LUT period sets the refresh rate: shorter is faster.
//|         ``lag_frames`` sets how many nudges each change gets. For example, with ``lag_frames`` = 5,
//|         a white pixel that changes to black is driven toward black for 5 refreshes, until the change
//|         reaches the reference frame.
//|
//|         ``lag_frames`` > 0 stores that many frames, ``lag_frames * width * height / 8`` bytes outside
//|         the VM heap, until the display is released. Each refresh sends the current frame and the
//|         reference frame, but only inside the union of the stored frames' dirty boxes. ``refresh()``
//|         returns as soon as the update starts, so poll ``busy`` before the next one. If the image stops
//|         changing, call ``refresh()`` ``lag_frames`` more times to finish the drive. The display is
//|         reset and sent the ``start_sequence`` only before the first refresh, and the ``stop_sequence``
//|         when it is released.
//|
//|         Fast updates need ``write_previous_ram_command``, ``busy_pin``, ``clean_sequence``, a non-empty
//|         ``stop_sequence``, the window commands and a monochrome display. Not available on boards
//|         without fast e-paper support.
//|
//|         .. warning:: ``lag_frames`` and ``write_previous_ram_command`` allow updates much faster than panel makers'
//|            limits on refresh rate. Fast updates need a balanced waveform, and long-term wear on the panel
//|            is unknown.
//|
//|         :param display_bus: The bus that the display is connected to
//|         :type _DisplayBus: fourwire.FourWire or paralleldisplaybus.ParallelBus
//|         :param ~circuitpython_typing.ReadableBuffer start_sequence: Byte-packed command sequence.
//|         :param ~circuitpython_typing.ReadableBuffer stop_sequence: Byte-packed command sequence.
//|         :param int width: Width in pixels
//|         :param int height: Height in pixels
//|         :param int ram_width: RAM width in pixels
//|         :param int ram_height: RAM height in pixels
//|         :param int colstart: The index if the first visible column
//|         :param int rowstart: The index if the first visible row
//|         :param int rotation: The rotation of the display in degrees clockwise. Must be in 90 degree increments (0, 90, 180, 270)
//|         :param int set_column_window_command: Command used to set the start and end columns to update
//|         :param int set_row_window_command: Command used so set the start and end rows to update
//|         :param int set_current_column_command: Command used to set the current column location
//|         :param int set_current_row_command: Command used to set the current row location
//|         :param int write_black_ram_command: Command used to write pixels values into the update region
//|         :param bool black_bits_inverted: True if 0 bits are used to show black pixels. Otherwise, 1 means to show black.
//|         :param int write_color_ram_command: Command used to write pixels values into the update region
//|         :param bool color_bits_inverted: True if 0 bits are used to show the color. Otherwise, 1 means to show color.
//|         :param int write_previous_ram_command: Command used to write the same pixel values again after each refresh,
//|           into the RAM the LUT pairs with the black RAM, such as the SSD1680 RAM 0x26. The LUT decides what each pair
//|           of bits does. It must treat this RAM as the previous image.
//|           When set, ``refresh()`` waits for the display to finish updating before it returns.
//|           Requires a non-empty ``stop_sequence``.
//|           Leave ``write_color_ram_command`` as None when it writes the same RAM, or it will overwrite the previous image.
//|           Not accepted on boards without fast e-paper support.
//|         :param int highlight_color: RGB888 of source color to highlight with third ePaper color.
//|         :param int highlight_color2: RGB888 of source color to highlight with fourth ePaper color.
//|         :param int refresh_display_command: Command used to start a display refresh. Single int or byte-packed command sequence
//|         :param float refresh_time: Time it takes to refresh the display before the stop_sequence should be sent. Ignored when busy_pin is provided.
//|         :param microcontroller.Pin busy_pin: Pin used to signify the display is busy
//|         :param bool busy_state: State of the busy pin when the display is busy
//|         :param float seconds_per_frame: Minimum number of seconds between screen refreshes
//|         :param bool always_toggle_chip_select: When True, chip select is toggled every byte
//|         :param bool grayscale: When true, the color ram is the low bit of 2-bit grayscale
//|         :param bool advanced_color_epaper: When true, the display is a 7-color advanced color epaper (ACeP)
//|         :param bool spectra6: When true, the display is a 6-color spectra6 epaper
//|         :param bool two_byte_sequence_length: When true, use two bytes to define sequence length
//|         :param float start_up_time: Time to wait after reset before sending commands
//|         :param bool address_little_endian: Send the least significant byte (not bit) of multi-byte addresses first. Ignored when ram is addressed with one byte
//|         :param int lag_frames: How many refreshes back the reference frame is, 0 to 32. 0, the
//|           default, turns fast updates off. More gives darker motion with more smear and uses more memory.
//|         :param ~circuitpython_typing.ReadableBuffer clean_sequence: Byte-packed commands for a full refresh, such as
//|           one using the waveform stored in the display, for use when both RAM planes are white. It runs before the
//|           first fast update. When the display is released or the code stops, the display finishes
//|           its drive, goes white and runs this and the ``stop_sequence``. Display drivers should provide it.
//|           It is only used with fast updates.
//|         """
//|         ...
//|
static mp_obj_t epaperdisplay_epaperdisplay_make_new(const mp_obj_type_t *type, size_t n_args, size_t n_kw, const mp_obj_t *all_args) {
    enum { ARG_display_bus, ARG_start_sequence, ARG_stop_sequence, ARG_width, ARG_height,
           ARG_ram_width, ARG_ram_height, ARG_colstart, ARG_rowstart, ARG_rotation,
           ARG_set_column_window_command, ARG_set_row_window_command, ARG_set_current_column_command,
           ARG_set_current_row_command, ARG_write_black_ram_command, ARG_black_bits_inverted,
           ARG_write_color_ram_command, ARG_color_bits_inverted, ARG_highlight_color, ARG_highlight_color2,
           ARG_refresh_display_command,  ARG_refresh_time, ARG_busy_pin, ARG_busy_state,
           ARG_seconds_per_frame, ARG_always_toggle_chip_select, ARG_grayscale, ARG_advanced_color_epaper, ARG_spectra6,
           ARG_two_byte_sequence_length, ARG_start_up_time, ARG_address_little_endian,
           #if CIRCUITPY_EPAPERDISPLAY_FAST
           ARG_write_previous_ram_command, ARG_lag_frames, ARG_clean_sequence,
           #endif
    };
    static const mp_arg_t allowed_args[] = {
        { MP_QSTR_display_bus, MP_ARG_REQUIRED | MP_ARG_OBJ },
        { MP_QSTR_start_sequence, MP_ARG_REQUIRED | MP_ARG_OBJ },
        { MP_QSTR_stop_sequence, MP_ARG_REQUIRED | MP_ARG_OBJ },
        { MP_QSTR_width, MP_ARG_INT | MP_ARG_KW_ONLY | MP_ARG_REQUIRED, },
        { MP_QSTR_height, MP_ARG_INT | MP_ARG_KW_ONLY | MP_ARG_REQUIRED, },
        { MP_QSTR_ram_width, MP_ARG_INT | MP_ARG_KW_ONLY | MP_ARG_REQUIRED, },
        { MP_QSTR_ram_height, MP_ARG_INT | MP_ARG_KW_ONLY | MP_ARG_REQUIRED, },
        { MP_QSTR_colstart, MP_ARG_INT | MP_ARG_KW_ONLY, {.u_int = 0} },
        { MP_QSTR_rowstart, MP_ARG_INT | MP_ARG_KW_ONLY, {.u_int = 0} },
        { MP_QSTR_rotation, MP_ARG_INT | MP_ARG_KW_ONLY, {.u_int = 0} },
        { MP_QSTR_set_column_window_command, MP_ARG_INT | MP_ARG_KW_ONLY, {.u_int = NO_COMMAND} },
        { MP_QSTR_set_row_window_command, MP_ARG_INT | MP_ARG_KW_ONLY, {.u_int = NO_COMMAND} },
        { MP_QSTR_set_current_column_command, MP_ARG_INT | MP_ARG_KW_ONLY, {.u_int = NO_COMMAND} },
        { MP_QSTR_set_current_row_command, MP_ARG_INT | MP_ARG_KW_ONLY, {.u_int = NO_COMMAND} },
        { MP_QSTR_write_black_ram_command, MP_ARG_INT | MP_ARG_REQUIRED },
        { MP_QSTR_black_bits_inverted, MP_ARG_BOOL | MP_ARG_KW_ONLY, {.u_bool = false} },
        { MP_QSTR_write_color_ram_command, MP_ARG_OBJ | MP_ARG_KW_ONLY, {.u_obj = mp_const_none} },
        { MP_QSTR_color_bits_inverted, MP_ARG_BOOL | MP_ARG_KW_ONLY, {.u_bool = false} },
        { MP_QSTR_highlight_color, MP_ARG_INT | MP_ARG_KW_ONLY, {.u_int = 0x000000} },
        { MP_QSTR_highlight_color2, MP_ARG_INT | MP_ARG_KW_ONLY, {.u_int = 0x000000} },
        { MP_QSTR_refresh_display_command, MP_ARG_OBJ | MP_ARG_REQUIRED },
        { MP_QSTR_refresh_time, MP_ARG_OBJ | MP_ARG_KW_ONLY, {.u_obj = MP_OBJ_NEW_SMALL_INT(40)} },
        { MP_QSTR_busy_pin, MP_ARG_OBJ | MP_ARG_KW_ONLY, {.u_obj = mp_const_none} },
        { MP_QSTR_busy_state, MP_ARG_BOOL | MP_ARG_KW_ONLY, {.u_bool = true} },
        { MP_QSTR_seconds_per_frame, MP_ARG_OBJ | MP_ARG_KW_ONLY, {.u_obj = MP_OBJ_NEW_SMALL_INT(180)} },
        { MP_QSTR_always_toggle_chip_select, MP_ARG_BOOL | MP_ARG_KW_ONLY, {.u_bool = false} },
        { MP_QSTR_grayscale, MP_ARG_BOOL | MP_ARG_KW_ONLY, {.u_bool = false} },
        { MP_QSTR_advanced_color_epaper, MP_ARG_BOOL | MP_ARG_KW_ONLY, {.u_bool = false} },
        { MP_QSTR_spectra6, MP_ARG_BOOL | MP_ARG_KW_ONLY, {.u_bool = false} },
        { MP_QSTR_two_byte_sequence_length, MP_ARG_BOOL | MP_ARG_KW_ONLY, {.u_bool = false} },
        { MP_QSTR_start_up_time, MP_ARG_OBJ | MP_ARG_KW_ONLY, {.u_obj = MP_OBJ_NEW_SMALL_INT(0)} },
        { MP_QSTR_address_little_endian, MP_ARG_BOOL | MP_ARG_KW_ONLY, {.u_bool = false} },
        #if CIRCUITPY_EPAPERDISPLAY_FAST
        { MP_QSTR_write_previous_ram_command, MP_ARG_OBJ | MP_ARG_KW_ONLY, {.u_obj = mp_const_none} },
        { MP_QSTR_lag_frames, MP_ARG_INT | MP_ARG_KW_ONLY, {.u_int = 0} },
        { MP_QSTR_clean_sequence, MP_ARG_OBJ | MP_ARG_KW_ONLY, {.u_obj = mp_const_none} },
        #endif
    };
    mp_arg_val_t args[MP_ARRAY_SIZE(allowed_args)];
    mp_arg_parse_all_kw_array(n_args, n_kw, all_args, MP_ARRAY_SIZE(allowed_args), allowed_args, args);

    mp_obj_t display_bus = args[ARG_display_bus].u_obj;

    mp_buffer_info_t start_bufinfo;
    mp_get_buffer_raise(args[ARG_start_sequence].u_obj, &start_bufinfo, MP_BUFFER_READ);
    mp_buffer_info_t stop_bufinfo;
    mp_get_buffer_raise(args[ARG_stop_sequence].u_obj, &stop_bufinfo, MP_BUFFER_READ);
    #if CIRCUITPY_EPAPERDISPLAY_FAST
    mp_int_t lag_frames = mp_arg_validate_int_range(args[ARG_lag_frames].u_int, 0, 32, MP_QSTR_lag_frames);
    bool fast = lag_frames > 0;
    // A reset can follow these displays' last RAM write, and SSD168x controllers only commit the
    // last byte when another command arrives.
    if (stop_bufinfo.len == 0 &&
        (fast || args[ARG_write_previous_ram_command].u_obj != mp_const_none)) {
        mp_arg_error_invalid(MP_QSTR_stop_sequence);
    }
    #endif


    const mcu_pin_obj_t *busy_pin = validate_obj_is_free_pin_or_none(args[ARG_busy_pin].u_obj, MP_QSTR_busy_pin);

    mp_int_t rotation = args[ARG_rotation].u_int;
    if (rotation % 90 != 0) {
        mp_raise_ValueError(MP_ERROR_TEXT("Display rotation must be in 90 degree increments"));
    }

    #if CIRCUITPY_EPAPERDISPLAY_FAST
    if (fast) {
        // Each one a driver can leave out by mistake names itself. The rest are the display type.
        qstr missing = MP_QSTRnull;
        if (args[ARG_busy_pin].u_obj == mp_const_none) {
            missing = MP_QSTR_busy_pin;
        } else if (args[ARG_clean_sequence].u_obj == mp_const_none) {
            missing = MP_QSTR_clean_sequence;
        } else if (args[ARG_write_previous_ram_command].u_obj == mp_const_none) {
            missing = MP_QSTR_write_previous_ram_command;
        } else if (args[ARG_set_column_window_command].u_int == NO_COMMAND) {
            missing = MP_QSTR_set_column_window_command;
        } else if (args[ARG_set_row_window_command].u_int == NO_COMMAND) {
            missing = MP_QSTR_set_row_window_command;
        } else if (args[ARG_write_color_ram_command].u_obj != mp_const_none ||
                   args[ARG_highlight_color].u_int != 0 || args[ARG_highlight_color2].u_int != 0 ||
                   args[ARG_grayscale].u_bool || args[ARG_advanced_color_epaper].u_bool ||
                   args[ARG_spectra6].u_bool) {
            missing = MP_QSTR_lag_frames;
        }
        if (missing != MP_QSTRnull) {
            mp_raise_ValueError_varg(MP_ERROR_TEXT("Invalid %q"), missing);
        }
    }
    #endif // CIRCUITPY_EPAPERDISPLAY_FAST

    displayio_display_bus_validate(display_bus);
    if (!mp_obj_is_true(display_bus)) {
        raise_deinited_error();
    }
    mp_obj_t native_bus = MP_OBJ_FROM_PTR(displayio_proxy_native(display_bus, mp_obj_get_type(display_bus)));

    mp_float_t refresh_time = mp_obj_get_float(args[ARG_refresh_time].u_obj);
    mp_float_t seconds_per_frame = mp_obj_get_float(args[ARG_seconds_per_frame].u_obj);
    mp_float_t start_up_time = mp_obj_get_float(args[ARG_start_up_time].u_obj);

    mp_int_t write_color_ram_command = NO_COMMAND;
    mp_int_t highlight_color = args[ARG_highlight_color].u_int;
    mp_int_t highlight_color2 = args[ARG_highlight_color2].u_int;
    if (args[ARG_write_color_ram_command].u_obj != mp_const_none) {
        write_color_ram_command = mp_obj_get_int(args[ARG_write_color_ram_command].u_obj);
    }
    #if CIRCUITPY_EPAPERDISPLAY_FAST
    mp_int_t write_previous_ram_command = NO_COMMAND;
    if (args[ARG_write_previous_ram_command].u_obj != mp_const_none) {
        write_previous_ram_command = mp_obj_get_int(args[ARG_write_previous_ram_command].u_obj);
    }
    #endif

    bool two_byte_sequence_length = args[ARG_two_byte_sequence_length].u_bool;

    mp_obj_t refresh_obj = args[ARG_refresh_display_command].u_obj;
    mp_buffer_info_t refresh_bufinfo;
    mp_int_t refresh_command;
    bool refresh_is_int = false;
    if (mp_obj_get_int_maybe(refresh_obj, &refresh_command)) {
        refresh_is_int = true;
    } else if (!mp_get_buffer(refresh_obj, &refresh_bufinfo, MP_BUFFER_READ)) {
        mp_raise_ValueError_varg(MP_ERROR_TEXT("Invalid %q"), MP_QSTR_refresh_display_command);
    }

    epaperdisplay_construct_args_t construct_args = {
        .bus = native_bus,
        .start_sequence = start_bufinfo.buf,
        .start_sequence_len = start_bufinfo.len,
        .start_up_time = start_up_time,
        .stop_sequence = stop_bufinfo.buf,
        .stop_sequence_len = stop_bufinfo.len,
        .width = args[ARG_width].u_int,
        .height = args[ARG_height].u_int,
        .ram_width = args[ARG_ram_width].u_int,
        .ram_height = args[ARG_ram_height].u_int,
        .colstart = args[ARG_colstart].u_int,
        .rowstart = args[ARG_rowstart].u_int,
        .rotation = rotation,
        .set_column_window_command = args[ARG_set_column_window_command].u_int,
        .set_row_window_command = args[ARG_set_row_window_command].u_int,
        .set_current_column_command = args[ARG_set_current_column_command].u_int,
        .set_current_row_command = args[ARG_set_current_row_command].u_int,
        .write_black_ram_command = args[ARG_write_black_ram_command].u_int,
        .black_bits_inverted = args[ARG_black_bits_inverted].u_bool,
        .write_color_ram_command = write_color_ram_command,
        .color_bits_inverted = args[ARG_color_bits_inverted].u_bool,
        .highlight_color = highlight_color,
        .highlight_color2 = highlight_color2,
        .refresh_time = refresh_time,
        .busy_pin = busy_pin,
        .busy_state = args[ARG_busy_state].u_bool,
        .seconds_per_frame = seconds_per_frame,
        .always_toggle_chip_select = args[ARG_always_toggle_chip_select].u_bool,
        .grayscale = args[ARG_grayscale].u_bool,
        .acep = args[ARG_advanced_color_epaper].u_bool,
        .spectra6 = args[ARG_spectra6].u_bool,
        .two_byte_sequence_length = two_byte_sequence_length,
        .address_little_endian = args[ARG_address_little_endian].u_bool,
        #if CIRCUITPY_EPAPERDISPLAY_FAST
        .write_previous_ram_command = write_previous_ram_command,
        .fast = fast,
        .lag_frames = lag_frames,
        #endif
    };
    #if CIRCUITPY_EPAPERDISPLAY_FAST
    mp_obj_t clean_obj = args[ARG_clean_sequence].u_obj;
    if (clean_obj != mp_const_none) {
        mp_buffer_info_t clean_bufinfo;
        mp_get_buffer_raise(clean_obj, &clean_bufinfo, MP_BUFFER_READ);
        construct_args.clean_sequence = clean_bufinfo.buf;
        construct_args.clean_sequence_len = clean_bufinfo.len;
    }
    #endif

    epaperdisplay_epaperdisplay_obj_t *self = displayio_native_init(NULL, &epaperdisplay_epaperdisplay_type, sizeof(*self), native_bus, false);
    if (refresh_is_int) {
        self->epaper.refresh_command[0] = refresh_command;
        construct_args.refresh_sequence = self->epaper.refresh_command;
        construct_args.refresh_sequence_len = two_byte_sequence_length ? 3 : 2;
    } else {
        construct_args.refresh_sequence = refresh_bufinfo.buf;
        construct_args.refresh_sequence_len = refresh_bufinfo.len;
    }
    common_hal_epaperdisplay_epaperdisplay_construct(self, &construct_args);
    return displayio_register(MP_OBJ_FROM_PTR(self));
}

// Helper to ensure we have the native super class instead of a subclass.
// Raises if the display has been released.
static epaperdisplay_epaperdisplay_obj_t *native_display(mp_obj_t display_obj) {
    return displayio_proxy_native(display_obj, &epaperdisplay_epaperdisplay_type);
}

static void check_for_deinit(epaperdisplay_epaperdisplay_obj_t *self) {
    if (common_hal_epaperdisplay_epaperdisplay_is_deinited(self)) {
        raise_deinited_error();
    }
}

//|     def deinit(self) -> None:
//|         """Release the display and its display bus, so their pins can be used again.
//|         The display bus is not released if another display still uses it.
//|         A `busio.SPI` or `busio.I2C` object that you passed to the display bus is not deinitialized.
//|
//|         If a refresh is in progress, this waits for it to finish, which may take seconds.
//|         If the display uses ``lag_frames`` and can't get its bus, this waits up to 30 seconds
//|         for the panel and bus before continuing. It does not raise.
//|
//|         To release a built-in display, or a display kept from an earlier run,
//|         use ``supervisor.runtime.display.deinit()``.
//|         """
//|         ...
//|
static mp_obj_t epaperdisplay_epaperdisplay_obj_deinit(mp_obj_t self_in) {
    mp_obj_t native = displayio_native_obj(self_in, &epaperdisplay_epaperdisplay_type);
    if (native != MP_OBJ_NULL) {
        displayio_display_deinit(native);
    }
    return mp_const_none;
}
MP_DEFINE_CONST_FUN_OBJ_1(epaperdisplay_epaperdisplay_deinit_obj, epaperdisplay_epaperdisplay_obj_deinit);

static mp_obj_t epaperdisplay_epaperdisplay_obj___del__(mp_obj_t self_in) {
    displayio_display_finalise(MP_OBJ_TO_PTR(self_in));
    return mp_const_none;
}
MP_DEFINE_CONST_FUN_OBJ_1(epaperdisplay_epaperdisplay___del___obj, epaperdisplay_epaperdisplay_obj___del__);

// Undocumented show() implementation with a friendly error message.
static mp_obj_t epaperdisplay_epaperdisplay_obj_show(mp_obj_t self_in, mp_obj_t group_in) {
    mp_raise_AttributeError(MP_ERROR_TEXT(".show(x) removed. Use .root_group = x"));
    return mp_const_none;
}
MP_DEFINE_CONST_FUN_OBJ_2(epaperdisplay_epaperdisplay_show_obj, epaperdisplay_epaperdisplay_obj_show);

//|     def update_refresh_mode(
//|         self,
//|         start_sequence: ReadableBuffer,
//|         seconds_per_frame: float = 180,
//|         *,
//|         refresh_sequence: Optional[ReadableBuffer] = None,
//|     ) -> None:
//|         """Updates the ``start_sequence`` and ``seconds_per_frame`` parameters to enable
//|         varying the refresh mode of the display. With fast updates (``lag_frames`` > 0), the display is
//|         reset and sent the new ``start_sequence`` before the next refresh.
//|         Do not modify or resize the buffers while the display is using them.
//|
//|         :param ReadableBuffer start_sequence: Byte sequence sent to initialize the display before each refresh.
//|         :param float seconds_per_frame: Minimum number of seconds between refreshes.
//|         :param ReadableBuffer refresh_sequence: Byte sequence sent to start a refresh.
//|           Pass it when switching between the stored waveform and a fast LUT, since they
//|           start a refresh differently. On the SSD1683, a fast LUT in RAM needs ``0x22 0x0C``
//|           before ``0x20``, and the stored waveform needs only ``0x20``.
//|           It uses the same format as ``start_sequence``.
//|           When it is None, the current refresh sequence is kept. Not accepted on boards
//|           without fast e-paper support."""
//|
static mp_obj_t epaperdisplay_epaperdisplay_update_refresh_mode(size_t n_args, const mp_obj_t *pos_args, mp_map_t *kw_args) {
    enum { ARG_start_sequence, ARG_seconds_per_frame,
           #if CIRCUITPY_EPAPERDISPLAY_FAST
           ARG_refresh_sequence,
           #endif
    };
    static const mp_arg_t allowed_args[] = {
        { MP_QSTR_start_sequence, MP_ARG_REQUIRED | MP_ARG_OBJ },
        { MP_QSTR_seconds_per_frame, MP_ARG_OBJ, {.u_obj = MP_OBJ_NEW_SMALL_INT(180)} },
        #if CIRCUITPY_EPAPERDISPLAY_FAST
        { MP_QSTR_refresh_sequence, MP_ARG_KW_ONLY | MP_ARG_OBJ, {.u_obj = mp_const_none} },
        #endif
    };
    epaperdisplay_epaperdisplay_obj_t *self = native_display(pos_args[0]);
    check_for_deinit(self);
    mp_arg_val_t args[MP_ARRAY_SIZE(allowed_args)];
    mp_arg_parse_all(n_args - 1, pos_args + 1, kw_args, MP_ARRAY_SIZE(allowed_args), allowed_args, args);

    // Get parameters
    mp_buffer_info_t start_sequence;
    mp_get_buffer_raise(args[ARG_start_sequence].u_obj, &start_sequence, MP_BUFFER_READ);
    float seconds_per_frame = mp_obj_get_float(args[ARG_seconds_per_frame].u_obj);

    mp_buffer_info_t *refresh_sequence_ptr = NULL;
    #if CIRCUITPY_EPAPERDISPLAY_FAST
    mp_buffer_info_t refresh_sequence;
    if (args[ARG_refresh_sequence].u_obj != mp_const_none) {
        mp_get_buffer_raise(args[ARG_refresh_sequence].u_obj, &refresh_sequence, MP_BUFFER_READ);
        refresh_sequence_ptr = &refresh_sequence;
    }
    #endif

    // Update parameters
    epaperdisplay_epaperdisplay_change_refresh_mode_parameters(self, &start_sequence, refresh_sequence_ptr,
        seconds_per_frame);
    return mp_const_none;
}
MP_DEFINE_CONST_FUN_OBJ_KW(epaperdisplay_epaperdisplay_update_refresh_mode_obj, 1, epaperdisplay_epaperdisplay_update_refresh_mode);

//|     def refresh(self) -> None:
//|         """Refreshes the display immediately or raises an exception if too soon. Use
//|         ``time.sleep(display.time_to_refresh)`` to sleep until a refresh can occur.
//|
//|         This returns when the update starts, not when it finishes. Before removing power from
//|         the display, wait until ``busy`` is False. If the display has a ``busy_pin``,
//|         `alarm.exit_and_deep_sleep_until_alarms()` waits for the update to finish by itself.
//|
//|         The minimum time between refreshes is ``seconds_per_frame``, 180 by default. With
//|         fast updates, set it to 0 and poll ``busy`` instead. The first refresh also runs the
//|         ``clean_sequence``, which takes seconds, and an interrupt during it raises when it
//|         ends."""
//|         ...
//|
static mp_obj_t epaperdisplay_epaperdisplay_obj_refresh(mp_obj_t self_in) {
    epaperdisplay_epaperdisplay_obj_t *self = native_display(self_in);
    check_for_deinit(self);
    bool ok = common_hal_epaperdisplay_epaperdisplay_refresh(self);
    if (!ok) {
        #if CIRCUITPY_EPAPERDISPLAY_FAST
        if (common_hal_epaperdisplay_epaperdisplay_has_lag_frames(self)) {
            // Interrupted is not too soon: raise what interrupted it.
            mp_handle_pending(true);
        }
        #endif
        mp_raise_RuntimeError(MP_ERROR_TEXT("Refresh too soon"));
    }
    return mp_const_none;
}
MP_DEFINE_CONST_FUN_OBJ_1(epaperdisplay_epaperdisplay_refresh_obj, epaperdisplay_epaperdisplay_obj_refresh);

#if CIRCUITPY_EPAPERDISPLAY_FAST
//|     def clean(self, frames: int = 8, *, full: bool = False) -> None:
//|         """Remove ghosting from a display using fast updates, with balanced drive. Not available
//|         on boards without fast e-paper support.
//|
//|         All pixels go to white for ``lag_frames`` frames to get to a white steady state. If ``full`` is True,
//|         the ``clean_sequence`` is sent, followed by the ``start_sequence``. Then every pixel is
//|         driven ``frames`` updates toward black and ``frames`` updates toward white. This blocks,
//|         but a playing video keeps decoding. The next ``refresh()`` draws everything again.
//|
//|         :param int frames: Updates in each direction. 0 skips the wipe.
//|         :param bool full: Also do a full refresh with ``clean_sequence``."""
//|         ...
//|
static mp_obj_t epaperdisplay_epaperdisplay_clean(size_t n_args, const mp_obj_t *pos_args, mp_map_t *kw_args) {
    enum { ARG_frames, ARG_full };
    static const mp_arg_t allowed_args[] = {
        { MP_QSTR_frames, MP_ARG_INT, {.u_int = 8} },
        { MP_QSTR_full, MP_ARG_KW_ONLY | MP_ARG_BOOL, {.u_bool = false} },
    };
    epaperdisplay_epaperdisplay_obj_t *self = native_display(pos_args[0]);
    check_for_deinit(self);
    mp_arg_val_t args[MP_ARRAY_SIZE(allowed_args)];
    mp_arg_parse_all(n_args - 1, pos_args + 1, kw_args, MP_ARRAY_SIZE(allowed_args), allowed_args, args);
    if (!common_hal_epaperdisplay_epaperdisplay_has_lag_frames(self)) {
        mp_raise_RuntimeError(MP_ERROR_TEXT("Invalid state"));
    }
    mp_int_t frames = mp_arg_validate_int_range(args[ARG_frames].u_int, 0, 255, MP_QSTR_frames);
    if (!common_hal_epaperdisplay_epaperdisplay_clean(self, frames, args[ARG_full].u_bool)) {
        // Interrupted is not too soon: raise what interrupted it.
        mp_handle_pending(true);
        mp_raise_RuntimeError(MP_ERROR_TEXT("Refresh too soon"));
    }
    return mp_const_none;
}
MP_DEFINE_CONST_FUN_OBJ_KW(epaperdisplay_epaperdisplay_clean_obj, 1, epaperdisplay_epaperdisplay_clean);
#endif // CIRCUITPY_EPAPERDISPLAY_FAST

//|     time_to_refresh: float
//|     """Time, in fractional seconds, until the ePaper display can be refreshed."""
static mp_obj_t epaperdisplay_epaperdisplay_obj_get_time_to_refresh(mp_obj_t self_in) {
    epaperdisplay_epaperdisplay_obj_t *self = native_display(self_in);
    check_for_deinit(self);
    uint32_t refresh_ms = common_hal_epaperdisplay_epaperdisplay_get_time_to_refresh(self);
    if (refresh_ms == 0) {
        return mp_obj_new_float(0.0);
    }
    // Make sure non-zero values are always more than zero (the float conversion may round down.)
    return mp_obj_new_float((refresh_ms + 100) / 1000.0);
}
MP_DEFINE_CONST_FUN_OBJ_1(epaperdisplay_epaperdisplay_get_time_to_refresh_obj, epaperdisplay_epaperdisplay_obj_get_time_to_refresh);

MP_PROPERTY_GETTER(epaperdisplay_epaperdisplay_time_to_refresh_obj,
    (mp_obj_t)&epaperdisplay_epaperdisplay_get_time_to_refresh_obj);

//|     busy: bool
//|     """True when the display is refreshing. This uses the ``busy_pin`` when available or the
//|        ``refresh_time`` otherwise. With fast updates, a panel still busy after 30 seconds is
//|        given up on, so this goes False and the next ``refresh()`` resets the panel and cleans it."""
static mp_obj_t epaperdisplay_epaperdisplay_obj_get_busy(mp_obj_t self_in) {
    epaperdisplay_epaperdisplay_obj_t *self = native_display(self_in);
    check_for_deinit(self);
    return mp_obj_new_bool(common_hal_epaperdisplay_epaperdisplay_get_busy(self));
}
MP_DEFINE_CONST_FUN_OBJ_1(epaperdisplay_epaperdisplay_get_busy_obj, epaperdisplay_epaperdisplay_obj_get_busy);

MP_PROPERTY_GETTER(epaperdisplay_epaperdisplay_busy_obj,
    (mp_obj_t)&epaperdisplay_epaperdisplay_get_busy_obj);

//|     width: int
//|     """Gets the width of the display in pixels"""
static mp_obj_t epaperdisplay_epaperdisplay_obj_get_width(mp_obj_t self_in) {
    epaperdisplay_epaperdisplay_obj_t *self = native_display(self_in);
    check_for_deinit(self);
    return MP_OBJ_NEW_SMALL_INT(common_hal_epaperdisplay_epaperdisplay_get_width(self));
}
MP_DEFINE_CONST_FUN_OBJ_1(epaperdisplay_epaperdisplay_get_width_obj, epaperdisplay_epaperdisplay_obj_get_width);

MP_PROPERTY_GETTER(epaperdisplay_epaperdisplay_width_obj,
    (mp_obj_t)&epaperdisplay_epaperdisplay_get_width_obj);

//|     height: int
//|     """Gets the height of the display in pixels"""
static mp_obj_t epaperdisplay_epaperdisplay_obj_get_height(mp_obj_t self_in) {
    epaperdisplay_epaperdisplay_obj_t *self = native_display(self_in);
    check_for_deinit(self);
    return MP_OBJ_NEW_SMALL_INT(common_hal_epaperdisplay_epaperdisplay_get_height(self));
}
MP_DEFINE_CONST_FUN_OBJ_1(epaperdisplay_epaperdisplay_get_height_obj, epaperdisplay_epaperdisplay_obj_get_height);

MP_PROPERTY_GETTER(epaperdisplay_epaperdisplay_height_obj,
    (mp_obj_t)&epaperdisplay_epaperdisplay_get_height_obj);

//|     rotation: int
//|     """The rotation of the display as an int in degrees."""
static mp_obj_t epaperdisplay_epaperdisplay_obj_get_rotation(mp_obj_t self_in) {
    epaperdisplay_epaperdisplay_obj_t *self = native_display(self_in);
    check_for_deinit(self);
    return MP_OBJ_NEW_SMALL_INT(common_hal_epaperdisplay_epaperdisplay_get_rotation(self));
}
MP_DEFINE_CONST_FUN_OBJ_1(epaperdisplay_epaperdisplay_get_rotation_obj, epaperdisplay_epaperdisplay_obj_get_rotation);
static mp_obj_t epaperdisplay_epaperdisplay_obj_set_rotation(mp_obj_t self_in, mp_obj_t value) {
    epaperdisplay_epaperdisplay_obj_t *self = native_display(self_in);
    check_for_deinit(self);
    common_hal_epaperdisplay_epaperdisplay_set_rotation(self, mp_obj_get_int(value));
    return mp_const_none;
}
MP_DEFINE_CONST_FUN_OBJ_2(epaperdisplay_epaperdisplay_set_rotation_obj, epaperdisplay_epaperdisplay_obj_set_rotation);


MP_PROPERTY_GETSET(epaperdisplay_epaperdisplay_rotation_obj,
    (mp_obj_t)&epaperdisplay_epaperdisplay_get_rotation_obj,
    (mp_obj_t)&epaperdisplay_epaperdisplay_set_rotation_obj);

//|     bus: _DisplayBus
//|     """The bus being used by the display"""
//|
static mp_obj_t epaperdisplay_epaperdisplay_obj_get_bus(mp_obj_t self_in) {
    epaperdisplay_epaperdisplay_obj_t *self = native_display(self_in);
    check_for_deinit(self);
    return common_hal_epaperdisplay_epaperdisplay_get_bus(self);
}
MP_DEFINE_CONST_FUN_OBJ_1(epaperdisplay_epaperdisplay_get_bus_obj, epaperdisplay_epaperdisplay_obj_get_bus);

MP_PROPERTY_GETTER(epaperdisplay_epaperdisplay_bus_obj,
    (mp_obj_t)&epaperdisplay_epaperdisplay_get_bus_obj);

//|     root_group: displayio.Group
//|     """The root group on the epaper display.
//|     If the root group is set to `displayio.CIRCUITPYTHON_TERMINAL`, the default CircuitPython terminal will be shown.
//|     If the root group is set to ``None``, no output will be shown.
//|     """
//|
//|
static mp_obj_t epaperdisplay_epaperdisplay_obj_get_root_group(mp_obj_t self_in) {
    epaperdisplay_epaperdisplay_obj_t *self = native_display(self_in);
    check_for_deinit(self);
    return common_hal_epaperdisplay_epaperdisplay_get_root_group(self);
}
MP_DEFINE_CONST_FUN_OBJ_1(epaperdisplay_epaperdisplay_get_root_group_obj, epaperdisplay_epaperdisplay_obj_get_root_group);

static mp_obj_t epaperdisplay_epaperdisplay_obj_set_root_group(mp_obj_t self_in, mp_obj_t group_in) {
    epaperdisplay_epaperdisplay_obj_t *self = native_display(self_in);
    check_for_deinit(self);
    displayio_group_t *group = NULL;
    if (group_in != mp_const_none) {
        group = MP_OBJ_TO_PTR(native_group(group_in));
    }

    common_hal_epaperdisplay_epaperdisplay_set_root_group(self, group);
    return mp_const_none;
}
MP_DEFINE_CONST_FUN_OBJ_2(epaperdisplay_epaperdisplay_set_root_group_obj, epaperdisplay_epaperdisplay_obj_set_root_group);

MP_PROPERTY_GETSET(epaperdisplay_epaperdisplay_root_group_obj,
    (mp_obj_t)&epaperdisplay_epaperdisplay_get_root_group_obj,
    (mp_obj_t)&epaperdisplay_epaperdisplay_set_root_group_obj);

static const mp_rom_map_elem_t epaperdisplay_epaperdisplay_locals_dict_table[] = {
    { MP_ROM_QSTR(MP_QSTR_deinit), MP_ROM_PTR(&epaperdisplay_epaperdisplay_deinit_obj) },
    { MP_ROM_QSTR(MP_QSTR___del__), MP_ROM_PTR(&epaperdisplay_epaperdisplay___del___obj) },
    { MP_ROM_QSTR(MP_QSTR_show), MP_ROM_PTR(&epaperdisplay_epaperdisplay_show_obj) },
    { MP_ROM_QSTR(MP_QSTR_update_refresh_mode), MP_ROM_PTR(&epaperdisplay_epaperdisplay_update_refresh_mode_obj) },
    { MP_ROM_QSTR(MP_QSTR_refresh), MP_ROM_PTR(&epaperdisplay_epaperdisplay_refresh_obj) },
    #if CIRCUITPY_EPAPERDISPLAY_FAST
    { MP_ROM_QSTR(MP_QSTR_clean), MP_ROM_PTR(&epaperdisplay_epaperdisplay_clean_obj) },
    #endif

    { MP_ROM_QSTR(MP_QSTR_width), MP_ROM_PTR(&epaperdisplay_epaperdisplay_width_obj) },
    { MP_ROM_QSTR(MP_QSTR_height), MP_ROM_PTR(&epaperdisplay_epaperdisplay_height_obj) },
    { MP_ROM_QSTR(MP_QSTR_rotation), MP_ROM_PTR(&epaperdisplay_epaperdisplay_rotation_obj) },
    { MP_ROM_QSTR(MP_QSTR_bus), MP_ROM_PTR(&epaperdisplay_epaperdisplay_bus_obj) },
    { MP_ROM_QSTR(MP_QSTR_busy), MP_ROM_PTR(&epaperdisplay_epaperdisplay_busy_obj) },
    { MP_ROM_QSTR(MP_QSTR_time_to_refresh), MP_ROM_PTR(&epaperdisplay_epaperdisplay_time_to_refresh_obj) },
    { MP_ROM_QSTR(MP_QSTR_root_group), MP_ROM_PTR(&epaperdisplay_epaperdisplay_root_group_obj) },
};
static MP_DEFINE_CONST_DICT(epaperdisplay_epaperdisplay_locals_dict, epaperdisplay_epaperdisplay_locals_dict_table);

MP_DEFINE_CONST_OBJ_TYPE(
    epaperdisplay_epaperdisplay_type,
    MP_QSTR_EPaperDisplay,
    MP_TYPE_FLAG_HAS_SPECIAL_ACCESSORS,
    make_new, epaperdisplay_epaperdisplay_make_new,
    unary_op, displayio_unary_op,
    locals_dict, &epaperdisplay_epaperdisplay_locals_dict,
    protocol, &epaperdisplay_epaperdisplay_protocol
    );
