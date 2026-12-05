"""How fast --board pico is: python3 bench_pico.py /path/to/circuitpython

Hardware only (a Pico running tools/pico-bridge). Prints a pin write+read round trip, a register
read over I2C when PICO_BME280=0x77 (or 0x76) names a BME280 on GP4/GP5, and a 240x240 RGB565
frame over SPI on GP18/GP19, as a program in the lab sees them.
"""

import os, sys

from harness import Run, drive

CODE = """import board, busio, digitalio, time
d = digitalio.DigitalInOut(board.GP2)
d.switch_to_output()
n = 200
t = time.monotonic_ns()
for i in range(n):
    d.value = i & 1
    d.value
print('pin round trip %.2f ms' % ((time.monotonic_ns() - t) / n / 1e6))
d.deinit()
BME = @BME@
if BME:
    i2c = busio.I2C(board.GP5, board.GP4)
    while not i2c.try_lock():
        pass
    b = bytearray(8)
    t = time.monotonic_ns()
    for _ in range(50):
        i2c.writeto_then_readfrom(BME, bytes([0xF7]), b)
    print('BME280 8-byte read %.2f ms' % ((time.monotonic_ns() - t) / 50 / 1e6))
    i2c.deinit()
spi = busio.SPI(board.GP18, MOSI=board.GP19, MISO=board.GP16)
while not spi.try_lock():
    pass
spi.configure(baudrate=24000000)
frame = bytes(240 * 240 * 2)
b = bytearray(1)
t = time.monotonic_ns()
for _ in range(5):
    spi.write(frame)
spi.readinto(b)
s = (time.monotonic_ns() - t) / 1e9
print('240x240 RGB565 frame %.0f ms, %.1f fps (SPI %.1f MHz)' % (s / 5 * 1000, 5 / s, spi.frequency / 1e6))
print('bench done')
"""

bme = os.environ.get("PICO_BME280", "None")
r = Run(["--board", "pico", "--drive", drive(CODE.replace("@BME@", bme))])
ok = r.wait_for("bench done", 60)
r.stop()
text = r.text()
if "no Pico bridge found" in text:
    print("SKIP no Pico bridge found")
    sys.exit(0)
for line in text.splitlines():
    if any(k in line for k in ("round trip", "BME280", "frame", "Error")):
        print(line.split("\\")[-1].strip())
if not ok:
    print("FAIL the bench did not finish:", text[-400:])
