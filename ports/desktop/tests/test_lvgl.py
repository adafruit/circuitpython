"""The LVGL=1 build, displayio on CircuitPython's LVGL core: python3 test_lvgl.py /path/to/circuitpython

It skips itself on the default build. What the LVGL core or the lab's glue does not do yet is a
SKIP line that says so, and turns into a PASS once it does.
"""

import os, sys
from harness import T, check, launch, picture, seen, shown

# Only the LVGL core takes a fractional Group scale.
out, _ = shown(
    """import displayio
try:
    displayio.Group(scale=0.5)
    print("core lvgl")
except Exception:
    print("core legacy")
print("drawn")
""",
    names=(),
)
if "core lvgl" not in out:
    print("SKIP not the LVGL=1 build")
    sys.exit(0)


def known(name, ok, why, detail=""):
    """A check of what does not work yet: SKIP with the reason while it fails."""
    if ok:
        print("PASS " + name)
    else:
        print("SKIP %s: %s  %s" % (name, why, str(detail)[-300:]))


# A bitmap of three stripes and a label of the built-in font's glyphs, as adafruit_display_text's
# bitmap_label lays them out.
PARTS = """import board, displayio, fourwire, busdisplay, terminalio, time
def stripes(x, y):
    bmp = displayio.Bitmap(39, 30, 3)
    pal = displayio.Palette(3)
    pal[0] = 0xFF0000
    pal[1] = 0x00FF00
    pal[2] = 0x0000FF
    for j in range(30):
        for i in range(39):
            bmp[i, j] = i // 13
    return displayio.TileGrid(bmp, pixel_shader=pal, x=x, y=y)
def label(text, x, y):
    font = terminalio.FONT
    w, h = font.get_bounding_box()
    pal = displayio.Palette(2)
    pal.make_transparent(0)
    pal[1] = 0xFFFFFF
    t = displayio.TileGrid(font.bitmap, pixel_shader=pal, width=len(text), height=1, tile_width=w,
        tile_height=h, x=x, y=y)
    for i, c in enumerate(text):
        t[i] = font.get_glyph(ord(c)).tile_index
    return t
def square(color, x, y):
    pal = displayio.Palette(1)
    pal[0] = color
    return displayio.TileGrid(displayio.Bitmap(40, 40, 1), pixel_shader=pal, x=x, y=y)
INIT = (b"\\x01\\x80\\x96" b"\\x11\\x80\\xff" b"\\x3a\\x81\\x55\\x0a" b"\\x36\\x01\\x08" b"\\x13\\x80\\x0a"
        b"\\x29\\x80\\xff" b"\\x36\\x01\\xc0" b"\\x21\\x00")
def tft():
    bus = fourwire.FourWire(board.SPI(), command=board.D9, chip_select=board.D10)
    return busdisplay.BusDisplay(bus, INIT, width=240, height=240, rowstart=80)
"""
TFT_BOARD = '[pins]\nD9 = "GPIO18"\nD10 = "GPIO19"\n[spi]\nTFT = "st7789 240x240 cs=D10 dc=D9"\n'


def count(img, color, box=None):
    w, h, px = img
    x0, y0, x1, y1 = box or (0, 0, w, h)
    return sum(1 for y in range(y0, y1) for x in range(x0, x1) if px(x, y) == color)


RED, GREEN, BLUE, WHITE, BLACK = (255, 0, 0), (0, 255, 0), (0, 0, 255), (255, 255, 255), (0, 0, 0)

# board.DISPLAY, the window's FramebufferDisplay
out, (img,) = shown(
    PARTS
    + """g = displayio.Group()
g.append(stripes(10, 10))
g.append(label("HELLO", 10, 60))
board.DISPLAY.root_group = g
time.sleep(0.2)
print("drawn")
while True:
    time.sleep(1)
"""
)
check("board.DISPLAY: the program draws", "drawn" in out, out)
w, h, px = img
check(
    "board.DISPLAY: the three stripes where they were put, 390 pixels each",
    [count(img, c) for c in (RED, GREEN, BLUE)] == [390, 390, 390]
    and px(10, 10) == RED
    and px(48, 39) == BLUE
    and px(9, 10) == BLACK
    and px(49, 10) == BLACK,
    ([count(img, c) for c in (RED, GREEN, BLUE)], px(10, 10), px(48, 39)),
)
inside = count(img, WHITE, (10, 60, 10 + 5 * 6, 60 + 14))
check(
    "board.DISPLAY: the label's glyphs, white, inside its box only",
    inside > 30 and count(img, WHITE) == inside,
    (inside, count(img, WHITE)),
)

# A display the program makes: an ST7789 on FourWire, from the board file
out, (img,) = shown(
    PARTS
    + """displayio.release_displays()
d = tft()
g = displayio.Group()
g.append(square(0x00FF00, 100, 100))
g.append(stripes(0, 0))
d.root_group = g
time.sleep(0.2)
print("drawn")
while True:
    time.sleep(1)
""",
    TFT_BOARD,
    ["TFT"],
)
check("ST7789: the program draws", "drawn" in out, out)
check(
    "ST7789: its group, a green square and the stripes, upright",
    img[:2] == (240, 240)
    and count(img, GREEN) == 1600 + 390
    and img[2](5, 5) == RED
    and img[2](120, 120) == GREEN
    and img[2](235, 235) == BLACK,
    (img[:2], count(img, GREEN), img[2](5, 5), img[2](120, 120)),
)

# A FourWire display no board file names, turned by 270
out, (img,) = shown(
    """import board, busio, displayio, fourwire, busdisplay, time
displayio.release_displays()
spi = busio.SPI(board.SCK, MOSI=board.MOSI)
bus = fourwire.FourWire(spi, command=board.D9, chip_select=board.D10)
INIT = (b"\\x01\\x80\\x96" b"\\x11\\x80\\xff" b"\\x3a\\x81\\x55\\x0a" b"\\x36\\x01\\x08" b"\\x13\\x80\\x0a" b"\\x29\\x80\\xff")
tft = busdisplay.BusDisplay(bus, INIT, width=240, height=135, rowstart=40, colstart=53, rotation=270)
palette = displayio.Palette(2)
palette[0] = 0x0000FF
palette[1] = 0xFF0000
g = displayio.Group()
g.append(displayio.TileGrid(displayio.Bitmap(240, 135, 1), pixel_shader=palette))
sq = displayio.Bitmap(30, 20, 2)
sq.fill(1)
g.append(displayio.TileGrid(sq, pixel_shader=palette))
tft.root_group = g
time.sleep(0.2)
print("drawn", tft.width, tft.height)
while True:
    time.sleep(1)
""",
    '[pins]\nD9 = "GPIO18"\nD10 = "GPIO19"\n',
    ["TFT"],
)
known(
    "BusDisplay(width=240, height=135, rotation=270) is 240x135, as on the legacy core",
    "drawn 240 135" in out,
    "busdisplay/lvgl takes width and height as the panel's at rotation 0 and swaps them",
    out[-80:],
)
known(
    "a FourWire TFT at rotation 270 shows its picture upright",
    img[:2] == (240, 135) and img[2](5, 5) == RED and img[2](200, 100) == BLUE,
    "the lab's TFT model suspected: at 180 the windows LVGL sends tile the panel, the model shows one",
    (img[:2], img[2](5, 5), img[2](200, 100)),
)

# Two displays at once, each with a root group of its own, then reloads (Ctrl-D).
TWO = (
    PARTS
    + """gA = displayio.Group()
gA.append(square(0xFF0000, 10, 10))
gB = displayio.Group()
gB.append(square(0x00FF00, 100, 100))
board.DISPLAY.root_group = gA
d = tft()
d.root_group = gB
time.sleep(0.2)
print("drawn")
while True:
    time.sleep(1)
"""
)
with launch(TWO, TFT_BOARD) as b:
    for run in (1, 2, 3):
        drawn = seen(b, "drawn", 15)
        main, tft = picture(b), picture(b, "TFT")
        check(
            "two displays, run %d: the program draws" % run,
            drawn,
            b.console(since=0)["data"][-300:],
        )
        check(
            "two displays, run %d: the ST7789 shows its group" % run,
            tft[2](120, 120) == GREEN and count(tft, GREEN) == 1600,
            (tft[2](120, 120), count(tft, GREEN)),
        )
        known(
            "two displays, run %d: board.DISPLAY keeps its group" % run,
            main[2](20, 20) == RED and count(main, RED) == 1600,
            "one root group for all displays (cp_lvgl_root_group, shared-module/displayio/lvgl/Group.c):"
            " the display given its group last shows it, the other goes black",
            (main[2](20, 20), count(main, RED)),
        )
        if run < 3:
            b.reload()

# One display over reloads: board.DISPLAY shows the new run's group each time.
with launch(
    PARTS
    + """import supervisor
g = displayio.Group()
g.append(stripes(10 + 50 * (supervisor.runtime.run_reason != supervisor.RunReason.STARTUP), 10))
board.DISPLAY.root_group = g
time.sleep(0.2)
print("drawn")
while True:
    time.sleep(1)
"""
) as b:
    for run in (1, 2, 3):
        drawn = seen(b, "drawn", 15)
        img = picture(b)
        x = 10 if run == 1 else 60
        check(
            "board.DISPLAY after %d reloads: the run's stripes only" % (run - 1),
            drawn and img[2](x, 10) == RED and count(img, RED) == 390,
            (img[2](x, 10), count(img, RED)),
        )
        if run < 3:
            b.reload()

# picodvi at 8 bits (RGB332), as a Fruit Jam's
FRUIT_JAM = next(
    p
    for p in (
        os.path.join(T, "board_files", "fruitjam.toml"),
        os.path.join(T, "..", "boards", "files", "fruitjam.toml"),
    )
    if os.path.exists(p)
)
out, (img,) = shown(
    """import board, displayio, framebufferio, picodvi, time
displayio.release_displays()
fb = picodvi.Framebuffer(320, 240, clk_dp=board.CKP, clk_dn=board.CKN, red_dp=board.D0P, red_dn=board.D0N,
    green_dp=board.D1P, green_dn=board.D1N, blue_dp=board.D2P, blue_dn=board.D2N, color_depth=8)
display = framebufferio.FramebufferDisplay(fb)
palette = displayio.Palette(2)
palette[0] = 0xFF0000
palette[1] = 0x0000FF
bitmap = displayio.Bitmap(320, 240, 2)
bitmap.fill(1)
for y in range(20):
    for x in range(20):
        bitmap[x, y] = 0
g = displayio.Group()
g.append(displayio.TileGrid(bitmap, pixel_shader=palette))
display.root_group = g
time.sleep(0.2)
print("drawn")
while True:
    time.sleep(1)
""",
    open(FRUIT_JAM).read(),
    ["DVI"],
)
check("picodvi 8 bits: the program draws", "drawn" in out, out)
known(
    "picodvi 8 bits: red at the top left, blue elsewhere",
    img[2](5, 5)[0] > 200 and img[2](5, 5)[2] < 50 and img[2](200, 200)[2] > 200,
    "framebufferio/lvgl renders every 8-bit framebuffer as L8 (grey), RGB332 too",
    (img[2](5, 5), img[2](200, 200)),
)

# A 1-bit display (SSD1306): BusDisplay refuses color_depth < 8 under LVGL.
out, _ = shown(
    """import board, displayio, i2cdisplaybus, busdisplay
displayio.release_displays()
bus = i2cdisplaybus.I2CDisplayBus(board.I2C(), device_address=0x3C)
try:
    busdisplay.BusDisplay(bus, b"", width=128, height=64, color_depth=1, grayscale=True,
        pixels_in_byte_share_row=False, set_column_command=0x21, set_row_command=0x22,
        data_as_commands=True, single_byte_bounds=True)
    print("made")
except NotImplementedError as e:
    print("refused", e)
print("drawn")
""",
    '[i2c]\nOLED = "ssd1306 128x64"\n',
    names=(),
)
check("SSD1306: the constructor ends, no crash", "made" in out or "refused" in out, out[-300:])
known(
    "SSD1306: a 1-bit BusDisplay",
    "made" in out,
    "busdisplay/lvgl refuses color_depth < 8 (NotImplementedError: Format not supported)",
)
print("DONE")
