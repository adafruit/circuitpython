# SPDX-FileCopyrightText: 2026 Mikey Sklar for Adafruit Industries
# SPDX-License-Identifier: MIT

"""A Palette shared by two displays redraws on both after it changes."""

import pytest
from PIL import Image

SHARED_PALETTE_CODE = """\
import board
import busdisplay
import displayio
import fourwire
import time
import vectorio
from microcontroller import pin

display = board.DISPLAY
display.auto_refresh = False
bus = fourwire.FourWire(board.SPI(), command=pin.P_10, chip_select=pin.P_11)
other = busdisplay.BusDisplay(bus, b'', width=64, height=64, auto_refresh=False)

palette = displayio.Palette(1)
palette[0] = 0xFF0000
bitmap = displayio.Bitmap(20, 20, 1)
for target, x in ((display, 10), (other, 0)):
    group = displayio.Group()
    group.append(displayio.TileGrid(bitmap, pixel_shader=palette, x=x, y=10))
    group.append(vectorio.Rectangle(pixel_shader=palette, width=20, height=20, x=x + 30, y=10))
    target.root_group = group
display.refresh()
other.refresh()

palette[0] = 0x00FF00
# The other display draws the change first. The board display must still see it.
other.refresh()
display.refresh()
print('ready')
while True:
    time.sleep(1)
"""


@pytest.mark.circuitpy_drive({"code.py": SHARED_PALETTE_CODE})
@pytest.mark.display(capture_times_ns=[8_000_000_000])
@pytest.mark.duration(12)
def test_palette_shared_by_two_displays(circuitpython):
    """A TileGrid and a VectorShape redraw after another display drew the change."""
    circuitpython.wait_until_done()
    output = circuitpython.serial.all_output
    assert "ready" in output
    assert "Traceback" not in output
    captures = circuitpython.display_capture_paths()
    if not captures or not captures[0].exists():
        pytest.skip("display capture was not produced")
    with Image.open(captures[0]) as image:
        actual = image.convert("RGB")
    assert actual.getpixel((20, 20)) == (0, 255, 0), "TileGrid kept the old color"
    assert actual.getpixel((50, 20)) == (0, 255, 0), "VectorShape kept the old color"
