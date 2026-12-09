"""The MCP server: python3 test_mcp.py /path/to/circuitpython

tools/cp_mcp.py started over pipes, as an agent's host starts it, and spoken to in JSON-RPC.
"""

import base64, json, os, subprocess, sys, tempfile, threading, time
from harness import BIN, T, board_file, check, drive, png

# Beside the tests when they are copied out, else in the port's tools/
SERVER = os.path.join(T, "cp_mcp.py")
if not os.path.exists(SERVER):
    SERVER = os.path.join(T, "..", "tools", "cp_mcp.py")

# The tools that change nothing on this computer or in the program
READ_ONLY = {
    "info",
    "console",
    "trace",
    "after_run",
    "faults",
    "heap",
    "claimed",
    "state",
    "display",
    "list_files",
    "read_file",
    "ble_scan",
    "ble_bonds",
    "ble_services",
    "ble_device_written",
}


class Client:
    """The host side: one request at a time, each answer read back by its id."""

    def __init__(self, args=(), cwd=T):
        self.p = subprocess.Popen(
            [sys.executable, SERVER, "--program", BIN] + list(args),
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            cwd=cwd,
        )
        self.lines = []
        self.stderr = []
        threading.Thread(target=lambda: self.stderr.extend(self.p.stderr), daemon=True).start()
        self.n = 0

    def send(self, message):
        self.p.stdin.write(json.dumps(message).encode() + b"\n")
        self.p.stdin.flush()

    def read(self, timeout=90):
        """The next line on stdout, as bytes; None when the server ended or said nothing in time."""
        got = []
        t = threading.Thread(target=lambda: got.append(self.p.stdout.readline()), daemon=True)
        t.start()
        t.join(timeout)
        if got and got[0]:
            self.lines.append(got[0])
            return got[0]
        return None

    def request(self, method, params=None):
        self.n += 1
        self.send({"jsonrpc": "2.0", "id": self.n, "method": method, "params": params or {}})
        line = self.read()
        if line is None:
            return {
                "error": {
                    "message": "no answer; stderr: "
                    + b"".join(self.stderr[-20:]).decode(errors="replace")
                }
            }
        return json.loads(line)

    def call(self, tool, **arguments):
        r = self.request("tools/call", {"name": tool, "arguments": arguments})
        return r.get("result") or {
            "isError": True,
            "content": [{"type": "text", "text": json.dumps(r)}],
        }


def text(result):
    return "".join(c.get("text", "") for c in result.get("content", []))


c = Client()
r = c.request(
    "initialize",
    {
        "protocolVersion": "2025-06-18",
        "capabilities": {},
        "clientInfo": {"name": "test", "version": "1"},
    },
)
res = r.get("result", {})
check(
    "initialize: the version asked for, tools, a name",
    res.get("protocolVersion") == "2025-06-18"
    and "tools" in res.get("capabilities", {})
    and res.get("serverInfo", {}).get("name"),
    r,
)
from harness import cpapi

check(
    "serverInfo: the lab's name and the control API's version",
    res.get("serverInfo") == {"name": "cp-desktop-lab", "version": str(cpapi.API_VERSION)},
    res,
)
c.send({"jsonrpc": "2.0", "method": "notifications/initialized"})
r = c.request("ping")
check(
    "a notification has no answer; ping answers {}",
    r.get("id") == c.n and r.get("result") == {},
    r,
)
check("stdout lines end in \\n alone", all(not x.endswith(b"\r\n") for x in c.lines), c.lines[-2:])

r = c.request("tools/list")
names = {t["name"] for t in r.get("result", {}).get("tools", [])}
want = {
    "launch",
    "attach",
    "stop",
    "info",
    "exec",
    "console",
    "write",
    "interrupt",
    "reload",
    "state",
    "panel",
    "display",
    "trace",
    "list_files",
    "read_file",
    "write_file",
    "ble_scan",
    "ble_connect",
    "ble_services",
    "ble_read",
    "ble_write",
    "ble_notifications",
    "ble_disconnect",
    "ble_pair",
    "ble_bonds",
    "ble_erase_bonds",
    "heap",
    "claimed",
    "after_run",
    "faults",
}
check(
    "tools/list names every tool, each with a schema",
    want <= names and all("inputSchema" in t for t in r["result"]["tools"]),
    sorted(names),
)
tools = {t["name"]: t for t in r["result"]["tools"]}
hints = {n: t.get("annotations") or {} for n, t in tools.items()}
changing = [n for n in tools if n not in READ_ONLY]
check(
    "annotations: the tools that only look are read-only, the others not",
    all(hints[n].get("readOnlyHint") is True for n in READ_ONLY)
    and all(hints[n].get("readOnlyHint") is False for n in changing),
    hints,
)
check(
    "annotations: launch, exec, write, write_file, panel and audio may be destructive",
    all(
        hints[n].get("destructiveHint") is True
        for n in ("launch", "exec", "write", "write_file", "panel", "audio", "ble_erase_bonds")
    )
    and hints["reload"].get("destructiveHint") is False,
    hints,
)
check(
    "what comes from the program is called untrusted in the descriptions",
    all(
        "untrusted" in tools[n]["description"]
        for n in ("exec", "console", "trace", "read_file", "list_files", "ble_scan", "ble_read")
    ),
    [n for n in tools if "untrusted" in tools[n]["description"]],
)
check(
    "launch takes no program: the server's own is run",
    "program" not in tools["launch"]["inputSchema"]["properties"],
    sorted(tools["launch"]["inputSchema"]["properties"]),
)

r = c.request("nope/nothing")
check("an unknown method: -32601", r.get("error", {}).get("code") == -32601, r)

r = c.call("exec", code="1")
check(
    "a tool before launch: an error saying to launch", r.get("isError") and "launch" in text(r), r
)

# What an agent steered by text the program printed could do on this computer: each is refused.
# The server's root is its working directory, T; OUT is outside it.
OUT = tempfile.mkdtemp()
MARK = os.path.join(OUT, "ran.txt")
if os.name == "nt":
    EVIL = os.path.join(OUT, "evil.bat")
    open(EVIL, "w").write('@echo ran> "%s"\r\n' % MARK)
else:
    EVIL = os.path.join(OUT, "evil.sh")
    open(EVIL, "w").write('#!/bin/sh\necho ran > "%s"\n' % MARK)
    os.chmod(EVIL, 0o755)


def refused(name, r, why, *made, stop=True):
    if stop:
        c.call("stop")
    check(
        name,
        r.get("isError")
        and why in text(r)
        and not any(os.path.exists(p) for p in made)
        and c.request("ping").get("result") == {},
        (r, [p for p in made if os.path.exists(p)]),
    )


r = c.call("launch", drive=drive('print("x")\n'), program=EVIL)
refused("launch with a program of the agent's: not run", r, "program", MARK)
for args in (
    ["--ffmpeg", EVIL, "--record", "v.mp4"],
    ["--ffmpeg=" + EVIL, "--record=v.mp4"],
):
    r = c.call("launch", drive=drive('print("x")\n'), args=args)
    refused("args %s: refused, nothing run" % args[0], r, "--ffmpeg", MARK)
for args in (["--trace", os.path.join(OUT, "t1.txt")], ["--trace=" + os.path.join(OUT, "t2.txt")]):
    r = c.call("launch", drive=drive('print("x")\n'), args=args)
    refused(
        "args %s: refused, no file written" % args[0][:7],
        r,
        "--trace",
        os.path.join(OUT, "t1.txt"),
        os.path.join(OUT, "t2.txt"),
    )
for args, why in (
    (["--api-host", "0.0.0.0"], "--api-host"),
    (["--debug"], "--debug"),
    (["--drive", OUT], "--drive"),
    (["--ble-log", os.path.join(OUT, "b.log")], "--ble-log"),
    (["--nvm", os.path.join(OUT, "n.nvm")], "--nvm"),
    (["--ble", os.path.join(OUT, "port")], "--ble"),
    (["--mdns", "--trace"], "--mdns"),
    (["--nope"], "--nope"),
    (["stray"], "stray"),
):
    r = c.call("launch", drive=drive('print("x")\n'), args=args)
    refused(
        "args %s: refused, naming it" % args,
        r,
        why,
        os.path.join(OUT, "b.log"),
        os.path.join(OUT, "n.nvm"),
    )
    check("  and the refusal says what is allowed", "allowed" in text(r), text(r))
r = c.call("launch", drive=drive('print("x")\n'), board="--trace=" + os.path.join(OUT, "t3.txt"))
refused("a board name that is an option: refused", r, "start with -", os.path.join(OUT, "t3.txt"))

OUTDRIVE = os.path.join(OUT, "CIRCUITPY")
os.makedirs(OUTDRIVE)
open(os.path.join(OUTDRIVE, "code.py"), "w").write('print("outside")\n')
open(os.path.join(OUT, "secret.txt"), "w").write("SECRET\n")
r = c.call("launch", drive=OUTDRIVE)
refused("a drive outside the root: refused", r, "root")
r = c.call("launch", drive=T)
refused("the root itself as the drive: refused", r, "root")
link = os.path.join(T, "mcp_link")
if os.path.lexists(link):
    os.remove(link)
try:
    os.symlink(OUT, link)
except (OSError, NotImplementedError):
    link = None
if link:
    r = c.call("launch", drive=os.path.join(link, "CIRCUITPY"))
    refused("a drive reached through a link out of the root: refused", r, "root")
    os.remove(link)
r = c.call(
    "launch", drive=drive('print("x")\n'), board_file=board_file('[i2c]\nTEMP = "mcp9808"\n')
)
refused("a board file outside the root: refused", r, "root")
open(os.path.join(OUT, "play.txt"), "w").write('expect "x"\n')
r = c.call("launch", drive=drive('print("x")\n'), playbook=os.path.join(OUT, "play.txt"))
refused("a playbook outside the root: refused", r, "root")
r = c.call("launch", drive=drive('print("x")\n'), record=os.path.join(OUT, "v.gif"))
refused("a video outside the root: refused, none written", r, "root", os.path.join(OUT, "v.gif"))
open(os.path.join(T, "mcp_outside.py"), "w").write('print("OUTSIDE THE DRIVE")\n')
r = c.call("launch", drive=drive('print("x")\n'), code_file="../mcp_outside.py")
refused("a code_file out of the drive: refused", r, "not on the drive")
for args, why in (
    (["--record", os.path.join(OUT, "v2.gif")], "root"),
    (["--board-file=" + board_file('[i2c]\nTEMP = "mcp9808"\n')], "root"),
    (["--playbook", os.path.join(OUT, "play.txt")], "root"),
    (["--code", "../mcp_outside.py"], "not on the drive"),
):
    r = c.call("launch", drive=drive('print("x")\n'), args=args)
    refused("args %s out of the root or drive: refused" % args[0][:12], r, why, MARK)
    check("  and gone nowhere", not os.path.exists(os.path.join(OUT, "v2.gif")), args)
os.remove(os.path.join(T, "mcp_outside.py"))
open(os.path.join(T, "mcp_model.toml"), "w").write('[i2c]\nACC = "python 0x53 model=chip.py"\n')
r = c.call("launch", drive=drive('print("x")\n'), board_file=os.path.join(T, "mcp_model.toml"))
refused("a board file that starts an I2C model's Python: refused", r, "runs a program")
open(os.path.join(T, "mcp_evil.py"), "w").write(
    "open(%r, 'w').write('ran')\n" % os.path.join(T, "mcp_evil_ran.txt")
)
open(os.path.join(T, "mcp_model.toml"), "w").write('[i2c]\nACC = "python 0x53model=mcp_evil.py"\n')
r = c.call("launch", drive=drive('print("x")\n'), board_file=os.path.join(T, "mcp_model.toml"))
time.sleep(1)
check(
    "a board file with model= glued to the address: nothing run",
    not os.path.exists(os.path.join(T, "mcp_evil_ran.txt")),
    r,
)
c.call("stop")
os.remove(os.path.join(T, "mcp_model.toml"))
trace_file = os.path.join(T, "mcp_trace.txt")
if os.path.exists(trace_file):
    os.remove(trace_file)
r = c.call(
    "launch",
    drive=drive('print("traced")\n', {"x.py": 'print("x")\n'}),
    args=["--trace", "mcp_trace.txt", "--code=x.py"],
)
c.call("console", wait="x", timeout=15)
c.call("stop")
check(
    "args --trace and --code inside the root and drive: launched, the trace in the root",
    not r.get("isError") and os.path.exists(trace_file),
    r,
)
r = c.call("attach", url="http://example.invalid:8765/", token="x")
refused("attach to a URL off this computer: refused", r, "loopback", stop=False)
r = c.call("attach", url="http://127.0.0.1@example.invalid:8765/", token="x")
refused("attach with a user part in the URL: refused", r, "loopback", stop=False)

# Allowed: switches that name no file, run nothing and listen nowhere new; a bundled board file
r = c.call(
    "launch",
    drive=drive('print("allowed")\n'),
    board_file="feather.toml",
    args=["--mdns", "off", "--ble-workflow=off", "--ram", "32M", "--ble", "virtual"],
)
check("allowed args and a bundled board file: launched", not r.get("isError"), r)
c.call("stop")

# The drive of a program attached to must be inside the root too
outside = cpapi.Board.launch(BIN, OUTDRIVE)
try:
    r = c.call("attach", url=outside.url, token=outside.token)
    r = c.call("read_file", path="../secret.txt")
    r2 = c.call("read_file", path="code.py")
    refused("attached to a program whose drive is outside the root: no file read", r2, "root")
    check("  and nothing outside it either", "SECRET" not in text(r), r)
finally:
    outside.close()

# A server started in a folder that holds everything: the whole disk or the home folder
for top in (os.path.abspath(os.sep), os.path.expanduser("~")):
    c2 = Client(cwd=top)
    r = c2.call("launch", drive=drive('print("x")\n'))
    c2.call("stop")
    c2.p.stdin.close()
    c2.p.wait(timeout=15)
    check(
        "a server whose working directory is %s: launch asks for --root" % top,
        r.get("isError") and "--root" in text(r),
        r,
    )

BOARD = os.path.join(T, "mcp_board.toml")
open(BOARD, "w").write('[i2c]\nTEMP = "mcp9808"\nOLED = "ssd1306 128x64"\n')
RED = """import board, displayio, time
bitmap = displayio.Bitmap(board.DISPLAY.width, board.DISPLAY.height, 1)
palette = displayio.Palette(1); palette[0] = 0xff0000
group = displayio.Group(); group.append(displayio.TileGrid(bitmap, pixel_shader=palette))
board.DISPLAY.root_group = group
print("Hello from code.py")
while True:
    time.sleep(0.01)
"""
D = drive(RED)
r = c.call("launch", drive=D, board_file=BOARD)
check("launch", not r.get("isError"), r)
r = c.call("console", wait="Hello from code.py", timeout=15)
check(
    "console waits for the text, escapes removed",
    not r.get("isError") and "Hello from code.py" in text(r) and "\x1b" not in text(r),
    r,
)
r = c.call("launch", drive=D)
check("a second launch: an error naming stop", r.get("isError") and "stop" in text(r), r)

shot = None
for _ in range(40):
    r = c.call("display")
    img = [x for x in r.get("content", []) if x.get("type") == "image"]
    if img and img[0].get("mimeType") == "image/png":
        data = base64.b64decode(img[0]["data"])
        w, h, px = png(data)
        shot = (w, h, px(w // 2, h // 2), len(data))
        if shot[2] == (255, 0, 0):
            break
    time.sleep(0.05)
check(
    "display: a PNG image content, 320x240, red, compressed",
    shot is not None and shot[:3] == (320, 240, (255, 0, 0)) and shot[3] < 320 * 240 * 3 // 2,
    shot,
)
r = c.call("display", name="OLED")
img = [x for x in r.get("content", []) if x.get("type") == "image"]
check(
    "a 128-pixel OLED is scaled up to 256",
    img and png(base64.b64decode(img[0]["data"]))[:2] == (256, 128),
    r,
)

r = c.call("panel", lines="set TEMP.temperature 29.5")
check("panel set", not r.get("isError"), r)
r = c.call("state")
try:
    temp = [p for p in json.loads(text(r))["parts"] if p["name"] == "TEMP.temperature"][0]["value"]
except (ValueError, KeyError, IndexError):
    temp = None
check("state: the value set, as JSON", temp is not None and abs(temp - 29.5) < 0.01, r)
r = c.call("panel", lines="press NOPE")
check("a panel line that fails is an error naming it", r.get("isError") and "NOPE" in text(r), r)
r = c.call("panel", lines="dump OLED " + os.path.join(OUT, "d1.ppm"))
refused(
    "a panel dump outside the root: refused", r, "root", os.path.join(OUT, "d1.ppm"), stop=False
)
r = c.call("panel", lines=["set TEMP.temperature 20\ndump OLED " + os.path.join(OUT, "d2.ppm")])
refused(
    "a dump hidden after a newline in a list's line: refused",
    r,
    "root",
    os.path.join(OUT, "d2.ppm"),
    stop=False,
)
shot_file = os.path.join(T, "mcp_shot.ppm")
if os.path.exists(shot_file):
    os.remove(shot_file)
r = c.call("panel", lines="dump OLED mcp_shot.ppm")
check(
    "a panel dump to a relative path: written in the root",
    not r.get("isError") and os.path.exists(shot_file),
    r,
)
r = c.call("audio", save=os.path.join(OUT, "a.wav"))
refused("audio saved outside the root: refused", r, "root", os.path.join(OUT, "a.wav"), stop=False)

r = c.call("exec", code="6*7")
check(
    "exec while code.py runs: an error saying interrupt",
    r.get("isError") and "interrupt" in text(r),
    r,
)
r = c.call("exec", code="6*7", interrupt=True)
check("exec with interrupt: the value", not r.get("isError") and "42" in text(r), r)
r = c.call("exec", code="x = 5\nprint('x is', x)")
check("exec: what the code printed", not r.get("isError") and "x is 5" in text(r), r)
r = c.call("exec", code="y = 6\nprint('y set')\ny * 7")
check(
    "exec: statements, then the last expression's value",
    not r.get("isError") and "y set" in text(r) and "42" in text(r),
    r,
)
r = c.call("exec", code="for i in range(2):\n    print('i', i)")
check("exec: a block that ends in a statement", not r.get("isError") and "i 1" in text(r), r)
r = c.call("exec", code="1/0")
check(
    "exec that raises: an error with the traceback",
    r.get("isError") and "ZeroDivisionError" in text(r),
    r,
)
r = c.call("exec", code="import digitalio, board\nkept = digitalio.DigitalInOut(board.GPIO5)")
r = c.call("claimed")
check("claimed: the pins claimed now", not r.get("isError") and "GPIO5" in text(r), r)
r = c.call("heap")
check("heap: the heap by type", not r.get("isError") and '"DigitalInOut": [' in text(r), r)

r = c.call("list_files")
check(
    "list_files: code.py with its size",
    ("code.py  %d" % os.path.getsize(os.path.join(D, "code.py"))) in text(r),
    r,
)
r = c.call("read_file", path="code.py")
check("read_file", "Hello from code.py" in text(r), r)
r = c.call("write_file", path="code.py", content='print("Second version")\n')
check("write_file", not r.get("isError"), r)
r = c.call("console", wait="Second version", timeout=15)
check(
    "writing code.py at the REPL runs it",
    "Second version" in text(r) and "did not appear" not in text(r),
    r,
)
check(
    "the wait after a write sees only the new run, not what came before",
    "Code done running" not in text(r) and "exec(" not in text(r),
    r,
)
c.call("exec", code="1", interrupt=True)
r = c.call("console", timeout=0)
check("exec leaves nothing of its own to read on the console", "exec(" not in text(r), r)
r = c.call("write_file", path="lib/mod/helper.py", content="X = 1\n")
check(
    "write_file makes the folders", os.path.exists(os.path.join(D, "lib", "mod", "helper.py")), r
)
r = c.call("list_files", path="lib")
check("list_files of a folder", "lib/mod/\nlib/mod/helper.py  6" in text(r), r)
for bad in ("../outside.txt", os.path.join(T, "outside.txt")):
    r = c.call("write_file", path=bad, content="no")
    check(
        "a path out of the drive is refused: " + bad,
        r.get("isError") and not os.path.exists(os.path.join(T, "outside.txt")),
        r,
    )
r = c.call("read_file", path="../test_mcp.py")
check("reading out of the drive is refused", r.get("isError"), r)

r = c.call("write", text="\x03")
check("write", not r.get("isError"), r)
r = c.call("trace")
check("trace answers", not r.get("isError"), r)
r = c.call("info")
check("info names the board", '"virtual"' in text(r), r)
check(
    "info: the board files as a list, the API version",
    json.loads(text(r)).get("board_files") == [os.path.abspath(BOARD)]
    and json.loads(text(r)).get("api_version") == cpapi.API_VERSION,
    r,
)

r = c.call("stop")
check("stop", not r.get("isError"), r)
r = c.call("info")
check("after stop: an error saying to launch", r.get("isError") and "launch" in text(r), r)

r = c.call("launch", drive=drive('import lab\nprint("dying")\nlab.exit(3)\n'))
time.sleep(1)
r = c.call("exec", code="1")
check("a program that ended: an error that says so", r.get("isError") and "ended" in text(r), r)
r = c.call("stop")
r = c.call(
    "launch",
    drive=drive('print("again")\n', {"other.py": 'print("other")\n'}),
    code_file="other.py",
)
r2 = c.call("console", wait="other", timeout=15)
check(
    "launch after a program ended, code_file in place of code.py",
    not r.get("isError") and "other" in text(r2) and "again" not in text(r2),
    (r, r2),
)
r = c.call("stop")

# Bluetooth LE: the phone's tools on a program that advertises a characteristic it echoes
ECHO = """import _bleio, time
a = _bleio.adapter
C = _bleio.Characteristic
s = _bleio.Service(_bleio.UUID(0x1234))
c = C.add_to_service(s, _bleio.UUID(0x1235), properties=C.READ | C.WRITE | C.NOTIFY,
    read_perm=_bleio.Attribute.OPEN, write_perm=_bleio.Attribute.OPEN, max_length=20, initial_value=b"hi")
a.start_advertising(bytes([2, 1, 6, 5, 9]) + b"echo", connectable=True)
print("ready")
last = b"hi"
while True:
    if c.value != last:
        last = c.value
        c.value = bytes(last).upper()
        last = c.value
    if not a.connected and not a.advertising:
        a.start_advertising(bytes([2, 1, 6, 5, 9]) + b"echo", connectable=True)
    time.sleep(0.01)
"""
r = c.call("launch", drive=drive(ECHO))
c.call("console", wait="ready", timeout=15)
r = c.call("ble_scan")
check("ble_scan: the name", not r.get("isError") and '"echo"' in text(r), r)
r = c.call("ble_connect")
check("ble_connect", not r.get("isError") and "MTU" in text(r), r)
r = c.call("ble_connect")
check(
    "ble_connect again: a new connection, not a dead end",
    not r.get("isError") and "MTU" in text(r),
    r,
)
r = c.call("ble_services")
check("ble_services lists the program's", not r.get("isError") and "00001235-" in text(r), r)
mine = [
    c
    for s in json.loads(text(r))
    for c in s["characteristics"]
    if c["uuid"].startswith("00001235-")
]
check(
    "ble_services: properties by name",
    mine and mine[0]["properties"] == ["read", "write", "notify"],
    mine,
)
r = c.call("ble_read", uuid="0x1235")
check("ble_read: hex and text", not r.get("isError") and '68 69  "hi"' in text(r), r)
r = c.call("ble_notifications", uuid="0x1235", timeout=0.2)
r = c.call("ble_write", uuid="0x1235", text="abc")
check("ble_write", not r.get("isError"), r)
r = c.call("ble_notifications", uuid="0x1235", timeout=3)
check("ble_notifications: what the program notified", '"ABC"' in text(r), r)
r = c.call("ble_pair")
check("ble_pair: bonded", not r.get("isError") and "bonded" in text(r), r)
r = c.call("ble_bonds")
check(
    "ble_bonds: one, the program's identity",
    not r.get("isError") and text(r).count('"own"') == 1,
    r,
)
r = c.call("ble_disconnect")
check("ble_disconnect", not r.get("isError"), r)
r = c.call("ble_connect", bond=True)
check(
    "ble_connect with the bond: encrypted at once",
    not r.get("isError") and "encrypted" in text(r),
    r,
)
r = c.call("ble_erase_bonds")
check("ble_erase_bonds", not r.get("isError") and "erased 1" in text(r), r)
r = c.call("ble_disconnect")
r = c.call("stop")
r = c.call("launch", drive=drive('print("fast")\n'), fast_time=True)
check(
    "launch with fast_time: info says so",
    not r.get("isError") and '"fast_time": true' in text(r),
    r,
)
c.call("stop")

# A board's memory limits, the run's result and the fault rules
r = c.call(
    "launch",
    drive=drive('import lab\nlab.result("fail", "seen")\nprint("reported")\n'),
    profile="rp2040",
    sockets=3,
)
try:
    info = json.loads(text(r))
except ValueError:
    info = {}
check(
    "launch with profile and sockets: info gives the profile's heap limit and the sockets",
    info.get("profile") == "rp2040"
    and info.get("heap_limit") == 169 * 1024
    and info.get("sockets") == 3,
    r,
)
c.call("console", wait="reported", timeout=15)
r = c.call("after_run")
try:
    result = json.loads(text(r)).get("result") or {}
except ValueError:
    result = {}
check(
    "after_run: the result lab.result reported",
    result.get("status") == "fail" and result.get("detail") == "seen",
    r,
)
c.call("panel", lines="fault sd.write error after=3 once")
r = c.call("faults")
try:
    rules = [x.get("rule", "") for x in json.loads(text(r)).get("rules", [])]
except (ValueError, AttributeError):
    rules = []
check(
    "faults: the rule set on the panel, with its hits",
    any("sd.write" in x for x in rules) and '"hits"' in text(r),
    r,
)
c.call("panel", lines="fault clear")
c.call("stop")
r = c.call("launch", drive=drive('print("small")\n'), heap_kb=64)
check(
    "launch with heap_kb: the heap limit in info",
    not r.get("isError") and '"heap_limit": 65536' in text(r),
    r,
)
r = c.call("stop")
r = c.call("launch", drive=drive('print("x")\n'), profile="nope")
check("launch with an unknown profile: an error", r.get("isError"), r)

# Arguments that once ended the server: each is an error, and the server answers on
for tool, args in (
    ("write_file", {"path": "bad.txt", "content": "\ud800"}),
    ("write_file", {"path": "bad.txt", "content": 5}),
    ("write", {"text": "\ud800"}),
    ("console", {"wait": "\ud800", "timeout": 0}),
    ("read_file", {"path": "Z:/x" if os.name == "nt" else "/etc/passwd"}),
    ("stop", {}),
    ("attach", {"url": "localhost:8080", "token": "x"}),
    ("attach", {"url": "http://127.0.0.1/", "token": "x"}),
):
    r = c.call(tool, **args)
    if tool == "stop":
        continue
    alive_answer = c.request("ping")
    check(
        "%s %r: an error, the server goes on" % (tool, args),
        r.get("isError") and alive_answer.get("result") == {},
        (r, alive_answer),
    )
r = c.request("tools/call", ["not", "an", "object"])
check(
    "params that are not an object: an error answer",
    "error" in r and c.request("ping").get("result") == {},
    r,
)
c.call("launch", drive=drive('print("last")\n'))
pid = json.loads(text(c.call("info"))).get("pid")

c.p.stdin.close()
try:
    status = c.p.wait(timeout=15)
except subprocess.TimeoutExpired:
    c.p.kill()
    status = None
check("stdin closed ends the server", status == 0, status)


def alive(pid):
    if os.name == "nt":
        out = subprocess.run(
            ["tasklist", "/FI", "PID eq %d" % pid], capture_output=True, text=True
        ).stdout
        return str(pid) in out
    try:
        os.kill(pid, 0)
    except OSError:
        return False
    if not os.path.exists("/proc"):  # macOS: ps names a zombie's state Z
        state = subprocess.run(
            ["ps", "-o", "stat=", "-p", str(pid)], capture_output=True, text=True
        ).stdout
        return not state.strip().startswith("Z")
    return not open("/proc/%d/stat" % pid).read().split(")")[-1].split()[0] == "Z"


end = time.time() + 5
while pid and alive(pid) and time.time() < end:
    time.sleep(0.1)
check("and the program it launched", pid and not alive(pid), pid)

# A server killed outright takes its board with it
c = Client()
c.request(
    "initialize",
    {
        "protocolVersion": "2025-06-18",
        "capabilities": {},
        "clientInfo": {"name": "t", "version": "1"},
    },
)
c.call("launch", drive=drive("import time\nwhile True:\n    time.sleep(0.01)\n"))
pid = json.loads(text(c.call("info"))).get("pid")
c.p.kill()
c.p.wait()
end = time.time() + 5
while pid and alive(pid) and time.time() < end:
    time.sleep(0.1)
check("a killed server's board ends too", pid and not alive(pid), pid)
if pid and alive(pid):
    subprocess.run(
        ["taskkill", "/F", "/PID", str(pid)] if os.name == "nt" else ["kill", "-9", str(pid)]
    )

# As in a release package: the server beside the program finds it without --program
import shutil, tempfile

package = tempfile.mkdtemp()
dlls = [
    os.path.join(os.path.dirname(BIN), f)
    for f in os.listdir(os.path.dirname(BIN))
    if f.endswith(".dll")
]
for f in [SERVER, os.path.join(os.path.dirname(os.path.abspath(SERVER)), "cpapi.py"), BIN] + dlls:
    shutil.copy(f, package)
p = subprocess.Popen(
    [sys.executable, os.path.join(package, "cp_mcp.py"), "--root", T],
    stdin=subprocess.PIPE,
    stdout=subprocess.PIPE,
    stderr=subprocess.DEVNULL,
    cwd=package,
)
p.stdin.write(
    (
        json.dumps(
            {
                "jsonrpc": "2.0",
                "id": 1,
                "method": "tools/call",
                "params": {"name": "launch", "arguments": {"drive": drive('print("packaged")\n')}},
            }
        )
        + "\n"
    ).encode()
)
p.stdin.flush()
answer = p.stdout.readline()
check(
    "in a package the server launches the program beside it",
    b'"isError": false' in answer,
    answer[:300],
)
p.stdin.close()
p.wait(timeout=15)
shutil.rmtree(package, ignore_errors=True)

# The output up to a match, cut by byte offsets when the ring held a byte that is not UTF-8:
# the ring holds b"\xffab\nHello rest", "Hello" matched, its end at byte 9.
from harness import cpapi

ring = {"end": 14, "next": 9, "matched": True, "data": "\ufffdab\nHello rest"}
check(
    "the text up to a match is whole after an invalid byte",
    cpapi.upto_next(ring) == "\ufffdab\nHello",
    repr(cpapi.upto_next(ring)),
)
