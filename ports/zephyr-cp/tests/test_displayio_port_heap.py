# SPDX-FileCopyrightText: Copyright (c) 2026
# SPDX-License-Identifier: MIT

"""Native display/owner lifetime tests for port-heap allocated objects."""

import pytest


SHARED_BUS_CODE = """\
import board
import busdisplay
import displayio
import fourwire
import gc
import supervisor
import time
from microcontroller import pin

def check_deinited(operation):
    try:
        operation()
    except ValueError:
        return
    raise AssertionError('released object used')

board_display_type = type(board.DISPLAY)
board_display = board.DISPLAY
board_bus = getattr(board_display, 'bus', None)
assert board_display
displayio.release_displays()
assert not board_display
assert not board.DISPLAY
operations = (
    lambda: board_display.refresh(),
    lambda: board_display.auto_refresh,
    lambda: setattr(board_display, 'auto_refresh', False),
    lambda: board_display.brightness,
    lambda: setattr(board_display, 'brightness', 1.0),
    lambda: board_display.width,
    lambda: board_display.height,
    lambda: board_display.rotation,
    lambda: setattr(board_display, 'rotation', 0),
    lambda: board_display.root_group,
    lambda: setattr(board_display, 'root_group', None),
)
if board_bus is not None:
    operations += (
        lambda: board_display.bus,
        lambda: board_display.fill_row(0, bytearray(2)),
        lambda: board_bus.reset(),
        lambda: board_bus.send(0, b''),
    )
for operation in operations:
    check_deinited(operation)
assert type(board.DISPLAY) is board_display_type
board.DISPLAY.deinit()
assert supervisor.runtime.display is None
check_deinited(lambda: setattr(supervisor.runtime, 'display', board.DISPLAY))
assert supervisor.runtime.display is None

bus = fourwire.FourWire(board.SPI(), command=pin.P_10, chip_select=pin.P_11, reset=pin.P_12)
assert bus
displays = [busdisplay.BusDisplay(bus, b'', width=64, height=64, auto_refresh=False)
    for _ in range(4)]
assert all(displays)
assert all(display.bus is bus for display in displays)
assert supervisor.runtime.display is None
assert all(type(display) is busdisplay.BusDisplay for display in displays)

# Repeatedly drop secondary references. LVGL draw buffers make a finalization
# failure exhaust the native simulator's port heap quickly.
for i in range(200):
    temporary = busdisplay.BusDisplay(bus, b'', width=64, height=64, auto_refresh=False)
    if i % 4 == 0:
        gc.collect()
del temporary
gc.collect()

class CustomDisplay(busdisplay.BusDisplay):
    pass

custom = CustomDisplay(bus, b'', width=64, height=64, auto_refresh=False)
assert custom
assert isinstance(custom, busdisplay.BusDisplay)
assert custom.bus is bus
supervisor.runtime.display = custom
assert supervisor.runtime.display is custom

# Each display must keep its root group alive while another display has its own
# root group and Python holds no other reference.
def set_group(display, x):
    display.root_group = displayio.Group(x=x)

set_group(displays[1], 37)
set_group(custom, 42)
gc.collect()
groups = [displayio.Group(x=i) for i in range(32)]
assert displays[1].root_group not in groups
assert displays[1].root_group.x == 37
assert custom.root_group.x == 42
custom.root_group = None

# Removing one display does not release a shared owner.
displays[0].deinit()
displays[0].deinit()
assert not displays[0]
assert displays[1]
assert bus
bus.reset()
assert displays[1].width == 64
try:
    displays[0].refresh()
    raise AssertionError('released display used')
except ValueError:
    pass

# Owner-first release invalidates every attached display and is idempotent.
bus.deinit()
bus.deinit()
assert not bus
for display in displays[1:] + [custom]:
    assert not display
    display.deinit()
check_deinited(lambda: setattr(supervisor.runtime, 'display', custom))

print('shared bus lifetime ok')
while True:
    time.sleep(1)
"""


BUS_REUSE_AFTER_GC_CODE = """\
import board
import busdisplay
import displayio
import fourwire
import gc
import time
from microcontroller import pin

displayio.release_displays()
bus = fourwire.FourWire(board.SPI(), command=pin.P_10, chip_select=pin.P_11, reset=pin.P_12)

def create_display():
    return busdisplay.BusDisplay(bus, b'', width=64, height=64, auto_refresh=False)

# No display retains this bus after each collection, but Python still does.
for _ in range(8):
    create_display()
    gc.collect()
    bus.reset()
replacement = create_display()
assert replacement.bus is bus
replacement.refresh()
print('collected displays left the bus usable')
while True:
    time.sleep(1)
"""


RELEASE_PRIMARY_CODE = """\
import board
import busdisplay
import displayio
import fourwire
import supervisor
import time
from microcontroller import pin

displayio.release_displays()
bus = fourwire.FourWire(board.SPI(), command=pin.P_10, chip_select=pin.P_11)
primary = busdisplay.BusDisplay(bus, b'', width=64, height=64, auto_refresh=False)
secondary = busdisplay.BusDisplay(bus, b'', width=64, height=64, auto_refresh=False)
supervisor.runtime.display = primary
assert supervisor.runtime.display is primary

displayio.release_displays()
displayio.release_displays()
assert supervisor.runtime.display is None
for display in (primary, secondary):
    display.deinit()
    assert not display
    try:
        display.refresh()
        raise AssertionError('released shared display used')
    except ValueError:
        pass
bus.deinit()
print('primary release ok')
while True:
    time.sleep(1)
"""


UNRELATED_OWNER_CODE = """\
import board
import busdisplay
import displayio
import fourwire
import time
from microcontroller import pin

displayio.release_displays()
primary_bus = fourwire.FourWire(board.SPI(), command=pin.P_10, chip_select=pin.P_11)
other_bus = fourwire.FourWire(board.SPI(), command=pin.P_20, chip_select=pin.P_21)
unattached = fourwire.FourWire(board.SPI(), command=None, chip_select=None)
primary = busdisplay.BusDisplay(primary_bus, b'', width=64, height=64, auto_refresh=False)
other = busdisplay.BusDisplay(other_bus, b'', width=64, height=64, auto_refresh=False)
displayio.release_displays()
assert other.width == 64
assert other.bus is other_bus
unattached.send(0x00, b'')
primary.deinit()
other.deinit()
other_bus.deinit()
unattached.deinit()
print('unrelated owner ok')
while True:
    time.sleep(1)
"""


SOFT_RELOAD_CODE = """\
import board
import busdisplay
import displayio
import fourwire
import supervisor
import time
from microcontroller import pin

try:
    with open('display-run.txt', 'r') as f:
        run = int(f.read()) + 1
except OSError:
    run = 0
with open('display-run.txt', 'w') as f:
    f.write(str(run))

if run == 0:
    displayio.release_displays()
    bus = fourwire.FourWire(board.SPI(), command=pin.P_10, chip_select=pin.P_11)
    primary = busdisplay.BusDisplay(bus, b'', width=64, height=64, auto_refresh=False)
    secondary = busdisplay.BusDisplay(bus, b'', width=64, height=64, auto_refresh=False)
    supervisor.runtime.display = primary
    assert supervisor.runtime.display is primary
    assert secondary.bus is bus
    print('reload first')
else:
    # The native primary survives, but its old VM proxy does not.
    primary = supervisor.runtime.display
    assert primary is not None
    assert primary.width == 64
    bus = primary.bus
    secondary = busdisplay.BusDisplay(bus, b'', width=64, height=64, auto_refresh=False)
    assert secondary.bus is bus
    primary.deinit()
    assert secondary.width == 64
    secondary.deinit()
    bus.deinit()
    print('soft reload lifetime ok')
time.sleep(1)
print('done')
"""


BOARD_AND_PRIMARY_CODE = """\
import board
import busdisplay
import displayio
import fourwire
import supervisor
import time
from microcontroller import pin

try:
    with open('display-run.txt', 'r') as f:
        run = int(f.read()) + 1
except OSError:
    run = 0
with open('display-run.txt', 'w') as f:
    f.write(str(run))

builtin = board.DISPLAY
assert builtin is not None
if run == 0:
    runtime = supervisor.runtime.display
    assert runtime is not None
    assert runtime.width == builtin.width
    builtin.root_group = displayio.Group()
    bus = fourwire.FourWire(board.SPI(), command=pin.P_10, chip_select=pin.P_11)
    primary = busdisplay.BusDisplay(bus, b'', width=64, height=64, auto_refresh=False)
    supervisor.runtime.display = primary
    print('two displays before reload')
elif run == 1:
    primary = supervisor.runtime.display
    assert primary is not builtin
    assert primary.width == 64
    assert builtin.width > 0
    builtin.root_group = displayio.Group()
    supervisor.runtime.display = None
    print('primary cleared before reload')
else:
    assert supervisor.runtime.display is None
    assert builtin.width > 0
    builtin.auto_refresh = False
    builtin.root_group = displayio.Group()
    builtin.refresh()
    displayio.release_displays()
    assert supervisor.runtime.display is None
    assert not board.DISPLAY
    print('built-in survived both reloads')
time.sleep(1)
"""


SUBCLASS_AND_RELEASED_BUILTIN_CODE = """\
import board
import busdisplay
import fourwire
import supervisor
import time
from microcontroller import pin

try:
    with open('display-run.txt', 'r') as f:
        run = int(f.read()) + 1
except OSError:
    run = 0
with open('display-run.txt', 'w') as f:
    f.write(str(run))

if run == 0:
    class CustomDisplay(busdisplay.BusDisplay):
        pass

    bus = fourwire.FourWire(board.SPI(), command=pin.P_10, chip_select=pin.P_11)
    custom = CustomDisplay(bus, b'', width=64, height=64, auto_refresh=False)
    supervisor.runtime.display = custom
    # In the same run, the assigned object comes back.
    assert supervisor.runtime.display is custom
    # Release the built-in display while it is not the primary display.
    assert board.DISPLAY
    board.DISPLAY.deinit()
    assert not board.DISPLAY
    print('subclass primary set, built-in released')
else:
    # The subclass object belonged to the old VM. The primary display is now
    # a plain object of its native type.
    primary = supervisor.runtime.display
    assert type(primary) is busdisplay.BusDisplay
    assert primary.width == 64
    # A released built-in display stays released until a hard reset.
    assert not board.DISPLAY
    try:
        supervisor.runtime.display = board.DISPLAY
        raise AssertionError('released display assigned')
    except ValueError:
        pass
    assert supervisor.runtime.display is primary
    bus = primary.bus
    primary.deinit()
    bus.deinit()
    print('subclass read back as native type, built-in still released')
time.sleep(1)
"""


BOARD_GROUP_LIFETIME_CODE = """\
import board
import displayio
import gc
import supervisor
import time

builtin = board.DISPLAY
try:
    with open('display-run.txt', 'r') as f:
        run = int(f.read())
except OSError:
    run = 0

if run == 0:
    # Clearing the primary stops the terminal but leaves the display usable.
    terminal_tiles = displayio.CIRCUITPYTHON_TERMINAL[0]
    terminal_tiles[0, 0] = 1
    assert terminal_tiles[0, 0] == 1
    supervisor.runtime.display = None
    assert terminal_tiles[0, 0] == 0

    # A built-in display must keep its group alive even when it's not primary
    # and no Python variable refers to the group.
    def attach_group():
        builtin.root_group = displayio.Group(x=37)

    attach_group()
    gc.collect()
    groups = [displayio.Group(x=i) for i in range(32)]
    assert builtin.root_group not in groups
    assert builtin.root_group.x == 37
    with open('display-run.txt', 'w') as f:
        f.write('1')
    print('built-in kept its group through GC')
elif run == 1:
    # The display survives, but the VM that owned the group did not.
    assert supervisor.runtime.display is None
    assert builtin.root_group is None
    builtin.root_group = displayio.Group(x=42)
    gc.collect()
    groups = [displayio.Group(x=i) for i in range(32)]
    assert builtin.root_group not in groups
    assert builtin.root_group.x == 42
    builtin.auto_refresh = False
    builtin.refresh()
    supervisor.runtime.display = builtin
    with open('display-run.txt', 'w') as f:
        f.write('2')
    print('built-in detached the old group on reload')
else:
    # The primary is still the board object, not a freshly created proxy.
    assert supervisor.runtime.display is builtin
    print('built-in identity survived reload')
time.sleep(1)
"""


EPAPER_SHARED_BUS_CODE = """\
import board
import busdisplay
import displayio
import epaperdisplay
import fourwire
import gc
import supervisor
import time
from microcontroller import pin

displayio.release_displays()
bus = fourwire.FourWire(board.SPI(), command=pin.P_10, chip_select=pin.P_11)
primary = busdisplay.BusDisplay(bus, b'', width=64, height=64, auto_refresh=False)
# The start sequence must survive GC without a Python reference. The stop
# sequence exercises a buffer slice that does not start at the base allocation.
secondary = epaperdisplay.EPaperDisplay(bus, bytes([0, 0x80, 80]),
    memoryview(bytes([0xff, 2, 0]))[1:], width=16, height=16,
    ram_width=16, ram_height=16, write_black_ram_command=0x24,
    refresh_display_command=0x20, refresh_time=0.01, seconds_per_frame=0)
supervisor.runtime.display = primary
assert secondary.bus is bus

def check_refresh_delay():
    # A new group forces a refresh even if there are no dirty pixels.
    secondary.root_group = displayio.Group()
    gc.collect()
    # Give GC a chance to reuse an unrooted backing allocation.
    junk = [bytes([0, 0x80, 0]) for _ in range(32)]
    junk.extend(bytearray([0xff, 0, 0x80, 0]) for _ in range(32))
    started = time.monotonic()
    secondary.refresh()
    assert time.monotonic() - started >= 0.07
    time.sleep(0.02)

check_refresh_delay()
# The replacement is a slice of a writable buffer, but stays fixed while in use.
secondary.update_refresh_mode(memoryview(bytearray([0xff, 0, 0x80, 80]))[1:],
    seconds_per_frame=0)
check_refresh_delay()
displayio.release_displays()
assert not bus
for display in (primary, secondary):
    assert not display
print('shared e-paper display released')
while True:
    time.sleep(1)
"""


FAILED_CONSTRUCTION_CODE = """\
import board
import busdisplay
import displayio
import fourwire
import gc
import supervisor
import time
from microcontroller import pin

displayio.release_displays()
bus = fourwire.FourWire(board.SPI(), command=pin.P_10, chip_select=pin.P_11)
for _ in range(16):
    try:
        busdisplay.BusDisplay(bus, b'', width=64, height=64, color_depth=1)
        raise AssertionError('LVGL accepted an unsupported depth')
    except NotImplementedError:
        pass
    assert supervisor.runtime.display is None
    gc.collect()
display = busdisplay.BusDisplay(bus, b'', width=64, height=64, auto_refresh=False)
supervisor.runtime.display = display
assert supervisor.runtime.display is display
assert display.bus is bus
print('failed construction left bus usable')
while True:
    time.sleep(1)
"""


PRIMARY_MOVE_FAILURE_CODE = """\
import busdisplay
import busio
import digitalio
import displayio
import fourwire
import gc
import supervisor
import time
from microcontroller import pin

try:
    with open('move-failure-run.txt', 'r') as f:
        run = int(f.read()) + 1
except OSError:
    run = 0
with open('move-failure-run.txt', 'w') as f:
    f.write(str(run))

if run == 0:
    displayio.release_displays()
    spi = busio.SPI(clock=pin.P_00, MOSI=pin.P_01, MISO=pin.P_02)
    bus = fourwire.FourWire(spi, command=pin.P_10, chip_select=pin.P_11)
    primary = busdisplay.BusDisplay(bus, b'', width=64, height=64, auto_refresh=False)
    backlight = digitalio.DigitalInOut(pin.P_12)
    secondary = busdisplay.BusDisplay(bus, b'', width=64, height=64,
        backlight=backlight, auto_refresh=False)
    supervisor.runtime.display = primary
    assert supervisor.runtime.display is primary

    # A deinitialized borrowed backlight makes only this display unmoveable.
    # It remains usable as primary for the rest of this VM.
    backlight.deinit()
    supervisor.runtime.display = secondary
    assert supervisor.runtime.display is secondary
    secondary.refresh()
    print('primary move failure accepted')
else:
    # The display survives, while the failed backlight move releases that
    # optional resource. Required bus move failures still release the display.
    primary = supervisor.runtime.display
    assert primary is not None
    assert primary.backlight is None
    primary.deinit()
    gc.collect()
    spi = busio.SPI(clock=pin.P_00, MOSI=pin.P_01, MISO=pin.P_02)
    spi.deinit()
    print('primary move failure handled on reload')
time.sleep(1)
print('done')
"""


@pytest.mark.parametrize(
    "board",
    ["native_native_sim", "native_native_sim_asan", "native_native_sim_lvgl_asan"],
    indirect=True,
)
@pytest.mark.circuitpy_drive({"code.py": SHARED_BUS_CODE})
@pytest.mark.duration(15)
def test_shared_bus_proxy_lifetime(circuitpython):
    circuitpython.wait_until_done()
    output = circuitpython.serial.all_output
    assert "shared bus lifetime ok" in output
    assert "Traceback" not in output


@pytest.mark.parametrize(
    "board", ["native_native_sim_asan", "native_native_sim_lvgl_asan"], indirect=True
)
@pytest.mark.circuitpy_drive({"code.py": BUS_REUSE_AFTER_GC_CODE})
@pytest.mark.duration(15)
def test_gc_of_last_display_leaves_bus_usable(circuitpython):
    circuitpython.wait_until_done()
    output = circuitpython.serial.all_output
    assert "collected displays left the bus usable" in output
    assert "Traceback" not in output


@pytest.mark.parametrize(
    "board",
    ["native_native_sim", "native_native_sim_asan", "native_native_sim_lvgl_asan"],
    indirect=True,
)
@pytest.mark.circuitpy_drive({"code.py": PRIMARY_MOVE_FAILURE_CODE})
@pytest.mark.port_resets(3)
@pytest.mark.duration(20)
def test_primary_resource_move_failure_is_handled_on_soft_reload(circuitpython):
    circuitpython.serial.wait_for("primary move failure accepted")
    circuitpython.serial.write("\x04")
    circuitpython.serial.wait_for("primary move failure handled on reload")
    circuitpython.wait_until_done()
    output = circuitpython.serial.all_output
    assert output.count("primary move failure accepted") == 1
    assert "Traceback" not in output


@pytest.mark.parametrize(
    "board",
    ["native_native_sim", "native_native_sim_asan", "native_native_sim_lvgl_asan"],
    indirect=True,
)
@pytest.mark.circuitpy_drive({"code.py": RELEASE_PRIMARY_CODE})
@pytest.mark.duration(15)
def test_primary_release_includes_shared_bus_displays(circuitpython):
    circuitpython.wait_until_done()
    output = circuitpython.serial.all_output
    assert "primary release ok" in output
    assert "Traceback" not in output


@pytest.mark.parametrize(
    "board",
    ["native_native_sim", "native_native_sim_asan", "native_native_sim_lvgl_asan"],
    indirect=True,
)
@pytest.mark.circuitpy_drive({"code.py": SOFT_RELOAD_CODE})
@pytest.mark.port_resets(3)
@pytest.mark.duration(15)
def test_primary_proxy_and_owner_survive_soft_reload(circuitpython):
    circuitpython.serial.wait_for("reload first")
    circuitpython.serial.write("\x04")
    circuitpython.serial.wait_for("soft reload lifetime ok")
    circuitpython.wait_until_done()
    output = circuitpython.serial.all_output
    assert output.count("reload first") == 1
    assert "Traceback" not in output


@pytest.mark.parametrize(
    "board",
    ["native_native_sim", "native_native_sim_asan", "native_native_sim_lvgl_asan"],
    indirect=True,
)
@pytest.mark.circuitpy_drive({"code.py": UNRELATED_OWNER_CODE})
@pytest.mark.duration(15)
def test_primary_release_leaves_unrelated_owner(circuitpython):
    circuitpython.wait_until_done()
    output = circuitpython.serial.all_output
    assert "unrelated owner ok" in output
    assert "Traceback" not in output


@pytest.mark.parametrize(
    "board",
    ["native_native_sim", "native_native_sim_asan", "native_native_sim_lvgl_asan"],
    indirect=True,
)
@pytest.mark.circuitpy_drive({"code.py": BOARD_AND_PRIMARY_CODE})
@pytest.mark.port_resets(4)
@pytest.mark.duration(20)
def test_builtin_survives_with_different_or_no_primary(circuitpython):
    circuitpython.serial.wait_for("two displays before reload")
    circuitpython.serial.write("\x04")
    circuitpython.serial.wait_for("primary cleared before reload")
    circuitpython.serial.write("\x04")
    circuitpython.serial.wait_for("built-in survived both reloads")
    circuitpython.wait_until_done()
    assert "Traceback" not in circuitpython.serial.all_output


@pytest.mark.parametrize(
    "board",
    ["native_native_sim", "native_native_sim_asan", "native_native_sim_lvgl_asan"],
    indirect=True,
)
@pytest.mark.circuitpy_drive({"code.py": SUBCLASS_AND_RELEASED_BUILTIN_CODE})
@pytest.mark.port_resets(3)
@pytest.mark.duration(20)
def test_subclass_primary_and_released_builtin_across_reload(circuitpython):
    circuitpython.serial.wait_for("subclass primary set, built-in released")
    circuitpython.serial.write("\x04")
    circuitpython.serial.wait_for("subclass read back as native type, built-in still released")
    circuitpython.wait_until_done()
    assert "Traceback" not in circuitpython.serial.all_output


@pytest.mark.parametrize(
    "board", ["native_native_sim_asan", "native_native_sim_lvgl_asan"], indirect=True
)
@pytest.mark.circuitpy_drive({"code.py": BOARD_GROUP_LIFETIME_CODE})
@pytest.mark.port_resets(4)
@pytest.mark.duration(20)
def test_builtin_group_lifetime(circuitpython):
    circuitpython.serial.wait_for("built-in kept its group through GC")
    circuitpython.serial.write("\x04")
    circuitpython.serial.wait_for("built-in detached the old group on reload")
    circuitpython.serial.write("\x04")
    circuitpython.serial.wait_for("built-in identity survived reload")
    circuitpython.wait_until_done()
    assert "Traceback" not in circuitpython.serial.all_output


@pytest.mark.parametrize("board", ["native_native_sim_lvgl_asan"], indirect=True)
@pytest.mark.circuitpy_drive({"code.py": FAILED_CONSTRUCTION_CODE})
@pytest.mark.duration(15)
def test_failed_constructor_leaves_no_display_and_keeps_bus(circuitpython):
    circuitpython.wait_until_done()
    output = circuitpython.serial.all_output
    assert "failed construction left bus usable" in output
    assert "Traceback" not in output


@pytest.mark.parametrize("board", ["native_native_sim_asan"], indirect=True)
@pytest.mark.circuitpy_drive({"code.py": EPAPER_SHARED_BUS_CODE})
@pytest.mark.duration(15)
def test_release_includes_epaper_on_primary_bus(circuitpython):
    circuitpython.wait_until_done()
    output = circuitpython.serial.all_output
    assert "shared e-paper display released" in output
    assert "Traceback" not in output
