"""The Pico bridge's protocol in Python (protocol.h, frame.c): for the tests and check_device.py."""

VID, PID = 0xCAFE, 0x4005
VERSION = 3  # what this firmware speaks
VERSION_OLDEST = 3  # the oldest the host talks to; newer ones too, by their capabilities
PAYLOAD_MAX = 4096

HELLO, RESET = 0x00, 0x01
GPIO_CONFIG, GPIO_WRITE, GPIO_READ, GPIO_READ_ALL = 0x10, 0x11, 0x12, 0x13
I2C_CONFIG, I2C_WRITE, I2C_READ, I2C_STOP = 0x20, 0x21, 0x22, 0x23
SPI_CONFIG, SPI_WRITE, SPI_TRANSFER, SPI_STOP, SPI_WRITE_Z = 0x30, 0x31, 0x32, 0x33, 0x34
ADC_READ = 0x40
PWM_START, PWM_DUTY, PWM_FREQ, PWM_STOP = 0x50, 0x51, 0x52, 0x53
NEOPIXEL = 0x60
UART_START, UART_WRITE, UART_READ, UART_STOP = 0x70, 0x71, 0x72, 0x73
ENCODER_START, ENCODER_READ, ENCODER_STOP = 0x80, 0x81, 0x82
PULSE_IN_START, PULSE_IN_READ, PULSE_IN_STOP, PULSE_OUT = 0x90, 0x91, 0x92, 0x93
ONEWIRE_RESET, ONEWIRE_READ_BIT, ONEWIRE_WRITE_BIT = 0xA0, 0xA1, 0xA2
ONEWIRE_INTERNAL_PULLUP = 1
COUNT_START, COUNT_READ, COUNT_STOP = 0xB0, 0xB1, 0xB2

GPIO_OUTPUT, GPIO_OPEN_DRAIN, GPIO_PULL_SHIFT = 0x01, 0x02, 2
PULL_NONE, PULL_UP, PULL_DOWN = 0, 1, 2
NO_PIN = 0xFF
PARITY_NONE, PARITY_EVEN, PARITY_ODD = 0, 1, 2

OK, BAD_COMMAND, BAD_PIN, NACK, TIMEOUT, BAD_ARG, TOO_LONG, PIN_IN_USE = range(8)
BOARDS = ("pico", "pico_w", "pico2", "pico2_w")
CAP_GPIO, CAP_I2C, CAP_SPI, CAP_BLE = 1, 2, 4, 8
CAP_ADC, CAP_PWM, CAP_NEOPIXEL, CAP_UART, CAP_ENCODER, CAP_PULSE = 16, 32, 64, 128, 256, 512
CAP_ONEWIRE, CAP_COUNT, CAP_SPI_Z = 1024, 2048, 4096
CAP_ALL = 0x1FFF & ~CAP_BLE  # what the firmware has, Bluetooth aside (W boards only)
# The capability a command needs, by its group (cmd & 0xF0).
CAP_OF = {
    0x00: CAP_GPIO,
    0x10: CAP_GPIO,
    0x20: CAP_I2C,
    0x30: CAP_SPI,
    0x40: CAP_ADC,
    0x50: CAP_PWM,
    0x60: CAP_NEOPIXEL,
    0x70: CAP_UART,
    0x80: CAP_ENCODER,
    0x90: CAP_PULSE,
    0xA0: CAP_ONEWIRE,
    0xB0: CAP_COUNT,
}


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
