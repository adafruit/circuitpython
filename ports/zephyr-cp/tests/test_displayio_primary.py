# SPDX-FileCopyrightText: 2026 Scott Shawcroft for Adafruit Industries
# SPDX-License-Identifier: MIT

"""Board and user code explicitly select the primary display.

board_init() selects the built-in display. User-created displays opt in by
assigning supervisor.runtime.display. The supervisor keeps only the selected
primary across the end of a VM in full lifetime mode.
"""

import pytest


PRIMARY_CODE = """\
import board
import displayio
import supervisor
import time
import zephyr_display

print('board primary:', supervisor.runtime.display is not None)

displayio.release_displays()
print('released:', supervisor.runtime.display is None)

display = zephyr_display.Display()
print('unassigned:', supervisor.runtime.display is None)
print('new root empty:', display.root_group is None)
supervisor.runtime.display = display
print('assigned:', supervisor.runtime.display is display)
print('splash attached:', display.root_group is displayio.CIRCUITPYTHON_TERMINAL)
print('done')

while True:
    time.sleep(1)
"""


@pytest.mark.circuitpy_drive({"code.py": PRIMARY_CODE})
@pytest.mark.duration(8)
def test_board_and_user_display_primary_selection(circuitpython):
    """The board display is primary; a user display must be assigned."""
    circuitpython.wait_until_done()

    output = circuitpython.serial.all_output
    assert "board primary: True" in output
    assert "released: True" in output
    assert "unassigned: True" in output
    assert "new root empty: True" in output
    assert "assigned: True" in output
    assert "splash attached: True" in output
    assert "done" in output
