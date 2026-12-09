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

LOOP = REGS + """last = None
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
                t = self.b.request("POST", "/api/i2c/serve", answer, raw=True)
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
    check("register again: the same slot, the slider kept", r == {"id": 0} and round(b.part("TMP.temperature")["value"]) == 40)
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
