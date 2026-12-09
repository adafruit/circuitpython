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
