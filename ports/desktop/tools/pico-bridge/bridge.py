"""The Pico bridge's protocol in Python (protocol.h, frame.c): for the tests and check_device.py."""

VID, PID = 0xCAFE, 0x4005
VERSION = 1
PAYLOAD_MAX = 4096

HELLO, RESET = 0x00, 0x01
GPIO_CONFIG, GPIO_WRITE, GPIO_READ, GPIO_READ_ALL = 0x10, 0x11, 0x12, 0x13
I2C_CONFIG, I2C_WRITE, I2C_READ, I2C_DEINIT = 0x20, 0x21, 0x22, 0x23
SPI_CONFIG, SPI_WRITE, SPI_TRANSFER, SPI_DEINIT = 0x30, 0x31, 0x32, 0x33

GPIO_OUTPUT, GPIO_OPEN_DRAIN, GPIO_PULL_SHIFT = 0x01, 0x02, 2
PULL_NONE, PULL_UP, PULL_DOWN = 0, 1, 2
NO_PIN = 0xFF

OK, BAD_COMMAND, BAD_PIN, NACK, TIMEOUT, BAD_ARG, TOO_LONG, PIN_IN_USE = range(8)
BOARDS = ("pico", "pico_w", "pico2", "pico2_w")
CAP_GPIO, CAP_I2C, CAP_SPI, CAP_BLE = 1, 2, 4, 8


def encode(seq, cmd, payload=b""):
    if len(payload) > PAYLOAD_MAX:
        raise ValueError("payload over %d bytes" % PAYLOAD_MAX)
    return (len(payload) + 2).to_bytes(2, "little") + bytes([seq & 0xFF, cmd]) + bytes(payload)


class Reader:
    """Frames from a byte stream: feed() returns the (seq, cmd, payload) that became whole."""

    def __init__(self):
        self.buf = b""

    def feed(self, data):
        self.buf += bytes(data)
        out = []
        while len(self.buf) >= 2:
            after = int.from_bytes(self.buf[:2], "little")
            if after < 2 or after > PAYLOAD_MAX + 2:
                self.buf = b""
                raise ValueError("frame length %d" % after)
            if len(self.buf) < 2 + after:
                break
            out.append((self.buf[2], self.buf[3], self.buf[4 : 2 + after]))
            self.buf = self.buf[2 + after :]
        return out
