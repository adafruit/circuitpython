# CP Desktop Lab

**A Swiss Army knife for CircuitPython developers.** CircuitPython as a program for Linux,
Windows and macOS: the supervisor, the VM and the CIRCUITPY drive run on your computer, the
terminal is the serial console, and a window is the display. Code written for a board runs as it
is, with the same libraries, without a board, or with real pins through a USB adapter or a
Raspberry Pi's header, and an AI assistant can run and check the code it writes.

**Unofficial.** This is a fork of [adafruit/circuitpython](https://github.com/adafruit/circuitpython)
with one port added, [`ports/desktop`](../ports/desktop). It is not made or supported by Adafruit.

![Four displays: the window, an ST7789 on SPI, an SSD1306 on I2C and a HUB75 matrix](../ports/desktop/docs/images/displays.gif)

## Get it

Download the package for your system from the
[Releases](https://github.com/MakerClassCZ/cp-desktop-lab/releases) page: Windows x64, macOS on
Apple silicon, or Linux on x86_64, aarch64 or i386. A Raspberry Pi with 64-bit Raspberry Pi OS
takes the aarch64 one. Unpack it and start the program from a terminal:

```
circuitpython.exe                     # Windows; ./circuitpython on Linux and macOS
./circuitpython --drive path/to/project
./circuitpython --board-file boards/files/pybadge.toml   # a PyBadge's pin names, buttons and NeoPixels
./circuitpython --board ft232h        # real pins through an FT232H
```

`./CIRCUITPY` is created on the first start. On Linux, SDL2 must be installed (`libsdl2-2.0-0`
on Debian and Ubuntu). The macOS program is not signed by Apple: after unpacking,
`xattr -dr com.apple.quarantine circuitpython-macos-arm64` once.
[Getting started](../ports/desktop/docs/getting-started.md) walks through the first program, the
first sensor and the libraries. The VS Code extension is
[CP Desktop Lab](https://marketplace.visualstudio.com/items?itemName=makerclass.cp-desktop-lab) in
the Marketplace: search for it in VS Code's Extensions view.

## On a Raspberry Pi

CircuitPython 11 has no port for the Raspberry Pi's own processor any more (`broadcom`), so it
no longer runs on a Raspberry Pi in place of Linux. The lab runs there as a program instead: the
`circuitpython-linux-aarch64` package on 64-bit Raspberry Pi OS, with `--board gpiochip` for the
header's GPIO, I2C and SPI:

```
./circuitpython --board gpiochip --drive path/to/project
```

[Real pins on a Raspberry Pi](../ports/desktop/docs/real-pins.md#real-pins-on-a-raspberry-pi---board-gpiochip)
has the details.

## Try the parts before you buy them

The virtual board has the parts a project is built from, and the libraries of the bundle drive
them as the real ones, so an idea can be tried before the hardware is ordered:

- **25 I2C sensor and driver models**: BME280, BMP280, SHT31D, SHT4x, AHT20, SCD40 and SCD41
  (CO2), MCP9808, LIS3DH, LSM6DS33, LIS3MDL, APDS9960, the DS3231 clock, the LC709203F and
  MAX17048 fuel gauges, PCA9685 servos, the seesaw encoder and soil sensor, HT16K33 and
  IS31FL3741 LED drivers, DRV2605 haptics, touch controllers and the Crickit. A driver that looks
  for one gets it plugged in, and its values are sliders on the board panel.
- **Displays**: ST7789, ILI9341, HX8357, GC9A01 and ST7735 TFTs on SPI, SSD1306 OLEDs on I2C,
  e-paper, touchscreens.
- **Parts on pins**: buttons, switches, potentiometers, LEDs and lamps, NeoPixels, servos, rotary
  encoders, an IR receiver, a microphone and a speaker, a DS18B20 thermometer, an SD card, an
  AirLift.

[The board panel and virtual parts](../ports/desktop/docs/board-panel.md) lists them all and how
a board file or `code.py` plugs them in.

![The board panel: a slider as a potentiometer, an encoder, a servo and a NeoPixel strip](../ports/desktop/docs/images/panel.gif)

## Let an AI assistant test its own code

An assistant that writes CircuitPython code usually cannot run it: it guesses, and you find the
mistakes on the board. Through the lab's MCP server it does the whole loop itself: it writes the
code, runs it, sees what it did (the console, the display, the sound, the bus traffic), fixes
it and runs it again, before the code reaches a board.

- **It runs what it writes** and reads the console, the exceptions and the REPL.
- **It sees the display:** a screen comes back as an image, so it checks a layout or a game by
  looking at it, and the board's state comes as numbers: NeoPixel colours, LEDs, servo angles.
- **It moves the world:** it presses buttons, turns encoders and sets a sensor's temperature or
  CO2 on the board panel, so it tests the cases a desk never shows.
- **It breaks things on purpose:** faults make an I2C sensor stop answering, Wi-Fi drop, a server
  refuse or an SD card fail, so the error handling gets tested too.
- **It checks what a board would:** a board's memory limit, pins left claimed, the heap by type,
  every I2C and SPI transfer, the sound played.
- **It works on real hardware too:** the same tools with an FT232H, an MCP2221A, a Pico or a
  Raspberry Pi's header.

`cp_mcp.py` in the package is the MCP server, for any assistant that speaks MCP; it needs only
Python 3. Claude Code:

```
claude mcp add circuitpython -- python3 /path/to/package/cp_mcp.py
```

Claude Desktop, in `claude_desktop_config.json`, with the project folder as `--root`:

```json
{"mcpServers": {"circuitpython": {"command": "python3",
  "args": ["/path/to/package/cp_mcp.py", "--root", "/path/to/project"]}}}
```

The code goes in a `CIRCUITPY` folder inside the project. More:
[AI assistants](../ports/desktop/docs/ai-assistants.md).

## Learning CircuitPython

Start without a board. Learning Guide code for a BME280 runs as it is: the driver looks for the
sensor, and the virtual board plugs one in and says so:

```
virtual: BME280 attached at I2C 0x77 (automatic)
```

Its values are sliders on the board panel, and attributes in the REPL:

```python
>>> import lab
>>> lab.attached["BME280"].temperature = 30
```

`examples/bme280` in the package is that example with its libraries. `lab.parts` lists every part
that can be plugged in; `lab.attach` and `lab.detach` plug them in and out from `code.py` or the
REPL ([Plugging parts in from Python](../ports/desktop/docs/board-panel.md#plugging-parts-in-from-python)).
In VS Code the extension steps through the code line by line and shows the variables. A computer
runs Python much faster than a board and has more memory:
[Running the lab](../ports/desktop/docs/running.md#run) says what that changes.

## Makers with a board

Try code faster than copying it to the board, and debug it with breakpoints:

- **Board files** in `boards/files/` (Feather, CLUE, PyBadge, PyGamer, MagTag, MatrixPortal,
  Circuit Playground, Pico and others) give code written for a board its pin names, buttons and
  NeoPixels.
- **Real pins:** an FT232H, an MCP2221A or a Raspberry Pi Pico on USB (`--board pico`), or a
  Raspberry Pi's own GPIO, I2C and SPI (`--board gpiochip`):
  [Real pins](../ports/desktop/docs/real-pins.md).
- **`--trace`** shows every I2C and SPI transfer, real or virtual.
- **A serial port** as `busio.UART`, **the computer's network** as `socketpool`, `wifi` and `ssl`,
  **Bluetooth LE** with a virtual controller or a Pico W as a real one
  ([Bluetooth LE](../ports/desktop/docs/bluetooth.md)).
- **Debugging in VS Code:** breakpoints, stepping, variables
  ([Debugging](../ports/desktop/docs/debugging.md)).

## Library authors and CircuitPython contributors

Test without hardware, and measure what a change costs:

- **`cpapi.py run`** runs a script headless and returns its outcome as an exit status, for a test
  or CI; the control API, the `lab` module, faults and playbooks script the virtual parts
  ([Controlling the program](../ports/desktop/docs/automation.md)).
- **Comparing two builds:** `cpapi.py ab` runs the same code on the current program and on one
  with a fix, for an issue or a PR
  ([Comparing two builds](../ports/desktop/docs/debugging.md#comparing-two-builds)).
- **Measuring libraries:** how much RAM an import takes on a board, without the board, and which
  functions take it ([Measuring the RAM of a library](../ports/desktop/docs/measuring-ram.md)).
  The `circuitpython-measure` packages (Windows, Linux) are that tool alone.
- **Building from source:** [Building the lab](../ports/desktop/docs/building.md).

## Games and sound

- **Games:** `displayio` and `picogame` in the window, the keyboard and game controllers as the
  buttons, sound; `examples/picogame` and `examples/gamepad` in the package.
- **Synths:** a MIDI keyboard on the board panel, played with the mouse or the computer's keys,
  and CC sliders: `usb_midi` reads them, so a `synthio` synth with `adafruit_midi` runs as on a
  board (`examples/synth`).
- **Screenshots and videos:** F12 saves a screenshot, and `--record game.mp4` records a video
  with its sound (with ffmpeg installed)
  ([Recording a video](../ports/desktop/docs/running.md#recording-a-video)).

## All the documentation

[`ports/desktop/README.md`](../ports/desktop/README.md) lists every page: the options, the board
panel, real pins, Bluetooth, debugging, the control API, measuring, building, and what is missing.

## Status

An experimental fork, built on CircuitPython 11.0.0. Problems and ideas go to this repository's
issues, not to Adafruit's.
