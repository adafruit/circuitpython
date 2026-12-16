# SPDX-FileCopyrightText: 2026 Mikey Sklar for Adafruit Industries
# SPDX-License-Identifier: MIT

"""A Bitmap shared by two displays redraws on both after it changes."""

import pytest
from PIL import Image

SHARED_BITMAP_CODE = """\
import board
import busdisplay
import displayio
import fourwire
import time
from microcontroller import pin

display = board.DISPLAY
display.auto_refresh = False
bus = fourwire.FourWire(board.SPI(), command=pin.P_10, chip_select=pin.P_11)
other = busdisplay.BusDisplay(bus, b'', width=64, height=64, auto_refresh=False)

palette = displayio.Palette(2)
palette[0] = 0xFF0000
palette[1] = 0x00FF00
bitmap = displayio.Bitmap(20, 20, 2)
for target, x in ((display, 10), (other, 0)):
    group = displayio.Group()
    # The whole bitmap as one tile, which redraws only the bitmap's dirty area.
    group.append(displayio.TileGrid(bitmap, pixel_shader=palette, x=x, y=10))
    # A 10x10 tile of the bitmap, which redraws the whole TileGrid.
    group.append(displayio.TileGrid(bitmap, pixel_shader=palette, x=x + 30, y=10,
                                    tile_width=10, tile_height=10))
    target.root_group = group
display.refresh()
other.refresh()

bitmap[5, 5] = 1
# The other display draws the change first. The board display must still see it.
other.refresh()
display.refresh()

bitmap[7, 5] = 1
other.refresh()
# A second change before the board display refreshes. The board display has not
# drawn the first one either, so it needs both.
bitmap[8, 5] = 1
bitmap[9, 5] = 1
display.refresh()
print('ready')
while True:
    time.sleep(1)
"""


@pytest.mark.circuitpy_drive({"code.py": SHARED_BITMAP_CODE})
@pytest.mark.display(capture_times_ns=[8_000_000_000])
@pytest.mark.duration(12)
def test_bitmap_shared_by_two_displays(circuitpython):
    """Both TileGrid paths redraw after another display drew the change."""
    circuitpython.wait_until_done()
    output = circuitpython.serial.all_output
    assert "ready" in output
    assert "Traceback" not in output
    captures = circuitpython.display_capture_paths()
    if not captures or not captures[0].exists():
        pytest.skip("display capture was not produced")
    with Image.open(captures[0]) as image:
        actual = image.convert("RGB")
    for x in (5, 7, 8, 9):
        assert actual.getpixel((10 + x, 15)) == (0, 255, 0), f"full-bitmap TileGrid missed x={x}"
        assert actual.getpixel((40 + x, 15)) == (0, 255, 0), f"tiled TileGrid missed x={x}"
    assert actual.getpixel((16, 15)) == (255, 0, 0), "unchanged pixel was redrawn wrong"


MANY_WRITES_CODE = """\
import board
import displayio
import time

display = board.DISPLAY
display.auto_refresh = False

palette = displayio.Palette(2)
palette[0] = 0xFF0000
palette[1] = 0x00FF00
bitmap = displayio.Bitmap(20, 20, 2)
group = displayio.Group()
group.append(displayio.TileGrid(bitmap, pixel_shader=palette, x=10, y=10))
display.root_group = group
display.refresh()

# 65536 pixel writes between two refreshes, the range of a 16-bit counter.
for _ in range(65535):
    bitmap[0, 0] = 0
bitmap[5, 5] = 1
display.refresh()
print('ready')
while True:
    time.sleep(1)
"""


@pytest.mark.circuitpy_drive({"code.py": MANY_WRITES_CODE})
@pytest.mark.display(capture_times_ns=[15_000_000_000])
@pytest.mark.duration(20)
def test_bitmap_many_writes_between_refreshes(circuitpython):
    """A change still redraws after 65536 pixel writes since the last refresh."""
    circuitpython.wait_until_done()
    output = circuitpython.serial.all_output
    assert "ready" in output
    assert "Traceback" not in output
    captures = circuitpython.display_capture_paths()
    if not captures or not captures[0].exists():
        pytest.skip("display capture was not produced")
    with Image.open(captures[0]) as image:
        actual = image.convert("RGB")
    assert actual.getpixel((15, 15)) == (0, 255, 0), "change after many writes was not drawn"
