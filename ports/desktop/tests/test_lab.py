"""The lab module: python3 test_lab.py /path/to/circuitpython

lab is the program's view of the lab: parts, panel lines, the run's result and the process's end.
board has the board's pins and buses only, as on a board.
"""

import os, re, shutil, subprocess, sys
from harness import BIN, T, board_file, check, launch, png
from harness import drive as fresh_drive
import cpapi

# Beside the tests when they are copied out, else in the port's tools/
CPAPI = os.path.join(T, "cpapi.py")
if not os.path.exists(CPAPI):
    CPAPI = os.path.join(T, "..", "tools", "cpapi.py")

with launch('print("ready")\n') as b:
    b.wait("Code done running.", timeout=15)
    out = b.exec(
        "import board, lab\n"
        "print([n for n in ('attach', 'detach', 'attached', 'parts', 'exit') if hasattr(board, n)])\n"
        "print(sorted(n for n in dir(lab) if not n.startswith('_')))"
    )
    check("board has none of the lab's names", "[]" in out.splitlines()[0], out)
    check(
        "lab has them",
        "['attach', 'attached', 'audio', 'claimed', 'detach', 'exit', 'fired', 'heap', 'info', 'panel', "
        "'parts', 'result', 'screenshot', 'trace']" in out,
        out,
    )
    out = b.exec(
        "import digitalio\n"
        "lab.attach(lab.parts.Button(board.GPIO5, name='B5'))\n"
        "d = digitalio.DigitalInOut(board.GPIO5)\n"
        "d.pull = digitalio.Pull.UP\n"
        "up = d.value\n"
        "lab.panel('press B5')\n"
        "print('pressed', up, d.value)\n"
        "lab.panel('release B5')\n"
        "print('released', d.value)"
    )
    check(
        "lab.panel presses a part as the API does",
        "pressed True False" in out and "released True" in out,
        out,
    )
    # What the program sees of the lab is what cpapi sees.
    out = b.exec(
        "import gc\n"
        "mark = lab.trace()[1]\n"
        "lab.panel('press B5', 'release B5')\n"
        "text, after = lab.trace(mark)\n"
        "print('trace', 'BUTTON B5 pressed' in text, 'BUTTON B5 released' in text, after > mark)\n"
        "print('claimed', lab.claimed())\n"
        "class Leak:\n    pass\n"
        "kept = [Leak() for _ in range(50)]\n"
        "gc.collect()\n"
        "h = lab.heap()\n"
        "print('heap', h['types']['Leak'], h['free'] > 0, h['largest_free'] <= h['free'], h['used'] > 0)\n"
        "i = lab.info()\n"
        "print('info', i['board'], i['profile'], i['pid'], i['machine'] != '')"
    )
    check(
        "lab.trace(offset): the lines since, and the next offset",
        "trace True True True" in out,
        out,
    )
    claimed = b.claimed()
    check(
        "lab.claimed() is cpapi's claimed()",
        "claimed %r" % claimed in out and len(claimed) == 1,
        (out, claimed),
    )
    heap = b.heap()
    check(
        "lab.heap(): a class's instances counted under its name, as cpapi's heap()",
        "heap [50, " in out and heap["types"]["Leak"][0] == 50,
        (out, heap.get("types", {}).get("Leak")),
    )
    info = b.info()
    check(
        "lab.info() is cpapi's info()",
        "info virtual None %d True" % info["pid"] in out and info["profile"] is None,
        (out, info),
    )
    out = b.exec(
        "try:\n    lab.panel('frobnicate B5')\nexcept ValueError as e:\n    print('err', e)"
    )
    check(
        "lab.panel: ValueError naming the line",
        "err not a panel line: frobnicate B5" in out,
        out,
    )
    out = b.exec(
        "for line in ('tap B5', 'fault i2c nack addr=0x18'):\n"
        "    try:\n        lab.panel(line)\n    except ValueError as e:\n        print('err', e)"
    )
    check(
        "lab.panel: tap on no MIDI keyboard says what tap is; a fault's address= is spelt out",
        "err tap plays a MIDI keyboard's note" in out and "address=" in out and "not addr=" in out,
        out,
    )
    out = b.exec("try:\n    lab.result('maybe')\nexcept ValueError as e:\n    print('err', e)")
    check("lab.result: pass, fail or skip only", "err status is" in out, out)

# The heap's sizes in bytes: used is gc.mem_alloc() (but for the global it went into), and the
# largest free block, after a collect in a fresh heap, is more than a sixteenth of the heap (in
# blocks of 16 bytes it never could be).
with launch('print("ready")\n', args=["--profile", "rp2040"]) as b:
    b.wait("Code done running.", timeout=15)
    out = b.exec(
        "import gc, lab\n"
        "gc.collect()\n"
        "used = gc.mem_alloc()\n"
        "h = lab.heap()\n"
        "print('sizes', 0 <= h['used'] - used < 1024, h['largest_free'] * 16 > h['total'],"
        " h['largest_free'] <= h['free'] < h['total'])"
    )
    check("lab.heap(): used, free and largest_free in bytes", "sizes True True True" in out, out)

# lab.screenshot: what a display shows, as PNG or BMP, a relative path in the starting directory.
SHOT = """import board, displayio, lab
bitmap = displayio.Bitmap(board.DISPLAY.width, board.DISPLAY.height, 1)
palette = displayio.Palette(1); palette[0] = 0xff0000
group = displayio.Group(); group.append(displayio.TileGrid(bitmap, pixel_shader=palette))
board.DISPLAY.auto_refresh = False
board.DISPLAY.root_group = group
board.DISPLAY.refresh()
print("shot", lab.screenshot("lab_shot.png"))
print("shot", lab.screenshot("lab_shot.bmp"))
print("shot", lab.screenshot("lab_oled.png", display="OLED"))
try:
    lab.screenshot("lab_nope.png", display="NOPE")
except RuntimeError as e:
    print("err", e)
"""
with launch(SHOT, '[i2c]\nOLED = "ssd1306 128x64"\n') as b:
    out = b.wait("Code done running.", timeout=15)
    drive = b.info()["drive"]
# The first line comes after the terminal title's escape sequence.
shots = re.findall(r"shot (\S+\.(?:png|bmp))", out)
try:
    check(
        "lab.screenshot returns each path, in the directory the lab started in (the drive's)",
        [os.path.basename(p) for p in shots] == ["lab_shot.png", "lab_shot.bmp", "lab_oled.png"]
        and all(
            os.path.normcase(os.path.dirname(os.path.abspath(p)))
            == os.path.normcase(os.path.dirname(os.path.abspath(drive)))
            for p in shots
        ),
        (shots, drive),
    )
    check(
        "lab.screenshot: RuntimeError for a display that is not there",
        "err NOPE shows nothing" in out,
        out,
    )
    if len(shots) == 3 and all(os.path.exists(p) for p in shots):
        w, h, px = png(open(shots[0], "rb").read())
        check(
            "the PNG: 320x240, red",
            (w, h, px(160, 120)) == (320, 240, (255, 0, 0)),
            (w, h, px(160, 120)),
        )
        bmp = open(shots[1], "rb").read()
        check("the BMP: a bitmap file", bmp[:2] == b"BM" and len(bmp) > 320 * 240 * 2, len(bmp))
        w, h, px = png(open(shots[2], "rb").read())
        check(
            "a board file's display, dark while off",
            (w, h, px(0, 0)) == (128, 64, (0, 0, 0)),
            (w, h, px(0, 0)),
        )
    else:
        check("lab.screenshot wrote the files", False, [p for p in shots if not os.path.exists(p)])
finally:
    for p in shots:
        if os.path.exists(p):
            os.remove(p)

# The program's files end at the drive: no "..", no host path, no link out; lab.screenshot and
# dump write pictures only, beside the drive as before.
OUTSIDE = os.path.join(T, "outside_" + str(os.getpid()))
os.makedirs(OUTSIDE, exist_ok=True)
open(os.path.join(OUTSIDE, "secret.txt"), "w").write("host secret")
ESCAPES = """import lab, os, storage
def tried(what, f):
    try:
        print(what, "allowed", f())
    except Exception as e:
        print(what, "refused", type(e).__name__)
tried("open /..", lambda: open("/../{o}/secret.txt").read())
tried("open ..", lambda: open("../{o}/secret.txt").read())
tried("listdir /..", lambda: "code.py" in os.listdir("/.."))
tried("stat /..", lambda: os.stat("/../{o}/secret.txt")[6])
tried("open lib/../..", lambda: open("lib/../../{o}/secret.txt").read())
tried("chdir ..", lambda: (os.chdir(".."), "code.py" in os.listdir("."), os.chdir("/"))[1])
tried("open link", lambda: open("/link/secret.txt").read())
tried("listdir link", lambda: os.listdir("/link"))
tried("new VfsPosix", lambda: type(storage.getmount("/"))().open({secret!r}, "r").read())
tried("open a descriptor", lambda: open(1, "w"))
tried("open own", lambda: open("/lib/own.txt").read())
os.chdir("/lib")
tried("open own relative", lambda: open("own.txt").read())
tried("open own up", lambda: open("../code.py").read()[:6])
os.chdir("/")
tried("shot absolute", lambda: lab.screenshot({shot!r}))
tried("shot ..", lambda: lab.screenshot("../shot_up.png"))
tried("shot no picture", lambda: lab.screenshot("shot.txt"))
tried("shot in start dir", lambda: lab.screenshot("shot_ok.png"))
tried("dump absolute", lambda: lab.panel("dump OLED {dump}"))
tried("dump ..", lambda: lab.panel("dump OLED ../dump_up.ppm"))
tried("dump no picture", lambda: lab.panel("dump OLED dump.txt"))
tried("dump in start dir", lambda: lab.panel("dump OLED dump_ok.ppm"))
print("escapes done")
"""
o = os.path.basename(OUTSIDE)
shot_abs = os.path.join(OUTSIDE, "shot_abs.png")
dump_abs = os.path.join(OUTSIDE, "dump_abs.ppm")
code = (
    ESCAPES.replace("{o}", o)
    .replace("{secret!r}", repr(os.path.join(OUTSIDE, "secret.txt")))
    .replace("{shot!r}", repr(shot_abs))
    .replace("{dump}", dump_abs.replace("\\", "/"))
)
files = {"lib/own.txt": "own file"}
d = fresh_drive(code, files)
try:
    os.symlink(OUTSIDE, os.path.join(d, "link"), target_is_directory=True)
    linked = True
except OSError:
    # Windows without the right to make links: a directory junction needs none.
    linked = (
        sys.platform == "win32"
        and subprocess.run(
            ["cmd", "/c", "mklink", "/J", os.path.join(d, "link"), OUTSIDE], capture_output=True
        ).returncode
        == 0
    )
cpapi_board = cpapi.Board.launch(BIN, d, board_file=board_file('[i2c]\nOLED = "ssd1306 128x64"\n'))
with cpapi_board as b:
    out = b.wait("escapes done", timeout=15)
for what in (
    "open /..",
    "open ..",
    "stat /..",
    "open lib/../..",
    "new VfsPosix",
    "open a descriptor",
):
    check("the drive's edge: %s refused" % what, what + " refused" in out, out[-600:])
# The VFS keeps "/.." at the top, as on a board.
for what in ("listdir /..", "chdir .."):
    check(
        "the drive's edge: %s stays on the drive" % what, what + " allowed True" in out, out[-600:]
    )
said = "".join(b.stderr)
check(
    "a refused path: once on stderr, naming --host-files",
    said.count("leads out of the drive") == 1 and "--host-files" in said,
    said[-600:],
)
if linked:
    for what in ("open link", "listdir link"):
        check(
            "the drive's edge: %s out of the drive refused" % what, what + " refused" in out, out
        )
check("the program's own files", "open own allowed own file" in out, out[-600:])
check("relative paths inside the drive", "open own relative allowed own file" in out, out[-600:])
check("'..' inside the drive", "open own up allowed import" in out, out[-600:])
for what in (
    "shot absolute",
    "shot ..",
    "shot no picture",
    "dump absolute",
    "dump ..",
    "dump no picture",
):
    check("pictures: %s refused" % what, what + " refused" in out, out[-600:])
start = os.path.dirname(d)
check("pictures: lab.screenshot beside the drive", "shot in start dir allowed" in out, out[-600:])
check("pictures: dump beside the drive", "dump in start dir allowed" in out, out[-600:])
written = [
    p
    for p in (
        shot_abs,
        dump_abs,
        os.path.join(os.path.dirname(start), "shot_up.png"),
        os.path.join(os.path.dirname(start), "dump_up.ppm"),
        os.path.join(start, "shot.txt"),
        os.path.join(start, "dump.txt"),
    )
    if os.path.exists(p)
]
check("pictures: nothing written outside", not written, written)
for n in ("shot_ok.png", "dump_ok.ppm", "shot_up.png", "dump_up.ppm", "shot.txt", "dump.txt"):
    for where in (start, os.path.dirname(start)):
        if os.path.exists(os.path.join(where, n)):
            os.remove(os.path.join(where, n))

# --host-files: the computer's files as before 1.0.
d = fresh_drive(code, files)
with cpapi.Board.launch(
    BIN, d, board_file=board_file('[i2c]\nOLED = "ssd1306 128x64"\n'), args=["--host-files"]
) as b:
    out = b.wait("escapes done", timeout=15)
check("--host-files: open /.. reaches the host", "open /.. allowed host secret" in out, out[-600:])
check(
    "--host-files: an absolute screenshot",
    "shot absolute allowed" in out and os.path.exists(shot_abs),
    out[-600:],
)
for n in ("shot_ok.png", "dump_ok.ppm", "shot_up.png", "dump_up.ppm", "shot.txt", "dump.txt"):
    for where in (start, os.path.dirname(start)):
        if os.path.exists(os.path.join(where, n)):
            os.remove(os.path.join(where, n))
shutil.rmtree(OUTSIDE, ignore_errors=True)

# The result: the run's, from the run that reported it; gone in a run that does not.
REPORT = """import lab, supervisor
if supervisor.runtime.run_reason == supervisor.RunReason.STARTUP:
    lab.result("fail", "first run")
print("reported")
"""
with launch(REPORT) as b:
    b.wait("Code done running.", timeout=15)
    first = b.result()
    b.reload()
    b.wait("Code done running.", timeout=15)
    second = b.result()
    check(
        "a run's result is in the after-run report",
        first == {"status": "fail", "detail": "first run"},
        first,
    )
    check("the next run's is its own: none reported", second is None, second)


def cpapi(*args, code):
    path = os.path.join(T, "lab_code.py")
    open(path, "w").write(code)
    try:
        r = subprocess.run(
            [sys.executable, CPAPI] + list(args) + [path],
            capture_output=True,
            text=True,
            timeout=300,
        )
    finally:
        os.remove(path)
    return r.returncode, r.stdout + r.stderr[-800:]


rc, out = cpapi("run", BIN, code='import lab\nlab.result("fail", "too slow")\n')
check(
    "cpapi run: a reported fail is printed, exit status 4",
    rc == 4 and "--- result: fail: too slow" in out,
    (rc, out[-600:]),
)
rc, out = cpapi("run", BIN, code='import lab\nlab.result("pass")\n')
check("cpapi run: a pass, exit status 0", rc == 0 and "--- result: pass" in out, (rc, out[-600:]))

# ab: the reported result is the outcome, unless the run ended in an exception.
rc, out = cpapi(
    "ab",
    BIN,
    BIN,
    "--names",
    "one,two",
    "--runs",
    "2",
    code='import lab\nlab.result("pass")\nraise OSError(5)\n',
)
check(
    "ab: an exception outranks a reported pass",
    rc == 0 and "| exception | 2/2" in out and "passed" not in out,
    out,
)
rc, out = cpapi(
    "ab",
    BIN,
    BIN,
    "--names",
    "one,two",
    "--runs",
    "2",
    code='import lab\nlab.result("fail", "late")\n',
)
check(
    "ab: a reported fail is a row of its own", "| failed | 2/2 `late` | 2/2 `late` |" in out, out
)
