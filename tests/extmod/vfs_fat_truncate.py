try:
    import os

    os.VfsFat
except (ImportError, AttributeError):
    print("SKIP")
    raise SystemExit


class RAMFS:
    SEC_SIZE = 512

    def __init__(self, blocks):
        self.data = bytearray(blocks * self.SEC_SIZE)

    # CIRCUITPY-CHANGES: made during v1.12 merge
    # Don't do any allocations in the below functions because they may be called
    # during a gc_sweep from a finalizer.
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


try:
    bdev = RAMFS(50)
    os.VfsFat.mkfs(bdev)
except MemoryError:
    print("SKIP")
    raise SystemExit

fs = os.VfsFat(bdev)
os.mount(fs, "/ramdisk")
os.chdir("/ramdisk")


# truncate()
def size():
    return os.stat("f")[6]


def contents():
    with open("f", "rb") as f:
        return f.read()


# longer than one cluster, so truncating has to free clusters
with open("f", "w+b") as f:
    if not hasattr(f, "truncate"):
        print("SKIP")
        raise SystemExit

    f.write(b"a" * 2000)

    # no argument: cut at the current position
    f.seek(1200)
    print(f.truncate(), f.tell())
    f.flush()
    print(size(), contents() == b"a" * 1200)

    # explicit size below the position: the position is clamped to the new end
    print(f.truncate(10), f.tell())
    f.write(b"b")

    # explicit size above the position: the position stays put
    f.seek(2)
    print(f.truncate(6), f.tell())

# growing fills with zeros, not with old contents of the freed blocks
with open("f", "r+b") as f:
    print(f.truncate(1500), f.tell())
data = contents()
print(len(data), data[:6], data[6:] == bytes(1494))

with open("f", "w+b") as f:
    f.write(b"abc")
    print(f.truncate(0), f.tell())
    try:
        f.truncate(-1)
    except OSError:
        print("negative rejected")
    f.write(b"xyz")
print(contents())

with open("f", "rb") as f:
    for n in (1, 10):
        try:
            f.truncate(n)
        except OSError:
            print("read-only rejected")
print(contents())

# growing past the end of the disk
with open("f", "r+b") as f:
    try:
        f.truncate(1000000)
    except OSError as e:
        print("full", e.errno == 28)

f = open("f", "rb")
f.close()
try:
    f.truncate(0)
except OSError:
    print("closed rejected")
