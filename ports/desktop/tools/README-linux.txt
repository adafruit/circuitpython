CP Desktop Lab for Linux: CircuitPython as a program, an experimental, unofficial build of
ports/desktop

The program needs SDL2 (on Debian and Ubuntu: sudo apt install libsdl2-2.0-0; for the i386
package libsdl2-2.0-0:i386). Run it from a terminal, in this folder:

    ./circuitpython                        CIRCUITPY is the folder ./CIRCUITPY, created on first start
    ./circuitpython --drive ~/path/to/folder

A board's names, NeoPixels and parts: boards/files/ holds board files of real boards (pybadge.toml,
clue.toml, feather.toml, magtag.toml, ...), so code written for one runs with its pin names:

    ./circuitpython --board-file boards/files/pybadge.toml --drive ~/path/to/project
    ./circuitpython --drive examples/panel/CIRCUITPY --board-file examples/panel/board.toml

A sensor without the sensor: examples/bme280 is the BME280 Learning Guide's example with its
libraries; the virtual board plugs a BME280 in and the board panel shows its values as sliders:

    ./circuitpython --drive examples/bme280/CIRCUITPY

The manual is in docs/ (README.md lists its pages): docs/getting-started.md first, then the
board panel and virtual parts, running the lab, real pins, debugging, the MCP server.

The terminal is the serial console: Ctrl-C interrupts, Ctrl-D reloads, any key opens the REPL,
Ctrl-\ or closing the window quits. Edit the files in the folder with any editor; code.py runs
again after each save. A window opens for the display; keys: arrows, Z X A S (A B X Y),
Enter (START), Backspace (SELECT), Q W (L R), Esc (MENU); F12 saves a screenshot.

DEBUGGING IN VS CODE
1. Install the extension: in VS Code's Extensions view, search for "CP Desktop Lab"
   (or Extensions > "..." > Install from VSIX > cp-desktop-lab-*.vsix from the release page).
2. Open your project folder, the one with code.py (File > Open Folder), and press F5. The
   first time the extension asks for the program: Locate... and pick this folder's
   circuitpython (or Download).
3. Set a breakpoint in code.py and press F5 again. debugadapter.py must stay beside circuitpython.

REAL PINS
    ./circuitpython --board ft232h      an FT232H breakout on USB
    ./circuitpython --board mcp2221     an MCP2221A breakout on USB
    ./circuitpython --board pico        a Raspberry Pi Pico with the Pico bridge (pico-bridge-*.uf2)
    ./circuitpython --board gpiochip    this computer's own GPIO, I2C and SPI, as on a Raspberry Pi
The USB adapters need permission to the device (a udev rule), the FT232H also libusb-1.0-0:
docs/real-pins.md has the rules.

A crash restarts the program in safe mode with a backtrace on stderr: send it back with what
you ran.
