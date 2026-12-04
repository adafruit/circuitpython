# SPDX-FileCopyrightText: 2026 Mikey Sklar for Adafruit Industries
#
# SPDX-License-Identifier: MIT

"""Bitmaps of 8 bits or fewer drawn through a ColorConverter, on both displayio compositors.

The LVGL compositor draws these as indexed images, with a table of the color the converter
gives each value. The expected frame is computed here from the same description. Only fully
saturated colors are used so the result doesn't depend on the display's pixel format: value 255
in RGB888, and a full 5 bit channel in the RGB555 and BGR555 colorspaces. Bitmaps of 4 bits or
fewer can't reach a saturated color, so their light pixels are a transparent value over the
green background instead.
"""

import pytest
from PIL import Image

BLACK = (0, 0, 0)
RED = (255, 0, 0)
GREEN = (0, 255, 0)
BLUE = (0, 0, 255)

_SETUP = """\
import board
import displayio
import time

display = board.DISPLAY
display.auto_refresh = False
CS = displayio.Colorspace

group = displayio.Group()
background = displayio.Palette(1)
background[0] = 0x00FF00
group.append(displayio.TileGrid(displayio.Bitmap(display.width, display.height, 1),
    pixel_shader=background))


def bitmap(value_count, value_at):
    b = displayio.Bitmap(20, 10, value_count)
    for y in range(10):
        for x in range(20):
            b[x, y] = value_at(x, y)
    return b


def converter(colorspace, transparent=None):
    c = displayio.ColorConverter(input_colorspace=colorspace)
    if transparent is not None:
        c.make_transparent(transparent)
    return c

"""

RENDER_CODE = (
    _SETUP
    + """\
# 8 bit bitmaps in three colorspaces.
group.append(displayio.TileGrid(bitmap(256, lambda x, y: 255 if x < 10 else 0),
    pixel_shader=converter(CS.RGB888), x=10, y=10))
group.append(displayio.TileGrid(bitmap(256, lambda x, y: 0x7C if y < 5 else 0),
    pixel_shader=converter(CS.RGB555_SWAPPED), x=40, y=10))
group.append(displayio.TileGrid(bitmap(256, lambda x, y: 31 if (x // 2) % 2 else 0),
    pixel_shader=converter(CS.BGR555), x=70, y=10))

# An 8 bit bitmap in a scaled group.
small = displayio.Bitmap(10, 5, 256)
for y in range(5):
    for x in range(10):
        small[x, y] = 31 if x < 5 else 0
scaled = displayio.Group(scale=2, x=100, y=10)
scaled.append(displayio.TileGrid(small, pixel_shader=converter(CS.RGB555)))
group.append(scaled)

# 1, 2 and 4 bit bitmaps whose top value is transparent.
for i, bits in enumerate((1, 2, 4)):
    top = (1 << bits) - 1
    group.append(displayio.TileGrid(bitmap(1 << bits, lambda x, y: top if x < 10 else 0),
        pixel_shader=converter(CS.RGB565, transparent=top), x=10 + 30 * i, y=40))

# An 8 bit bitmap with a transparent value.
group.append(displayio.TileGrid(bitmap(256, lambda x, y: 5 if x < 10 else 255),
    pixel_shader=converter(CS.RGB888, transparent=5), x=100, y=40))

display.root_group = group
display.refresh()
print("shown")
time.sleep(30)
"""
)

CHANGE_CODE = (
    _SETUP
    + """\
blue_left = lambda x, y: 255 if x < 10 else 0
made_transparent = converter(CS.RGB888)
group.append(displayio.TileGrid(bitmap(256, blue_left), pixel_shader=made_transparent,
    x=10, y=10))
made_opaque = converter(CS.RGB888, transparent=255)
group.append(displayio.TileGrid(bitmap(256, blue_left), pixel_shader=made_opaque,
    x=40, y=10))

display.root_group = group
display.refresh()
print("first")
time.sleep(10)

made_transparent.make_transparent(255)
made_opaque.make_opaque(255)
display.refresh()
print("second")
time.sleep(20)
"""
)


def _frame(width, height):
    return [[GREEN] * width for _ in range(height)]


def _fill(frame, x0, y0, color_at, width=20, height=10):
    for y in range(height):
        for x in range(width):
            if 0 <= y0 + y < len(frame) and 0 <= x0 + x < len(frame[0]):
                frame[y0 + y][x0 + x] = color_at(x, y)


def _render_expected(width, height):
    frame = _frame(width, height)
    _fill(frame, 10, 10, lambda x, y: BLUE if x < 10 else BLACK)
    _fill(frame, 40, 10, lambda x, y: RED if y < 5 else BLACK)
    _fill(frame, 70, 10, lambda x, y: RED if (x // 2) % 2 else BLACK)
    _fill(frame, 100, 10, lambda x, y: BLUE if x < 10 else BLACK)
    for i in range(3):
        _fill(frame, 10 + 30 * i, 40, lambda x, y: GREEN if x < 10 else BLACK)
    _fill(frame, 100, 40, lambda x, y: GREEN if x < 10 else BLUE)
    return frame


def _change_expected(width, height, changed):
    frame = _frame(width, height)
    shown = (GREEN, BLUE) if changed else (BLUE, GREEN)
    _fill(frame, 10, 10, lambda x, y: shown[0] if x < 10 else BLACK)
    _fill(frame, 40, 10, lambda x, y: shown[1] if x < 10 else BLACK)
    return frame


def _compare(path, expected_for):
    with Image.open(path) as img:
        rgb = img.convert("RGB")
    expected = expected_for(rgb.width, rgb.height)
    mismatches = []
    for y in range(rgb.height):
        for x in range(rgb.width):
            actual = rgb.getpixel((x, y))
            if actual != expected[y][x]:
                mismatches.append((x, y, expected[y][x], actual))
    assert not mismatches, f"{len(mismatches)} pixels differ, first: {mismatches[:8]}"


@pytest.mark.circuitpy_drive({"code.py": RENDER_CODE})
@pytest.mark.display(capture_times_ns=[8_000_000_000])
@pytest.mark.duration(12)
def test_colorconverter_render(circuitpython):
    """Low bit bitmaps draw through a ColorConverter the same way on both compositors."""
    circuitpython.wait_until_done()
    assert "shown" in circuitpython.serial.all_output
    captures = circuitpython.display_capture_paths()
    if not captures or not captures[0].exists():
        pytest.skip("display capture was not produced")
    _compare(captures[0], _render_expected)


# Legacy displayio doesn't redraw a TileGrid when only its ColorConverter changes.
@pytest.mark.parametrize(
    "board", ["native_native_sim_lvgl", "native_native_sim_lvgl_asan"], indirect=True
)
@pytest.mark.circuitpy_drive({"code.py": CHANGE_CODE})
@pytest.mark.display(capture_times_ns=[8_000_000_000, 20_000_000_000])
@pytest.mark.duration(24)
def test_colorconverter_transparency_change(circuitpython):
    """make_transparent() and make_opaque() redraw a TileGrid that is already shown."""
    circuitpython.wait_until_done()
    output = circuitpython.serial.all_output
    assert "first" in output
    assert "second" in output
    captures = circuitpython.display_capture_paths()
    if len(captures) < 2 or not captures[1].exists():
        pytest.skip("display capture was not produced")
    _compare(captures[0], lambda w, h: _change_expected(w, h, changed=False))
    _compare(captures[1], lambda w, h: _change_expected(w, h, changed=True))
