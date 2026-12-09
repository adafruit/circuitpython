"""board.DISPLAY as an e-paper: python3 test_board_epaper.py /path/to/circuitpython

A board file's [board] display = "epaper ..." makes board.DISPLAY an EPaperDisplay on a fourwire
bus of the virtual board, as a MagTag's board.c does, instead of the window: the program meets
its refresh rate (time_to_refresh, "Refresh too soon") and busy time, and the panel EPD shows it.
"""

import subprocess
from harness import BIN, HEADLESS, board_file, check, drive, launch

BOARD = """[pins]
EPD_BUSY = "GPIO23"
EPD_RESET = "GPIO24"
EPD_DC = "GPIO25"
EPD_CS = "GPIO26"

[board]
display_size = "296x128"
display = "epaper sck=GPIO10 mosi=GPIO11 cs=EPD_CS dc=EPD_DC reset=EPD_RESET busy=EPD_BUSY gray"
"""

CODE = """import board, displayio, supervisor, time
d = board.DISPLAY
print("type", type(d).__name__, d.width, d.height, supervisor.runtime.display is d)
print("first wait", d.time_to_refresh)
g = displayio.Group()
bmp = displayio.Bitmap(d.width, d.height, 2)
pal = displayio.Palette(2)
pal[0], pal[1] = 0xFFFFFF, 0x000000
for y in range(d.height // 2):
    for x in range(d.width // 2):
        bmp[x, y] = 1
g.append(displayio.TileGrid(bmp, pixel_shader=pal))
d.root_group = g
time.sleep(d.time_to_refresh)
d.refresh()
print("busy after refresh", d.busy)
try:
    d.refresh()
    print("second refresh ok")
except RuntimeError as e:
    print("second refresh:", e)
print("next in", round(d.time_to_refresh))
t = time.monotonic()
while d.busy and time.monotonic() - t < 5:
    time.sleep(0.01)
print("refreshed, busy", d.busy)
"""


def quarters(b):
    p = b.pixels("EPD")
    w, h = p.width, p.height
    return [
        p[w // 4, h // 4],
        p[3 * w // 4, h // 4],
        p[w // 4, 3 * h // 4],
        p[3 * w // 4, 3 * h // 4],
    ]


with launch(CODE, board=BOARD) as b:
    out = b.wait("refreshed", timeout=30)
    out += b.wait("\n", timeout=5)
    check(
        "board.DISPLAY is an EPaperDisplay of the board file's size, the runtime's display",
        "type EPaperDisplay 296 128 True" in out,
        out[:300],
    )
    check(
        "the refresh too soon is refused, as on the board",
        "second refresh: Refresh too soon" in out,
        out[-300:],
    )
    check("time_to_refresh counts the board's seconds per frame", "next in 5" in out, out[-300:])
    check(
        "busy after the refresh, then not",
        "busy after refresh True" in out and "refreshed, busy False" in out,
        out[-300:],
    )
    p = b.pixels("EPD")
    check(
        "the panel EPD, upright, as large", (p.width, p.height) == (296, 128), (p.width, p.height)
    )
    q = quarters(b)
    check(
        "the picture: the top left quarter black",
        q == [0, 0xFFFFFF, 0xFFFFFF, 0xFFFFFF],
        [hex(c) for c in q],
    )
    d = b.pixels("DISPLAY")
    check(
        "DISPLAY in the API is the e-paper's picture",
        (d.width, d.height, d[10, 10]) == (296, 128, 0),
        (d.width, d.height),
    )

# The run ends: the display and its six pins stay the board's; a reload refreshes it again.
SHORT = """import board, displayio
d = board.DISPLAY
g = displayio.Group()
bmp = displayio.Bitmap(d.width, d.height, 2)
pal = displayio.Palette(2)
pal[0], pal[1] = 0xFFFFFF, 0x000000
bmp.fill(RUN)
g.append(displayio.TileGrid(bmp, pixel_shader=pal))
d.root_group = g
while d.time_to_refresh > 0:
    pass
d.refresh()
while d.busy:
    pass
print("refreshed", RUN)
"""
with launch(SHORT.replace("RUN", "1"), board=BOARD) as b:
    b.wait("refreshed 1", timeout=30)
    b.wait("Code done running.", timeout=10)
    left = b.after_run()["leaked_pins"]
    check("after the run no pin leaks", left == [], left)
    b.reload()
    out = b.wait("refreshed 1", timeout=30)
    check("a reload refreshes board.DISPLAY again", "refreshed 1" in out, out[-200:])
    check(
        "the panel shows the second run's picture",
        b.pixels("EPD")[5, 5] == 0,
        hex(b.pixels("EPD")[5, 5]),
    )

# The panel's refresh time from an [spi] line on the same chip select.
SLOW = BOARD + '\n[spi]\nEPD = "epaper cs=EPD_CS refresh_ms=1500"\n'
TIMED = """import board, time
d = board.DISPLAY
while d.time_to_refresh > 0:
    pass
d.refresh()
t = time.monotonic()
while d.busy:
    pass
print("busy for", round(time.monotonic() - t, 1))
"""
with launch(TIMED, board=SLOW) as b:
    out = b.wait("busy for", timeout=30) + b.wait("\n", timeout=5)
    check(
        "[spi] refresh_ms on its chip select sets the busy time",
        "busy for 1.5" in out or "busy for 1.4" in out,
        out[-100:],
    )

# A size whose sides are not whole bytes, turned the other way.
ODD = BOARD.replace('"296x128"', '"250x122"').replace(" gray", " rotation=90")
with launch(CODE, board=ODD) as b:
    out = b.wait("refreshed", timeout=30)
    p = b.pixels("EPD")
    q = quarters(b)
    check(
        "250x122 at rotation 90: the panel as large, the picture upright",
        (p.width, p.height) == (250, 122) and q == [0, 0xFFFFFF, 0xFFFFFF, 0xFFFFFF],
        ((p.width, p.height), [hex(c) for c in q]),
    )

# The MagTag's buttons answer their keys with no display window open.
KEYS = board_file("sleep 1500\ndown z\nsleep 400\nup z\n", "keys.txt")
BUTTON = """import board, digitalio, time
b = digitalio.DigitalInOut(board.BUTTON_A)
b.pull = digitalio.Pull.UP
print("ready", type(board.DISPLAY).__name__)
t = time.monotonic()
while b.value and time.monotonic() - t < 10:
    time.sleep(0.01)
print("pressed" if not b.value else "never pressed")
"""
KEYED = BOARD.replace("[board]", '[button]\nBUTTON_A = "key=Z"\n\n[board]').replace(
    "[pins]\n", '[pins]\nBUTTON_A = "GPIO4"\n'
)
with launch(BUTTON, board=KEYED, env=dict(HEADLESS, CIRCUITPY_TEST_KEYS=KEYS)) as b:
    out = b.wait("pressed", timeout=20)
    check(
        "a key presses the board file's button with the e-paper as board.DISPLAY",
        "ready EPaperDisplay" in out and "never" not in out,
        out[-200:],
    )

# The program releases the board's display and makes its own on the same pins: the panel answers.
OWN = """import board, displayio, epaperdisplay, fourwire, busio, time
displayio.release_displays()
spi = busio.SPI(board.GPIO10, board.GPIO11)
bus = fourwire.FourWire(spi, command=board.EPD_DC, chip_select=board.EPD_CS, reset=board.EPD_RESET)
start = b"\\x12\\x80\\x00\\x14" b"\\x11\\x00\\x01\\x03"
d = epaperdisplay.EPaperDisplay(bus, start, b"\\x10\\x80\\x01\\x01\\x64", width=296, height=128,
    rotation=270, ram_width=250, ram_height=296, busy_pin=board.EPD_BUSY, busy_state=True,
    write_black_ram_command=0x24, write_color_ram_command=0x26, set_column_window_command=0x44,
    set_row_window_command=0x45, set_current_column_command=0x4E, set_current_row_command=0x4F,
    refresh_display_command=0x20, address_little_endian=True, two_byte_sequence_length=True)
g = displayio.Group()
bmp = displayio.Bitmap(296, 128, 2)
pal = displayio.Palette(2)
pal[0], pal[1] = 0xFFFFFF, 0x000000
for y in range(64, 128):
    for x in range(148, 296):
        bmp[x, y] = 1
g.append(displayio.TileGrid(bmp, pixel_shader=pal))
d.root_group = g
d.refresh()
while d.busy:
    time.sleep(0.01)
print("own refreshed")
"""
with launch(OWN, board=BOARD) as b:
    out = b.wait("own refreshed", timeout=30)
    q = quarters(b)
    check(
        "released, the program's own SSD1680 on the same pins draws on the panel",
        q == [0xFFFFFF, 0xFFFFFF, 0xFFFFFF, 0],
        [hex(c) for c in q],
    )

with launch('import board\nprint("type", type(board.DISPLAY).__name__)\n') as b:
    out = b.wait("type", timeout=10) + b.wait("\n", timeout=5)
    check(
        "without the setting board.DISPLAY is the window", "FramebufferDisplay" in out, out[-100:]
    )

for bad, why in (
    ('display = "epaper cs=GPIO26"', "give sck, mosi"),
    ('display = "lcd"', "expected"),
    ('display = "296x128"', "the size is display_size"),
    (
        'display = "epaper sck=GPIO10 mosi=GPIO11 cs=GPIO26 dc=GPIO25 reset=GPIO24 busy=NOPE"',
        "no pin NOPE",
    ),
):
    p = subprocess.run(
        [BIN, "--drive", drive(""), "--board-file", board_file("[board]\n" + bad + "\n")],
        capture_output=True,
        text=True,
        timeout=20,
        env=HEADLESS,
    )
    check(
        "a wrong display line stops the start: " + why,
        p.returncode != 0 and why in p.stderr,
        (p.returncode, p.stderr[-200:]),
    )
print("DONE")
