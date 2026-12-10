"""A plugged-in Pico bridge, checked by hand: python3 check_device.py [PORT]

Without PORT it takes the bridge's CDC 0 by VID:PID (pyserial). A wire from GP2 to GP3 makes the
loopback line meaningful; without it GP3 reads its pull-down (0).
"""

import os, sys, time, zlib

import serial
from serial.tools import list_ports

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bridge as pb


def find():
    for p in list_ports.comports():
        if p.vid == pb.VID and p.pid == pb.PID and (p.location or "").endswith(".0"):
            return p.device
    for p in list_ports.comports():
        if p.vid == pb.VID and p.pid == pb.PID:
            return p.device
    sys.exit("no Pico bridge found")


class Bridge:
    def __init__(self, port):
        self.s = serial.Serial(port, timeout=1)
        self.r = pb.Reader()
        self.seq = 0
        self.waiting = []

    def send(self, cmd, payload=b""):
        self.seq = (self.seq + 1) & 0xFF
        self.s.write(pb.encode(self.seq, cmd, payload))
        self.waiting.append(self.seq)

    def replies(self, n):
        out = []
        while len(out) < n:
            data = self.s.read(max(1, self.s.in_waiting))
            if not data:
                sys.exit("no reply (%d of %d)" % (len(out), n))
            out += self.r.feed(data)
        for seq, cmd, payload in out:
            if seq != self.waiting.pop(0):
                sys.exit("reply out of order: %d" % seq)
        return [payload for _, _, payload in out]

    def call(self, cmd, payload=b""):
        self.send(cmd, payload)
        return self.replies(1)[0]


def check(name, ok, detail=""):
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else "  " + str(detail)))


def u32(n):
    return n.to_bytes(4, "little")


def check_gpio(b):
    b.call(pb.RESET, u32(0))
    check("GP2 output", b.call(pb.GPIO_CONFIG, bytes([2, pb.GPIO_OUTPUT]))[0] == pb.OK)
    check(
        "GP3 input, pull-down",
        b.call(pb.GPIO_CONFIG, bytes([3, pb.PULL_DOWN << pb.GPIO_PULL_SHIFT]))[0] == pb.OK,
    )
    for level in (1, 0):
        b.call(pb.GPIO_WRITE, bytes([2, level]))
        print("GP2 =", level, "-> GP3 reads", b.call(pb.GPIO_READ, bytes([3]))[1])
    check("pin 30 refused", b.call(pb.GPIO_READ, bytes([30]))[0] == pb.BAD_PIN)
    n = 1000
    t = time.perf_counter()
    for i in range(n):
        b.call(pb.GPIO_WRITE, bytes([2, i & 1]))
        b.call(pb.GPIO_READ, bytes([3]))
    ms = (time.perf_counter() - t) / n * 1000
    check("write + read round trip %.3f ms, within 1.5" % ms, ms <= 1.5)
    t = time.perf_counter()
    for i in range(n):
        b.send(pb.GPIO_WRITE, bytes([2, i & 1]))
    b.replies(n)
    print("%d writes without waiting: %.3f ms each" % (n, (time.perf_counter() - t) / n * 1000))


def check_i2c(b):
    # I2C0 on GP4 (SDA) and GP5 (SCL); a BME280 there when BME280=0x77 (or 0x76) is set.
    b.call(pb.RESET, u32(0))
    check(
        "I2C on GP0/GP2 refused",
        b.call(pb.I2C_CONFIG, bytes([2, 0]) + u32(100000))[0] == pb.BAD_PIN,
    )
    r = b.call(pb.I2C_CONFIG, bytes([5, 4]) + u32(100000))
    check("I2C on GP5/GP4 at 100 kHz", r[0] == pb.OK, r)
    print("I2C actual hz", int.from_bytes(r[1:5], "little"))
    check(
        "GPIO on GP4 while the bus holds it",
        b.call(pb.GPIO_CONFIG, bytes([4, 0]))[0] == pb.PIN_IN_USE,
    )
    found = [a for a in range(0x08, 0x78) if b.call(pb.I2C_WRITE, bytes([a, 1]))[0] == pb.OK]
    print("I2C scan:", [hex(a) for a in found])
    bme = os.environ.get("BME280")
    if bme:
        a = int(bme, 0)
        check("BME280 answers", a in found, found)
        b.call(pb.I2C_WRITE, bytes([a, 0, 0xD0]))
        r = b.call(pb.I2C_READ, bytes([a]) + (1).to_bytes(2, "little"))
        check("BME280 chip id 0x60", r[0] == pb.OK and r[1:] == b"`", r)
    absent = next(a for a in range(0x08, 0x78) if a not in found)
    check(
        "a read from an absent address: NACK",
        b.call(pb.I2C_READ, bytes([absent, 1, 0]))[0] == pb.NACK,
    )
    check("I2C deinit", b.call(pb.I2C_STOP)[0] == pb.OK)
    check("GP4 free again", b.call(pb.GPIO_CONFIG, bytes([4, 0]))[0] == pb.OK)


def check_spi(b, caps):
    # SPI0: SCK GP18, MOSI GP19, no MISO (a display's pins).
    b.call(pb.RESET, u32(0))
    cfg = lambda sck, mosi, miso, hz=24000000, mode=0, bits=8: b.call(
        pb.SPI_CONFIG, bytes([sck, mosi, miso]) + u32(hz) + bytes([mode, bits])
    )
    check("SPI on GP18/GP2 refused", cfg(18, 2, pb.NO_PIN)[0] == pb.BAD_PIN)
    check("SPI with 7 bits refused", cfg(18, 19, pb.NO_PIN, bits=7)[0] == pb.BAD_ARG)
    r = cfg(18, 19, 16)
    check("SPI on GP18/GP19/GP16 at 24 MHz", r[0] == pb.OK, r)
    print("SPI actual hz", int.from_bytes(r[1:5], "little"))
    r = b.call(pb.SPI_TRANSFER, bytes([0xFF]) + (4).to_bytes(2, "little"))
    check("SPI transfer of 4 fill bytes", r[0] == pb.OK and len(r) == 5, r)
    r = b.call(pb.SPI_TRANSFER, bytes([0]) + (2).to_bytes(2, "little") + b"4")
    check("SPI transfer of 2 given bytes", r[0] == pb.OK and len(r) == 3, r)
    frame = bytes(240 * 240 * 2)
    frames = 5
    t = time.perf_counter()
    for _ in range(frames):
        n = 0
        for at in range(0, len(frame), pb.PAYLOAD_MAX):
            b.send(pb.SPI_WRITE, frame[at : at + pb.PAYLOAD_MAX])
            n += 1
        ok = all(p[:1] == bytes([pb.OK]) for p in b.replies(n))
    fps = frames / (time.perf_counter() - t)
    # USB is the limit: about 500 KB/s from Windows, 4.3 fps here.
    check("240x240 RGB565 frames: %.1f fps, at least 4" % fps, ok and fps >= 4)
    if caps & pb.CAP_SPI_Z:
        # The same frames compressed (raw deflate, each chunk on its own).
        co = zlib.compressobj(1, zlib.DEFLATED, -12)
        z = (pb.PAYLOAD_MAX).to_bytes(2, "little") + co.compress(frame[: pb.PAYLOAD_MAX]) + co.flush()
        t = time.perf_counter()
        for _ in range(frames):
            n = 0
            for at in range(0, len(frame), pb.PAYLOAD_MAX):
                b.send(pb.SPI_WRITE_Z, z)
                n += 1
            ok = all(p[:1] == bytes([pb.OK]) for p in b.replies(n))
        ok = ok and b.call(pb.GPIO_READ, bytes([2]))[0] == pb.OK  # waits until they are out
        fps = frames / (time.perf_counter() - t)
        check("the same frames compressed: %.1f fps, at least 10" % fps, ok and fps >= 10)
        b.call(pb.SPI_WRITE_Z, (100).to_bytes(2, "little") + bytes([0xFF, 0xFF]))
        check("a broken compressed write: SPI deinit says so", b.call(pb.SPI_STOP)[0] == pb.BAD_ARG)
    check("SPI deinit", b.call(pb.SPI_STOP)[0] == pb.OK)


def main():
    b = Bridge(sys.argv[1] if len(sys.argv) > 1 else find())
    hello = b.call(pb.HELLO)
    caps = int.from_bytes(hello[3:7], "little")
    names = [n for n, bit in (("GPIO", 1), ("I2C", 2), ("SPI", 4), ("BLE", 8)) if caps & bit]
    print("version", hello[1], "board", pb.BOARDS[hello[2]], "caps", " ".join(names))
    check_gpio(b)
    check("I2C in the capabilities", caps & pb.CAP_I2C)
    if caps & pb.CAP_I2C:
        check_i2c(b)
    check("SPI in the capabilities", caps & pb.CAP_SPI)
    if caps & pb.CAP_SPI:
        check_spi(b, caps)


if __name__ == "__main__":
    main()
