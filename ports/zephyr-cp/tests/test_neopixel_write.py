# SPDX-FileCopyrightText: 2026 Adafruit Industries LLC
# SPDX-License-Identifier: MIT

"""Test bit-banged neopixel_write output through native_sim's GPIO trace."""

from pathlib import Path

import pytest
from perfetto.trace_processor import TraceProcessor


PAYLOAD = b"\xa5\x3c\xff\x00"

NEOPIXEL_WRITE_CODE = r"""\
import digitalio
import microcontroller
import neopixel_write

pin = digitalio.DigitalInOut(microcontroller.pin.P_01)
pin.direction = digitalio.Direction.OUTPUT
neopixel_write.neopixel_write(pin, b"\xa5\x3c\xff\x00")
pin.deinit()

# neopixel_write releases and reclaims its temporary GPIO claim. Deinit must
# therefore release the caller's claim normally too.
pin = digitalio.DigitalInOut(microcontroller.pin.P_01)
pin.deinit()
print("done")
"""


def parse_gpio_trace(trace_file: Path, pin_name: str) -> list[tuple[int, int]]:
    """Return (timestamp_ns, value) for a GPIO trace track."""
    tp = TraceProcessor(file_path=str(trace_file))
    result = tp.query(
        f'''
        SELECT c.ts, c.value
        FROM counter c
        JOIN track t ON c.track_id = t.id
        WHERE t.name = "{pin_name}"
        ORDER BY c.ts
        '''
    )
    return [(row.ts, int(row.value)) for row in result]


@pytest.mark.parametrize("board", ["native_native_sim"], indirect=True)
@pytest.mark.circuitpy_drive({"code.py": NEOPIXEL_WRITE_CODE})
def test_neopixel_write_bitbang_trace(circuitpython):
    """The trace decodes to the payload and has the emulated WS2812 timing."""
    circuitpython.wait_until_done()
    assert "done" in circuitpython.serial.all_output

    trace = parse_gpio_trace(circuitpython.trace_file, "gpio_emul.01")
    pulses = []
    level = 0
    rise = None
    for ts, value in trace:
        if ts == 0 or value == level:
            continue
        level = value
        if value:
            rise = ts
        elif rise is not None:
            pulses.append((rise, ts))
            rise = None

    assert len(pulses) == len(PAYLOAD) * 8, (
        f"Expected {len(PAYLOAD) * 8} pulses, got {len(pulses)}: {trace}"
    )

    # The emulator stretches WS2812's sub-microsecond timing to whole
    # microseconds: zero = 1 us high, one = 2 us high, period = 3 us.
    bits = []
    for rise, fall in pulses:
        high_ns = fall - rise
        if high_ns == 1_000:
            bits.append(0)
        elif high_ns == 2_000:
            bits.append(1)
        else:
            pytest.fail(f"Unexpected NeoPixel high time: {high_ns} ns")

    decoded = bytes(
        int("".join(str(bit) for bit in bits[offset : offset + 8]), 2)
        for offset in range(0, len(bits), 8)
    )
    assert decoded == PAYLOAD

    periods = [next_rise - rise for (rise, _), (next_rise, _) in zip(pulses, pulses[1:])]
    assert all(period == 3_000 for period in periods), periods
    assert trace[-1][1] == 0, "The data line must finish low"
