# SPDX-FileCopyrightText: 2026 Mikey Sklar for Adafruit Industries
# SPDX-License-Identifier: MIT

"""Test settings.toml handling."""

import pytest


# This value is not a quoted string, so reading it prints an error before the first VM starts.
@pytest.mark.circuitpy_drive(
    {
        "code.py": 'print("hello world")\n',
        "settings.toml": "CIRCUITPY_WEB_API_PASSWORD = 12345\n",
    }
)
def test_invalid_setting_at_startup(circuitpython):
    """Check that code.py still runs when a setting read during startup is invalid."""
    circuitpython.wait_until_done()

    output = circuitpython.serial.all_output
    assert "An error occurred while retrieving 'CIRCUITPY_WEB_API_PASSWORD'" in output
    assert "Invalid format" in output
    assert "hello world" in output
