"""A pretend Pico bridge on a pseudo-terminal (Linux, macOS), for tests without hardware.

FakeBridge(board="pico") opens a pty and answers the bridge protocol from a thread: GPIO levels
it keeps, an I2C bus with devices at `present` addresses, an SPI bus that records what it got.
The program opens .path (CIRCUITPY_PICO_BRIDGE=path) as it would the real CDC 0.
"""

import os, select, sys, threading, tty, zlib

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
        version=pb.VERSION,
        caps=None,
    ):
        self.version = version  # HELLO's version
        # HELLO's capabilities (None: all the firmware has); a command outside them is BAD_COMMAND
        self.caps = pb.CAP_ALL if caps is None else caps
        self.stale = stale  # a reply left from an earlier session comes before HELLO's
        self.board = pb.BOARDS.index(board)
        self.present = set(present)
        self.close_after = close_after  # stop answering and close after this many requests
        self.silent = silent  # never answer (a Pico with other firmware)
        self.spi_writes_z = 0  # SPI_WRITE_Z requests
        self.z_error = pb.OK  # a broken SPI_WRITE_Z's status, for the next SPI_STOP
        self.fail_spi_write = fail_spi_write  # the Nth SPI_WRITE (from 1) answers BAD_ARG
        self.levels = [0] * 30
        self.outputs = set()
        self.pulls = {}
        self.spi_data = bytearray()
        self.spi_writes = 0
        self.requests = []
        self.bus_pins = set()
        self.adc = {26: 1000, 27: 2048, 28: 4095}  # 12-bit readings
        self.pwm = {}  # pin -> [hz, duty]
        self.pulses_out = []  # (pin, duty, durations)
        self.neopixels = []  # (pin, bytes)
        self.uarts = {}  # id: (tx, rx, baud, bits, parity, stop)
        self.uart_out = bytearray()
        self.uart_in = {}  # id: what has arrived
        self.uart_echo = False  # what is written comes back, as a wire from TX to RX would
        self.encoders = set()  # pin a of each running encoder
        self.enc_steps = {}
        self.enc_pins = {}  # pin a -> (a, b)
        self.pulsein = None  # (pin, idle, trigger)
        self.pulses_in = []  # what PULSE_IN_READ hands out
        self.pulses_stream = 0  # pulses that arrive between two reads, for ever
        self.ow_present = False  # a 1-Wire device answers a reset
        self.ow_bits = []  # what 1-Wire reads get, then 1s
        self.ow_written = []  # (pin, bit) of 1-Wire writes
        self.ow_flags = set()  # the flags 1-Wire requests came with
        self.ow_zero = False  # every 1-Wire bit reads 0, as with no pull-up on the line
        self.ow_line_low = False  # a 1-Wire reset finds the line low, as with no pull-up
        self.counters = {}  # pin: (edge, pull) of a running countio
        self.counts = {}  # pin: the edges the Pico has counted since its start
        self.count_preset = {}  # pin: what the next start has counted by the first read
        self.count_starts = []  # (pin, edge, pull) of each COUNT_START taken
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
        # The reader stops first: on macOS closing a pty that a thread is reading blocks forever.
        self._stop = True
        if threading.current_thread() is not self.thread:
            self.thread.join()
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
                if not select.select([self.master], [], [], 0.1)[0]:
                    continue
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
            caps = self.caps | (pb.CAP_BLE if self.board in (1, 3) else 0)
            return bytes([pb.OK, self.version, self.board]) + caps.to_bytes(4, "little")
        need = pb.CAP_SPI_Z if cmd == pb.SPI_WRITE_Z else pb.CAP_OF.get(cmd & 0xF0, pb.CAP_GPIO)
        if not self.caps & need:
            return bytes([pb.BAD_COMMAND])
        if cmd == pb.RESET:
            self.pwm.clear()
            self.uarts.clear()
            self.encoders.clear()
            self.pulsein = None
            self.counters.clear()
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
        if cmd == pb.SPI_WRITE_Z:
            self.spi_writes_z += 1
            want = int.from_bytes(p[:2], "little")
            try:
                data = zlib.decompress(p[2:], -15)
            except zlib.error:
                data = None
            if data is None or len(data) != want or want > 4096:
                self.z_error = pb.BAD_ARG
                return OK
            self.spi_data += data
            return OK
        if cmd == pb.SPI_TRANSFER:
            n = int.from_bytes(p[1:3], "little")
            out = p[3:] if len(p) > 3 else bytes([p[0]]) * n
            self.spi_data += out
            return OK + bytes(out)
        if cmd == pb.I2C_STOP:
            self.bus_pins -= self.i2c_pins
            return OK
        if cmd == pb.SPI_STOP:
            self.bus_pins -= self.spi_pins
            status, self.z_error = self.z_error, pb.OK
            return bytes([status])
        return self._answer2(cmd, p)

    def _answer2(self, cmd, p):
        OK = bytes([pb.OK])
        if cmd == pb.ADC_READ:
            if p[0] not in self.adc or not self._pin_ok(p[0]):
                return bytes([pb.BAD_PIN])
            return OK + self.adc[p[0]].to_bytes(2, "little")
        if cmd == pb.PWM_START:
            pin, hz = p[0], int.from_bytes(p[1:5], "little")
            if not self._pin_ok(pin):
                return bytes([pb.BAD_PIN])
            if hz == 0 or hz > 62_500_000:
                return bytes([pb.BAD_ARG])
            if pin in self.bus_pins:
                return bytes([pb.PIN_IN_USE])
            self.pwm[pin] = [hz, int.from_bytes(p[5:7], "little")]
            self.bus_pins.add(pin)
            return OK + hz.to_bytes(4, "little")
        if cmd in (pb.PWM_DUTY, pb.PWM_FREQ, pb.PWM_STOP, pb.PULSE_OUT) and p[0] not in self.pwm:
            return bytes([pb.BAD_ARG])
        if cmd == pb.PWM_DUTY:
            self.pwm[p[0]][1] = int.from_bytes(p[1:3], "little")
            return OK
        if cmd == pb.PWM_FREQ:
            self.pwm[p[0]] = [int.from_bytes(p[1:5], "little"), int.from_bytes(p[5:7], "little")]
            return OK + p[1:5]
        if cmd == pb.PWM_STOP:
            del self.pwm[p[0]]
            self.bus_pins.discard(p[0])
            return OK
        if cmd == pb.PULSE_OUT:
            durations = [int.from_bytes(p[i : i + 2], "little") for i in range(3, len(p), 2)]
            self.pulses_out.append((p[0], int.from_bytes(p[1:3], "little"), durations))
            return OK
        if cmd == pb.NEOPIXEL:
            if p[0] in self.bus_pins:
                return bytes([pb.PIN_IN_USE])
            self.neopixels.append((p[0], bytes(p[1:])))
            return OK
        if cmd == pb.UART_START:
            uid, tx, rx = p[0], p[1], p[2]
            aux = self.board in (2, 3)  # RP2350: TX also on n % 4 == 2, RX on 3
            for pin, roles in ((tx, (0, 2) if aux else (0,)), (rx, (1, 3) if aux else (1,))):
                if pin != pb.NO_PIN and (pin % 4 not in roles or (pin + 4) // 8 % 2 != uid):
                    return bytes([pb.BAD_PIN])
            if uid in self.uarts:
                return bytes([pb.PIN_IN_USE])
            self.uarts[uid] = (tx, rx, int.from_bytes(p[3:7], "little"), p[7], p[8], p[9])
            self.uart_in[uid] = bytearray()
            self.bus_pins |= {x for x in (tx, rx) if x != pb.NO_PIN}
            return OK + p[3:7]
        if cmd in (pb.UART_WRITE, pb.UART_READ, pb.UART_STOP) and p[0] not in self.uarts:
            return bytes([pb.BAD_ARG])
        if cmd == pb.UART_WRITE:
            self.uart_out += p[1:]
            if self.uart_echo:
                self.uart_in[p[0]] += p[1:]
            return OK
        if cmd == pb.UART_READ:
            buf = self.uart_in[p[0]]
            n = min(int.from_bytes(p[1:3], "little"), len(buf), pb.PAYLOAD_MAX - 1)
            got = bytes(buf[:n])
            del buf[:n]
            return OK + got
        if cmd == pb.UART_STOP:
            self.bus_pins -= {x for x in self.uarts[p[0]][:2] if x != pb.NO_PIN}
            del self.uarts[p[0]]
            return OK
        if cmd == pb.ENCODER_START:
            if len(self.encoders) >= 4:
                return bytes([pb.PIN_IN_USE])
            self.encoders.add(p[0])
            self.enc_pins[p[0]] = (p[0], p[1])
            self.bus_pins |= {p[0], p[1]}
            return OK
        if cmd in (pb.ENCODER_READ, pb.ENCODER_STOP) and p[0] not in self.encoders:
            return bytes([pb.BAD_ARG])
        if cmd == pb.ENCODER_READ:
            return OK + (self.enc_steps.get(p[0], 0) & 0xFFFFFFFF).to_bytes(4, "little")
        if cmd == pb.ENCODER_STOP:
            self.encoders.discard(p[0])
            self.bus_pins -= set(self.enc_pins.pop(p[0], ()))
            return OK
        if cmd == pb.PULSE_IN_START:
            if self.pulsein is not None and self.pulsein[0] != p[0]:
                return bytes([pb.PIN_IN_USE])
            self.pulsein = (p[0], p[1], int.from_bytes(p[2:4], "little"))
            return OK
        if cmd == pb.PULSE_IN_READ:
            most = min(int.from_bytes(p[:2], "little"), 2047)
            self.pulses_in += [50] * self.pulses_stream
            out, self.pulses_in = self.pulses_in[:most], self.pulses_in[most:]
            return OK + b"".join(d.to_bytes(2, "little") for d in out)
        if cmd == pb.PULSE_IN_STOP:
            self.pulsein = None
            return OK
        return self._answer3(cmd, p)

    def _answer3(self, cmd, p):
        OK = bytes([pb.OK])
        if cmd in (pb.ONEWIRE_RESET, pb.ONEWIRE_READ_BIT, pb.ONEWIRE_WRITE_BIT):
            if p[0] > 29:
                return bytes([pb.BAD_PIN])
            self.ow_flags.add(p[-1])  # the last byte: ONEWIRE_INTERNAL_PULLUP or 0
            if cmd == pb.ONEWIRE_RESET:
                return OK + bytes([0 if self.ow_present else 1, 1 if self.ow_line_low else 0])
            if cmd == pb.ONEWIRE_READ_BIT:
                if self.ow_zero:
                    return OK + bytes([0])
                return OK + bytes([self.ow_bits.pop(0) if self.ow_bits else 1])
            self.ow_written.append((p[0], p[1]))
            return OK
        if cmd == pb.COUNT_START:
            pin, edge, pull = p[0], p[1], p[2]
            if pin > 29 or pin % 2 == 0:
                return bytes([pb.BAD_PIN])
            if edge > 1:
                return bytes([pb.BAD_ARG])
            if pin in self.counters or (pin - 1) in self.pwm or pin in self.pwm:
                return bytes([pb.PIN_IN_USE])
            self.counters[pin] = (edge, pull)
            self.counts[pin] = self.count_preset.pop(pin, 0)  # a start counts from 0
            self.count_starts.append((pin, edge, pull))
            return OK
        if cmd == pb.COUNT_READ:
            if p[0] not in self.counters:
                return bytes([pb.BAD_ARG])
            return OK + (self.counts.get(p[0], 0) & 0xFFFFFFFF).to_bytes(4, "little")
        if cmd == pb.COUNT_STOP:
            self.counters.pop(p[0], None)
            return OK
        return bytes([pb.BAD_COMMAND])
