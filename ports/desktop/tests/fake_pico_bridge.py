"""A pretend Pico bridge on a pseudo-terminal (Linux, macOS), for tests without hardware.

FakeBridge(board="pico") opens a pty and answers the bridge protocol from a thread: GPIO levels
it keeps, an I2C bus with devices at `present` addresses, an SPI bus that records what it got.
The program opens .path (CIRCUITPY_PICO_BRIDGE=path) as it would the real CDC 0.
"""

import os, sys, threading, tty

_HERE = os.path.dirname(os.path.abspath(__file__))
# Beside the tests when ci-test.sh copied them, else in the port's tools.
_PB = os.path.join(_HERE, "pico-bridge")
sys.path.insert(
    0, _PB if os.path.isdir(_PB) else os.path.join(_HERE, "..", "tools", "pico-bridge")
)
import bridge as pb

W_RESERVED = (23, 24, 25, 29)


class FakeBridge:
    def __init__(
        self,
        board="pico",
        present=(0x77,),
        close_after=None,
        silent=False,
        fail_spi_write=None,
        stale=False,
    ):
        self.stale = stale  # a reply left from an earlier session comes before HELLO's
        self.board = pb.BOARDS.index(board)
        self.present = set(present)
        self.close_after = close_after  # stop answering and close after this many requests
        self.silent = silent  # never answer (a Pico with other firmware)
        self.fail_spi_write = fail_spi_write  # the Nth SPI_WRITE (from 1) answers BAD_ARG
        self.levels = [0] * 30
        self.outputs = set()
        self.pulls = {}
        self.spi_data = bytearray()
        self.spi_writes = 0
        self.requests = []
        self.bus_pins = set()
        self.i2c_pins = set()
        self.spi_pins = set()
        self.master, slave = os.openpty()
        tty.setraw(slave)
        self.path = os.ttyname(slave)
        self._slave = slave
        self._stop = False
        self.thread = threading.Thread(target=self._run, daemon=True)
        self.thread.start()

    def close(self):
        self._stop = True
        for fd in (self.master, self._slave):
            try:
                os.close(fd)
            except OSError:
                pass

    def _pin_ok(self, pin):
        return pin < 30 and not (self.board in (1, 3) and pin in W_RESERVED)

    def _run(self):
        r = pb.Reader()
        while not self._stop:
            try:
                data = os.read(self.master, 8192)
            except OSError:
                return
            if not data:
                return
            for seq, cmd, payload in r.feed(data):
                self.requests.append((cmd, bytes(payload)))
                if self.close_after is not None and len(self.requests) > self.close_after:
                    self.close()
                    return
                if self.silent:
                    continue
                if self.stale and cmd == pb.HELLO:
                    self.stale = False
                    os.write(
                        self.master, pb.encode((seq + 100) & 0xFF, pb.GPIO_READ, bytes([pb.OK, 1]))
                    )
                reply = self._answer(cmd, payload)
                try:
                    os.write(self.master, pb.encode(seq, cmd, reply))
                except OSError:
                    return

    def _answer(self, cmd, p):
        OK = bytes([pb.OK])
        if cmd == pb.HELLO:
            caps = (
                pb.CAP_GPIO | pb.CAP_I2C | pb.CAP_SPI | (pb.CAP_BLE if self.board in (1, 3) else 0)
            )
            return bytes([pb.OK, pb.VERSION, self.board]) + caps.to_bytes(4, "little")
        if cmd == pb.RESET:
            keep = int.from_bytes(p[:4], "little")
            for pin in range(30):
                if not keep & (1 << pin):
                    self.outputs.discard(pin)
                    self.pulls.pop(pin, None)
            self.bus_pins.clear()
            return OK
        if cmd in (pb.GPIO_CONFIG, pb.GPIO_WRITE, pb.GPIO_READ):
            pin = p[0]
            if not self._pin_ok(pin):
                return bytes([pb.BAD_PIN])
            if pin in self.bus_pins:
                return bytes([pb.PIN_IN_USE])
            if cmd == pb.GPIO_CONFIG:
                flags = p[1]
                (self.outputs.add if flags & pb.GPIO_OUTPUT else self.outputs.discard)(pin)
                self.pulls[pin] = (flags >> pb.GPIO_PULL_SHIFT) & 3
                return OK
            if cmd == pb.GPIO_WRITE:
                self.levels[pin] = p[1]
                return OK
            level = (
                self.levels[pin] if pin in self.outputs else int(self.pulls.get(pin) == pb.PULL_UP)
            )
            return bytes([pb.OK, level])
        if cmd == pb.I2C_CONFIG:
            scl, sda = p[0], p[1]
            if not (sda % 2 == 0 and scl % 2 == 1 and sda // 2 % 2 == scl // 2 % 2):
                return bytes([pb.BAD_PIN])
            self.bus_pins -= self.i2c_pins
            self.i2c_pins = {scl, sda}
            self.bus_pins |= self.i2c_pins
            return OK + p[2:6]
        if cmd == pb.I2C_WRITE:
            return OK if p[0] in self.present else bytes([pb.NACK])
        if cmd == pb.I2C_READ:
            if p[0] not in self.present:
                return bytes([pb.NACK])
            return OK + bytes([0x60]) * int.from_bytes(p[1:3], "little")
        if cmd == pb.SPI_CONFIG:
            sck, mosi, miso = p[0], p[1], p[2]
            if (
                sck % 4 != 2
                or (mosi != pb.NO_PIN and mosi % 4 != 3)
                or (miso != pb.NO_PIN and miso % 4 != 0)
            ):
                return bytes([pb.BAD_PIN])
            self.bus_pins -= self.spi_pins
            self.spi_pins = {x for x in (sck, mosi, miso) if x != pb.NO_PIN}
            self.bus_pins |= self.spi_pins
            return OK + p[3:7]
        if cmd == pb.SPI_WRITE:
            self.spi_writes += 1
            if self.fail_spi_write == self.spi_writes:
                return bytes([pb.BAD_ARG])
            self.spi_data += p
            return OK
        if cmd == pb.SPI_TRANSFER:
            n = int.from_bytes(p[1:3], "little")
            out = p[3:] if len(p) > 3 else bytes([p[0]]) * n
            self.spi_data += out
            return OK + bytes(out)
        if cmd == pb.I2C_DEINIT:
            self.bus_pins -= self.i2c_pins
            return OK
        if cmd == pb.SPI_DEINIT:
            self.bus_pins -= self.spi_pins
            return OK
        return bytes([pb.BAD_COMMAND])
