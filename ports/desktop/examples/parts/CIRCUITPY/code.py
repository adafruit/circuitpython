# Parts plugged in from the program: a button, an LED and a BME280 sensor (lab.parts).
import time

import board, lab
import digitalio
from microcontroller import pin

lab.attach(lab.parts.Button(pin.GPIO16, name="BUTTON"))
lab.attach(lab.parts.LED(pin.GPIO17, color="green", name="LAMP"))
env = lab.attach(lab.parts.BME280(name="ENV"))

key = digitalio.DigitalInOut(pin.GPIO16)
key.pull = digitalio.Pull.UP
lamp = digitalio.DigitalInOut(pin.GPIO17)
lamp.switch_to_output()

i2c = board.I2C()
while not i2c.try_lock():
    pass
print("on the I2C bus:", [hex(address) for address in i2c.scan()])
i2c.unlock()

print("Hold BUTTON on the panel, move ENV.temperature's slider.")
last = None
while True:
    lamp.value = not key.value  # pressed reads low
    if env.temperature != last:
        last = env.temperature
        print("temperature", last, "C")
    time.sleep(0.05)
