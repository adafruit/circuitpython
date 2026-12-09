# The board panel and virtual parts

[All pages](../README.md)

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
Playground, a Trinket or Gemma M0, the Trinkeys (touch pads, a switch, an encoder), a Pico (`GP0`-`GP28`,
the Pico's own numbers), a MagTag (its buttons the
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
| `fault ...` | a fault (see [Faults](automation.md#faults)) |

A touch pad (`[touch]`, `lab.parts.Touch`) is a part like a button: `press T1` and `release T1`;
`touch` and `untouch` are for touchscreens. A line that is not one is refused with "not a panel
line". The playbook adds `sleep`, `wait`, `expect` and `expect-not` (see [The playbook](automation.md#the-playbook)).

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
| `adxl345` | 0x53 | x, y, z in g (lying still: z = 1): an ADXL345 or ADXL343 (`adafruit_adxl34x`), 4 mg a count, the offset registers added, a sample always ready |
| `adxl375` | 0x53 | x, y, z in g: the +/-200 g ADXL375 (`adafruit_adxl37x`), the same at 49 mg a count; its chip id is the ADXL345's; a program that imports `adafruit_adxl37x` gets it at 0x53 |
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

#### Models in Python

A chip the lab has no model of can be written as a class in CPython (the computer's Python, not
the program's), to check that a library and the chip agree on the protocol. The model runs in
its own process and answers the bus through the control API, so the program's heap and memory
figures stay as they are; the models above are the faithful ones, for work on a small board's
memory. The program needs no change: `code.py` reads the chip as it would on a board.

```python
import cpapi

class MMA8451(cpapi.RegisterModel):
    """An accelerometer: WHO_AM_I 0x1A at 0x0D, x, y, z from 0x01, 14 bits, MSB first."""
    address = 0x1D
    channels = [cpapi.Channel("x", "g", -8, 8, 0), cpapi.Channel("y", "g", -8, 8, 0),
                cpapi.Channel("z", "g", -8, 8, 1)]

    def __init__(self):
        super().__init__()
        self.registers[0x0D] = 0x1A

    def on_write(self, reg, value):
        if reg == 0x2B:
            value &= ~0x40  # the reset is over at once
        self.registers[reg] = value

    def register(self, reg, values):
        if 0x01 <= reg <= 0x06:
            per_g = 4096 >> (self.registers[0x0E] & 0x03)  # the range: 2, 4 or 8 g
            raw = int(round(values["xyz"[(reg - 1) // 2]] * per_g)) << 2 & 0xFFFF
            return raw >> 8 if reg % 2 else raw & 0xFF
        return self.registers[reg]
```

`RegisterModel` is the usual chip: the first byte written sets the register pointer, the rest
are written from it on (`on_write(reg, value)`, by default into `registers`, 256 bytes), and a
read returns `register(reg, values)` from the pointer on; both move the pointer, past 0xff to
0x00. `I2CModel` is the bare one: `write(data, values)` and `read(n, values)`. `values` holds the
channels' panel values by name; each channel is a slider (`MMA8451.x`), set by panel lines too,
and `self.set("x", 0.5)` moves it from the model. Raising `cpapi.Nack` does not acknowledge the
transfer (the program gets `EIO`); any other exception does the same and its traceback goes to
the model's stderr. A probe or a scan is answered by the lab, so it never waits for the model.

From a test, `b.attach_model(MMA8451(), reload=True)` puts it on the bus of a program started
with `cpapi` and serves it on a thread; `reload=True` starts the program again, its first read
answered. Beside a program started by hand or from VS Code, `python cpapi.py model PORT chip.py`
serves the file's class until Ctrl-C (the program's `--api PORT`, `CIRCUITPY_API_TOKEN` in the
environment; `--class`, `--name` and `--address` choose). A board file line
`ACC = "python 0x1d"` keeps the address for it, so no model above is attached there
automatically before the model comes; `ACC = "python 0x1d model=chips/mma8451.py"` (the path
from the board file's folder) makes the program start the model itself, in a process of its
own that ends with it (`--python PATH`, else `CIRCUITPY_PYTHON`, else `python3` or `python` in
`PATH`; `cpapi.py` beside the program or in `../tools`). It turns the control API on for it and
says on stderr which process serves the model; after a reset the new process starts its own.
With no Python the program ends with status 2. Through MCP such a board file is refused, as it
runs a program. A transfer waits for the model's answer for 2 s, then
fails with `ETIMEDOUT` and stderr says `virtual: I2C model ACC did not answer in 2 s` (and
that its process ended, when the board file's model process has). Each client serves only the
models it registered, so a test's models and a board file's can share a program. A transfer through a model took about 1.3 ms on Linux and
7-14 ms on Windows (one byte read, the same computer); a real bus at 100 kHz takes about 0.3 ms.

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

A board whose `board.DISPLAY` is an e-paper (a MagTag) gets one with a `[board]` line, in place
of the window: an `EPaperDisplay` of `display_size` on a `fourwire` bus of the pins given, made
at the start as the board's own firmware makes it, refreshed at most every `seconds_per_frame`
(5 by default, as a MagTag: a refresh sooner raises `RuntimeError: Refresh too soon`), in four
greys with `gray`. The panel shows it as `EPD`, and `DISPLAY` in `lab.screenshot`, the control
API and `--record` means that panel. A refresh is busy for 100 ms, as any panel's; an `[spi]`
line on its chip select sets the time (a MagTag's takes about a second):

```
[board]
display_size = "296x128"
display = "epaper sck=GPIO10 mosi=GPIO11 cs=EPD_CS dc=EPD_DC reset=EPD_RESET busy=EPD_BUSY gray"
[spi]
EPD = "epaper cs=EPD_CS refresh_ms=1000"
```

`rotation=` (270 by default) turns the panel's own rows as the board's do. With the line there
is no window, and settings.toml's `CIRCUITPY_DISPLAY_*` have nothing to set. `boards/files/magtag.toml`
has the line commented out; `tests/test_board_epaper.py` checks it.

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
breadboard, with the `lab` module (see [The lab module](automation.md#the-lab-module)). `lab.parts` is the catalogue (Tab lists it): `Button`, `Switch`, `LED`,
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

Next: [Real pins](real-pins.md) · [Debugging](debugging.md) · [Controlling the program](automation.md)
