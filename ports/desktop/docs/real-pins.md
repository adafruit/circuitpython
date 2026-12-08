# Real pins

[All pages](../README.md)

## Real pins with an FT232H

`--board ft232h` gives the program the pins of an FT232H breakout on USB (Adafruit's or any
other), so `digitalio`, `busio.SPI`, `busio.I2C` and the libraries of the bundle built on them run
as on a microcontroller:

```
import board, busio, digitalio
import adafruit_bme280.basic as bme280
led = digitalio.DigitalInOut(board.D4)
led.switch_to_output(True)
sensor = bme280.Adafruit_BME280_I2C(board.I2C())
print(sensor.temperature, sensor.pressure, sensor.relative_humidity)
```

The names are Blinka's: `D0`-`D7` (ADBUS0-7), `C0`-`C7` (ACBUS0-7), `SCK`/`SCL` = `D0`,
`MOSI`/`SDA` = `D1`, `MISO` = `D2`; `board.SPI()` and `board.I2C()` give the shared buses.
`supervisor.runtime.display` is still the window. For I2C the chip reads SDA back on `D2`, so `D1` and `D2`
must be tied together (the switch on Adafruit's board does that). A chip-select for SPI is any
other pin as a `digitalio` output, as the bundle's drivers expect.

The program needs libusb-1.0 and the FT232H on a driver libusb can use:

- Linux: `libusb-1.0.so.0` (package `libusb-1.0-0`) and permission to the device, with a udev
  rule such as `SUBSYSTEM=="usb", ATTR{idVendor}=="0403", ATTR{idProduct}=="6014", MODE="0666"`
  in `/etc/udev/rules.d/99-ft232h.rules`. The `ftdi_sio` serial driver is detached automatically.
- Windows: `libusb-1.0.dll` beside `circuitpython.exe` (in the zip), and the FT232H switched
  from FTDI's driver to WinUSB with [Zadig](https://zadig.akeo.ie/): Options → List All Devices,
  pick "USB Serial Converter" with USB ID 0403 6014, choose WinUSB, Replace Driver. The chip stops
  being a COM port until the driver is rolled back in Device Manager.
- macOS: `libusb-1.0.0.dylib` beside the program (in the package) or Homebrew's
  (`brew install libusb`); no driver change.

What the chip's MPSSE engine cannot do: inputs have fixed pull-ups (`Pull.DOWN` raises), SPI
modes 1 and 3, I2C clock stretching, UART, PWM, analog and `neopixel`. Every pin access is a USB
round trip of about a millisecond, so bit-banging in Python is slow; SPI and I2C transfers move
whole buffers in one go. One FT232H at a time, the first one found; a USB error ends its use until
the program is restarted. `supervisor.reload()` puts every pin back to input,
`microcontroller.reset()` restarts the program and opens the chip again. Closing the window
releases the pins; a program killed from outside (Ctrl-\, a signal, the console
closed) leaves them as they were until the chip is opened again.

## Real pins with an MCP2221A

`--board mcp2221` does the same with an MCP2221A breakout, the plug-and-play one: it is a USB HID
device, so no driver change on Windows and no libusb anywhere. What it has: `G0`-`G3` for
`digitalio` (push-pull, no pull-ups: `Pull.UP`, `Pull.DOWN` and open drain raise), `SCL`/`SDA`
on the chip's own I2C engine (`busio.I2C`, `board.I2C()`, 47-400 kHz, clock stretching works),
`analogio.AnalogIn` on `G1`-`G3` (10 bits against VDD) and `analogio.AnalogOut` on `G2` or `G3`
(the one 5-bit DAC). What it lacks: SPI (`busio.SPI` raises), pull-ups, more than four pins; a pin
access takes about two milliseconds. `SCL` and `SDA` are bus pins only: `digitalio` on them
raises. The chip's settings are changed in SRAM only, so a power cycle restores its defaults.

Linux needs permission to the hidraw device, with a udev rule such as
`KERNEL=="hidraw*", ATTRS{idVendor}=="04d8", ATTRS{idProduct}=="00dd", MODE="0666"`. Windows and
macOS need nothing. The chip's UART is a serial port of its own (a COM port, `/dev/ttyACM*`,
`/dev/cu.usbmodem*`): `busio.UART` on `board.TX`/`board.RX` uses it, found by the chip's USB IDs.

## Real pins with an MCP2222

Experimental: written from the datasheet and never run on a chip yet.

`--board mcp2222` takes an MCP2222 breakout (Adafruit 6559), the MCP2221A's successor, through
its vendor interface with libusb-1.0. Six pins `G0`-`G5` (IO0-IO5) for `digitalio`, with an input
pull-up (`Pull.UP`) and open drain; `SCL`/`SDA` on the chip's I2C engine (`busio.I2C`,
`board.I2C()`: 100 kHz, 400 kHz or 1 MHz, the fastest not above the one asked for, clock
stretching up to 25 ms); `SCK`/`MOSI`/`MISO` on its SPI engine (`busio.SPI`, `board.SPI()`: modes
0-3, 187.5 kHz to 12 MHz in seven steps, 8-bit words). The names are Blinka's. `SCL`, `SDA`,
`SCK`, `MOSI` and `MISO` are bus pins only. No analog and no pull-down.

A chip select is a `digitalio` pin, as the bundle's drivers expect. The chip's SPI engine still
wants a pin of its own as a hardware chip select, toggled with every transfer: it takes the first
of `G4`, `G2`, `G1` and `G0` that `digitalio` does not have, and moves when `digitalio` takes it.
The chip has no I2C write without a stop: `writeto_then_readfrom()` goes out as its write-read
command, with a repeated start; a scan reads a byte from each address, as it cannot send an
address alone. Pins are set in the chip's RAM only; a pin given up goes back to its setting at
start (by default IO3 is a clock output, IO4 a chip select and IO5 an alert input).

Linux needs `libusb-1.0.so.0` and permission to the device, with a udev rule such as
`SUBSYSTEM=="usb", ATTR{idVendor}=="04d8", ATTR{idProduct}=="0b15", MODE="0666"`; Windows binds
the vendor interface to WinUSB by itself; macOS needs nothing. The chip's UART is its own serial
port, as on the MCP2221A. Not yet checked on a chip: written from the datasheet (DS40002695A) and
Microchip's `pymcp2222`; `tests/test_mcp2222.py` checks it on one.

## Real pins on a Raspberry Pi: --board gpiochip

`--board gpiochip` runs on a Linux computer that has pins of its own, through the kernel's
interfaces and no library: the GPIO character device (`--gpiochip`, default `/dev/gpiochip0`),
an i2c-dev bus (`--i2c-bus`, default 1) and a spidev device (`--spidev`, default
`/dev/spidev0.0`). The pins are named as Blinka names a Raspberry Pi's header: `D0`-`D27` (BCM
numbers, the chip's line offsets), `SDA` = `D2`, `SCL` = `D3`, `SCK`, `MOSI`, `MISO`, `CE0`,
`CE1`, and `board.I2C()`, `board.SPI()`; `board.TX`/`board.RX` are `/dev/serial0` unless `--uart`
names another port. `digitalio` has pull-ups, pull-downs and open drain where the chip offers
them; a pin the kernel uses (the I2C or SPI pins while their drivers are loaded) is "in use".
The I2C bus speed is the kernel's (`dtparam=i2c_arm_baudrate` on a Pi), not the program's, and
spidev drives `CE0` itself. The user needs access to the devices (the `gpio`, `i2c` and `spi`
groups on Raspberry Pi OS). Without a GPIO chip the board says so and does not start; on
Windows it is listed and refuses. Run on a Raspberry Pi with Raspberry Pi OS.

`neopixel` works on `MOSI` (`D10`) while spidev is there: each bit goes out as one SPI byte at
6.4 MHz, so the kernel's SPI driver keeps the timing. A write is at most as long as spidev's
buffer allows, `/sys/module/spidev/parameters/bufsiz` (4096 bytes by default, 170 pixels; raise
it with `spidev.bufsiz=` on the kernel's command line). Other pins raise, and `busio.SPI` cannot
share the pin with a strip. Checked on the Pi without LEDs attached; on a Pi 4 a changing core
clock can upset the timing (`core_freq_min=500` in `config.txt` holds it).

## Real pins with a Pico: --board pico

`--board pico` uses a Raspberry Pi Pico, Pico W, Pico 2 or Pico 2 W as the program's pins. The
Pico runs a small firmware of its own, the Pico bridge (`tools/pico-bridge`): copy
`pico-bridge-pico.uf2`, `-picow.uf2`, `-pico2.uf2` or `-pico2w.uf2` from the release to the
board's `RPI-RP2` (`RP2350`) drive while BOOTSEL is held. No driver is needed anywhere.

The pins have the names CircuitPython's Pico boards give them: `GP0`-`GP28`, `A0`-`A2` (=
`GP26`-`GP28`) and `LED` (= `GP25`). On a W board `GP23`-`GP25` belong to the radio and are
refused, `LED` with them. What works:

- `digitalio` on any pin, with `Pull.UP`, `Pull.DOWN` and open drain.
- One `busio.I2C` on any SDA/SCL pair the chip allows, as `busio.I2C(board.GP5, board.GP4)`.
  An address that does not answer raises `OSError` 19, as on a board.
- One `busio.SPI` on any pins the chip allows for SPI, 8-bit words, modes 0-3.
- Both UARTs as `busio.UART` on TX/RX pairs the chip allows, as `busio.UART(board.GP0, board.GP1)`
  (a Pico 2 also on `GP2`/`GP3` and the like, through UART_AUX). What arrives is kept on the Pico
  (4 KB each) until the program reads it.
- `analogio.AnalogIn` on `GP26`-`GP28` (12 bits, shown as 16).
- `pwmio.PWMOut` on any pin; two pins of one PWM slice share a frequency, as on a Pico.
- `neopixel_write`, up to 4095 bytes (1365 RGB pixels) at once.
- `rotaryio.IncrementalEncoder`, up to four, counted on the Pico.
- One `pulseio.PulseIn`, timed on the Pico, and `pulseio.PulseOut` with its carrier.
- PulseIn and the encoders see edges up to about 200 kHz, all their pins together; a faster
  signal loses edges but the Pico keeps answering.
- `countio.Counter` on an odd pin (a PWM slice's channel B), RISE or FALL, counted by the Pico's
  PWM as on a board.
- `onewireio.OneWire` on any free pin (with a pull-up, as on a board): resets and bits are timed
  on the Pico, a bit takes about 0.3 ms. Without the pull-up the line stays low, and the program says
  so. `[board] onewire = "internal-pullup"` in a board file uses
  the Pico's own pull-up and samples a bit late: out of spec and not what a board does, but a
  DS18B20 on a short cable reads.
- On a W board, Bluetooth (`_bleio`) through the same cable, unless `--ble` names another
  controller.

There is no `board.I2C()`, `board.SPI()` or `board.UART()`, as on CircuitPython's Pico boards.

Speed, measured on Windows with an RP2040: a pin write and read take 0.33 ms; a 240x240 RGB565
frame over SPI takes about 270 ms (3.7 frames a second). USB carries about 500 KB/s here, which
sets the frame rate more than the SPI clock does.

With several bridges plugged in the program does not start but lists them;
`--board pico=SERIAL` picks one, and `--list-boards` shows each one's serial number. A Pico with
other firmware (u2if, CircuitPython) is reported as such. The program takes a bridge of protocol
version 3 or newer and uses what the bridge says it has: on older bridge firmware a module the
firmware lacks (say `onewireio`) raises `NotImplementedError` asking for the new `.uf2`, and the
rest keeps working; a bridge older than version 3 is refused. If the bridge is unplugged while a
program runs, the next pin or bus call raises `OSError: Pico bridge lost; restart the program`.
Opening its serial port at 1200 baud puts the Pico back in its bootloader. `CIRCUITPY_PICO_BRIDGE=PORT` uses the
bridge on that serial port without looking for it by its USB IDs.

## A serial port as busio.UART

`--uart PORT` (`COM5`, `/dev/ttyUSB0`, a pseudo-terminal) puts `busio.UART(board.TX, board.RX,
...)` and `board.UART()` on that port of the computer, on any board; a USB serial adapter gives a
board's UART code real wires. Baud rate, 5-8 bits, parity, 1 or 2 stop bits, `timeout`,
`in_waiting`, `reset_input_buffer()` and a changed `baudrate` work; flow control and RS485
raise. On Linux only the standard baud rates. On the virtual board a UART takes any two free
pins, and without `--uart` its port is virtual: what the program writes goes to the trace
(`UART TX 4: 41 54 0d 0a  AT..`), a read waits its timeout and gets nothing. On other boards
without `--uart`, and not on an MCP2221 or MCP2222, the class raises `RuntimeError`.

The virtual board's `TX`, `RX`, `SCL`, `SDA`, `SCK`, `MOSI` and `MISO` are plain pins too
(`digitalio`, `touchio` and the like take them), as on a microcontroller, while no bus holds them.

## The trace

`--trace PATH` writes the trace to PATH (`-` for stderr), one line each, so `tail -f` shows what a
library sends to a sensor and what the board does: every I2C, SPI and UART transfer, the panel's
parts and pins, the gamepad, HID and MIDI, Bluetooth, the network, faults and the playbook.
`GET /api/trace` and `lab.trace()` read the same lines, with or without `--trace`.

Each line is the program's time in seconds, then the kind of thing as its first word, in
capitals, so a filter can pick by it: `I2C`, `SPI`, `UART`, `NEOPIXEL`, `PULSEOUT`, `BUTTON`,
`SWITCH`, `TOUCH`, `LED`, `ANALOG` (an analog input's slider and an `AnalogOut`), `PANEL` (a
sensor's value, a mic's level, a DS18B20), `PWM`, `I2S`, `PWMAUDIO`, `ENCODER`, `IR`, `PULSES`,
`COUNT`, `GAMEPAD`, `HID`, `MIDI`, `TOUCHSCREEN`, `EPD`, `SD`, `FAULT`, `PLAYBOOK`, `WIFI`, `NET`,
`MDNS`, `AIRLIFT`, `BLE` and `I2CDEV` (what a virtual I2C device does, by its name:
`I2CDEV PCA9685 3 307/4096 at 50 Hz`, `I2CDEV HAPTIC plays 47`). After it comes the part, pin or
device by the board's name for it.

```
    1.753 I2C 0x68 W 00 (no stop)
    1.756 I2C 0x68 R 3: 12 34 05
    2.010 I2C 0x55 probe -> NACK
    3.100 UART TX 6: 68 65 6c 6c 6f 0a  hello.
```

Next: [Debugging](debugging.md) · [Bluetooth LE](bluetooth.md)
