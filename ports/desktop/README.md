# CP Desktop Lab

CircuitPython for Linux, Windows and macOS, as a program: the supervisor, the VM and the CIRCUITPY drive run in one process,
the terminal is the serial console, and SDL2 provides the display, the buttons and the sound. It
is meant for Linux handhelds (Miyoo, Anbernic and the like) and as a fast way to run
CircuitPython code on a desktop, Linux, Windows or macOS. This port is experimental, built on CircuitPython
11.0.0.

## Build

Needs GCC 10 or newer, the SDL2 development files (`libsdl2-dev` on Debian and Ubuntu),
CircuitPython's Python packages, the submodules the port uses (not all of the repository's) and
CircuitPython's tags, from which the build takes its version (a clone of this repository has
none of them).

```
tools/bootstrap.sh --submodules     # or: make fetch-port-submodules (more of them, slower)
make -C ../.. fetch-tags            # the tags of adafruit/circuitpython
pip install -r ../../requirements-dev.txt
make                        # build-linux/circuitpython
make CC="gcc -m32" BUILD=build-linux-i386     # a 32-bit build on a 64-bit PC
```

Another SDL2 can be given with `SDL_CFLAGS` and `SDL_LIBS`.

The Windows program is a cross build from Linux with [llvm-mingw](https://github.com/mstorsjo/llvm-mingw)
and the MinGW development package of SDL2 from [libsdl.org](https://github.com/libsdl-org/SDL/releases):

```
make BUILD=build-windows CROSS_COMPILE=x86_64-w64-mingw32- SDL_DIR=/path/to/SDL2-2.32.8/x86_64-w64-mingw32
```

`build-windows/circuitpython.exe` runs on Windows 10 and 11 with `SDL2.dll` from the same SDL2
package beside it; the C runtime and winpthreads are built in. A crash prints an address that
`x86_64-w64-mingw32-addr2line -f -e build-windows/circuitpython.exe 0x...` resolves (with the
program from the build directory, or a release's `-debug` package: the others are stripped).

On macOS (Apple silicon) the build is native, with Xcode's command line tools and SDL2 from
Homebrew (`brew install sdl2`), or SDL's own `SDL2.framework` from the SDL2 `.dmg` in a directory
given as `SDL_FRAMEWORK_DIR` (what the release package has beside the program):

```
make BUILD=build-macos
make BUILD=build-macos SDL_FRAMEWORK_DIR=/path/to/dir/with/SDL2.framework
```

## Run

```
build-linux/circuitpython [OPTION]...
```

`--help` lists every option. An option's value follows it (`--board ft232h`) or joins it with `=`
(`--board=ft232h`); a size takes `K`, `M` or `G` (`--heap 512K`, `--ram 64M`), and without one is
in the option's unit (`--ram` and `--drive-size` MB, `--heap` KB). A wrong option or value stops
the start with a line that names it, exit status 2.

`--board` is `virtual` (the default: the window, the keyboard and game controllers as buttons),
`ft232h`, `mcp2221`, `mcp2222` or `pico` (real pins through that chip or board on USB; `pico=SERIAL`
picks one of several), or `gpiochip` (this computer's own GPIO, as on a Raspberry Pi); see below.
`--list-boards` lists them and whether each one's adapter is plugged in, and `--list-usb
VID:PID:IF` the serial ports of a USB device's interface with their serial numbers.

The heap may take all of `--ram` (16 MB), far more than a board has. `--profile NAME` lets it grow
only as large as a board's, so a program runs out of memory where it would there: `rp2040`
(a PicoPad), `samd51` (a PyBadge), `esp32s3` (a Feather ESP32-S3 TFT, 2 MB PSRAM) and `rp2350`
(a Fruit Jam, 8 MB PSRAM), each set so that as many 4 KB buffers fit as at the board's REPL.
Pointers are 8 bytes here, so small objects (lists, dicts, instances) take up to twice the room;
the i386 program has the board's object sizes. `--heap SIZE` sets the limit directly.

A profile limits the sockets too: `rp2040`, `esp32s3` and `rp2350` let the program open 8 at
once, as their ports do, and the ninth raises `RuntimeError: Out of sockets`; `--sockets N` sets
the limit directly. Without either the program opens as many as it likes.

CIRCUITPY is a directory, `./CIRCUITPY` by default. A missing directory is created on first start
with what a blank board has: `code.py`, `settings.toml` and `lib/`. Edit the files with any editor
or copy a project in, and `code.py` reloads after each change, as when a computer saves to a
board's drive. Hidden files such as editor swap files and `.git` do not trigger a reload.

Python sees the directory read-only, as on a board whose drive is connected to a computer.
`storage.remount("/", readonly=False)` in `boot.py` gives it to Python instead: Python can write,
and host edits stop reloading `code.py`. Unlike FAT, file names are case-sensitive, and
`storage.erase_filesystem()` leaves the directory as it is. `storage.map_file()` maps a file of
the directory straight into memory.

The directory is the program's whole filesystem, as the drive is a board's: `open("/../x")`,
`../x` from the top and a link that leads out of the directory raise `OSError` (ENOENT), so an
example or a library from the internet cannot read or write your other files.
`lab.screenshot(path)` and `lab.panel("dump NAME PATH")` write a picture (`.png`/`.bmp`, `.ppm`)
in the directory the lab started in, under a relative path without `..`. `--host-files` lifts
all of this, as before 1.0 (a `lib/` that is a link to a folder elsewhere needs it). What you
pass on the command line (`--trace`, `--record`, `--ble-log` ...), a playbook and the control
API are yours and take any path.

On Windows the drive is `.\CIRCUITPY` by default and any path works, `C:\Users\me\game` as well
as a relative one.

`--code FILE` runs a file of the drive in place of `code.py`, `--code games/snake.py`, from its
own directory (its imports and `open()` find what lies beside it), every run of the process: after
a reload, after it ends and after Ctrl-D, as `supervisor.set_next_code_file()` with every sticky
option. A file that is not on the drive stops the start; a program that calls
`supervisor.set_next_code_file()` itself has the last word.

`--drive` can also name a FAT image file. A missing path ending in `.img` becomes a new image of
`--drive-size` MB, formatted like a blank board. The host reads and writes an image with mtools or
a loop mount, but only while CircuitPython is not running:

```
mcopy -i CIRCUITPY.img -o code.py ::code.py
mcopy -i CIRCUITPY.img -s -o mygame/* ::/
```

`microcontroller.nvm` is 4 KB, as on a raspberrypi board, kept in a file beside the drive and not
on it, as a board keeps it in flash outside CIRCUITPY: `CIRCUITPY.nvm` for `CIRCUITPY` (or
`CIRCUITPY.img`), or `--nvm PATH`. A new one reads `0xFF`, as erased flash does; each write is in
the file when it returns, so the next process, a reset or another run of the same drive reads it.

The console works as on a board: Ctrl-C interrupts, Ctrl-D reloads, any key enters the REPL.
Ctrl-\, closing the window or `lab.exit()` (from code or the REPL, with an optional exit
status) ends the program. `microcontroller.reset()` restarts the process, and a
crash restarts it in safe mode with a backtrace on stderr; `addr2line -f -e
build-linux/circuitpython 0x...` turns its `circuitpython(+0x...)` lines into function names. A
second crash right after such a restart ends the program instead. On Windows a reset starts a new
process and the old one waits for it, so after sixteen resets in a row the program ends.

A desktop runs Python a hundred times faster than a microcontroller, and a virtual sensor answers
at once. A program that relies on its board's slowness for its pace runs too fast: a loop without
`time.sleep()` that plots a sensor (the CLUE's sensor plotter) samples every few microseconds and
draws a flat line. Such a program needs the sleep it should have had on the board too.

## Display, buttons and sound

`supervisor.runtime.display` is a `framebufferio.FramebufferDisplay` over an `sdl.Framebuffer`
(`board.DISPLAY` is the same object, for older code), so the console appears on screen and
`displayio`, `terminalio` and `picogame` draw into it. SDL2 picks the window system on a desktop
and KMS/DRM or fbdev on a handheld. `settings.toml` sets it up:

| key | default | meaning |
|---|---|---|
| `CIRCUITPY_DISPLAY_WIDTH`, `CIRCUITPY_DISPLAY_HEIGHT` | 320, 240 | the picture in pixels |
| `CIRCUITPY_DISPLAY_SCALE` | 2 | window size as a multiple of the picture |
| `CIRCUITPY_DISPLAY_FULLSCREEN` | false | fill the screen, whole-pixel scaling |
| `CIRCUITPY_DISPLAY_ROTATION` | 0 | 0, 90, 180 or 270 |

The virtual board is neutral: `board.GPIO0` to `board.GPIO27`, the buses and the display, no
buttons. A board file brings a real board's names and buttons. `--board-file
boards/files/picopad.toml` gives it the PicoPad's, `board.SW_UP` to `board.SW_MENU`, low while
pressed, so `keypad.Keys` and code written for the PicoPad work unchanged. A gamepad's buttons
follow a game controller, which is how SDL reports a handheld's own buttons, or the keyboard:

| button | key | button | key |
|---|---|---|---|
| UP, DOWN, LEFT, RIGHT | arrows | START | Enter |
| A, B | Z, X | SELECT | Backspace |
| X, Y | A, S | L, R | Q, W |
| MENU | Esc | | |

A `[gamepad]` section in a board file (below) puts a button on a pin and shows the gamepad on
the board panel as the PicoPad's face, the D-pad, SELECT and START, Y X over B A, to click, each
with its key. `keys=` gives a button keys of its own, by their SDL names, in place of its
defaults (a key named leaves the button it had). A button the section does not name is not
there:

```
[pins]
SW_A = "GPIO4"
SW_UP = "GPIO0"
[gamepad]
A = "pin=SW_A keys=Space, Z"
UP = "pin=SW_UP"
```

A button without `pin=` is for a `[shiftreg]` to read. A single button that is not a handheld's
takes a key in `[button]`: `BUTTON = "key=Z"`. The keys work in the panel's window as in the
display's. `examples/gamepad` flies a ship with them, and `examples/picogame` the same ship in
`picogame`, with a flame and sparks.

`audioio.AudioOut(board.SPEAKER)` plays through SDL2 audio: samples, `audiomixer` and `synthio`.

F12 or `kill -USR1` saves a screenshot, `screenshot-NNN.bmp` or the file named by
`CIRCUITPY_SCREENSHOT`. The program saves one with `lab.screenshot()`.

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

## Bluetooth LE

`_bleio` is the HCI host stack the AirLift boards use (`devices/ble_hci`), and `_bleio.adapter` is
there when `code.py` starts, as on a CLUE, so `BLERadio()` code runs unchanged; it is enabled on
first use and stays across reloads. Its controller:

| option | `_bleio.adapter` is |
|---|---|
| (none), `--ble on`, `--ble virtual` | the virtual controller inside the lab |
| `--ble PORT` (`COM48`, `/dev/ttyACM0`) | a real controller on that serial port (H4 over USB CDC) |
| `--ble off` | `None`, as on a board without Bluetooth |

A Pico W or Pico 2 W with the Pico bridge (`pico-bridge-picow.uf2`, `pico-bridge-pico2w.uf2`;
with `--board pico` it needs no `--ble`) or an nRF52840 board with Zephyr's `hci_uart` makes a
controller for `--ble PORT`; [tools/hci-bridge](tools/hci-bridge/README.md) also lists
what to try by hand with real phones and browsers. A board file of a board without Bluetooth says
`[board] ble = "off"`; `--ble` wins over it. AirLift code that builds its own
`_bleio.Adapter(uart=...)` over `--uart` runs with `--ble off` (there is one adapter).
`--fast-time` refuses `--ble PORT`: a real controller keeps real time.

What works: the program as a peripheral (advertising, services, notifications) and as a central
(scanning, connecting, the GATT client), pairing and bonds, and the BLE workflow (files and the
REPL over Bluetooth). The ATT MTU is up to 247 (244 bytes a notification or a write); there are no
long writes. Each drive has its own address (02:dc and a hash of its path; `CIRCUITPY_BLE_ADDRESS`
sets it). The trace shows each step (`BLE ADV`, `SCAN`, `REPORT`, `CONNECT`, `ATT`, `PAIR`,
`ENCRYPTED`, `BOND`, `FT`, `DISCONNECT`), never a key; `--ble-log PATH` writes every HCI packet as
btsnoop, which Wireshark opens (keys included, as a real HCI log has them). The board panel has a
BLE row.

### The phone, and the devices around the program

With the virtual controller a test or an agent plays the other side, through the control API
(`/api/ble`, below), `cpapi` or the MCP server. The phone connects to what the program advertises,
as Bluefruit Connect or nRF Connect would:

```python
with cpapi.Board.launch("circuitpython", "CIRCUITPY") as b:
    b.wait("ready")
    print(b.ble.scan())                       # Advertisement(name='CLUE', services=[...])
    p = b.ble.connect()                       # the MTU exchanged
    print(p.services())                       # GAP, GATT and the program's
    p.uart_write(cpapi.bluefruit.color(255, 0, 0))   # a Bluefruit Connect colour packet
    print(p.uart_read(timeout=2))             # what the program wrote to its Nordic UART
    p.write(0x1235, b"on")                    # by UUID; read(), subscribe(), notifications() too
```

For a program that scans and connects, `cpapi.Air` fills the air with devices:
`cpapi.devices` has a heart rate sensor, a Nordic UART device and a beacon, and
`cpapi.Peripheral` makes others (services, characteristics, values, errors). `cpapi.Air(a, b)`
puts two labs on one air, CLUE to CLUE (by hand: `python tools/cpapi.py air 8765 8766` for two
labs started with `--api 8765` and `--api 8766` and the same `CIRCUITPY_API_TOKEN`).

```python
with cpapi.Board.launch("circuitpython", "CIRCUITPY") as b, cpapi.Air(b) as air:
    hrm = air.add(cpapi.devices.heart_rate(bpm=72))   # advertises 0x180D as "HRM"
    b.wait("connected")                       # code.py scans and connects with adafruit_ble
    hrm.beat(80)                              # a measurement the program reads
```

The MCP server has `ble_scan`, `ble_connect`, `ble_services`, `ble_read`, `ble_write`,
`ble_notifications`, `ble_disconnect`, `ble_pair`, `ble_bonds`, `ble_erase_bonds`, and
`ble_device_add`, `ble_device_notify`, `ble_device_written`, `ble_device_remove` for the devices.
`CIRCUITPY_TEST_BLE_FAULT` (test-only, for the lab's own tests, not a stable interface) makes the
virtual controller a different one: `no-public-address`
(as Zephyr's on an nRF), `no-static-address`, `extended` (extended advertising only, as an
nRF52840's) or `small-buffers` (27-byte ACL packets); `no-sc` takes P-256 from the host, which
then pairs as a port without it does: LE Legacy only.

### Pairing and bonds

The program pairs as a CLUE does, "Just Works" (no code to compare or type): with LE Secure
Connections when the phone asks for them (Windows does, and pairs with nothing less), else with
LE Legacy pairing (an iPhone takes either). A characteristic with `Attribute.ENCRYPT_NO_MITM`
needs an encrypted link: a phone is refused (ATT error 0x05) and pairs by itself, so a BLE
keyboard (`adafruit_ble`'s `HIDService`) works. The
program can ask: `connection.pair()` waits until the link is encrypted or raises
`SecurityError`; `pair(bond=False)` keeps nothing; `connection.paired` says whether the link is
encrypted. A bonded phone comes back without pairing again and gets its subscriptions back; if
the program's services changed meanwhile, it is told (Service Changed). As a central the program
does not pair yet: `connection.pair()` raises `NotImplementedError`.

Bonds are kept in `CIRCUITPY.bonds` beside the drive (or `--ble-bonds PATH`), the bytes a board
keeps in flash, for each controller apart; they survive a restart. `_bleio.adapter.erase_bonding()`
forgets them; remove the board on the phone too ("Forget this device"), or its next connection
fails. Not there: numeric comparison and passkeys, so `*_WITH_MITM` attributes stay refused and
`connection.authenticated` is `False`. Secure Connections protect a link from a listener, even
one that heard the pairing; legacy pairing only from a later one. Neither, being Just Works,
protects from a man in the middle.

`cpapi`'s phone pairs as a phone does (`auto_pair=False` shows the bare refusals), with LE Legacy
pairing, or with LE Secure Connections as Windows asks for them (`connect(sc=True)`,
`pair(sc=True)`):

```python
p = b.ble.connect(identity=cpapi.Identity())  # from a resolvable private address of its own
print(p.read(0x2A4B))                         # refused, so it pairs, then reads; or p.pair()
bond = p.bond                                 # the keys and identities exchanged
p.disconnect()
p = b.ble.connect(bond=bond)                  # back from a new address, encrypted at once
print(b.ble.bonds())                          # the program's bond store
```

### The BLE workflow: files and the REPL over Bluetooth

A CLUE without USB lets code.circuitpython.org, Glider or the Adafruit apps edit CIRCUITPY and use
the REPL over Bluetooth. The lab does the same with `--ble-workflow`:

| option | at start |
|---|---|
| `--ble-workflow off` (default) | nothing: the lab behaves as without it, and keeps its bonds |
| `--ble-workflow on` | the workflow's services; no bond: discovery mode (advertised as `CIRCUITPYxxxx` with the 0xFEBB service); bonded: private advertising, from an address only a bonded phone recognises |
| `--ble-workflow discover` | as reset with the boot button held: bonds erased, then discovery mode; once (a later reset boots as `on`) |

The workflow's files and serial service need an encrypted link: a new phone pairs in discovery
mode only; outside it only bonded phones come back (the program's own services pair any phone,
as above). A board file says `[board] ble_workflow = "on"`; the option wins.
`CIRCUITPY_BLE_WORKFLOW = false` in `settings.toml` turns it off as on a board. The panel's BLE row
shows `workflow: discover "CIRCUITPY3a7f"` and has a Discover button; `POST /api/ble/discover` (and
`b.ble.discover()`) does the same: the lab resets into discovery mode. Saving a file from the phone
reloads `code.py` and the phone stays connected, as on a CLUE; a program with services of its own
restarts the stack at its reload, and the phone connects again. The host and the phone can both
edit the drive, with no lock between them: the last one to write wins.

On Windows, pair the board in Settings (Bluetooth > Add device > `CIRC`) before connecting from
code.circuitpython.org in Chrome or Edge: Windows asks the user to confirm a Just Works pairing,
and Web Bluetooth answers no (Pairing Failed 0x0c).

```python
with cpapi.Board.launch("circuitpython", "CIRCUITPY", args=["--ble-workflow", "on"]) as b:
    p = b.ble.connect()                       # pairs at the first refusal
    print(p.files.listdir("/"))               # [FileEntry('code.py', 22), FileEntry('lib/', 0)]
    p.files.write("/code.py", 'print("hi")\n')  # the lab reloads; the phone stays connected
    p.console.write("print(6 * 7)\r")         # the REPL over BLE (Ctrl-C: p.console.interrupt())
    print(p.console.read(timeout=1))
```

`read`, `write`, `delete` (recursive), `mkdir`, `move` and `version` too; a status other than ok
raises `FileTransferError` (`e.status`: `error_no_file`, `error_readonly` ...). The trace shows
each command and answer: `BLE FT <- WRITE /code.py 412 bytes`, `BLE FT -> WRITE_PACING ok 0/412`.
With a real controller and a browser: `--ble COM48 --ble-workflow discover`, then in Chrome at
code.circuitpython.org choose Bluetooth, pick `CIRCUITPYxxxx` and pair when asked.

## The board panel: NeoPixels, buttons, sliders and other boards' pin names

On the virtual board the program's parts appear in a window, "CircuitPython board": NeoPixels
on top, then a row per part with its name, its control and its exact value. A part appears when
the program uses it (and says so on stderr), ahead of the program from a board file, or from
Python with `lab.attach` (see [Plugging parts in from Python](#plugging-parts-in-from-python)).

| part | in the program | on the panel |
|---|---|---|
| NeoPixels | `neopixel_write` (the `neopixel` library) | a row or a matrix, as LEDs look |
| `[button]` | `digitalio` input | pressed while the mouse or its key holds it (`"low"`, the default, or `"high"`: the level it reads while pressed; `key=Z` a key, by its SDL name); `lab.parts.Button(pin, active=, key=)` |
| `[switch]` | `digitalio` input | toggled by a click |
| `[led]` | `digitalio` output | a lamp in a colour (`"red"`, `"#ffa000"` ...) |
| `[analog]` | `analogio.AnalogIn` / `AnalogOut` | a slider (drag; the wheel moves 1/64, Shift+wheel 1 count) / a bar, raw and volts |
| `[pwm]` | `pwmio.PWMOut` | a lamp at the duty cycle, or with `"servo"` the arm's angle (750-2250 us for 0-180 degrees, as `adafruit_motor.servo` drives one); duty, frequency, pulse width |
| `[touch]` | `touchio.TouchIn` | a pad, touched while held |
| `[speaker]` | `audiobusio.I2SOut` | plays through the computer's sound output; a level meter, rate, bits and channels |
| `[mic]` | `audiobusio.PDMIn` | `"tone 440"` (the default) or `"noise"` as loud as a slider, or `"mic"`: the computer's microphone |
| `[encoder]` | `rotaryio.IncrementalEncoder` on its two pins: `ENC_A = "pin_b=ENC_B"` | `-` and `+` turn it a detent, as does the wheel; the detents turned. `rotaryio` with the pins swapped counts the other way, as on a real encoder |
| `[ir]` | `pulseio.PulseIn` | a receiver: `send` hands it a remote's NEC code, the value (four bytes, `"255,2,247,8"` the Adafruit mini remote's 1, which an empty value means); a PulseIn on any virtual pin gets one |
| `[shiftreg]` | `keypad.ShiftRegisterKeys` (on its data pin) | the gamepad's buttons, shifted out in the order `buttons=` gives: `"clock=PIN latch=PIN buttons=B,A,START,SELECT"` |

`audiopwmio.PWMAudioOut` plays through the computer as `I2SOut` does, on the same speaker row.

`--board-file FILE` adds names to the chosen board, lays out NeoPixels and places parts, in TOML
as `settings.toml`:

```
[pins]
NEOPIXEL = "GPIO14"      # a pin number, 0-27
BUTTON = "GPIO4"         # or a name the board has
A0 = "GPIO21"
[neopixel]
NEOPIXEL = "8x8 serpentine"
[button]
BUTTON = "key=Z"         # the Z key presses it, as does the panel
[analog]
A0 = ""
```

`--board-file` may be given more than once. The files are read in order, a later one may use the
names an earlier one gave, and a part a later file places where an earlier one did, or under its
name, replaces it: the first file can be a board, the next what is plugged in today
(`--board-file boards/files/pybadge.toml --board-file today.toml`).

NeoPixel layouts are `"10"` (a row), `"8x8"` (a matrix, filled row by row) or `"16x16
serpentine GRBW"` (every other row reversed, as most matrices are wired, and the byte order of
RGBW pixels; `GRB`, the WS2812's, is the default); `--neopixel NAME=LAYOUT` does the same on the
command line. On the virtual board pin 13 is also the speaker. `boards/files/` has board files for a Feather, a Circuit
Playground, a Trinket or Gemma M0, a Pico (`GP0`-`GP27`, the Pico's own numbers), a MagTag (its buttons the
Z X A S keys), a CLUE (its five sensors on the virtual
I2C bus), a PyBadge and a PyGamer (their buttons the gamepad's, through a shift register), a
MatrixPortal (its HUB75 matrix on the panel), a PicoPad (its gamepad), a Metro, a Metro RP2350
and a Metro M4 AirLift, a MacroPad (its keys, encoder and OLED), a NeoTrellis M4, a FunHouse, a
Feather RP2040 Prop-Maker, a QT Py, a Circuit Playground Bluefruit, a Fruit Jam and a PyPortal
(its touchscreen the main window, below), and an AirLift FeatherWing to add to a Feather's. Most of their `[pins]` come
from the real boards' `pins.c`; where a board has more pins than the virtual board's 28, its file
says which names it leaves out. A board file's `[board]` section names the real board where libraries
ask: `platform = "Atmel SAMD21"` is `sys.platform` (adafruit_circuitplayground picks by it),
`machine = "Adafruit Pybadge with samd51j19"` is `os.uname().machine` (adafruit_pybadger,
the MagTag and PyPortal libraries pick by it), and `display_size = "240x240"` is the size of the
board's display, so `board.DISPLAY` has the CLUE's 240x240, the PyBadge's 160x128 or the
MagTag's 296x128 (`CIRCUITPY_DISPLAY_WIDTH` and `_HEIGHT` in `settings.toml` still win).

Every change goes to the trace (`--trace`), the user's and the program's: `NEOPIXEL NEOPIXEL 3: ff0000
00ff00 0000ff`, `BUTTON D9 pressed`, `GAMEPAD A pressed`, `ANALOG A0 = 40000 (2.014 V)`, `PWM D5 duty 32768 (50.0%)
1000 Hz 500 us`, `TOUCH T1 on`, `LED D13 on`, `I2S I2S_DATA play 22050 Hz 16-bit mono`, `PWMAUDIO SPEAKER play ...`, `ENCODER ENC 3`, `IR IR_RX 255,2,247,8`, `PULSES IR_RX 3`, `COUNT D5 +10`, `PULSEOUT IR_TX 38000 Hz 67: 9000 4500 ...` (a
`pulseio.PulseOut`'s pulses in microseconds; `send()` takes as long as they last). Reads are not traced. [The panel's lines](#the-panels-lines) move it all without a window. `touchio` exists on the virtual board only, `pwmio`, `pulseio` and `countio` there and on a Pico, `audiobusio` on every board (a record of
the generator takes as long as its samples last, as on a board); `analogio`
uses the MCP2221's ADC and DAC on `--board mcp2221`.

`usb_hid` and `usb_midi` are there on every board, with a board's devices and ports, so code
written for `adafruit_hid` and `adafruit_midi` runs; the port is no USB device, so what they send
goes to the trace only, `HID KEYBOARD 02 00 04 00 00 00 00 00`, `MIDI OUT 90 3c 64`. What comes in
on `usb_midi.ports[0]` is what the MIDI keyboard below plays.

### The panel's lines

What a person does on the panel, a program, a test or an agent does with panel lines, one
language in `POST /api/panel`, `cpapi`'s `b.panel()`, MCP's `panel`, the program's `lab.panel()`
and the playbook. Each line is a verb and its target:

| line | does |
|---|---|
| `set NAME N` | a slider (an analog input, a mic's level, a CC) to N |
| `set DEV.CHANNEL VALUE` | a sensor's channel (`set ENV.temperature 24.5`; a DS18B20 by its name) |
| `set SD present 0\|1`, `set EPD busy stuck\|auto` | an SD card pulled out and back; an e-paper's busy line |
| `press NAME`, `release NAME` | a button, switch or touch pad, or a gamepad button (`press START`) |
| `press KEYS NOTE`, `release KEYS NOTE`, `tap KEYS NOTE` | a MIDI keyboard's note (`C4` or `60`); `tap` presses and lets it go |
| `turn NAME DETENTS` | an encoder, negative counter-clockwise |
| `send NAME [CODE]` | an IR receiver: its code, or another (`255,2,127,128`) |
| `pulses PIN US,US,...` | durations in microseconds into the `PulseIn` on that pin, the first away from idle |
| `count PIN N` | N edges for the `countio.Counter` on that pin |
| `down KEY`, `up KEY` | a computer key, by its position on a US keyboard (`down Z`) |
| `touch DISPLAY X Y`, `untouch DISPLAY` | a touchscreen (below): down or moved there, lifted |
| `dump DISPLAY PATH` | what a display shows, as a PPM |
| `close` | the panel window, as its close button does |
| `fault ...` | a fault (see [Faults](#faults)) |

A touch pad (`[touch]`, `lab.parts.Touch`) is a part like a button: `press T1` and `release T1`;
`touch` and `untouch` are for touchscreens. A line that is not one is refused with "not a panel
line". The playbook adds `sleep`, `wait`, `expect` and `expect-not` (see [The playbook](#the-playbook)).

### A MIDI keyboard and CC sliders

A `[midi]` section puts a two-octave keyboard and sliders that send MIDI Control Changes on the
board panel; the program reads them from `usb_midi.ports[0]`, as from a USB MIDI keyboard on a
board, so `adafruit_midi` code (a `synthio` synth, a MIDI controller's code) runs unchanged:

```
[midi]
KEYS = "keyboard"              # from C3; "keyboard C2" from C2; "keyboard channel=2"
CUTOFF = "cc 74"               # CC 74 at 64; "cc 74 100" starts at 100; "cc 1 channel=2"
```

The keys are clicked (the lower on a key, the louder) or played on the computer's keyboard by
position, as trackers lay it out: the lower octave on `Z X C V B N M , . /` (`Y X C ...` on a
QWERTZ keyboard) with its black keys on `S D  G H J  L ;`, the upper on `Q W E R T Y U I O P` with
its black keys on `2 3  5 6 7  9 0`; each key on the panel shows its computer key. Page Up and Page
Down move the keyboard an octave. On a board with a keyboard those keys play notes, so the
gamepad gives up Z, X, A, S, Q and W and keeps its other keys. A slider sends its 0-127 value as
it moves (the wheel 8, Shift+wheel 1), and each slider's value comes first on a run's first read.
Each run starts with nothing queued. Everything that comes in is traced as `MIDI IN 90 3c 64`.

From Python, `lab.attach(lab.parts.Keyboard(low="C2"))` and
`lab.attach(lab.parts.CC(74, name="CUTOFF", value=64))`; a CC slider's `value` moves it, a
keyboard's `held` lists the notes held. Panel lines play them:
`tap KEYS C4`, `press KEYS C4`, `release KEYS 60`, `set CUTOFF 100`; `/api/state` has
`"midi": {"keyboard": "KEYS", "low": "C3", "high": "C5", "channel": 1, "held": [...]}`.
`examples/synth` is a synth with a filter and an echo on three sliders.

### Virtual I2C devices

On the virtual board `busio.I2C` is a virtual bus on any two pins, and `board.SCL`, `board.SDA`,
`board.I2C()` and `board.STEMMA_I2C()` reach it. A board file's `[i2c]` section puts device
models on it, `NAME = "MODEL [ADDRESS]"`; their libraries read them as the real parts, and each
value is a slider on the board panel (`ACCEL.x`, `ENV.temperature` ...), set by a panel line too
(`set ENV.temperature 24.5`) and traced (`PANEL ENV.temperature = 24.50 C`, beside the bus transfers):

| model | default address | values |
|---|---|---|
| `lis3dh` | 0x18 | x, y, z in g (lying still: z = 1) |
| `bme280` | 0x77 | temperature (C), humidity (%), pressure (hPa) |
| `mcp9808` | 0x18 | temperature (C) |
| `ds3231` | 0x68 | the computer's local time; a time set moves it |
| `lc709203f` | 0x0b | percent, voltage |
| `bmp280` | 0x77 | temperature (C), pressure (hPa) |
| `lsm6ds33` | 0x6a | x, y, z in g (the gyro still) |
| `lis3mdl` | 0x1c | x, y, z in microtesla |
| `apds9960` | 0x39 | proximity, red, green, blue (clear their sum; no gestures) |
| `sht31d` | 0x44 | temperature (C), humidity (%) |
| `sht4x` | 0x44 | temperature (C), humidity (%): SHT40, SHT41, SHT45 |
| `scd41`, `scd40` | 0x62 | co2 (ppm), temperature (C), humidity (%); a measurement is ready while the periodic one runs and after a single shot (the SCD41's; the SCD40 refuses it); settings read back |
| `aht20` | 0x38 | temperature (C), humidity (%): AHT10, AHT20 |
| `max17048` | 0x36 | percent, voltage |
| `drv2605` | 0x5a | an effect played goes to the trace (`I2CDEV HAPTIC plays 47`) |
| `pca9685` | 0x40 | its 16 outputs go to the trace as a servo sees them (`I2CDEV PWM 0 307/4096 at 50 Hz: 1.50 ms high`); ServoKit, MotorKit (0x60) |
| `rotary` | 0x36 | position, button (1 pressed): the seesaw rotary encoder (4991), its NeoPixel to the trace; a seesaw library at an address no model has gets one too (the ANO and quad encoders) |
| `soil` | 0x36 | moisture (about 200 dry to 2000 wet), temperature (C): the seesaw soil sensor |
| `ht16k33` | 0x70 | none: the matrix and segment backpacks take what is written (the trace has it) |
| `is31fl3741` | 0x30 | none: the LED Glasses and the 13x9 RGB matrix take what is written, page by page |
| `tsc2007` | 0x48 | x, y (0-4095), pressure (0 untouched, over 100 touched); a touch on its display sets them (below) |
| `ft6206` | 0x38 | x, y (pixels), touched: a FocalTouch capacitive controller (`adafruit_focaltouch`), one point |
| `cst816` | 0x15 | x, y (pixels), touched: a CST816T capacitive controller (`adafruit_cst8xx`), one point |
| `crickit` | 0x49 | touch1-touch4 (raw, 300 untouched); a seesaw with the Crickit's pins: servos, motors and drives (PWM) and its NeoPixels go to the trace (`I2CDEV CRICKIT SERVO1 4915/65535 at 50 Hz: 1.50 ms high`), signals read their pull |

```
[i2c]
ACCEL = "lis3dh 0x19"
ENV = "bme280"
```

`boards/files/feather.toml` has all five, `circuitplayground.toml` the Circuit Playground's
LIS3DH for `adafruit_circuitplayground.express`. With no `[i2c]` the bus is empty, as a board
with nothing on its connector, until a driver looks for a device: an `I2CDevice` at an empty
address gets the model of the chip whose library makes it (`adafruit_mcp9808` an MCP9808 at
0x18, not the LIS3DH there; `adafruit_pca9685` a PCA9685 at MotorKit's 0x60 too), else the first
model above whose own address it is (0x6a an LSM6DS33, named LSM6DS33 on the panel), as if the
breakout were plugged in, and a line on stderr says so: `virtual: MCP9808 attached at I2C 0x18
(automatic, for adafruit_mcp9808; for another chip: [i2c] X = "lis3dh")`. A scan does not add any.

### 1-Wire thermometers

A board file's `[ds18b20]` section puts DS18B20 thermometers on a pin's 1-Wire bus,
`NAME = "PIN"` or `NAME = "PIN CELSIUS"` (22 C unless given); several names on one pin share its
bus. `onewireio`, `adafruit_onewire` and `adafruit_ds18x20` find and read them as real ones: a
search finds each ROM (family 0x28, a serial number from the name, so the same in every run),
the scratchpad holds 85 C until the first conversion, the resolution is 9 to 12 bits, and the ROM
and scratchpad carry their CRCs. Each is a slider on the panel, set by a panel line too
(`set T1 24.5`) and traced (`PANEL T1 = 24.50 C`). A conversion is done at once.

```
[ds18b20]
INSIDE = "D5 21.5"
OUTSIDE = "D5 -3"
```

### Displays on the buses

`fourwire` and `i2cdisplaybus` drive displays as on a board, and on the virtual board they can be
virtual ones the board panel shows, upright as the module would be. A board file's `[spi]`
section puts colour TFTs on the virtual SPI bus (`board.SPI()`, `SCK`, `MOSI`, `MISO`, or any
pins), its `[i2c]` section SSD1306 OLEDs on the I2C one:

```
[spi]
TFT = "st7789 240x240 cs=D10 dc=D9"     # also ili9341, hx8357, gc9a01, st7735
[i2c]
OLED = "ssd1306 128x64"                  # 0x3c, or give the address: "ssd1306 128x32 0x3d"
```

The TFT model takes the display commands every one of these controllers shares (window,
memory write, display on and off) and learns where the module's glass sits in the controller's
memory from the first refresh, so a driver's `rowstart`/`colstart` come out right; the SSD1306
takes horizontal, vertical and page addressing. `adafruit_st7789`, `adafruit_ili9341`,
`adafruit_displayio_ssd1306` and the like run unchanged. The panel line `dump NAME PATH` saves
what a display shows as a PPM. The virtual board keeps its window (`supervisor.runtime.display`) beside them; a program
that calls `displayio.release_displays()` first releases it too, as on a board.
`supervisor.runtime.display.brightness` dims the window.

A display no board file names appears when the program makes it: a `busdisplay.BusDisplay` on a
`fourwire` bus with any cs pin gets a colour TFT (`TFT`, `TFT2`...) as large as the program says,
an `i2cdisplaybus` at any address an SSD1306 (`OLED`...), 128x32 when the driver says so. The
program's `rotation` is turned back, so the panel shows the picture upright, as on the module.

A display the program makes (a display bus and a display, a board file's OLED too) is released
when the run ends, with its pins, as on a board since CircuitPython 11. To keep it after the run,
the program sets `supervisor.runtime.display = display`. The window (`board.DISPLAY`) is kept
either way.

### E-paper

An `epaperdisplay.EPaperDisplay` on a `fourwire` bus of the virtual board gets a panel, `EPD`
(`EPD2` for a second), from what the driver declares: its size, RAM, window and RAM commands,
busy pin and colours. The panel takes the commands as the controller would: the black and the
colour RAM are written through the windows the driver sets (or row after row when it sets
none), and only the refresh command shows them, upright; then the busy pin reads busy for the
refresh time. Monochrome, a highlight colour, four greys, 7-colour ACeP and Spectra 6 show in
their colours. `adafruit_ssd1680`, `adafruit_uc8151d`, `adafruit_spd1656` and the like run
unchanged. The panel decodes the bits with the driver's own inversion flags, so a wrong flag in
a driver does not show; the controller's other settings (data entry direction, LUTs) are not
modelled.

`/api/state` has `epaper`, `busy` and `refreshes` for each such display, and the trace a line
`EPD EPD refresh N` at each refresh (`EPD EPD refresh while busy` when one comes too soon).
A board file's line sets the refresh time (100 ms by default) or keeps the panel busy for ever,
to see what a program does with a panel that never answers:

```
[spi]
EPD = "epaper cs=EPD_CS refresh_ms=1500"    # or: "epaper cs=EPD_CS stuck"
```

`tests/test_epaper.py` checks the pictures of the SSD1680 and SPD1656 drivers' settings, the
busy pin and both options.

### Touchscreens

A click or a drag with the left mouse button on a display, in the main window or on a display
of the panel, is a touch there, read by what the board file binds to that display. The main
window shows the mouse cursor when something reads touches on it.

```
[touchscreen]
TOUCH = "resistive TOUCH_XL TOUCH_XR TOUCH_YD TOUCH_YU calibration=5200,59000,5800,57000"
[i2c]
CTP = "ft6206 display=TFT"               # also cst816, tsc2007
```

A resistive panel sits on four pins, in `adafruit_touchscreen`'s order (X1 X2 Y1 Y2): an
`AnalogIn` on one of them reads the voltage the panel's two plates give for the pins the program
drives, so the library's pressure check and both axes work as on the glass. `calibration=` is
the library's raw minimum and maximum per axis, where the display's edges fall (default
0,65535,0,65535). An I2C controller takes the touch as its channels, so the panel's sliders
follow. `display=NAME` binds either to a display; without it, the board file's first display,
else the main window (`DISPLAY`). A touch reports in the controller's frame, the glass's: a
display the program turns (`rotation=90`) reports as the unturned module does, and the program
turns the point as it would on the module. `swap`, `flip_x` and `flip_y` mount a panel the other
way. `boards/files/pyportal.toml` has the PyPortal's panel.

The panel lines `touch NAME X Y` (down there, or moved there) and `untouch NAME` touch a display
without the mouse, in what it shows; `cpapi.Board.touch(x, y)`, `untouch()` and `touch_tap(x, y)` send
them. The trace has `TOUCHSCREEN DISPLAY 120,45` and `TOUCHSCREEN DISPLAY up`, and the
panel's state each display's `touch`.

`rgbmatrix.RGBMatrix` on any of the virtual board's pins shows on the panel as the display `MATRIX` (HUB75
panels have no controller to model: what the program refreshes is what the panel shows, dark
while `brightness` is 0). `adafruit_matrixportal` builds it as on a MatrixPortal with
`boards/files/matrixportal.toml`. Tiled and serpentine chains show as the program lays them out.

`picodvi.Framebuffer`, an RP2040's or an RP2350's DVI output, shows on the panel as the display
`DVI`, in the colour depth the program asks for (1 and 2 bits grey, 4 bits RGBI, 8 bits RGB332,
16 bits RGB565, 32 bits RGB888). `fruitjam.toml` and `metro_rp2350.toml` have its pins, `CKP` to
`D2N`.

An SD card on the virtual SPI bus answers as a card does in SPI mode, so `sdcardio.SDCard` and
`adafruit_sdcard` read and write it and `storage.VfsFat` mounts it at `/sd`, the folder a new
drive has. `[spi] SD = "sdcard cs=SD_CS"` puts one on a pin (the Metro, Metro RP2350 and Fruit
Jam files have it); a card reset sent on any other single chip select puts one there, said on
stderr. Its blocks are `CIRCUITPY-SD.img` beside the drive, 16 MB, made and formatted at its
first use and kept from one run to the next, as a card is.

### Plugging parts in from Python

On the virtual board parts are plugged in and pulled out from `code.py` or the REPL, as on a
breadboard, with the `lab` module (see [The lab module](#the-lab-module)). `lab.parts` is the catalogue (Tab lists it): `Button`, `Switch`, `LED`,
`Potentiometer`, `Lamp`, `Servo`, `Touch`, `Speaker`, `Mic`, `Encoder`, `IR`, `NeoPixel` and a
kind per I2C sensor model, in capitals (`BME280`, `LIS3DH` ...). Calling a kind describes a part;
`lab.attach(part)` puts it on the board and returns it; `lab.detach(part)` or
`lab.detach("NAME")` takes it off; `lab.attached` is a dict, name to part, of the parts above on
the board, wherever they came from.

Some parts come only from a board file and have no kind in `lab.parts`: the DS18B20 (`[ds18b20]`),
the gamepad and its shift register (`[gamepad]`, `[shiftreg]`), touchscreens (`[touchscreen]`,
and the FT6206 and CST816 of `[i2c]`), displays (the SSD1306 of `[i2c]`, the `[spi]` displays and
e-paper), the SD card and the AirLift. They are not in `lab.attached`; the panel's lines and
`/api/state` reach them.

```python
>>> import board, lab
>>> env = lab.attach(lab.parts.BME280(address=0x76, name="ENV"))
>>> env.temperature = 35            # the panel's slider moves; the library reads 35
>>> led = lab.attach(lab.parts.LED(board.GPIO16, color="green"))
>>> led
<LED LED1 on GPIO16: off>
>>> lab.detach("ENV")        # the library's next read raises, as with the wire pulled
>>> sorted(lab.attached)
['LED1']
```

A kind takes its pin (an encoder its two, `Encoder(pin_a, pin_b)`; a sensor its `address=`, by
default the model's), `name=` (by default its kind numbered,
`LED1`, `LED2` ..., the first free one when it is attached; a sensor the model in capitals, a
NeoPixel strip its pin's name; up to 23 characters, 11 for a sensor) and at
most one option, written as the board file writes it: `Button(pin, active="low")` (`"high"`
for a button that reads high while pressed; `key="Z"` also presses it from that key),
`LED(pin, color="red")`, `Lamp(pin, color="red")`, `Mic(pin, source="tone 440")`,
`IR(pin, code="255,2,247,8")`, `NeoPixel(pin, layout="10")`. A kind's `repr` lists them with the values
its option takes (`LED(pin, *, color="red", name=None)  color: red, green, ...`), and a sensor's
channels with their units; a keyword the kind does not take raises with that line.

An attached part's values are its attributes; setting one is what moving its control on the
panel does:

| part | values |
|---|---|
| `Button`, `Switch`, `Touch` | `pressed`, `on`, `touched` |
| `LED` | `value`: lit (read only) |
| `Potentiometer`, `Mic` | `value`, `level`: 0-65535 (a potentiometer reads what an `AnalogOut` wrote) |
| `Lamp`, `Servo` | `duty` and `frequency`, `angle` (read only) |
| `Encoder` | `position` in detents (read only), `turn(detents)` |
| `IR` | `send(code=None)` |
| `Speaker` | `playing` (read only) |
| `NeoPixel` | `colors`: `(r, g, b)` or `(r, g, b, w)` per pixel (read only) |
| a sensor | each channel by its name (`env.temperature`, `accel.z`), kept within its range as the slider is |

A value of a part that is not on the board raises `RuntimeError`. A part's place is its pin, its
I2C address or its strip's data pin. A part attached where another is, or under another's name,
replaces it, in board files too; the same kind at the same place keeps the live part and its
values, so `code.py` may attach its parts on every run. A part pulled out is gone as on a board:
its I2C address is not acknowledged (the library raises), an LED or a strip shows nothing, a
button's pin reads its pull, an `AnalogIn` reads 0; objects the program holds work again when a
part is attached there again, and the automatic attaching leaves the place empty until then.
What was attached and pulled out stays over a reload; a reset or a new start begins from the
board files again.

Every part the automatic attaching adds says so on stderr, `virtual: BME280 attached at I2C 0x77
(automatic)` or `virtual: Potentiometer A0 attached at A0 (automatic)`, and its `repr` ends in
`(automatic)`: when the guess is wrong (several chips share an address), detach it and attach
what is really there. A closed panel window shows again when a part is added.
`examples/parts` plugs in a button, an LED and a BME280 from its `code.py`.

### Wi-Fi

`wifi.radio` is the computer's network, so code written for a Wi-Fi board runs as it is:
`connect()` succeeds at once (the computer is online already; the network named goes to the
trace, `WIFI connect Home`), and `socketpool.SocketPool(wifi.radio)` opens the computer's
sockets, `adafruit_requests` and `adafruit_connection_manager` included. With
`CIRCUITPY_WIFI_SSID` in `settings.toml` the radio is connected when the program starts, as on
a board. `ipv4_address`, `ipv4_gateway`, `ipv4_subnet`, `ipv4_dns`, `mac_address` and
`hostname` are the computer's, from the interface its default route takes; a server a program
starts on `ipv4_address` is reachable from the computer and the network. When the computer will
not give a TCP server its port (another program has it, or it is below 1024 and the port runs on
Linux without root), the server takes 8080, 8081 ... (the ports after its own when that is 8080
or more) and the console says so: `port 80 is not allowed, using 8080`. UDP keeps its port.

`ap_info` and a scan give the network the computer is on: its Wi-Fi (`nmcli` on Linux, the WLAN
service on Windows) or, on Ethernet, one named as the program asked for. `ping()` is a real
ping. An access point, `wifi.Monitor`, a static address and setting the DNS raise
`NotImplementedError`. The web workflow keeps serving on the computer's network with no
`CIRCUITPY_WIFI_SSID`.

`mdns.Server(wifi.radio)` (or `hostnetwork.HostNetwork()`) answers on the computer's network as a
board's does, for its `hostname` and the services the program advertises: an `adafruit_httpserver`
example is found as `cpy-xxxxxx.local` and `_http._tcp`. It is a small responder of the lab's own
on UDP 5353, shared with the computer's mDNS service (Avahi, Bonjour, Windows'), IPv4 only, and it
says nothing the program did not ask for. The hostname is `cpy-` and the MAC's last three bytes
unless the program set `wifi.radio.hostname` (the computer's own name stays the computer's); the
address is the computer's. TXT records are sent, up to 32, as on a raspberrypi board; 25
services at most. `find()` asks the network and returns what answered, other labs included, not
the program's own services. With the web workflow on, `Server(wifi.radio)` is the workflow's,
which also answers `circuitpython.local` and advertises `_circuitpython._tcp`, as on a board.
On macOS 15 and later the system asks once whether the app that started the program (Terminal,
VS Code) may use the local network; without that, stderr says the computer refused to send.
`--mdns off` (or `[board] mdns = "off"` in a board file) sends no names or services:
`advertise_service()` is accepted and stderr says so once; `find()` still works. The trace has
`MDNS advertise _http._tcp 8080` and `MDNS find _http._tcp: 2`.

### AirLift

A board that goes online through an ESP32 co-processor running nina-fw (PyPortal, MatrixPortal,
Metro M4 AirLift, Fruit Jam, an AirLift FeatherWing or breakout) has one on the virtual SPI bus:
`[spi] ESP = "airlift cs=ESP_CS busy=ESP_BUSY reset=ESP_RESET gpio0=ESP_GPIO0"` (`gpio0=` may be
left out). It answers nina-fw's SPI commands as `adafruit_esp32spi` sends them, so that library,
`adafruit_requests` over it and `adafruit_pyportal`/`adafruit_matrixportal` run unchanged, on the
computer's network as `wifi` is: any network name connects, the address, scan and time are the
computer's. Its ten sockets are TCP and UDP clients, TCP servers (a port the computer will not
give moves to 8080 as `wifi`'s do) and TLS, which the ESP32 does itself: the program names the
host, the lab checks the server against the certificates `ssl` trusts.
`CIRCUITPY_AIRLIFT_CAFILE=ca.pem` trusts that CA instead, for a local test server. A command it
does not know answers nina-fw's error (the library raises `BrokenPipeError`) and is named once on
stderr. The ESP32's own pins (its RGB LED) go to the trace with what it does on the network:

```
AIRLIFT reset
AIRLIFT connect Home
AIRLIFT socket 0 TLS api.github.com:443
AIRLIFT socket 0 closed
AIRLIFT pin 25 pwm 127
```

A reset of the ESP32 (RESET low, as `ESP_SPIcontrol()` does) or of the program closes its sockets.
Bluetooth through the ESP32 and the ESP32 as an access point are not there.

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

## Network

The host's network is a network interface like `wifi.radio`:

```
import hostnetwork, socketpool, ssl
pool = socketpool.SocketPool(hostnetwork.HostNetwork())
context = ssl.create_default_context()     # for adafruit_requests and other TLS code
```

TCP, UDP, DNS and TLS with the usual root certificates work. An accepted socket starts
non-blocking, as on the ESP32 port.

With `CIRCUITPY_WEB_API_PASSWORD` in `settings.toml` the web workflow serves the drive, the
serial console and the file editor at `http://127.0.0.1:8080` when
`CIRCUITPY_WEB_API_PORT = 8080` is set too (port 80 needs root). It listens on 127.0.0.1 only,
so a browser on this computer reaches it and nothing else does. `--web-host 0.0.0.0` (or one
address of the computer) puts it on the network, as a board on Wi-Fi is. Then the password gives
whatever `code.py` can do: anyone who has it saves a `code.py` that runs at once, with the drive's
files and the network as this computer, and with `--host-files` with all your files. The password
crosses the network in clear text (HTTP Basic), so use this only on a network you trust.

## Debugging

`--debug [PORT]` loads the debug adapter (`debugadapter.py` beside the program) into the VM
before `code.py` and waits for an editor speaking the Debug Adapter Protocol on
`127.0.0.1:PORT` (default 5678). Then `code.py` runs under `sys.settrace`: breakpoints in
`code.py` and in `lib/*.py`, step into, over and out, the call stack, the local and global
variables of each frame, and expressions evaluated in a frame. The display keeps running in its
window while the program is stopped. `vscode/` is the VS Code extension: it starts the program
in a terminal and connects the editor (see `vscode/README.md`; the packaged `.vsix` is on the
Releases page). Any other DAP client attaches the same way.

The debug port runs any code an editor sends it (a breakpoint condition is Python), so it takes
requests only from an editor that knows the program's token. Start the program with
`CIRCUITPY_DEBUG_TOKEN` in its environment (the VS Code extension does this for its launches),
or let it make one: it prints `circuitpython: debug port 5678 token 3f9a...` on stderr. The
editor's `launch` or `attach` request carries the token in its arguments as `"token"`, or
better as `"tokenProof"`: the hex SHA-256 of the `circuitpythonNonce` in the `initialize`
response followed by the token, which tells a program listening on the port in its place
nothing (the extension sends only this). A
connection must start with `initialize`, then `launch` or `attach`; anything else, a wrong token,
and anything but DAP's `Content-Length` framing (an HTTP request from a web page) close the
connection, and the program keeps waiting for the editor.

Breakpoints take a condition (`count > 3`), a hit count (`5` stops at the fifth hit, also
`>= 5` and `% 5`; counted only when the condition holds) and a log message (`count is
{count}`, written to the Debug Console instead of stopping). A condition that raises stops there
and says why once, as debugpy does. A breakpoint on a blank or comment line moves to the next line
with code; one after the last line is unverified. Lines are checked by compiling the file in the
program; a `.mpy` or a file that does not compile keeps its breakpoints where they were set.

Exception breakpoints:
- **Uncaught Exceptions** (on by default) stops where an exception is raised that no `except`
  clause of that frame or its callers covers, with its frames and variables, before `code.py`
  ends; after Continue it also goes to the Problems panel. A `with` or `finally` block does not
  count as catching. An `except` clause for another type does: the stop then comes where the
  exception leaves that clause, in that frame. An exception that C code catches (`hasattr()` on a
  property that raises, `getattr(x, name, default)`) stops although nothing in Python catches
  it; `StopIteration` never stops.
- **Raised Exceptions** (off by default) stops where any exception is raised, caught or not.

Either stops once per exception, not again in each frame it leaves, and shows its type and
message. MicroPython traces only `Exception` subclasses, so `KeyboardInterrupt`, `SystemExit`
and a reload never stop.

Pause stops at the next line Python runs: in `time.sleep(5)` that is when the sleep ends, as it
is in C code that does not return. Requests while the program runs (pause, new breakpoints) are
read every 50 ms of running Python. Disconnect lets the program run on without the debugger;
Stop reloads it, and it waits for the editor again.

A program under the debugger runs about three times slower. Python files compiled from source
show their locals; a `.mpy` keeps no variable names. After a reload (a file saved on the drive)
the program waits for the editor again.

## Bugs in the core: the debug and 32-bit packages

Besides the usual packages, stripped, a release has:

| package | what it is for |
|---|---|
| `circuitpython-linux-x86_64-debug`, `-aarch64-debug`, `-i386-debug`, `-macos-arm64-debug`, `-windows-x64-debug` | the same programs with their symbols |
| `circuitpython-linux-i386` | 32-bit, as the MCUs are: `size_t`, pointers and `mp_int_t` the width the shared code was written for |

A crash in the core prints `hard fault`, the command that reads its backtrace and the program's
addresses (others, in libc or a DLL, marked `outside the program`), then the program goes on in
safe mode, as a board does:

```
circuitpython: hard fault, signal 11; backtrace for addr2line -f -e circuitpython:
  0x7f3c1a242520 (outside the program)
  0x1129e5
  0x12ef7e
  addr2line -f -e /home/me/circuitpython 0x1129e5 0x12ef7e
```

On Linux the last line is that command for this program, to paste. The debug package's program
turns the addresses into functions, files and lines, also those a stripped program of the same
release printed, since the code is the same: `addr2line -f -e circuitpython 0x1129e5 0x12ef7e`
on Linux (with the debug program's path), `llvm-addr2line` (or
`x86_64-w64-mingw32-addr2line`) on Windows, `atos -o circuitpython` on macOS, where the lines are
in `circuitpython.dSYM` beside it.

## Controlling the program: --api

`--api [PORT]` opens a local HTTP interface for other programs (an editor, tests, an AI agent's
tools): the console as a stream and as input, code run in the REPL, the board panel's parts, the
displays as PNG and the trace. The default port is 8765; `--api 0` takes a free one. The
program says where on stderr:

```
circuitpython: api http://127.0.0.1:54321/ token 3f9c...
```

Every request carries `Authorization: Bearer TOKEN`. The token is `CIRCUITPY_API_TOKEN` when set
(a program that starts this one chooses it), else a random one. The interface listens on
127.0.0.1 only; `--api-host ADDR` listens elsewhere and needs `CIRCUITPY_API_TOKEN`. A request
naming another `Host`, or a browser's preflight, is refused, so a web page cannot reach it.
`exec` runs any code with the computer's files and network: the token is the key to that.

| endpoint | does |
|---|---|
| `GET /api/info` | `api_version` (this table's version, 1), `version` (CircuitPython's), `machine`, board, `board_files` (a list, in order), `profile`, `heap_limit`, `sockets`, drive, process id, `boot` (new after a reset), `status`: `code.py`, `REPL`, `Done` ...; `fast_time`, `skipped_ms` |
| `GET /api/console?since=N&wait=TEXT&timeout_ms=MS&max=BYTES` | the console's output from offset N; with `wait`, when TEXT has come (`matched`), waiting up to `timeout_ms`; `next` is where to read on; `max` caps the bytes returned (default 64 KB) |
| `POST /api/console` | the body, as typed (Ctrl-C included) |
| `POST /api/interrupt`, `POST /api/reload`, `POST /api/quit` | Ctrl-C; Ctrl-D (stopping code.py first); end the program |
| `POST /api/exec` | `{"code": ..., "timeout_ms": 10000, "interrupt": false}` → `{ok, output, value, error}`; `value` is the repr of an expression, or of the code's last line when that is one |
| `GET /api/state` | the panel's parts, NeoPixels, displays and gamepad buttons, as JSON; a part's fields have the names `lab.parts` gives them (`pressed`, `touched`, `on`, `value`, `color`, `level`, `rate`, `number`), and a part on a pin has `pin` (`GPIOn`) and `pin_name` (the board's name) |
| `POST /api/panel` | panel lines, one a line (`set ENV.temperature 24.5`, `press A`, `turn ENC 2`, `send IR_RX`, `down Z`; [the verbs](#the-panels-lines)), applied before the answer |
| `GET /api/display?name=NAME` | the window (`DISPLAY`), or a board file's display, as PNG |
| `GET /api/trace?since=N&wait=TEXT&timeout_ms=MS&max=BYTES` | the trace, as the console; with or without `--trace` |
| `GET /api/faults` | the fault rules (`rule`, `inside`: set by the run, `hits`, `fired`) and the faults fired in this run |
| `GET /api/claimed` | the pins claimed now, by the board's names |
| `GET /api/heap` | the VM's heap by type: `total`, `used`, `free`, `largest_free`, `types` (`{name: [count, bytes]}`, the largest first; `bytes` for blocks that are no object); `{}` between runs |
| `GET /api/after-run` | what the last run left behind once its VM ended: `result` (what it reported with `lab.result`, or null), `faults_fired`, `leaked_pins`, `outside_heap` and `outside_heap_change` (bytes), `runs` (VMs seen ending), `vm_running` |
| `GET /api/audio`, `POST /api/audio/start`, `/stop` | the recordings of the audio outputs (`pin`, `rate`, `channels`, `frames`, `underruns`, `dropped`, and the first channel's `peak`, `rms`, `frequency`, `silences`); start clears them and records from then on |
| `GET /api/audio/wav?index=N` | a recording as a WAV file |
| `GET /api/ble` | the Bluetooth controller (`virtual`, `serial`, `off`), what is advertised (`data`, `scan_response` in hex, `name`, `connectable`), the address, the connection, whether it is `scanning`; `links`: each connection's `handle`, `peer`, the program's `role` and whether it is `encrypted`; `encrypted` and `key_size` of the first encrypted one; `bonds`, their number for this controller; the BLE workflow's state (`workflow`: `off`, `discover`, `reconnecting`, `connected`, `on`) and `bonded` |
| `POST /api/ble/discover` | the BLE workflow's discovery mode: the lab resets, bonds erased, advertised as `CIRCUITPYxxxx` (409 when the workflow is off) |
| `POST /api/ble/connect`, `/disconnect` | the phone joins what the program advertises, or leaves (409 with a real controller); `{"address": "4a:...", "type": "random"}`: the phone connects from that address; with `{"address": ...}` alone (and `"random"`) a peer of that address does, as a central, or that peer's link ends |
| `POST /api/ble/peer` | a peer in the air: `{"address", "random", "data", "scan_response", "connectable", "rssi"}` (hex data) advertises; `{"address", "advertising": false}` is silent, its link kept; `{"address", "gone": true}` leaves, its link ended |
| `POST /api/ble/l2cap` | an L2CAP frame to the program on any channel: `{"address", "cid", "data"}` (hex) from that peer, from the phone without `"address"` |
| `GET /api/ble/events?since=N&timeout_ms=MS` | what happens in the air, in one order (`next`, `lost`, `events`): `adv` (the program's advertising, on or off), `scan`, `connected` and `disconnected` (`peer`, the program's `role`, `handle`, `reason`), every `l2cap` frame the program sends on any link and channel, the phone's too (`peer`, `cid`, `data`) |
| `POST /api/ble/att` | an ATT PDU from the phone to the program, as hex |
| `GET /api/ble/att?timeout_ms=MS` | the ATT PDUs the program sent the phone since the last call (`pdus`, hex), waiting for the first |
| `POST /api/ble/smp`, `GET /api/ble/smp?timeout_ms=MS` | the same for SMP (pairing, channel 6) |
| `POST /api/ble/encrypt` | `{"ltk": hex, "ediv": N, "rand": hex}`: the phone encrypts its link (with `"address"`, that peer its own); `{"status": 0}`, or 6 (the program has no such key), or 0x3d (another key: the link ends) |
| `GET /api/ble/bonds?keys=1`, `POST /api/ble/bonds/erase` | the bond store (`bonds`: our identity, `role`, the `peer`'s identity; the keys with `keys=1`), and `erase_bonding()`; with a real controller too |
| `GET /api/ble/test-crypto` | test-only, not part of the stable API: the host's `c1`, `s1` and `ah` on the Bluetooth Core's sample data, a self-check for the lab's own tests |

`wait` is always a text to wait for; a time to wait is always `timeout_ms`, in milliseconds, in the
query and in `exec`'s body. The Python client (`cpapi`) and the MCP server take seconds
(`timeout=`). `api_version` goes up when an endpoint, a parameter or a field changes or goes;
`cpapi.API_VERSION` is the version a `cpapi` speaks and the MCP server's `serverInfo.version`.

`exec` types the code into the REPL as one line, so it runs as a person typing would: after
`code.py` has ended, in the REPL's variables, which last from one `exec` to the next. While
`code.py` runs it answers 409 unless `interrupt` is true. `value` is what the REPL would print
for an expression. A running program is the debugger's (`--debug`); a program that wants to be
watched prints, and the console stream has it. `state`, `panel` and `display` exist on the
virtual board. After `microcontroller.reset()` the program listens on the same port with the
same token; a console or trace read that gives the `boot` its offset came from (`&boot=ID`), or an
offset past the end, reads the new run from its start.

`tools/cpapi.py` is a client with no dependencies beyond Python's own library:

```python
from cpapi import Board
with Board.launch("./circuitpython", "CIRCUITPY", board_file="feather.toml") as b:
    b.wait("ready")                     # the console, no sleeping
    b.press("BUTTON_A")
    b.wait("pressed")
    assert b.part("LED")["value"]
    b.set("ENV.temperature", 29.5)
    print(b.eval("6 * 7", interrupt=True))   # '42'
    open("screen.png", "wb").write(b.display())
    p = b.pixels()                      # the same picture as pixels
    print(p.width, p.height, hex(p[10, 20]))     # 320 240 0xff0000
    print(p.count_colors())             # {0xff0000: 76700, 0xffffff: 100}
    print(p.diff(lambda x, y: 0xFF0000 if y < 10 else None))  # [(x, y, here, expected), ...]
```

`pixels(name)` is a `Picture`: `width`, `height`, `rgb` (three bytes a pixel, rows from the
top) and `p[x, y]` as `0xRRGGBB`. `count_colors()` counts the pixels of each colour; `diff()`
lists the pixels that differ from another `Picture` of the same size, or from a function of
`(x, y)` that gives the colour expected there, or `None` where any colour will do.
`Picture.from_png()` reads a saved `display()`.

`python3 tools/cpapi.py run PROGRAM CODE` runs a script once from the command line, with no
Python of one's own: CODE (a `.py` file as `code.py`, or a directory as the drive) headless until
`code.py` ends or `--wait TEXT` comes, its console printed without the terminal's escapes.
`--colors` adds the display's pixels per colour, `--png PATH` saves it, `--runs N` runs `code.py`
N times in one process (Ctrl-D between), `--code FILE` runs a file of a drive directory in
place of `code.py`, `--record FILE` makes a video of the run (Recording a video, below), and `--board-file`, `--board`, `--display`, `--fast-time` and `--timeout` are
as above. The exit status is 0; 1 when it did not end in time
or the program ended; 2 after a hard fault, whose backtrace comes last; 3 when `code.py` ended in
an exception; 4 when it reported a fail with `lab.result`; 64 for wrong arguments.

`python3 tools/cpapi.py ab PROGRAM_A PROGRAM_B CODE` runs CODE `--runs` times (5) on each of two
programs and prints a Markdown table for an issue or a PR: how many runs ended well, in an
exception (the most common one), a hard fault or not in time, the pins left claimed, each run's
outcome and the last line printed. A run that ended well and reported a result with
`lab.result` counts as `passed`, `failed` or `skipped`, with the detail it gave. `--names main,fix` names the columns; `--board-file`,
`--board`, `--wait`, `--timeout`, `--fast-time` and `--code` are as for `run`.
`tools/build-variant.sh NAME CHANGE...` builds the second program: a temporary worktree of
HEAD with the submodules of this checkout linked in, each CHANGE (a commit, a range `A..B`, or
a `.patch`/`.diff` file) applied, the program left in `build-variants/NAME/`. A fix on a branch
of adafruit/circuitpython applies as its commits or `gh pr diff N > fix.diff`:

```
gh pr diff 11808 -R adafruit/circuitpython > fix.diff
ports/desktop/tools/build-variant.sh fix ../../fix.diff
python3 ports/desktop/tools/cpapi.py ab ports/desktop/build-linux/circuitpython \
    ports/desktop/build-variants/fix/circuitpython repro.py --names main,fix
```

`--wav FILE` records the audio outputs, prints a line per recording and saves the first. After
each run it prints the pins its objects left claimed and, from the second run on, a change of
the memory outside the heap (see "What a run leaves behind" below).

`tests/test_api.py` and the button and encoder cases of `tests/test_panel.py` use it.

### For AI agents: an MCP server

`tools/cp_mcp.py` (standard library only) serves the API to an agent over MCP's stdio transport.
Its tools launch the program on a drive (or attach to one already running), run code in the REPL,
read and wait for the console, type into it, interrupt and reload, read the state, move the panel,
return a display as an image and list, read and write the drive's files (a write reloads
`code.py`, as on a board). `trace` reads the trace, `audio` what the audio outputs played,
`heap` and `claimed` the heap by type and the pins in use, `after_run` the run's result, faults
fired and leaked pins, `faults` the fault rules and their hits; `launch` takes a board's
memory limits (`profile`, `heap_kb`, `sockets`). The `ble_` tools are the phone of a BLE
program, the `ble_device_` tools the devices around a central. For Claude Code, in the
project's `.mcp.json`:

```json
{"mcpServers": {"cp-desktop-lab": {"command": "python3",
  "args": ["ports/desktop/tools/cp_mcp.py", "--program", "ports/desktop/build-linux/circuitpython"]}}}
```

On Windows `python` and `build-windows/circuitpython.exe`. Without `--program` it takes
`CIRCUITPY_PROGRAM`, then the build next to `tools/`, then `circuitpython` in the PATH's
directories (never the working directory). One board at a time; it runs headless unless `launch`
asks for the window. `stop`, or the server's end, quits a board it launched; one it attached to
keeps running. Console text comes without escape sequences, at most its last 20000 characters,
and a call waits at most 60 s. `tests/test_mcp.py` drives it as a host would.

What the agent can reach is set by whoever starts the server, not by the agent, because text the
program prints, a file it reads or a BLE device's name can carry instructions to the agent:

- The program is the server's (`--program`); `launch` takes none.
- Every path a tool takes (`drive`, `board_file`, `playbook`, `record`, `audio`'s `save`, a
  panel line `dump NAME PATH`, the paths in `args`) must resolve, links and `..` followed, inside
  the root: `--root DIR`, default the server's working directory (Claude Code starts it in the
  project). A relative path is taken from the root; the drive is a folder in it, not the root
  itself. A root that is a whole disk or the home folder is refused: start the server with
  `--root` and a project folder (Claude Desktop starts servers in `/`). `code_file` and `--code`
  must be on the drive. After `attach`, the file tools work only when the program's drive is
  inside the root.
- `launch`'s `args` takes only: `--board`, `--neopixel`, `--ble` (`on`, `off`, `virtual` or a
  serial port), `--uart` (a serial port: `COM5`, `/dev/tty...`, `/dev/cu....`,
  `/dev/serial/by-id/...`), `--gpiochip /dev/gpiochipN`, `--spidev /dev/spidevN.M`,
  `--i2c-bus`, `--ble-workflow`, `--mdns`, `--drive-size`, `--ram`, `--heap`, `--profile`,
  `--sockets`, `--fast-time`, `--audio-capture`, `--record-display`, `--record-fps`,
  `--record-scale`; and with a path inside the root `--trace` (or `-`), `--record`,
  `--playbook`, `--board-file` (or a bundled one by name), `--ble-log`, `--ble-bonds`, `--nvm`.
  Refused, with a message that lists these: `--ffmpeg` (it runs a program; ffmpeg comes from
  `CIRCUITPY_FFMPEG` or the PATH of the server), `--api`, `--api-host` and `--debug` (listeners),
  `--drive` (`launch`'s `drive`), `--list-boards`, `--list-usb`, anything unknown.
- `attach` takes only `http://127.0.0.1:PORT/` or `http://localhost:PORT/`, so the token goes
  nowhere else.
- The tools carry MCP annotations (protocol 2025-03-26 on): the ones that only look are
  `readOnlyHint`; `launch`, `exec`, `write`, `write_file`, `panel`, `audio` and
  `ble_erase_bonds` are `destructiveHint`. Leave those to ask before they run.
- What a tool returns from the program (console, `exec`, files, BLE names and values) is
  untrusted data, and its description says so; it is not filtered.

The program itself is not confined: code in the VM (`exec`, `code.py`, a playbook's `dump` line,
`lab.screenshot()`, `lab.panel('dump ...')`) writes where the program's own path checks let it.

The three ways to start the program name its options as follows:

| command line | `cpapi` `Board.launch` | MCP `launch` |
|---|---|---|
| `--drive DIR` | `drive` | `drive` |
| `--board-file FILE` (several) | `board_file` (a name or a list) | `board_file` (a path or a list) |
| `--board NAME` | `board` | `board` |
| the window (shown by default) | `headless=True` (default) | `window=False` (default) |
| `--code FILE` | `code_file` | `code_file` |
| `--fast-time`, `--audio-capture` | `fast_time`, `audio_capture` | `fast_time`, `audio_capture` |
| `--playbook`, `--record`, `--record-display` | `playbook`, `record`, `record_display` | the same |
| `--profile`, `--heap KB`, `--sockets N` | `profile`, `heap_kb`, `sockets` | `profile`, `heap_kb`, `sockets` |
| anything else | `args=[...]` | `args` (the options listed above only) |

Ending it: `lab.exit()` from the program, `POST /api/quit`, `cpapi`'s `quit()` (or `close()`, which
also waits for a video), MCP `stop`.

### The lab module

`import lab` is the program's own view of the lab; on a board there is no `lab`, so code for
both imports it in a `try`. `board` has what a board has (pins, buses, `DISPLAY`), and the
lab's own things are here:

- `lab.parts`, `lab.attach`, `lab.detach`, `lab.attached`: parts on the virtual board (see
  [Plugging parts in from Python](#plugging-parts-in-from-python)).
- `lab.panel(*lines)`: panel lines, as `POST /api/panel` and `b.panel()` take them
  (`press A`, `set ENV.temperature 30`, `fault sd.write error once`); a line that is not one raises
  `ValueError`. `lab.fired()`: the faults fired in this run, `(point, action, times)`.
- `lab.result(status, detail="")`: the run's result, `"pass"`, `"fail"` or `"skip"`; a
  later call replaces it. The after-run report has it (`b.result()` in `cpapi`), `cpapi.py run`
  exits 4 on a fail and `ab` counts it. A run that ends in an exception has failed whatever it
  reported.
- `lab.trace(since=0)`: the trace from an offset, and the offset to read on from:
  `(text, next)`. The lines are kept from the first call (from the start with `--api`), so a
  program takes an offset first: `mark = lab.trace()[1]`, then `lab.trace(mark)`.
- `lab.claimed()`, `lab.heap()`, `lab.audio()`, `lab.info()`: the pins claimed now, the heap by
  type (`gc.collect()` first: `lab.heap()["types"]["Point"]` is `[count, bytes]`), the audio
  recordings with their peak, rms, frequency and silences (`--audio-capture`), and the lab
  (board, profile, limits, fast time). Each is the control API's answer (`/api/claimed`,
  `/api/heap`, `/api/audio`, `/api/info`) read as JSON, so the program and `cpapi`
  (`b.claimed()`, `b.heap()`, `b.audio()`, `b.info()`) see the same.
- `lab.screenshot(path=None, display="DISPLAY")`: saves what a display shows now and returns
  the file's path. A path ending in `.png` is a PNG, `.bmp` a BMP; without a path it is
  `screenshot-NNN.bmp`, as F12 names it. The path is relative to the directory the lab started
  in and stays in it: an absolute path, `..` or another ending raises `ValueError`
  (`--host-files` takes any path).
  `display` names a board file's display. With `auto_refresh` off, call `refresh()` first.
- `lab.exit(status=0)`: ends the process.

```python
try:
    import lab
except ImportError:
    lab = None
...
if lab:
    lab.result("pass" if ok else "fail", detail)
```

### Faults

A fault is a panel line: at a named point a call fails, on a count, never at random, so a run
repeats exactly and `ab` compares two programs on the same failure.

```
fault POINT ACTION [ARG] [FILTER=VALUE] [after=N] [count=N|once]
fault clear [POINT]
```

| point | actions | filters | what the program sees |
|---|---|---|---|
| `sd.read` | `error`, `timeout` | `block=` | the card's error token, or no data token: sdcardio's `OSError` |
| `sd.write` | `error`, `timeout` | `block=` | the write refused, or the card busy for good (until a new `SDCard` resets it) |
| `i2c` | `nack`, `hold` | `address=` | the address not acknowledged (`ENODEV`), or SDA held low (`ETIMEDOUT`) |
| `wifi.connect` | `fail`, `auth`, `noap` | `ssid=` | `ConnectionError`: `Unknown failure 205` (as a Pico W says it), `Authentication failure`, `No network with that ssid` |
| `wifi.link` | `drop` | | the link gone at the next network call: `wifi.radio.connected` false, open connections reset, lookups fail, until `wifi.radio.connect()` |
| `net.dns` | `fail` | `host=` | `gaierror`, `Name or service not known` |
| `net.socket` | `full` | | `RuntimeError: Out of sockets` |
| `net.connect` | `refuse`, `timeout` | `host=`, `port=` | `OSError` `ECONNREFUSED`; `ETIMEDOUT` after the socket's timeout (10 s without one) |
| `net.send` | `error`, `cut N` | `host=`, `port=` | `OSError` `EIO`; the peer gets N more bytes and then the end, the program `ECONNRESET` |
| `net.recv` | `reset`, `cut N`, `stall` | `host=`, `port=` | `OSError` `ECONNRESET`; N more bytes, then the end (`0`); nothing comes, as from a silent peer, until the socket's timeout |

`after=N` lets the first N matching calls through, `count=N` fires N times (`once`: one),
without either every time; a filter narrows a rule to a block, an address, a network, a host or
a port (the host as the program named it). Rules are checked in the order given, and the first
that fires decides. `net.recv` counts the receives that bring data, `wifi.link` each network
call and each wait inside a receive, the other points their calls. The waits run on the program's clock, so `--fast-time` takes no real time for them.

The network's points act on both of the lab's networks: `wifi` and `socketpool` on the
computer's, and an AirLift's, where nina-fw's answers (a status, a failed start, no socket)
reach the program as `adafruit_esp32spi` raises them. Only the program's TCP sockets meet
`net.send` and `net.recv`; UDP and the web workflow's sockets do not. Rules from the program
(`lab.panel`) end with its run and its `fault clear` clears only those; rules from the API or
the test key script stay, counting on across reloads, until a `fault clear` from outside. Each
firing is in the trace (`FAULT i2c 0x18: nack`), `lab.fired()` and `b.fired()` list this
run's, the after-run report has the last run's (`faults_fired`), `cpapi.py run` prints them and
`ab` adds a row.

Some states are not calls but a part's: `set SD present 0` pulls the board file's SD card out
(it answers nothing) and `set SD present 1` pushes it in again, as a new card; `set EPD busy
stuck` holds an e-paper panel's BUSY from now, `set EPD busy auto` lets it follow the refresh
again.

```python
import lab
lab.panel("fault sd.write error after=3 once")
...                          # the fourth block written fails
print(lab.fired())           # [('sd.write', 'error', 1)]
```

### The playbook

`--playbook FILE` (`playbook=` in `cpapi`'s `launch` and the MCP `launch`, `--playbook` for
`cpapi.py run` and `ab`) drives a run from outside without a line of Python: panel lines,
faults among them, and four lines of its own.

```
# a comment
sleep MS            the program's time
wait "TEXT" [MS]    until the program prints TEXT (10 s of program time when no MS)
expect "TEXT"       TEXT came since the last wait's match, else the playbook fails here
expect-not "TEXT"   it did not
```

```
wait "connected"
fault i2c nack address=0x44 once
wait "Traceback" 5000
expect "OSError"
```

It plays on the VM thread, on the program's clock: a line after a `wait` applies before the
program's next statement, and `sleep` and `wait` mean the same with `--fast-time`, whose jumps
stop at the playbook's times. It starts from its top at each `code.py` run, `ab`'s and
`--runs`' reloads included, and its faults end with the run. Its outcome joins the run's
result: `pass` when it reached its end, else `fail` with the line and why (`playbook line 4:
"OSError" was not printed`; also when the run ended while it waited). Its fail outranks a pass
the program reported with `lab.result`; its pass is the result when the program reported
none. A program that hangs without sleeping never moves the program's clock, and its run ends
as it does without a playbook: not in time.

### What a run leaves behind

The objects free their pins themselves when a run ends (their finalizers), as on the boards'
ports, which no longer reset every pin. A pin that no object
released stays claimed into the next run, which gets `ValueError: GPIO5 in use` as a board would,
and the program says so on stderr: `still claimed after the run: GPIO5`. `GET /api/after-run`
(`after_run()` in `cpapi`, `after_run` in MCP) has it after each VM: the pins (a display kept
for the terminal keeps its own, which is no leak), the bytes allocated outside the VM's heap and
their change since the VM before. A change that repeats from run to run is memory a board loses
on every reload. `tests/test_after_run.py` makes every kind of object without `deinit()` and
makes them again.

The board's buses, `board.I2C()`, `board.SPI()`, `board.UART()` and `board.STEMMA_I2C()`, stay up
from one run to the next, as on a board since CircuitPython 11: the next run's `board.I2C()`
gets the same bus, ready to use. A later run's `busio.I2C(board.SCL, board.SDA)` finds the pins
taken and gets `ValueError: SCL in use` until a reset (`microcontroller.reset()`) or a new start.
Use `board.I2C()` in every run, or `busio` in every run. The lab says which bus holds the pin,
just before the error:

```
board.I2C() from an earlier run holds SCL: use board.I2C() again, or reset
```

### Recording the sound

`--audio-capture` (`audio_capture=True` in `cpapi`'s `launch`, in the MCP `launch` too) keeps
what `AudioOut`, `I2SOut` and `PWMAudioOut` play, as 16-bit samples, one recording per output
pin; `POST /api/audio/start` clears them and records from then on. `audio()` in `cpapi` gives a
`Recording` per output: `samples`, `rate`, `channels`, `seconds`, `peak()` and `rms()` (0 to 1),
`frequency()` of a tone, `silences(min_ms, level)` (gaps and drop-outs), `underruns` (the output
ran dry with more to play, in real time) and `save(path)` as WAV; each takes a `start` and an
`end` in seconds. With `--fast-time` the recording is what the program's clock played, made
as fast as the computer allows: a looped sample is kept whole, not skipped as when silent.
`audiocore.get_buffer()` and `reset_buffer()` are there too, as in the unix coverage build.
`tests/test_audio_capture.py` checks a tone's frequency, length and level and a gap.

### Recording a video

`--record FILE` makes a video of what the display shows, with the sound of the audio outputs:
`.mp4` (and `.mkv`, `.mov`: H.264 and AAC), `.webm` (VP9 and Opus) or `.gif` (no sound). It is
`record=` in `cpapi`'s `launch` and in the MCP `launch`, and `--record` for `cpapi.py run`, whose
`--display` is then the display recorded. ffmpeg encodes it and is needed: the program looks for
it at the start (`--ffmpeg PATH`, else `CIRCUITPY_FFMPEG`, else `ffmpeg` in `PATH`) and ends
with status 2 when there is none.

The video runs on the program's clock, from the program's start to its end, 30 frames a second
(`--record-fps N`): each frame is the display as it was at its time, and the sound is put at the
time it plays. With `--fast-time` a ten-minute wait is ten minutes of video, made in seconds,
and the program's clock is not slowed by the encoding. `--record-display NAME` records a board
file's display (`TFT`, `OLED`) instead of `board.DISPLAY`; the video keeps the size the display
had when it first showed, each pixel `--record-scale N` times larger (default: whole pixels to
about 480 high, 240x240 becomes 480x480). An off display is black, and `board.DISPLAY` dims with
its `brightness`. The frames go to ffmpeg as they come; at the end ffmpeg adds the sound, so the
file is there once the program has ended (`close()` in `cpapi` waits for it). Beside it while
recording are `FILE.part.mkv` and `FILE.part.pcm`. After `microcontroller.reset()` the next
process records into `FILE-2.mp4`, and after a hard fault the video up to it stays in
`FILE.part.mkv`. Only the display is recorded, not the board panel (its NeoPixels and parts).
`tests/test_record.py` reads a video back with ffmpeg: its colours at their times, the tone where
it played, and a long sleep in fast time.

### Fast time

`--fast-time` (`fast_time=True` in `cpapi`, `fast_time` in the MCP `launch`) is for tests of
programs that wait: a game whose enemy takes eight seconds to cross the screen, an animation
slowed down for the eye, a loop that reads a sensor every five seconds. A sleep returns at once
and moves the program's clock on by its length, so the program sees the time it expects and runs
as fast as the computer allows. The test waits for events (console text, a part's state, the
display), not for time; `GET /api/info` says `fast_time` and how much has been skipped.

What skips: `time.sleep`, `asyncio.sleep` and `select.poll` timeouts, every core delay,
`display.refresh(target_frames_per_second=...)`, in `code.py`, `boot.py` and the REPL alike.
`time.monotonic`, `supervisor.ticks_ms`, `time.time`, `rtc.RTC` and a board file's DS3231 all read
the program's clock. Sound is silent but plays by that clock, so `while audio.playing:` ends when
the sample would have; the virtual board's UART timeouts skip too. What does not skip: busy loops
on `time.monotonic()`, socket timeouts, the autoreload delay and the API's own timeouts. Input from the panel, the test key script
(its `sleep MS` included) and the API arrives in the computer's time, so its moment in the game
is not exact. The window shows at most 60 pictures a second of the computer's time; the API's
display picture is always the latest. Output written faster than a test reads it can fall off the
console ring.

Real hardware runs in real time: `--fast-time` is refused on the `ft232h`, `mcp2221`, `mcp2222`,
`pico` and `gpiochip` boards, with `--uart`, with `--ble PORT` and with the computer's microphone
(`[mic]` `"mic"`).

## Measuring the RAM of a library

How much RAM does `import adafruit_scd30` take on a PyBadge? `measure.py` tells, with or without the
board.

**1. Download** `circuitpython-measure-windows.zip`, `circuitpython-measure-linux.tar.gz` (a PC) or
`circuitpython-measure-linux-armhf.tar.gz` (a Raspberry Pi) from the
[releases](https://github.com/MakerClassCZ/cp-desktop-lab/releases) and unpack it. You need Python
3.9 or newer; on a PC with Linux also `libsdl2-2.0-0:i386`, on a Raspberry Pi `libsdl2-2.0-0:armhf`
(on a 64-bit Raspberry Pi OS first `sudo dpkg --add-architecture armhf`, then
`sudo apt install libc6:armhf libsdl2-2.0-0:armhf`). There is no package for macOS.

**2. Get the libraries as `.mpy` files**, as they are on a board: the `lib` folder of an unpacked
[library bundle](https://circuitpython.org/libraries), or your own library compiled with `mpy-cross`
(`mpy-cross my_library.py`).

**3. Measure**, in the unpacked folder:

```
python measure.py adafruit_scd30 adafruit_hts221 --lib path/to/bundle/lib --board pybadge
```

```
module                           own  in this program  with its imports
adafruit_scd30                  4073             4320              4320
adafruit_hts221                 4236             3936              8592  adafruit_register ...
```

`measure.py`'s `--board` names the board whose RAM is measured (a measurement profile, such as
`pybadge`), not the program's `--board`.

Bytes of RAM:

- **own**: the library alone. Use it to compare two versions of a library.
- **in this program**: what the import added in this test. It can jump by hundreds of bytes with the
  number of names a program has, because the table of names grows in big steps.
- **with its imports**: also the libraries it imports, which are listed after it.

Boards (`--board`):

| Chip | Boards |
|---|---|
| SAMD21 | `circuitplayground_express`, `trinket_m0`, `qtpy_m0` |
| SAMD51 | `pybadge`, `feather_m4_express`, `pyportal` |
| RP2040 | `raspberry_pi_pico`, `raspberry_pi_pico_w`, `adafruit_feather_rp2040`, `adafruit_qtpy_rp2040` |
| RP2350 | `raspberry_pi_pico2`, `raspberry_pi_pico2_w`, `adafruit_fruit_jam` |
| ESP32-S2 | `adafruit_feather_esp32s2`, `adafruit_magtag_2.9_grayscale` |
| ESP32-S3 | `adafruit_feather_esp32s3_tft`, `adafruit_metro_esp32s3`, `adafruit_qtpy_esp32s3_4mbflash_2mbpsram` |

A warning tells when the board has a library in its firmware, where it takes less.

**Another board.** `--board` takes a name from the table or a file. The file is the board's profile:
what of its firmware changes the RAM Python code takes, that is the built-in modules and names, the
sizes of the core's structures and where `.mpy` code lives (in RAM on SAMD boards, in flash on the
others). [circsnug](https://github.com/MakerClassCZ/circsnug) makes it from a build of the firmware:
`csnug profile BOARD@TAG -o board.json`, then `--board board.json`. Profiles for more boards can be
asked for in the Lab's [issues](https://github.com/MakerClassCZ/cp-desktop-lab/issues).

**4. See what takes the RAM:**

```
python measure.py adafruit_scd30 --lib path/to/bundle/lib --board pybadge --parts
python measure.py adafruit_scd30 --lib path/to/bundle/lib --board pybadge --html scd30.html
```

`--parts` lists the classes, functions, names and texts. `--html` draws them as a map; open the file
in a browser.

**5. Check on a board** (any CircuitPython board, also one not listed above):

```
pip install pyserial
python measure.py adafruit_scd30 --lib path/to/bundle/lib --device E:
```

`--device` is the CIRCUITPY drive. Close the serial monitor first. Your `code.py` is not changed. A
board cannot tell `own`, and its number can be some hundred bytes too high. If a run is interrupted,
the next one cleans up.

How exact it is: with 12 libraries the Lab gave the same number as a Feather ESP32-S3 TFT for 11,
was within 16 bytes of a Circuit Playground Express and within 128 bytes of a PyBadge (the boards
ran development builds of 11.0.0 from around beta.0, with profiles of those builds; the profiles of
11.0.0-beta.0 now in the Lab gave the same numbers for four libraries tried again). Whether a whole
program fits, only the board can say. `--json` prints the results for a script.

## Sleep and the watchdog

`alarm` sleeps as a board does. `alarm.light_sleep_until_alarms()` waits in the program for a
`TimeAlarm` or a `PinAlarm` (a button on the panel, a key, a pin of a USB adapter) and returns the
one that fired. `alarm.exit_and_deep_sleep_until_alarms()` ends the program; the process waits,
and when an alarm fires starts again from `boot.py`, `alarm.wake_alarm` telling which,
`alarm.sleep_memory` kept and `microcontroller.cpu.reset_reason` `DEEP_SLEEP_ALARM`. A key on the
console during a deep sleep is the reset button: the board starts again with no wake alarm. With
`--fast-time` a sleep with only time alarms is over at once.

`microcontroller.watchdog` counts on the program's clock: in `WatchDogMode.RAISE` a program that
stops feeding it gets `watchdog.WatchDogTimeout`, in `RESET` the board resets.

## Without a screen

`SDL_VIDEODRIVER=dummy` runs without a display and `SDL_AUDIODRIVER=disk` writes the sound to a
file. `--playbook FILE` drives a program headless with panel lines, waits and checks (see
[The playbook](#the-playbook)). `CIRCUITPY_TEST_KEYS` (test-only, for the lab's own tests, not a
stable interface) names a file or FIFO of panel lines and `sleep MS` (real time) played once a
window opens.

## Not yet

- Native `.mpy` files (turbo): loading them needs executable memory.
- On Windows: `audiomp3` (its decoder's inline assembly is for MSVC).
- mDNS over IPv6; CircuitPython's own use of an AirLift (`_airlift`, the web workflow over it).
- Bluetooth LE: pairing as a central, numeric comparison and passkeys, long writes.
- `touchio`, `rgbmatrix`, `picodvi` and the SD card on the virtual board only (`pwmio`, `pulseio`
  and `countio` on it and a Pico); `usb` (USB host) and `espcamera` not at all; `alarm` without touch alarms.
- Builds and packages for handhelds: the port needs a cross compiler with the device's SDL2
  (PortMaster for Anbernic and others, the OnionOS toolchain for the Miyoo Mini).
