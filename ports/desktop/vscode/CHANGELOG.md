# Changelog

## 0.7.0

Downloads CP Desktop Lab 1.0.0; works with desktop-v0.9.18 or newer.

- The program it offers to download is the 1.0.0 release (CircuitPython 11.0.0).
- The README and the build hint link to the lab's new documentation pages.

## 0.6.0

Needs desktop-v0.9.18 or newer.

- The debug port needs a token. A launch gives the program a random one in its environment
  (`CIRCUITPY_DEBUG_TOKEN`), so F5 works as before. An attach takes `"token"` (what
  `circuitpython --debug` printed) and asks for it when it is missing. The token never goes over
  the connection: the extension sends a hash of it with the nonce the program gives, and sends
  nothing to a program that gives none.
- The extension talks to the debug port itself and refuses every request the port sends back
  (`runInTerminal` and the like): a program other than CircuitPython listening there cannot run
  anything through VS Code.

## 0.5.0

The first version for the Visual Studio Marketplace and Open VSX.

- An icon: the MakerClass pixel-art logo with "LAB".
- The program is found without a launch.json entry: launch.json's `program`, else the
  `cpDesktopLab.program` setting, else the program the extension downloaded, else `circuitpython`
  (`circuitpython.exe` on Windows) on the PATH. `program` is no longer required.
- When none is found, a prompt offers **Download** (the CP Desktop Lab release this version was
  packaged with, checked against its sha256 and kept in the extension's storage), **Locate…** (saved
  to the user settings) and **Open releases page**. Computers without a ready-made program (Intel
  Macs, Windows on ARM, 32-bit ARM Linux) are told to build it from source.
- F5 without a launch.json runs `code.py` of the folder; the Run and Debug view offers the launch.
- A program that ends before it opens the debug port fails at once instead of after 30 seconds.
- Needs a trusted workspace; runs where the files are (`extensionKind: workspace`).
- Icon, license, repository links and this changelog.

## 0.4.0

- Renamed to CP Desktop Lab: the debug type is `cpdesktoplab` (was `circuitpython`), the settings
  and commands start with `cpDesktopLab.`.
- `--board pico`: real pins through a Raspberry Pi Pico running the bridge firmware.
- `--board mcp2222`.

## 0.3.1

- F5 with other settings than the running program's asks to restart it or connect as it is.
- Libraries go into the launch's drive.
- Run this file: the editor's file in place of `code.py`.
