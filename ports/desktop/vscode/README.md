# CP Desktop Lab for VS Code

Debug `code.py` running in CP Desktop Lab, CircuitPython as a program for Linux, Windows and
macOS: breakpoints (with conditions, hit counts and log messages), stops on uncaught or raised
exceptions, stepping, the call stack, local and global variables, and expressions, with the
display in its window, on the virtual board or with real pins through an FT232H, an MCP2221A or
a Raspberry Pi Pico. Unofficial: CP Desktop Lab is not made by Adafruit and is not part of the
CircuitPython project; it runs CircuitPython-compatible code.

![A conditional breakpoint stops a bouncing-ball animation in the lab's window, with the variables in VS Code](https://raw.githubusercontent.com/MakerClassCZ/cp-desktop-lab/desktop/ports/desktop/vscode/images/debugging.gif)

The boards: `virtual` (the window, the keyboard and game controllers), `ft232h`, `mcp2221`,
`mcp2222`, `gpiochip` (a Raspberry Pi's own pins) and `pico` (a Raspberry Pi Pico with the bridge
firmware).

From 0.4.0 the extension is CP Desktop Lab: in `.vscode/launch.json` the type is `cpdesktoplab`
(was `circuitpython`), and the settings and commands start with `cpDesktopLab.`.

The debug adapter runs inside CircuitPython (`debugadapter.py` beside the program, started by
`circuitpython --debug PORT`); this extension starts the program in a terminal and connects
VS Code to it.

## Install

Install **CP Desktop Lab** from the Extensions view (the Visual Studio Marketplace or Open VSX), or
the `.vsix` from the [releases page](https://github.com/MakerClassCZ/cp-desktop-lab/releases)
(Extensions > `...` > Install from VSIX).

The extension needs the CP Desktop Lab program, `circuitpython` (`circuitpython.exe` on Windows).
It looks for it in this order:

1. `"program"` in the launch configuration;
2. the `cpDesktopLab.program` setting;
3. the program it downloaded itself;
4. `circuitpython` on the PATH.

When there is none, it offers to **Download** it: the release of
[cp-desktop-lab](https://github.com/MakerClassCZ/cp-desktop-lab/releases) this version of the
extension was made with, checked against the sha256 recorded in the extension, unpacked into the
extension's own storage. **Locate…** picks a program you have (and saves it in your settings),
**Open releases page** opens the downloads. Ready-made programs exist for Linux (x86_64, aarch64,
i386), Windows x64 and macOS on Apple silicon; on other computers (Intel Macs, Windows on ARM,
32-bit ARM Linux) build it from source as
[Building the lab](https://github.com/MakerClassCZ/cp-desktop-lab/blob/desktop/ports/desktop/docs/building.md)
says. On Linux the program needs SDL2 (`sudo apt install libsdl2-2.0-0`).

The program, its terminal and the debug connection run on the computer with the files: under
Remote-SSH or WSL the window opens there. The extension works only in a trusted workspace, since it
runs the program a workspace names.

## Use

Open the CIRCUITPY folder (the one with `code.py`), set breakpoints in `code.py` or in `lib/*.py`
and press F5. The program starts in a terminal, waits for the editor and then runs `code.py`
under the debugger. Its console is the terminal.

A launch configuration in `.vscode/launch.json` sets the rest (all optional):

```json
{
  "type": "cpdesktoplab",
  "request": "launch",
  "name": "CP Desktop Lab: run code.py",
  "program": "/path/to/circuitpython",
  "drive": "${workspaceFolder}",
  "board": "ask",
  "port": 5678
}
```

**CircuitPython: Run this file** (the run button of a Python file's editor, or the file's menu in
the explorer) runs that file of the drive in place of `code.py` (`--code`), with the rest of the
launch configuration above, or the defaults without one. A program already running is stopped
first. `"code": "games/snake.py"` in the configuration does the same for F5.

## The board

`board` picks what the program runs as (`--board`):

| value | meaning |
|---|---|
| `ask` (default) | the board chosen in the status bar; asked on the first launch |
| `auto` | the one adapter that is plugged in; asked when none or several are |
| `virtual`, `ft232h`, `mcp2221`, `mcp2222`, `gpiochip`, `pico` | that board, always |

The status bar shows the chosen board; clicking it, or **CP Desktop Lab: Select board** in the
command palette, opens the list with each adapter marked as connected or not (the program's
`--list-boards`). The choice is kept per workspace. A `--board` in `args` wins over `board`. A program
that is already running keeps its board until its terminal is closed.

`"args": ["--fast-time"]` runs the program in fast time: its sleeps return at once and move its
clock on, for a game or an animation that would take its time (virtual board only; see
[Fast time](https://github.com/MakerClassCZ/cp-desktop-lab/blob/desktop/ports/desktop/docs/automation.md#fast-time)).

## The board panel and other boards' pin names

`"boardFile": "${workspaceFolder}/feather.toml"` passes `--board-file`: names such as `NEOPIXEL`,
`D5`, `LED` added to the board, NeoPixel layouts and the parts of the board panel, the window
where buttons, switches, sliders, PWM lamps, touch pads and NeoPixels of the virtual board are
shown and moved (see
[the board panel](https://github.com/MakerClassCZ/cp-desktop-lab/blob/desktop/ports/desktop/docs/board-panel.md); the port has `boards/files/feather.toml` and
`circuitplayground.toml`).

## The bus panel

With a board that has real pins, every I2C, SPI and UART transfer of the running program appears
in the **CircuitPython bus** output panel, one line each:

```
    1.753 I2C 0x68 W 00 (no stop)
    1.756 I2C 0x68 R 3: 12 34 05
    2.010 I2C 0x55 probe -> NACK
```

The panel opens by itself at the first line, without taking the focus; **CircuitPython: Show
bus trace** brings it back, and the panel's filter box narrows it to an address or a bus.
`"traceBus": false` in the launch configuration turns it off, `true` turns it on for the virtual
board too. It is the program's `--trace FILE`, which works without the editor as well.

## Libraries

**CircuitPython: Install library…** asks for a name (`bme280`, `adafruit_bme280` or
`adafruit-circuitpython-bme280`) and puts that library and the libraries it needs into `lib/` on
the drive, from PyPI. **CircuitPython: Install libraries used by code.py** does the same for every
library `code.py` imports and names the ones PyPI does not have. They are installed as `.py`
source: the program runs it as well as `.mpy`, and the debugger shows local variables only for
source. Blinka and the packages only a computer needs are left out.

What may be installed comes from the index of the Adafruit CircuitPython Bundle (the file circup
reads), from its latest release on GitHub and checked against the sha256 GitHub lists: a library
found from an import, and every dependency, has to be in it, since anyone can publish a PyPI
project called `adafruit-circuitpython-something`. A name you type into Install library may be
any PyPI project. The files come from PyPI, each wheel checked against the sha256 PyPI lists.

`node libinstall.js DRIVE [--from-code] [NAME...]` does it without VS Code.

## Errors

`File "code.py", line 3` and `File "/lib/x.py", line 2` in a traceback in the CircuitPython
terminal are links to that line. An exception that would end `code.py` stops the debugger where it
was raised (the Uncaught Exceptions filter in the Breakpoints view, on by default); after Continue
it goes to the **Problems** panel, on that line, and the next run clears it.

## Reconnecting

A saved file reloads the program, while `code.py` runs or after it ended, and the program waits
for the editor again; the extension notices and starts the next session by itself, so saving a
file and watching it stop at the breakpoint needs no F5. Stop in the editor never reconnects.
`cpDesktopLab.reconnectAfterReload` turns this off.

To attach to a program you started yourself with `circuitpython --debug 5678`, use a
configuration with `"request": "attach"`. The program prints a line
`circuitpython: debug port 5678 token 3f9a...`; the extension asks for that token when you attach
(or put it in the configuration as `"token"`, or start the program with your own
`CIRCUITPY_DEBUG_TOKEN`). The debug port takes requests only from an editor that presents the
token, so no web page and no other user of the computer can drive it. A launch needs none of
this: the extension gives the program it starts a token of its own. The extension also refuses
every request the debug port sends back (such as `runInTerminal`).

Python files compiled from source show their local variables; `.mpy` files keep no variable
names, so for them only globals are visible.

## Network use

The extension collects no telemetry. It connects to GitHub to download the program (only when
you choose Download) and to GitHub and PyPI to install libraries (only when you ask for one).

## Tests

`node --test test/*.test.js` runs the board logic, the file follower, the library installer (its
PyPI part skips offline), the program lookup and download, and the extension against a fake
`vscode` module.

`node test/e2e/run.js PATH_TO_CIRCUITPYTHON` runs it in a real VS Code with a fresh profile: a
breakpoint, a variable, the reconnect after a saved file, none after Stop, Run this file. It uses the `code` on
the PATH, or `$VSCODE`; VS Code refuses to run tests while another instance of the same build is
open, so point `VSCODE` at a separate copy (an Insiders zip) to keep working in yours. With an
MCP2221 plugged in, `CP_E2E_MCP2221=1` adds an I2C scan that has to reach the bus panel.
