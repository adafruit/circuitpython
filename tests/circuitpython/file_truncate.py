# Host file truncate(), compared against CPython.
import os

name = "file_truncate.tmp"

with open(name, "w+b") as f:
    f.write(b"0123456789")

    # no argument: cut at the current position
    f.seek(8)
    print(f.truncate(), f.tell())

    # explicit size doesn't move the position
    f.seek(2)
    print(f.truncate(5), f.tell())
    f.seek(0)
    print(f.read())

    # growing fills with zeros
    print(f.truncate(8))
    f.seek(0)
    print(f.read())

    try:
        f.truncate(-1)
    except (OSError, ValueError):
        print("negative rejected")

with open(name, "rb") as f:
    try:
        f.truncate(0)
    except OSError:
        print("read-only rejected")
    print(len(f.read()))

os.remove(name)
