# Building the lab

[All pages](../README.md)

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

## The LVGL build (experimental)

CircuitPython has two cores that compose what displayio shows: the scanline core most boards
use, and one built on [LVGL](https://lvgl.io) (`CIRCUITPY_DISPLAYIO_LVGL`), which the ESP32-P4
boards and the Zephyr port use. The Python API is the same. The lab uses the scanline core;
`LVGL=1` builds it on the LVGL core instead, to try displayio code or a change to that core
without such a board:

```
git -C ../.. submodule update --init --depth 1 lib/lvgl
make LVGL=1                 # build-linux-lvgl/circuitpython; build-windows-lvgl, build-macos-lvgl likewise
```

The releases don't have this build. It has no `picogame` and no `tilepalettemapper`, and the LVGL
core draws no display of fewer than 8 bits per pixel (an SSD1306, for example). `tests/test_lvgl.py`
checks it; what does not work yet is a SKIP line there.

Next: [Debugging](debugging.md)
