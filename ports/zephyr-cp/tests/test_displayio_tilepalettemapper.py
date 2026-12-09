# SPDX-FileCopyrightText: 2026 Mikey Sklar for Adafruit Industries
# SPDX-License-Identifier: MIT

"""A TileGrid redraws when the palette behind its TilePaletteMapper changes."""

import pytest
from PIL import Image

PALETTE_CHANGE_CODE = """\
import board
import displayio
import time

try:
    import tilepalettemapper
except ImportError:
    print('no tilepalettemapper')
    raise SystemExit

display = board.DISPLAY
display.auto_refresh = False

palette = displayio.Palette(2)
palette[0] = 0xFF0000
palette[1] = 0x00FF00
mapper = tilepalettemapper.TilePaletteMapper(palette, 2)
bitmap = displayio.Bitmap(10, 10, 2)
group = displayio.Group()
group.append(displayio.TileGrid(bitmap, pixel_shader=mapper, x=10, y=10))
display.root_group = group
display.refresh()

palette[0] = 0x0000FF
display.refresh()
print('ready')
while True:
    time.sleep(1)
"""


@pytest.mark.circuitpy_drive({"code.py": PALETTE_CHANGE_CODE})
@pytest.mark.display(capture_times_ns=[6_000_000_000])
@pytest.mark.duration(10)
def test_tilepalettemapper_palette_change(circuitpython):
    """Changing a color in the mapper's palette redraws the TileGrid."""
    circuitpython.wait_until_done()
    output = circuitpython.serial.all_output
    if "no tilepalettemapper" in output:
        pytest.skip("tilepalettemapper is not in this build")
    assert "ready" in output
    assert "Traceback" not in output
    captures = circuitpython.display_capture_paths()
    if not captures or not captures[0].exists():
        pytest.skip("display capture was not produced")
    with Image.open(captures[0]) as image:
        actual = image.convert("RGB")
    assert actual.getpixel((15, 15)) == (0, 0, 255), "palette change was not drawn"
