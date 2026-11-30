"""Real pins through an MCP2222: python3 test_mcp2222.py /path/to/circuitpython

Skips when no MCP2222 is found. Tiers by what is wired, through the environment:
  MCP2222_LOOP=G0,G1     a wire between two GPIO (tier 2)
  MCP2222_UART_LOOP=1    TX wired to RX (tier 2b)
  MCP2222_SPI_LOOP=1     MOSI wired to MISO (tier 2c)
  MCP2222_PCF8523=0x68   a PCF8523 clock on the chip's SCL/SDA, e.g. on STEMMA QT (tier 3)
"""

import os
from harness import Chip, check, fetch_libs

chip = Chip("mcp2222", ("no MCP2222 found", "libusb-1.0 not found"))
run, D = chip.run, chip.D

# tier 1: the board, GPIO, the buses, reloads
ok, text = run(
    'import board\nprint("id", board.board_id)\n'
    'print("names", sorted(n for n in dir(board) if n[0] in "GMS" and n != "SPI"))\n',
    "names [",
)
check(
    "board_id and pin names",
    "id mcp2222" in text
    and "names ['G0', 'G1', 'G2', 'G3', 'G4', 'G5', 'MISO', 'MOSI', 'SCK', 'SCL', 'SCLK', 'SDA']"
    in text,
    text,
)
run(
    """import board, digitalio
try:
    digitalio.DigitalInOut(board.SCL)
    print("scl accepted")
except ValueError as e:
    print("scl VE", "Invalid pin" in str(e))
""",
    "scl VE True",
    name="digitalio on SCL raises",
)
run(
    """import board, digitalio
d = digitalio.DigitalInOut(board.G0)
try:
    d.switch_to_input(digitalio.Pull.DOWN)
    print("down accepted")
except ValueError:
    print("down VE")
d.switch_to_input(digitalio.Pull.UP)
print("pull up", d.value)
""",
    "pull up True",
    name="Pull.DOWN raises, Pull.UP reads high",
)
run(
    """import board, digitalio
for p in (board.G0, board.G3, board.G5):
    d = digitalio.DigitalInOut(p)
    d.switch_to_output(True)
    a = d.value
    d.value = False
    print("readback", a, d.value)
    d.deinit()
""",
    "readback True False",
    name="outputs read back, also on IO3 and IO5 (a clock and an alert pin by default)",
)
run(
    """import board, digitalio, supervisor
if supervisor.runtime.run_reason == supervisor.RunReason.STARTUP:
    digitalio.DigitalInOut(board.G2).switch_to_output(True)
    supervisor.reload()
else:
    d = digitalio.DigitalInOut(board.G2)
    d.switch_to_output(False)
    print("after reload", d.value)
""",
    "after reload False",
    timeout=15,
    name="soft reload keeps the device",
)
chip.after_reset(
    """import board, digitalio, microcontroller
if first:
    microcontroller.reset()
else:
    d = digitalio.DigitalInOut(board.G2); d.switch_to_output(True)
    print("after reset", d.value)
""",
    "after reset True",
    "microcontroller.reset re-opens the device",
)
chip.second_refused("cannot open MCP2222")
run(
    """import board, busio, digitalio
spi = board.SPI()
while not spi.try_lock():
    pass
spi.configure(baudrate=1000000)
cs = digitalio.DigitalInOut(board.G4)
cs.switch_to_output(True)
cs.value = False
spi.write(bytes(range(100)))
buf = bytearray(70)
spi.readinto(buf, write_value=0xFF)
cs.value = True
print("spi", spi.frequency, len(buf))
""",
    "spi 750000 70",
    name="spi: the speed below the one asked for, a write and a read, G4 as the chip select",
)
run(
    """import board, busio
i2c = busio.I2C(board.SCL, board.SDA)
while not i2c.try_lock():
    pass
try:
    i2c.writeto(0x55, b"\\x00")
    print("absent accepted")
except OSError as e:
    print("absent errno", e.errno, "scan ok", 0x55 not in i2c.scan())
""",
    "absent errno 19 scan ok True",
    timeout=20,
    name="i2c absent address errno 19",
)
ok, text, lines = run(
    """import board, busio
i2c = busio.I2C(board.SCL, board.SDA)
while not i2c.try_lock():
    pass
try:
    i2c.writeto(0x55, bytes([1, 2, 0xab]))
except OSError:
    pass
i2c.scan()
print("traced")
""",
    "traced",
    timeout=20,
    traced=True,
)
check(
    "trace: a write to an absent address",
    any(
        l.split()[1:] == ["I2C", "0x55", "W", "01", "02", "ab", "->", "NACK"]
        for l in lines
        if len(l.split()) > 1
    ),
    "\n".join(lines[:5]),
)
check(
    "trace: the scan's probes",
    sum(1 for l in lines if " probe" in l) >= 100
    and any(l.endswith("0x55 probe -> NACK") for l in lines),
    "\n".join(lines[-3:]),
)

# tier 2: a wire between two GPIO
loop = os.environ.get("MCP2222_LOOP")
if loop:
    a, b = loop.split(",")
    for x, y in ((a, b), (b, a)):
        run(
            """import board, digitalio
a = digitalio.DigitalInOut(board.%s); b = digitalio.DigitalInOut(board.%s)
a.switch_to_output(True); r1 = b.value
a.value = False; r2 = b.value
print("loop", r1, r2)
"""
            % (x, y),
            "loop True False",
            name="loop drives %s -> %s" % (x, y),
        )
    run(
        """import board, digitalio
a = digitalio.DigitalInOut(board.%s); b = digitalio.DigitalInOut(board.%s)
b.switch_to_input(digitalio.Pull.UP)
a.switch_to_output(False, drive_mode=digitalio.DriveMode.OPEN_DRAIN)
lo = b.value
a.value = True
print("open drain", lo, b.value)
"""
        % (a, b),
        "open drain False True",
        name="open drain pulls low and lets go to the pull-up",
    )
else:
    print("SKIP tier 2 (set MCP2222_LOOP=G0,G1)")

# tier 2b: the chip's own serial port with TX wired to RX
if os.environ.get("MCP2222_UART_LOOP"):
    run(
        """import board, busio
uart = busio.UART(board.TX, board.RX, baudrate=115200, timeout=1)
uart.reset_input_buffer()
uart.write(b"loop 123")
print("uart", uart.read(8))
""",
        "uart b'loop 123'",
        timeout=15,
        name="uart through the chip's serial port, TX wired to RX",
    )
else:
    print("SKIP tier 2b (set MCP2222_UART_LOOP=1 with TX wired to RX)")

# tier 2c: MOSI wired to MISO
if os.environ.get("MCP2222_SPI_LOOP"):
    run(
        """import board
spi = board.SPI()
while not spi.try_lock():
    pass
spi.configure(baudrate=3000000)
out = bytes((i * 7) & 0xFF for i in range(300))
back = bytearray(300)
spi.write_readinto(out, back)
fill = bytearray(10)
spi.readinto(fill, write_value=0x5A)
print("spi loop", bytes(back) == out, fill == bytearray([0x5A] * 10))
""",
        "spi loop True True",
        timeout=15,
        name="spi loopback: 300 bytes full duplex, a read sends its fill byte",
    )
else:
    print("SKIP tier 2c (set MCP2222_SPI_LOOP=1 with MOSI wired to MISO)")

# tier 3: a PCF8523 real-time clock on the chip's bus (STEMMA QT)
rtc = os.environ.get("MCP2222_PCF8523")
if rtc:
    addr = int(rtc, 0)
    run(
        """import board, busio
i2c = busio.I2C(board.SCL, board.SDA)
while not i2c.try_lock():
    pass
before = bytearray(20); long = bytearray(1100); after = bytearray(20)
i2c.writeto_then_readfrom(%d, b"\\x00", before)
i2c.writeto_then_readfrom(%d, b"\\x00", long)
i2c.writeto_then_readfrom(%d, b"\\x00", after)
# the register pointer wraps every 20 bytes; the clock may tick meanwhile
same = sum(1 for i in range(1100) if long[i] in (before[i %% 20], after[i %% 20]))
print("long read", same == 1100, same)
"""
        % (addr, addr, addr),
        "long read True",
        timeout=20,
        name="i2c write-read with a long read (1100 bytes)",
    )
    run(
        """import board, busio
i2c = busio.I2C(board.SCL, board.SDA)
while not i2c.try_lock():
    pass
regs = bytearray(20)
i2c.writeto_then_readfrom(%d, b"\\x00", regs)
i2c.writeto(%d, b"\\x00" + bytes(regs) * 6 + bytes(regs[:7]))
back = bytearray(20)
i2c.writeto_then_readfrom(%d, b"\\x00", back)
print("long write", back[0:3] == regs[0:3] and back[6:] == regs[6:])
"""
        % (addr, addr, addr),
        "long write True",
        timeout=20,
        name="i2c long write to the clock (three packets)",
    )
    fetch_libs(
        os.path.join(D, "lib"),
        [
            "adafruit-circuitpython-pcf8523",
            "adafruit-circuitpython-register",
            "adafruit-circuitpython-busdevice",
        ],
    )
    ok, text = run(
        """import board, adafruit_pcf8523.pcf8523 as pcf
rtc = pcf.PCF8523(board.I2C())
t = rtc.datetime
print("rtc", t.tm_year, t.tm_mon, 2000 <= t.tm_year <= 2099 and 1 <= t.tm_mon <= 12)
""",
        "rtc ",
        timeout=15,
    )
    check(
        "pcf8523 library reads the clock",
        ok and " True" in text.split("rtc ")[-1].splitlines()[0],
        text,
    )
else:
    print("SKIP tier 3 (set MCP2222_PCF8523=0x68)")
print("DONE")
