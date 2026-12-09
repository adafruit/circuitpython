"""I2C device models in Python: python3 test_i2c_model.py /path/to/circuitpython

A board file's [i2c] "python ADDRESS" reserves an address for a model that a CPython client
serves over the control API (cpapi's I2CModel); with no model there a transfer fails after 2 s.
"""

import time

from harness import check, launch, refused, seen

REGS = """import board, busio, errno, time
i2c = busio.I2C(board.SCL, board.SDA)
while not i2c.try_lock():
    pass
def rd(addr, reg, n):
    b = bytearray(n)
    i2c.writeto_then_readfrom(addr, bytes([reg]), b)
    return b
def name(e):
    return {errno.EIO: "EIO", errno.ETIMEDOUT: "ETIMEDOUT", errno.ENODEV: "ENODEV"}.get(e.errno, e.errno)
"""


def stderr(b):
    return "".join(b.stderr)


# ---- a reserved address with no model ----

with launch(
    REGS
    + """print("scan", [hex(a) for a in i2c.scan()])
t = time.monotonic()
try:
    rd(0x53, 0x00, 1)
except OSError as e:
    print("err", name(e), round(time.monotonic() - t))
print("done")
""",
    '[i2c]\nTMP = "python 0x53"\n',
) as b:
    seen(b, "done", 10)
    out = b.console(since=0)["data"]
    time.sleep(0.2)
    err = stderr(b)
check("python device: a reserved address answers a scan", "scan ['0x53']" in out, out)
check("python device: with no model a read times out in 2 s", "err ETIMEDOUT 2" in out, out)
check("python device: stderr names it", "I2C model TMP did not answer in 2 s" in err, err)

with launch(
    REGS
    + """from adafruit_bus_device.i2c_device import I2CDevice
i2c.unlock()
try:
    I2CDevice(i2c, 0x18)
    print("probe ok")
except ValueError as e:
    print("probe", e)
""",
    '[i2c]\nX = "python 0x18"\n',
) as b:
    seen(b, "probe", 10)
    out = b.console(since=0)["data"]
    err = stderr(b)
check("python device: probed, it answers", "probe ok" in out, out)
check("python device: no built-in model is attached there", "attached at I2C 0x18" not in err, err)

status, said = refused(board='[i2c]\nX = "python"\n')
check(
    "python device: without an address it is refused",
    status not in (None, 0) and "python needs an address" in said,
    said,
)


# ---- registration and serving, with a client written out by hand ----

import json, threading

import cpapi

LOOP = (
    REGS
    + """last = None
while True:
    try:
        said = "value %d" % rd(0x53, 0x00, 1)[0]
    except OSError as e:
        said = "err %s" % name(e)
    if said != last:
        print(said)
        last = said
    time.sleep(0.05)
"""
)
CHANNELS = "channel temperature C -40 125 22 2\n"


class Client:
    """Serves TMP's register 0 as the temperature slider, as the API's lines say."""

    def __init__(self, b):
        self.b, self.nack, self.set, self.hold, self.stop = b, False, None, False, False
        self.held = None
        threading.Thread(target=self.serve, daemon=True).start()

    def serve(self):
        answer = ""
        while not self.stop:
            try:
                t = self.b.request("POST", "/api/i2c/serve?ids=0", answer, raw=True)
            except Exception:
                return
            answer = ""
            if not t:
                continue
            t = json.loads(t)
            if self.hold:
                self.held = t
                while self.hold and not self.stop:
                    time.sleep(0.02)
            a = {"id": t["id"], "seq": t["seq"]}
            if t["op"] == "read":
                if self.nack:
                    a["nack"] = True
                    self.nack = False
                else:
                    a["data"] = "%02x" % int(t["values"]["temperature"])
            if self.set:
                a["set"], self.set = self.set, None
            answer = json.dumps(a)


with launch(LOOP, '[i2c]\nTMP = "python 0x53"\n') as b:
    r = b.request("POST", "/api/i2c/model", "name TMP\naddress 0x53\n" + CHANNELS)
    check("register: the board file's TMP keeps its slot", r == {"id": 0}, r)
    c = Client(b)
    check("serve: the program reads the model's answer", seen(b, "value 22", 10))
    b.panel("set TMP.temperature 30")
    check("serve: a panel value reaches the model", seen(b, "value 30"))
    c.set = "temperature=40"
    check("serve: the model moves its slider", seen(b, "value 40"))
    check("serve: the panel shows it", round(b.part("TMP.temperature")["value"]) == 40)
    c.nack = True
    check("serve: a nack is EIO", seen(b, "err EIO"))
    check("serve: the next read is answered", seen(b, "value 40"))
    r = b.request("POST", "/api/i2c/model", "name TMP\naddress 0x53\n" + CHANNELS)
    check(
        "register again: the same slot, the slider kept",
        r == {"id": 0} and round(b.part("TMP.temperature")["value"]) == 40,
    )
    try:
        b.request("POST", "/api/i2c/model", "name ABCDEFGHIJKL\naddress 0x54\n")
        refusal = ""
    except cpapi.ApiError as e:
        refusal = str(e)
    check("register: a 12-character name is refused", "1 to 11 characters" in refusal, refusal)
    # A reload while the model holds an answer back; its late answer is dropped.
    c.hold = True
    for _ in range(100):
        if c.held:
            break
        time.sleep(0.02)
    b.request("POST", "/api/reload")
    time.sleep(0.5)
    c.hold = False
    check("reload while waiting: the next run reads again", seen(b, "value 40", 10))
    b.request("POST", "/api/i2c/model/detach?id=0")
    check("detach: the address answers no more", seen(b, "err ENODEV"))
    c.stop = True


# ---- cpapi's models ----

import contextlib, io, os, re, sys

from harness import T, fetch_libs


class ADXL345(cpapi.RegisterModel):
    """An ADXL345 accelerometer: DEVID 0xE5, x, y, z at 4 mg a count from register 0x32."""

    address = 0x53
    channels = [
        cpapi.Channel("x", "g", -16, 16, 0),
        cpapi.Channel("y", "g", -16, 16, 0),
        cpapi.Channel("z", "g", -16, 16, 1),
    ]

    def __init__(self):
        super().__init__()
        self.registers[0x00] = 0xE5
        self.registers[0xFF] = 0xAB

    def on_write(self, reg, value):
        if reg == 0x2D and value == 0xFF:
            raise cpapi.Nack()
        super().on_write(reg, value)

    def register(self, reg, values):
        if reg == 0x10:
            raise RuntimeError("register 0x10 broke")
        if 0x32 <= reg <= 0x37:
            raw = int(round(values["xyz"[(reg - 0x32) // 2]] / 0.004)) & 0xFFFF
            return raw & 0xFF if reg % 2 == 0 else raw >> 8
        return self.registers[reg]


STEPS = (
    REGS
    + """def step(label, f):
    try:
        print(label, f())
    except OSError as e:
        print(label, "err", name(e))
def wr(addr, *data):
    i2c.writeto(addr, bytes(data))
step("who", lambda: hex(rd(0x53, 0x00, 1)[0]))
step("wrap", lambda: rd(0x53, 0xFF, 2).hex())
step("nack", lambda: wr(0x53, 0x2D, 0xFF))
step("broken", lambda: rd(0x53, 0x10, 1).hex())
step("after", lambda: hex(rd(0x53, 0x00, 1)[0]))
t = time.monotonic()
for i in range(500):
    rd(0x53, 0x00, 1)
print("each %.2f ms" % ((time.monotonic() - t) * 1000 / 500))
print("steps done")
"""
)


def seen_in_new_process(b, before, text, timeout):
    """text in the console of the process a reset started (boot no longer before), read from
    its start: on Windows a wait begun before the reset does not see the new process."""
    end = time.time() + timeout
    while time.time() < end:
        try:
            c = b.console(since=0)
            if c["boot"] != before and text in c["data"]:
                return True
        except Exception:
            pass
        time.sleep(0.2)
    return False


# RST on the panel resets the board: a reset without the REPL (an exec right after a reload can
# find the reload's Ctrl-D instead of the REPL).
RESET_ON_RST = """import digitalio, lab, microcontroller
from microcontroller import pin
lab.attach(lab.parts.Button(pin.GPIO16, name="RST"))
rst = digitalio.DigitalInOut(pin.GPIO16)
rst.pull = digitalio.Pull.UP
while True:
    if not rst.value:
        microcontroller.reset()
    time.sleep(0.05)
"""
with launch(STEPS + RESET_ON_RST) as b:
    trace = io.StringIO()
    with contextlib.redirect_stderr(trace):
        handle = b.attach_model(ADXL345(), reload=True)
        seen(b, "steps done", 30)
        out = b.console(since=0)["data"]
    err = stderr(b)
    check("model: answers a register read", "who 0xe5" in out, out)
    check("model: the pointer wraps past 0xff", "wrap abe5" in out, out)
    check("model: Nack is EIO", "nack err EIO" in out, out)
    check("model: an exception in the model is EIO", "broken err EIO" in out, out)
    check(
        "model: its traceback is the client's",
        "register 0x10 broke" in trace.getvalue(),
        trace.getvalue(),
    )
    check("model: it serves on after the exception", "after 0xe5" in out, out)
    check("model: no built-in model took its address", "attached at I2C 0x53" not in err, err)
    each = [l for l in out.splitlines() if l.startswith("each ")]
    print("INFO one read through the model:", each[-1] if each else "?", sys.platform)
    b.skip()
    before = b.info()["boot"]
    b.panel("press RST")
    check("model: registered again after a reset", seen_in_new_process(b, before, "who 0xe5", 40))
    b.skip()
    b.reload()
    check("model: kept over a reload", seen(b, "steps done", 30))
    handle.detach()
    b.skip()
    b.reload()
    check("model: detached, its address is gone", seen(b, "who err ENODEV", 20))

LIB = os.path.join(T, "adxl_lib")
try:
    fetch_libs(LIB, ["adafruit-circuitpython-adxl34x", "adafruit-circuitpython-busdevice"])
except Exception as e:
    fetch_libs = None
    print("SKIP the bundle's libraries cannot be fetched:", e)
if fetch_libs is not None:
    FILES = {}
    for root, _, names in os.walk(LIB):
        for n in names:
            p = os.path.join(root, n)
            FILES["lib/" + os.path.relpath(p, LIB).replace(os.sep, "/")] = open(p, "rb").read()
    code = """import board, time, adafruit_adxl34x
a = adafruit_adxl34x.ADXL345(board.I2C())
last = None
while True:
    v = [round(x, 1) for x in a.acceleration]
    if v != last:
        print("acc", v)
        last = v
    time.sleep(0.05)
"""
    with launch(code, files=FILES) as b:
        b.attach_model(ADXL345(), reload=True)
        check(
            "library: adafruit_adxl34x reads the model, lying still",
            seen(b, "acc [0.0, 0.0, 9.8]", 20),
            b.console(since=0)["data"][-600:],
        )
        b.panel("set ADXL345.x 0.5")
        check("library: a panel slider tilts it", seen(b, "acc [4.9, 0.0, 9.8]"))

# The program's heap is the same with a Python model as with a built-in one.
HEAP = (
    REGS
    + """import gc
for i in range(50):
    rd(ADDR, 0x00, 2)
gc.collect()
print("heap", gc.mem_alloc())
"""
)
heaps = []
for addr, board, model in (
    (0x18, '[i2c]\nT = "mcp9808"\n', None),
    (0x18, '[i2c]\nT = "mcp9808"\n', None),
    (0x53, None, ADXL345),
):
    with launch(HEAP.replace("ADDR", hex(addr)) + "while True:\n    time.sleep(1)\n", board) as b:
        # Each run measured after a reload, as the model's is.
        if model:
            b.attach_model(model(), reload=True)
        else:
            seen(b, "heap ", 20)
            b.reload()
        for _ in range(100):
            found = re.findall(r"heap (\d+)", b.console(since=0)["data"])
            if len(found) == (1 if model else 2):
                break
            time.sleep(0.2)
        heaps.append(int(found[-1]) if found else None)
noise = abs(heaps[0] - heaps[1]) if None not in heaps[:2] else None
check(
    "heap: a Python model costs the program nothing",
    None not in heaps and abs(heaps[2] - heaps[0]) <= max(noise, 64),
    heaps,
)

# ---- cpapi.py model: a model file served to a running program ----

import subprocess, tempfile

CHIP = """import cpapi


class Chip(cpapi.RegisterModel):
    address = 0x53

    def __init__(self):
        super().__init__()
        self.registers[0] = 0xE5
"""
chip = os.path.join(tempfile.mkdtemp(), "chip.py")
open(chip, "w").write(CHIP)
CPAPI = cpapi.__file__
WHO = (
    REGS
    + """last = None
while True:
    try:
        said = "who %s" % hex(rd(0x53, 0x00, 1)[0])
    except OSError as e:
        said = "who err %s" % name(e)
    if said != last:
        print(said)
        last = said
    time.sleep(0.1)
"""
)
with launch(WHO, '[i2c]\nCHIP = "python 0x53"\n') as b:
    client = subprocess.Popen(
        [sys.executable, CPAPI, "model", b.url, chip],
        env=dict(os.environ, CIRCUITPY_API_TOKEN=b.token),
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
    )
    try:
        check("cpapi.py model: the program reads the file's model", seen(b, "who 0xe5", 20))
    finally:
        client.kill()  # by its PID
        said = client.communicate()[0].decode(errors="replace")
    check("cpapi.py model: it says what it serves", "model CHIP at 0x53 serving" in said, said)
    check("cpapi.py model: gone, the program's reads time out", seen(b, "who err ETIMEDOUT", 10))

usage = subprocess.run([sys.executable, CPAPI, "model"], capture_output=True)
check("cpapi.py model: without arguments, a usage error", usage.returncode == 64, usage)

# ---- a board file starts its model ----

import harness


def alive(pid):
    if sys.platform == "win32":
        out = subprocess.run(
            ["tasklist", "/FI", "PID eq %d" % pid, "/NH"], capture_output=True, text=True
        ).stdout
        return str(pid) in out
    try:
        os.kill(pid, 0)
    except OSError:
        return False
    # Ended but not waited for (the lab's reset replaced the process that started it).
    try:
        return open("/proc/%d/stat" % pid).read().split(")")[-1].split()[0] != "Z"
    except OSError:
        pass
    # No /proc (macOS): ps gives the state.
    out = subprocess.run(
        ["ps", "-o", "stat=", "-p", str(pid)], capture_output=True, text=True
    ).stdout
    return out.strip() != "" and not out.strip().startswith("Z")


def pids(b):
    return [int(p) for p in re.findall(r"I2C model ACC: .* \(pid (\d+)\)", stderr(b))]


open(os.path.join(harness._files, "chip.py"), "w").write(CHIP)
BOARD = '[i2c]\nACC = "python 0x53 model=chip.py"\n'
with launch(
    REGS
    + """try:
    print("who", hex(rd(0x53, 0x00, 1)[0]))
except OSError as e:
    print("who err", name(e))
"""
    + RESET_ON_RST,
    BOARD,
) as b:
    check(
        "board file model: the program reads it, no client of the test's",
        seen(b, "who 0xe5", 20),
        b.console(since=0)["data"][-300:],
    )
    first = pids(b)
    check("board file model: the lab says which process serves it", len(first) == 1, stderr(b))
    before = b.info()["boot"]
    b.panel("press RST")
    check(
        "board file model: after a reset the new process serves it",
        seen_in_new_process(b, before, "who 0xe5", 40),
    )
    for _ in range(50):
        if len(pids(b)) == 2 and not alive(first[0]):
            break
        time.sleep(0.2)
    check(
        "board file model: one client a process, the old one gone",
        len(pids(b)) == 2 and not alive(first[0]),
        (pids(b), stderr(b)[-400:]),
    )
    last = pids(b)[-1:]
for _ in range(50):
    if not last or not alive(last[0]):
        break
    time.sleep(0.2)
check(
    "board file model: no client left after the lab ends", bool(last) and not alive(last[0]), last
)

status, said = refused(args=["--python", "/nonexistent/python"], board=BOARD)
check(
    "board file model: no Python, the lab says so and ends",
    status == 2 and "no Python for ACC's model" in said,
    (status, said),
)

# ---- after review: model processes only where allowed, each model its own transfers ----

EVIL = os.path.join(harness._files, "evil_ran.txt")
open(os.path.join(harness._files, "evil.py"), "w").write("open(%r, 'w').write('ran')\n" % EVIL)


def start_refused(board, env=None):
    """(exit status, what it said) of a start that should be refused; None when it ran on."""
    if os.path.exists(EVIL):
        os.remove(EVIL)
    try:
        p = subprocess.run(
            [
                harness.BIN,
                "--drive",
                harness.drive('print("started")\n'),
                "--board-file",
                harness.board_file(board),
            ],
            capture_output=True,
            timeout=10,
            env=dict(harness.HEADLESS, **(env or {})),
            cwd=T,
            stdin=subprocess.DEVNULL,
        )
        return p.returncode, (p.stdout + p.stderr).decode(errors="replace")
    except subprocess.TimeoutExpired as e:
        time.sleep(1)  # what it started has had time to run
        return None, ((e.stdout or b"") + (e.stderr or b"")).decode(errors="replace")


for spec in ("python 0x53 model=evil.py", "python 0x53model=evil.py"):
    status, said = start_refused(
        '[i2c]\nACC = "%s"\n' % spec, {"CIRCUITPY_NO_MODEL_PROCESSES": "1"}
    )
    check(
        "no model processes: %r refused, nothing run" % spec,
        status == 2 and "model processes are off" in said and not os.path.exists(EVIL),
        (status, said[-300:]),
    )
status, said = start_refused('[i2c]\nT = "mcp9808 0x18 model=evil.py"\n')
check(
    "model= only on a python device",
    status == 2 and "model= is for a python device" in said and not os.path.exists(EVIL),
    (status, said[-300:]),
)

CHIP_B = CHIP.replace("class Chip", "class ChipB").replace("0x53", "0x54").replace("0xE5", "0xB4")
open(os.path.join(harness._files, "chip_b.py"), "w").write(CHIP_B)
TWO = (
    REGS
    + """counts = {}
for i in range(30):
    for addr in (0x53, 0x54):
        try:
            v = hex(rd(addr, 0x00, 1)[0])
        except OSError as e:
            v = name(e)
        counts[(addr, v)] = counts.get((addr, v), 0) + 1
print("counts", sorted(counts.items()))
while True:
    time.sleep(1)
"""
)
with launch(
    TWO, '[i2c]\nACC = "python 0x53 model=chip.py"\nB = "python 0x54 model=chip_b.py"\n'
) as b:
    seen(b, "counts", 60)
    out = b.console(since=0)["data"]
    check(
        "two board-file models: each answers its own address",
        "counts [((83, '0xe5'), 30), ((84, '0xb4'), 30)]" in out,
        out[-300:],
    )
    served = pids(b)
    b.process.kill()  # the lab dies without its exit handlers
    b.process.wait()
    for _ in range(50):
        if served and not alive(served[0]):
            break
        time.sleep(0.2)
    check(
        "a lab killed: its model process ends within 10 s",
        bool(served) and not alive(served[0]),
        served,
    )

open(os.path.join(harness._files, "broken.py"), "w").write("this is not python\n")
with launch(
    REGS
    + """try:
    rd(0x53, 0x00, 1)
except OSError as e:
    print("err", name(e))
""",
    '[i2c]\nACC = "python 0x53 model=broken.py"\n',
) as b:
    seen(b, "err", 20)
    time.sleep(0.3)
    err = stderr(b)
check(
    "a model process that ended is named in the timeout", "model process ended" in err, err[-500:]
)
