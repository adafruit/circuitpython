# After the last frame, OnDiskGif starts again with the first one. This must also
# work when the file has more data after the last frame, such as a comment.
try:
    import os, gifio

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


HEADER = (
    b"GIF89a\x02\x00\x01\x00\x81\x00\x00"  # 2x1 pixels, 4 colors
    b"\x00\x00\x00\xff\x00\x00\x00\xff\x00\x00\x00\xff"
    b"\x21\xff\x0bNETSCAPE2.0\x03\x01\x00\x00\x00"  # loop forever
)
TRAILER = b"\x3b"


def frame(color, delay):
    # LZW codes of 3 bits: clear, color, color, end
    codes = 4 | color << 3 | color << 6 | 5 << 9
    return (
        b"\x21\xf9\x04\x00" + bytes([delay, 0]) + b"\x00\x00"
        b"\x2c\x00\x00\x00\x00\x02\x00\x01\x00\x00"
        b"\x02\x02" + codes.to_bytes(2, "little") + b"\x00"
    )


def extension(label, *blocks):
    return b"\x21" + label + b"".join(bytes([len(b)]) + b for b in blocks) + b"\x00"


FRAMES = frame(1, 10) + frame(2, 20) + frame(3, 30)

bdev = RAMFS(50)
os.VfsFat.mkfs(bdev)
fs = os.VfsFat(bdev)


def test(name, data, count=7):
    with fs.open("test.gif", "wb") as f:
        f.write(data)
    with fs.open("test.gif", "rb") as f:
        gif = gifio.OnDiskGif(f)
        print(name, gif.frame_count)
        for _ in range(count):
            delay = gif.next_frame()
            print(" ", round(delay, 2), hex(gif.bitmap[0, 0]), hex(gif.bitmap[1, 0]))
        gif.deinit()


test("no extra data", HEADER + FRAMES + TRAILER)
test("comment", HEADER + FRAMES + extension(b"\xfe", b"made by hand") + TRAILER)
# The decoder must not take the commas for the start of an image.
test("commas", HEADER + FRAMES + extension(b"\xfe", b"," * 200) + TRAILER)
test("long comment", HEADER + FRAMES + extension(b"\xfe", b"a" * 255, b"b" * 255) + TRAILER)
test("application", HEADER + FRAMES + extension(b"\xff", b"EXAMPLE1.0\x00", b"abc") + TRAILER)
test("no image", HEADER + FRAMES + b"\x21\xf9\x04\x00\x0a\x00\x00\x00" + TRAILER)
test("padding", HEADER + FRAMES + TRAILER + bytes(300))
test(
    "comment between frames",
    HEADER + frame(1, 10) + extension(b"\xfe", b"hi") + frame(2, 20) + TRAILER,
)
