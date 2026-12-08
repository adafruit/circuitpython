CP Desktop Lab for Windows: CircuitPython as a program, an experimental, unofficial build of
ports/desktop

Run it from a terminal (Windows Terminal, cmd or PowerShell):

    circuitpython.exe                      CIRCUITPY is the folder .\CIRCUITPY, created on first start
    circuitpython.exe --drive C:\path\to\folder

A board's names, NeoPixels and parts: boards\files\ holds board files of real boards (pybadge.toml,
clue.toml, feather.toml, magtag.toml, ...), so code written for one runs with its pin names:

    circuitpython.exe --board-file boards\files\pybadge.toml --drive C:\path\to\project
    circuitpython.exe --drive examples\panel\CIRCUITPY --board-file examples\panel\board.toml

Parts from Python (import lab): on the virtual board lab.parts lists what can be plugged in, lab.attach
and lab.detach plug parts in and out from code.py or the REPL, and lab.attached is what is
on the board (lab.attached["BME280"].temperature = 30); examples\parts shows a button, an LED and a
sensor:

    circuitpython.exe --drive examples\parts\CIRCUITPY

A MIDI keyboard and CC sliders on the board panel, which usb_midi.ports[0] reads as from a USB
MIDI keyboard (play it with the mouse or the computer keys Y X C ... and Q W E ...); examples\synth
is a synthio synth with a filter and an echo on three sliders:

    circuitpython.exe --drive examples\synth\CIRCUITPY --board-file examples\synth\board.toml

The manual is in docs/ (README.md lists its pages): docs/getting-started.md first, then the
board panel and virtual parts, running the lab, real pins, debugging, the MCP server.

The terminal is the serial console: Ctrl-C interrupts, Ctrl-D reloads, any key opens the REPL,
Ctrl-\ or closing the window quits. Edit the files in the folder with any editor; code.py runs
again after each save. A window opens for the display; keys: arrows, Z X A S (A B X Y),
Enter (START), Backspace (SELECT), Q W (L R), Esc (MENU); F12 saves a screenshot. Game
controllers work through XInput.

DEBUGGING IN VS CODE
1. Install the extension: in VS Code's Extensions view, search for "CP Desktop Lab"
   (or Extensions > "..." > Install from VSIX > cp-desktop-lab-*.vsix from the release page).
2. Open your project folder, the one with code.py (File > Open Folder), and press F5. The
   first time the extension asks for the program: Locate... and pick this folder's
   circuitpython.exe (or Download). README of the extension: Extensions > CP Desktop Lab.
3. Set a breakpoint in code.py or lib\helper.py and press F5 again. The program starts in a terminal
   inside VS Code, waits for the editor, then runs code.py under the debugger: stepping, the
   call stack, Locals and Globals, and the Watch and Debug Console evaluate expressions.
   After you save a file the program reloads and waits again; press F5 again.
   debugadapter.py must stay beside circuitpython.exe.

REAL PINS WITH AN FT232H
    circuitpython.exe --board ft232h --drive C:\path\to\project
gives board.D0-D7, C0-C7, busio.SPI (SCK D0, MOSI D1, MISO D2) and busio.I2C (SCL D0, SDA D1,
with D1 and D2 tied) through an FT232H breakout on USB; libraries of the bundle run unchanged.
The chip has to be on the WinUSB driver: in Zadig (zadig.akeo.ie), Options > List All Devices,
pick "USB Serial Converter" with USB ID 0403 6014, choose WinUSB, Replace Driver. libusb-1.0.dll
must stay beside circuitpython.exe (its license is in libusb-LICENSE.txt).

REAL PINS WITH AN MCP2221A
    circuitpython.exe --board mcp2221 --drive C:\path\to\project
gives board.G0-G3, busio.I2C, analogio and the chip's serial port as board.UART(); no driver
is needed.

Not on Windows yet: audiomp3. Sound plays through the default audio device.

A crash prints "hard fault, exception ... at 0x...": send that line back with what you ran.
