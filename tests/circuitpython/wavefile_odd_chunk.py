# RIFF chunks are padded to an even length; the pad byte is not counted in the
# chunk size. A WaveFile with an odd-sized chunk before "data" must skip it.
try:
    import os, audiocore

    os.VfsFat
except (ImportError, AttributeError):
    print("SKIP")
    raise SystemExit


class RAMFS:
    SEC_SIZE = 512

    def __init__(self, blocks):
        self.data = bytearray(blocks * self.SEC_SIZE)

    def readblocks(self, n, buf):
        for i in range(len(buf)):
            buf[i] = self.data[n * self.SEC_SIZE + i]
        return 0

    def writeblocks(self, n, buf):
        for i in range(len(buf)):
            self.data[n * self.SEC_SIZE + i] = buf[i]
        return 0

    def ioctl(self, op, arg):
        if op == 4:  # MP_BLOCKDEV_IOCTL_BLOCK_COUNT
            return len(self.data) // self.SEC_SIZE
        if op == 5:  # MP_BLOCKDEV_IOCTL_BLOCK_SIZE
            return self.SEC_SIZE


def le(value, size):
    return value.to_bytes(size, "little")


def chunk(tag, body):
    pad = b"\0" if len(body) % 2 else b""
    return tag + le(len(body), 4) + body + pad


def wav_u8_mono(extra, data):
    # PCM, mono, 16 kHz, 8 bits per sample
    fmt = le(1, 2) + le(1, 2) + le(16000, 4) + le(16000, 4) + le(1, 2) + le(8, 2)
    body = b"WAVE" + chunk(b"fmt ", fmt) + extra + chunk(b"data", data)
    return b"RIFF" + le(len(body), 4) + body


bdev = RAMFS(50)
os.VfsFat.mkfs(bdev)
fs = os.VfsFat(bdev)

# A LIST/INFO chunk as written by many audio editors, with an odd-length title.
info = chunk(b"INAM", b"odd\0")
for extra_len in range(4):
    extra = chunk(b"LIST", b"INFO" + info + b"x" * extra_len)
    name = "odd-%d.wav" % extra_len
    with fs.open(name, "wb") as f:
        f.write(wav_u8_mono(extra, bytes(range(32, 40))))
    with fs.open(name, "rb") as f:
        try:
            sample = audiocore.WaveFile(f)
        except OSError as e:
            print(extra_len, "OSError", e.errno)
            continue
        audiocore.reset_buffer(sample)
        result, buf = audiocore.get_buffer(sample)
    print(extra_len, result, list(buf))
