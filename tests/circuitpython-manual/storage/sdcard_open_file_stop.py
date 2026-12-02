# SPDX-FileCopyrightText: 2026 Mikey Sklar for Adafruit Industries
#
# SPDX-License-Identifier: MIT
# Manual test that a file left open on an SD card keeps its data when code.py stops.
# Run on a board with board.SD_CS and an SD card. It writes without flushing, then stops. The next
# run prints PASS or FAIL and removes the file. Repeat with STOP set to each way of stopping.
import board
import gc
import os
import sdcardio
import storage
import supervisor
import time

STOP = "reload"  # "reload", "finish", "exception", or "wait" to press Ctrl-C or save a file
NAME = "/sd/open_file_stop.txt"
DATA = "unflushed write should survive the VM stop\n"

# Leave free blocks below the SDCard object for later allocations to reuse.
heap_space = bytearray(4096)
sd = sdcardio.SDCard(board.SPI(), board.SD_CS)
del heap_space
gc.collect()
storage.mount(storage.VfsFat(sd), "/sd")

try:
    size = os.stat(NAME)[6]
except OSError:
    size = None

if size is not None:
    with open(NAME) as result:
        print("PASS" if result.read() == DATA else "FAIL: wrong contents")
    os.remove(NAME)
    print("Press Ctrl-D to run again.")
    while True:
        time.sleep(1)

print("Writing without flushing. Stop:", STOP)
test_file = open(NAME, "w")
test_file.write(DATA)
if STOP == "reload":
    supervisor.reload()
elif STOP == "exception":
    raise ValueError("expected")
elif STOP == "wait":
    while True:
        time.sleep(0.1)
