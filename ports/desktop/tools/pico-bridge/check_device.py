"""A plugged-in Pico bridge, checked by hand: python3 check_device.py [PORT]

Without PORT it takes the bridge's CDC 0 by VID:PID (pyserial). A wire from GP2 to GP3 makes the
loopback line meaningful; without it GP3 reads its pull-down (0).
"""

import os, sys, time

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


def main():
    b = Bridge(sys.argv[1] if len(sys.argv) > 1 else find())
    hello = b.call(pb.HELLO)
    caps = int.from_bytes(hello[3:7], "little")
    names = [n for n, bit in (("GPIO", 1), ("I2C", 2), ("SPI", 4), ("BLE", 8)) if caps & bit]
    print("version", hello[1], "board", pb.BOARDS[hello[2]], "caps", " ".join(names))
    b.call(pb.RESET, (0).to_bytes(4, "little"))
    print("GP2 output:", b.call(pb.GPIO_CONFIG, bytes([2, pb.GPIO_OUTPUT]))[0] == pb.OK)
    print(
        "GP3 input, pull-down:",
        b.call(pb.GPIO_CONFIG, bytes([3, pb.PULL_DOWN << pb.GPIO_PULL_SHIFT]))[0] == pb.OK,
    )
    for level in (1, 0):
        b.call(pb.GPIO_WRITE, bytes([2, level]))
        print("GP2 =", level, "-> GP3 reads", b.call(pb.GPIO_READ, bytes([3]))[1])
    print("pin 30 refused:", b.call(pb.GPIO_READ, bytes([30]))[0] == pb.BAD_PIN)
    n = 1000
    t = time.perf_counter()
    for i in range(n):
        b.call(pb.GPIO_WRITE, bytes([2, i & 1]))
        b.call(pb.GPIO_READ, bytes([3]))
    print("write + read round trip: %.3f ms" % ((time.perf_counter() - t) / n * 1000))
    t = time.perf_counter()
    for i in range(n):
        b.send(pb.GPIO_WRITE, bytes([2, i & 1]))
    b.replies(n)
    print("%d writes without waiting: %.3f ms each" % (n, (time.perf_counter() - t) / n * 1000))
    for name, fn in extra:
        fn(b)


extra = []

if __name__ == "__main__":
    main()
