# Getting started

[All pages](../README.md)

## Download

The [Releases](https://github.com/MakerClassCZ/cp-desktop-lab/releases) page has a package for
each system:

| System | File |
|---|---|
| Windows (x64) | `circuitpython-windows-x64.zip` |
| macOS (Apple silicon) | `circuitpython-macos-arm64.tar.gz` |
| Linux on a PC | `circuitpython-linux-x86_64.tar.gz` (32-bit: `-i386`) |
| Linux on ARM (Raspberry Pi OS 64-bit and others) | `circuitpython-linux-aarch64.tar.gz` |

The `-debug` packages hold the same program with its symbols, for a crash's backtrace. Unpack the
package anywhere. On Linux the program needs SDL2 (`sudo apt install libsdl2-2.0-0` on Debian and
Ubuntu). The macOS program is not signed by Apple: run
`xattr -dr com.apple.quarantine circuitpython-macos-arm64` once after unpacking.

## The first program

Start the program from a terminal in the unpacked folder:

```
circuitpython.exe          (Windows)
./circuitpython            (Linux, macOS)
```

On the first start it makes the folder `CIRCUITPY` in the folder you start it from, with what
a new board has: `code.py`, `settings.toml` and an empty `lib/`. The terminal is the serial
console, and a window opens as the display. Open `CIRCUITPY/code.py` in any editor, change it and save: the program
reloads it, as a board does when its drive is saved to. Ctrl-C stops `code.py`, any key then
opens the REPL, Ctrl-D runs `code.py` again, and Ctrl-\ or closing the window quits.

`--drive PATH` uses another folder as CIRCUITPY, so a project can live anywhere:

```
./circuitpython --drive path/to/project
```

## The first sensor

`examples/bme280` in the package is the BME280 Learning Guide's example, unchanged, with its
libraries in `lib/`. The virtual board has no BME280, so the lab plugs one in when the library
asks for it, and the board panel shows its temperature, humidity and pressure as sliders:

```
./circuitpython --drive examples/bme280/CIRCUITPY
```

Move a slider and the printed values follow. The same files run on a board with a real BME280.

## Libraries

As on a board, libraries go into `CIRCUITPY/lib`: copy them from the `lib` folder of the
[library bundle](https://circuitpython.org/libraries). In VS Code, **CP Desktop Lab: Install
library…** does it for you, and **CP Desktop Lab: Install libraries used by code.py** installs
everything `code.py` imports.

## VS Code

The extension starts the program, stops at breakpoints and shows the variables. Install
**CP Desktop Lab** from VS Code's Extensions view (the
[Marketplace](https://marketplace.visualstudio.com/items?itemName=makerclass.cp-desktop-lab);
the `.vsix` on the Releases page works too), open the folder with `code.py` and press F5; the extension offers to download the program
when it finds none. [The extension's README](https://github.com/MakerClassCZ/cp-desktop-lab/blob/desktop/ports/desktop/vscode/README.md) has the rest.

## Next

- [The board panel and virtual parts](board-panel.md): buttons, NeoPixels, sliders, sensors and
  displays, and the board files that give code written for a PyBadge or a CLUE its pin names.
- [Running the lab](running.md): every option, the display, the keys and game controllers, sound,
  recording a video.
- [Real pins](real-pins.md): the same code on real sensors through a USB adapter or a Pico.
