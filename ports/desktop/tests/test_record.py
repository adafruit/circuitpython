"""--record, a video of a run: python3 test_record.py /path/to/circuitpython

The program sends what a display shows to ffmpeg, a frame every 1/30 s of the program's clock,
and the audio outputs' samples at the times they play; at the end ffmpeg puts them together.
The video is read back with ffmpeg: the colour of each frame and the sound's level. Without
ffmpeg (CIRCUITPY_FFMPEG or PATH) only the refusal to start is checked.
"""

import array, os, shutil, subprocess, sys, tempfile
from harness import BIN, HEADLESS, T, check, cpapi, launch

W = tempfile.mkdtemp()
FFMPEG = os.environ.get("CIRCUITPY_FFMPEG") or shutil.which("ffmpeg")

p = subprocess.run(
    [
        BIN,
        "--drive",
        os.path.join(W, "CIRCUITPY"),
        "--record",
        os.path.join(W, "x.mp4"),
        "--ffmpeg",
        os.path.join(W, "no-ffmpeg"),
    ],
    capture_output=True,
    env=HEADLESS,
    stdin=subprocess.DEVNULL,
    timeout=30,
)
said = p.stderr.decode(errors="replace")
check(
    "no ffmpeg: --record ends the program at once, status 2, and says so",
    p.returncode == 2 and "--record needs ffmpeg" in said,
    (p.returncode, said[-300:]),
)
if not FFMPEG:
    print("SKIP no ffmpeg: install it or set CIRCUITPY_FFMPEG")
    sys.exit(0)

FPS = 30


def frames(video, w=8, h=8):
    """Each frame's middle pixel, (r, g, b)."""
    raw = subprocess.run(
        [
            FFMPEG,
            "-v",
            "error",
            "-i",
            video,
            "-vf",
            "scale=%d:%d" % (w, h),
            "-f",
            "rawvideo",
            "-pix_fmt",
            "rgb24",
            "-",
        ],
        capture_output=True,
    ).stdout
    size = w * h * 3
    middle = (h // 2 * w + w // 2) * 3
    return [tuple(raw[i + middle : i + middle + 3]) for i in range(0, len(raw) - size + 1, size)]


def colour(rgb):
    """The colour a frame is (yuv 4:2:0 is lossy): red, green, blue, black or None."""
    if any(40 <= x <= 160 for x in rgb):
        return None
    names = {(1, 0, 0): "red", (0, 1, 0): "green", (0, 0, 1): "blue", (0, 0, 0): "black"}
    return names.get(tuple(int(x > 160) for x in rgb))


def changes(video):
    """[(seconds, colour)] where the frames' colour changes, the first frame's too."""
    out = []
    for i, c in enumerate(colour(x) for x in frames(video)):
        if not out or (c is not None and c != out[-1][1]):
            out.append((i / FPS, c))
    return out


def sound(video, rate=8000):
    """The sound as mono samples at rate; empty without a sound track."""
    pcm = subprocess.run(
        [
            FFMPEG,
            "-v",
            "error",
            "-i",
            video,
            "-vn",
            "-f",
            "s16le",
            "-ac",
            "1",
            "-ar",
            str(rate),
            "-",
        ],
        capture_output=True,
    ).stdout
    return array.array("h", pcm[: len(pcm) // 2 * 2])


def loud(samples, rate=8000, level=3000):
    """(first, last) second the sound is louder than level, and the longest quiet span between, s."""
    at = [i for i, x in enumerate(samples) if abs(x) > level]
    if not at:
        return None, None, None
    gap = max((b - a for a, b in zip(at, at[1:])), default=0)
    return at[0] / rate, at[-1] / rate, gap / rate


def duration(video):
    return len(frames(video)) / FPS


SHOW = """import array, audiocore, audioio, board, displayio, math, time
bitmap = displayio.Bitmap(board.DISPLAY.width, board.DISPLAY.height, 1)
palette = displayio.Palette(1)
palette[0] = 0xFF0000
group = displayio.Group()
group.append(displayio.TileGrid(bitmap, pixel_shader=palette))
board.DISPLAY.root_group = group
board.DISPLAY.refresh()
wave = array.array("h", [int(math.sin(2 * math.pi * i / 50) * 16000) for i in range(50)])
sample = audiocore.RawSample(wave, sample_rate=22050)
out = audioio.AudioOut(board.SPEAKER)
time.sleep(1)
palette[0] = 0x0000FF
board.DISPLAY.refresh()
time.sleep(1)
out.play(sample, loop=True)
time.sleep(2)
out.stop()
palette[0] = 0x00FF00
board.DISPLAY.refresh()
time.sleep(1)
print("shown")
while True:
    time.sleep(1)
"""


def near(a, b, within):
    return a is not None and b is not None and abs(a - b) <= within


for fast in (True, False):
    how = "fast time" if fast else "real time"
    video = os.path.join(W, "show-%s.mp4" % ("fast" if fast else "real"))
    with launch(SHOW, fast_time=fast, record=video) as b:
        b.wait("shown", timeout=30)
    check("%s: the video is there" % how, os.path.exists(video), os.listdir(W))
    if not os.path.exists(video):
        continue
    seen = changes(video)
    names = [c for _, c in seen if c != "black"]
    check("%s: red, then blue, then green" % how, names == ["red", "blue", "green"], seen)
    at = {c: t for t, c in seen}
    within = 0.07 if fast else 0.15
    check(
        "%s: blue a second after red, green three seconds after blue" % how,
        near(at.get("blue", 0) - at.get("red", 0), 1, within)
        and near(at.get("green", 0) - at.get("blue", 0), 3, within),
        seen,
    )
    first, last, gap = loud(sound(video))
    check(
        "%s: the tone from a second after blue to green, without a gap" % how,
        near(first, at.get("blue", 0) + 1, within)
        and near(last, at.get("green"), within + 0.05)
        and gap < 0.02,
        (first, last, gap, seen),
    )
    check(
        "%s: the video goes on to the end of the run" % how,
        duration(video) >= at.get("green", 99) + 0.9,
        (duration(video), seen),
    )
    leftovers = [f for f in os.listdir(W) if ".part." in f]
    check("%s: no parts left beside it" % how, not leftovers, leftovers)

# A long sleep in fast time is as long in the video, and the program's clock moves by the sleep only
# however long ffmpeg takes to encode it.
LONG = """import board, displayio, time
palette = displayio.Palette(1)
palette[0] = 0x0000FF
group = displayio.Group()
group.append(displayio.TileGrid(displayio.Bitmap(board.DISPLAY.width, board.DISPLAY.height, 1), pixel_shader=palette))
board.DISPLAY.root_group = group
t = time.monotonic()
time.sleep(120)
palette[0] = 0xFF0000
print("slept %.2f" % (time.monotonic() - t))
time.sleep(1)
print("end")
while True:
    pass
"""
video = os.path.join(W, "long.mp4")
with launch(LONG, fast_time=True, record=video) as b:
    b.wait("end", timeout=60)
    out = b.console(since=0)["data"]
slept = float(out.split("slept ")[1].split()[0]) if "slept " in out else None
check("fast time: sleep(120) is 120 s of the program's clock", near(slept, 120, 0.1), out[-200:])
at = {c: t for t, c in changes(video)}
check(
    "fast time: and as long in the video, blue to red",
    near(at.get("red", 0) - at.get("blue", 0), 120, 0.1),
    changes(video),
)

# A board file's display, as a GIF (no sound): whole pixels, 240 to 480.
TFT = """import board, displayio, fourwire, busdisplay, time
displayio.release_displays()
bus = fourwire.FourWire(board.SPI(), command=board.D9, chip_select=board.D10)
INIT = (b"\\x01\\x80\\x96" b"\\x11\\x80\\xff" b"\\x3a\\x81\\x55\\x0a" b"\\x36\\x01\\x08" b"\\x13\\x80\\x0a"
        b"\\x29\\x80\\xff" b"\\x36\\x01\\xc0" b"\\x21\\x00")
display = busdisplay.BusDisplay(bus, INIT, width=240, height=240, rowstart=80)
palette = displayio.Palette(1)
palette[0] = 0xFF0000
group = displayio.Group()
group.append(displayio.TileGrid(displayio.Bitmap(240, 240, 1), pixel_shader=palette))
display.root_group = group
display.refresh()
time.sleep(0.5)
print("drawn")
while True:
    time.sleep(1)
"""
TFT_BOARD = '[pins]\nD9 = "GPIO18"\nD10 = "GPIO19"\n[spi]\nTFT = "st7789 240x240 cs=D10 dc=D9"\n'
gif = os.path.join(W, "tft.gif")
with launch(TFT, board=TFT_BOARD, fast_time=True, record=gif, record_display="TFT") as b:
    b.wait("drawn", timeout=30)
probe = subprocess.run([FFMPEG, "-hide_banner", "-i", gif], capture_output=True).stderr.decode(
    errors="replace"
)
check("a board file's display as a GIF: 480x480", "480x480" in probe, probe[-400:])
seen = changes(gif)
check("its picture: red at the end", seen and seen[-1][1] == "red", seen)

# cpapi.py run --record: the video of a run from the command line.
code = os.path.join(W, "run.py")
open(code, "w").write('import time\nprint("hello")\ntime.sleep(0.5)\n')
video = os.path.join(W, "run.webm")
p = subprocess.run(
    [
        sys.executable,
        os.path.join(os.path.dirname(cpapi.__file__), "cpapi.py"),
        "run",
        BIN,
        code,
        "--record",
        video,
        "--fast-time",
    ],
    capture_output=True,
    env=HEADLESS,
    timeout=120,
)
out = (p.stdout + p.stderr).decode(errors="replace")
check(
    "cpapi.py run --record: status 0, the video saved",
    p.returncode == 0 and "--- video saved: " + video in out and os.path.exists(video),
    (p.returncode, out[-400:]),
)
