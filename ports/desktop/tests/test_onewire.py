"""1-Wire on the virtual board: python3 test_onewire.py /path/to/circuitpython

[ds18b20] puts DS18B20 thermometers on a pin's bus; adafruit_onewire finds them and
adafruit_ds18x20 reads them, as on a board. The panel's "set NAME CELSIUS" changes one.
"""

import os, sys
from harness import T, check, fetch_libs, run

LIB = os.path.join(T, "onewire_lib")
try:
    fetch_libs(LIB, ["adafruit-circuitpython-onewire", "adafruit-circuitpython-ds18x20"])
except Exception as e:
    print("SKIP test_onewire: the libraries could not be fetched (%s)" % e)
    sys.exit(0)
FILES = {}
for root, _, names in os.walk(LIB):
    for n in names:
        p = os.path.join(root, n)
        FILES["lib/" + os.path.relpath(p, LIB).replace(os.sep, "/")] = open(p, "rb").read()

BOARD = '[pins]\nOW = "GPIO5"\nEMPTY = "GPIO6"\n[ds18b20]\nT1 = "OW 21.6"\nT2 = "OW -10.25"\n'

CODE = """import board, time, onewireio
from adafruit_onewire.bus import OneWireBus
from adafruit_onewire.device import OneWireDevice
from adafruit_ds18x20 import DS18X20
bus = OneWireBus(board.OW)
roms = bus.scan()
print("found", len(roms), sorted(r.family_code for r in roms), all(bus.crc8(r.rom) == 0 for r in roms))
d = OneWireDevice(bus, roms[0])
with d:
    d.write(bytes([0xBE]))
    s = bytearray(9)
    d.readinto(s)
print("power on", (s[1] << 8 | s[0]) / 16, bus.crc8(s) == 0)
sensors = [DS18X20(bus, r) for r in roms]
print("temps", sorted(s.temperature for s in sensors))
sensors[0].resolution = 9
print("nine bits", sensors[0].resolution, sorted([sensors[0].temperature * 2 % 1 == 0]))
for s in sensors:
    s.resolution = 12
print("first")
time.sleep(1)
print("then", sorted(s.temperature for s in sensors))
e = onewireio.OneWire(board.EMPTY)
print("empty bus", e.reset(), e.read_bit())
print("done")
"""

out, trace = run(CODE, "wait first\nset T1 30.5\n", "done", BOARD, FILES)
check("both thermometers found, family 0x28, ROM CRCs right", "found 2 [40, 40] True" in out, out)
check("before a conversion the scratchpad holds 85 C, CRC right", "power on 85.0 True" in out, out)
check("adafruit_ds18x20 reads both (12 bits)", "temps [-10.25, 21.625]" in out, out)
check("9 bits: half degrees", "nine bits 9 [True]" in out, out)
check("set NAME CELSIUS changes one", "then [-10.25, 30.5]" in out, out)
check("set is traced", "PANEL T1 = 30.50 C" in trace, trace)
check("a pin without thermometers: nothing answers", "empty bus True True" in out, out)

# The bus as a real one behaves where programs go wrong.
EDGE = """import board, lab, onewireio
ow = onewireio.OneWire(board.OW)
def write(b):
    for i in range(8):
        ow.write_bit(bool(b >> i & 1))
def read(n):
    out = bytearray(n)
    for k in range(n):
        for i in range(8):
            out[k] |= ow.read_bit() << i
    return out
def crc8(data):
    crc = 0
    for b in data:
        for _ in range(8):
            mix = (crc ^ b) & 1
            crc >>= 1
            if mix:
                crc ^= 0x8C
            b >>= 1
    return crc
ow.reset()
write(0xEC)
print("alarm at power on", ow.read_bit(), ow.read_bit())
ow.reset()
ow.write_bit(True); ow.write_bit(True); ow.write_bit(True)
ow.reset()
write(0x33)
both = read(8)
print("half a byte forgotten", both[0] == 0x28)
ow.reset()
write(0xCC)
write(0x44)
ow.reset()
write(0xCC)
write(0xBE)
print("skip rom collides", crc8(read(9)) != 0)
ow.reset()
write(0x33)
lab.detach("T2")
one = read(8)
print("detached stops", crc8(one) == 0)
for value in ("nan", "abc"):
    try:
        lab.panel("set T1 " + value)
        print("taken", value)
    except ValueError as e:
        print("refused", value)
print("edge done")
"""
out, _ = run(EDGE, "", "edge done", BOARD, FILES)
check("ALARM SEARCH finds nobody before a conversion", "alarm at power on True True" in out, out)
check("a reset forgets a half-written byte", "half a byte forgotten True" in out, out)
check(
    "SKIP ROM + READ SCRATCHPAD with two collide (CRC fails)", "skip rom collides True" in out, out
)
check("a thermometer detached mid-transaction stops answering", "detached stops True" in out, out)
check(
    "set NAME nan and set NAME abc are refused", "refused nan" in out and "refused abc" in out, out
)
