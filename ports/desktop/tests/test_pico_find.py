"""A Pico bridge's serial port, found by VID, PID and interface: python3 test_pico_find.py /path/to/circuitpython

Hardware only: skips when no bridge (tools/pico-bridge) is plugged in.
"""

import subprocess, sys

from harness import BIN, check

r = subprocess.run([BIN, "--list-usb", "CAFE:4005:0"], capture_output=True, text=True, timeout=20)
check("--list-usb runs", r.returncode == 0, r.stdout + r.stderr)
lines = [l.split() for l in r.stdout.splitlines() if l.strip()]
if r.returncode == 0 and not lines:
    print("SKIP no Pico bridge found")
    sys.exit(0)
check("one bridge, its port and serial number", len(lines) == 1 and len(lines[0]) == 2, r.stdout)
if lines:
    path, serial = lines[0]
    check(
        "the serial number is the flash ID (16 hex digits)",
        len(serial) == 16 and all(c in "0123456789ABCDEF" for c in serial),
        serial,
    )
r = subprocess.run([BIN, "--list-usb", "CAFE:4005:2"], capture_output=True, text=True, timeout=20)
# Interface 2 is the Bluetooth controller of a Pico W or Pico 2 W: none, or the same bridge's.
ble = [l.split() for l in r.stdout.splitlines() if l.strip()]
check(
    "interface 2 only on the bridge itself (a W board's Bluetooth)",
    r.returncode == 0 and (ble == [] or (len(ble) == 1 and lines and ble[0][1] == lines[0][1])),
    r.stdout,
)
r = subprocess.run([BIN, "--list-usb", "nonsense"], capture_output=True, text=True, timeout=20)
check(
    "a malformed --list-usb is refused",
    r.returncode != 0 and "VID:PID:INTERFACE" in r.stderr,
    r.stderr,
)
