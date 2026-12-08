# WaveFile must reject format chunks it cannot play instead of creating a sample
# with uninitialized or unusable fields.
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


def pcm_fmt(channels, bits):
    rate = 16000
    block_align = channels * bits // 8
    return (
        le(1, 2)
        + le(channels, 2)
        + le(rate, 4)
        + le(rate * block_align, 4)
        + le(block_align, 2)
        + le(bits, 2)
    )


def wav(fmt, data=bytes(32)):
    body = b"WAVEfmt " + le(len(fmt), 4) + fmt + b"data" + le(len(data), 4) + data
    return b"RIFF" + le(len(body), 4) + body


bdev = RAMFS(50)
os.VfsFat.mkfs(bdev)
fs = os.VfsFat(bdev)

cases = (
    ("8-byte fmt", pcm_fmt(1, 8)[:8]),
    ("14-byte fmt", pcm_fmt(1, 8)[:14]),
    ("0 channels", pcm_fmt(0, 8)),
    ("3 channels", pcm_fmt(3, 8)),
    ("0 bits", pcm_fmt(1, 0)),
    ("4 bits", pcm_fmt(1, 4)),
    ("12 bits", pcm_fmt(1, 12)),
    ("24 bits", pcm_fmt(1, 24)),
    ("mono 8 bits", pcm_fmt(1, 8)),
    ("stereo 16 bits", pcm_fmt(2, 16)),
)

for name, fmt in cases:
    with fs.open("test.wav", "wb") as f:
        f.write(wav(fmt))
    with fs.open("test.wav", "rb") as f:
        try:
            sample = audiocore.WaveFile(f)
        except ValueError as e:
            print(name, "ValueError:", e)
        else:
            print(name, sample.channel_count, sample.bits_per_sample)
