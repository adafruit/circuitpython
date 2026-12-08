# Measuring the RAM of a library

[All pages](../README.md)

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

Next: [Controlling the program](automation.md) · [Debugging](debugging.md)
