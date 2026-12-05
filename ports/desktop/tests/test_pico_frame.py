"""The Pico bridge's frame codec, C and Python: python3 test_pico_frame.py [/path/to/circuitpython]

Builds tools/pico-bridge/test_frame.c with the host's C compiler ($CC, else cc) and runs it, then
checks tools/pico-bridge/bridge.py against the same bytes. Needs no program and no hardware.
"""

import os, subprocess, sys, tempfile

T = os.path.dirname(os.path.abspath(__file__))
# Beside the tests when ci-test.sh copied them, else in the port's tools.
PB = os.path.join(T, "pico-bridge")
if not os.path.isdir(PB):
    PB = os.path.join(T, "..", "tools", "pico-bridge")
sys.path.insert(0, PB)


def check(name, ok, detail=""):
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else "  " + str(detail)[-500:]))


exe = os.path.join(tempfile.mkdtemp(), "test_frame")
cc = subprocess.run(
    [
        os.environ.get("CC", "cc"),
        "-Wall",
        "-Werror",
        "-I",
        PB,
        "-o",
        exe,
        os.path.join(PB, "test_frame.c"),
        os.path.join(PB, "frame.c"),
    ],
    capture_output=True,
    text=True,
)
check("test_frame.c builds", cc.returncode == 0, cc.stderr)
if cc.returncode == 0:
    r = subprocess.run([exe], capture_output=True, text=True)
    print(r.stdout, end="")
    check("test_frame passes", r.returncode == 0, r.stdout)

try:
    import bridge
except ImportError as e:
    check("bridge.py imports", False, e)
    sys.exit(0)

check("encode HELLO, sequence 7", bridge.encode(7, bridge.HELLO, b"") == bytes.fromhex("02000700"))
two = bridge.encode(1, bridge.GPIO_WRITE, b"\x02\x01") + bridge.encode(
    2, bridge.GPIO_READ, b"\x03"
)
r = bridge.Reader()
got = []
for b in two:
    got += r.feed(bytes([b]))
check(
    "two frames a byte at a time",
    got == [(1, bridge.GPIO_WRITE, b"\x02\x01"), (2, bridge.GPIO_READ, b"\x03")],
    got,
)
check("two frames in one call", bridge.Reader().feed(two) == got)
try:
    bridge.Reader().feed((bridge.PAYLOAD_MAX + 3).to_bytes(2, "little"))
    check("a length over the largest payload raises", False)
except ValueError:
    check("a length over the largest payload raises", True)
