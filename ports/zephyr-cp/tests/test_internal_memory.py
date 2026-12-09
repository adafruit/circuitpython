# SPDX-FileCopyrightText: 2026 Vladimir Smitka
# SPDX-License-Identifier: MIT

"""Test microcontroller.internal_memory.

native_sim has one kind of RAM, so the port sets 96 kB of it aside as "internal RAM". The test
tells the two apart by how much fits.
"""

import pytest

CODE = """\
import gc
import microcontroller


def fill():
    buffers = []
    try:
        with microcontroller.internal_memory:
            while True:
                buffers.append(bytearray(4096))
    except MemoryError:
        pass
    return len(buffers)


# Leave 360 kB of free room in the heap outside internal RAM. A block that took it would hold
# far more than 96 kB.
spare = [bytearray(4096) for _ in range(100)]
spare = spare[::10]
gc.collect()

# The block raises when internal RAM is full.
first = fill()
print("full:", 10 < first < 24)

# After the block, allocations are not held to internal RAM any more: 160 kB fit.
outside = [bytearray(4096) for _ in range(40)]
print("outside:", len(outside))
outside = None

# Internal RAM comes back when the buffers are collected.
gc.collect()
second = fill()
print("again:", first - second <= 1)
gc.collect()

# Small objects too, more of them than one area holds.
with microcontroller.internal_memory:
    tuples = [(i, i + 1) for i in range(1500)]
print("tuples:", len(tuples))
tuples = None
gc.collect()

# Garbage made in the block is collected before more internal RAM is taken: 400 kB of
# temporary buffers pass through 96 kB.
with microcontroller.internal_memory:
    for i in range(200):
        temporary = bytearray(2000)
print("temporary:", len(temporary))
print("done")
"""


@pytest.mark.circuitpy_drive({"code.py": CODE})
def test_internal_memory(circuitpython):
    """Allocations in the block come from the 96 kB set aside, the others do not."""
    circuitpython.wait_until_done()

    output = circuitpython.serial.all_output
    assert "full: True" in output
    assert "outside: 40" in output
    assert "again: True" in output
    assert "tuples: 1500" in output
    assert "temporary: 2000" in output
    assert "done" in output
