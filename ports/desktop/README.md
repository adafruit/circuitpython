# CP Desktop Lab

CircuitPython for Linux, Windows and macOS, as a program: the supervisor, the VM and the CIRCUITPY drive run in one process,
the terminal is the serial console, and SDL2 provides the display, the buttons and the sound. A
fast way to run CircuitPython code on a desktop, with or without a board. This port is
experimental, built on CircuitPython 11.0.0.

The manual is in pages under [`docs/`](docs/). Each lists the sections it took from this file,
so an old link to a section here finds it below.

- **[Getting started](docs/getting-started.md)**: Download, start, the first `code.py` and the first sensor.
- **[Running the lab](docs/running.md)**: Options, the CIRCUITPY drive, the display, keys and sound, the network, recording sound and video.
  - <a id="run"></a>[Run](docs/running.md#run)
  - <a id="display-buttons-and-sound"></a>[Display, buttons and sound](docs/running.md#display-buttons-and-sound)
  - <a id="network"></a>[Network](docs/running.md#network)
  - <a id="recording-the-sound"></a>[Recording the sound](docs/running.md#recording-the-sound)
  - <a id="recording-a-video"></a>[Recording a video](docs/running.md#recording-a-video)
  - <a id="sleep-and-the-watchdog"></a>[Sleep and the watchdog](docs/running.md#sleep-and-the-watchdog)
  - <a id="without-a-screen"></a>[Without a screen](docs/running.md#without-a-screen)
- **[The board panel and virtual parts](docs/board-panel.md)**: Buttons, NeoPixels, sliders, virtual I2C sensors, displays, touchscreens, Wi-Fi and the AirLift, board files.
  - <a id="the-board-panel-neopixels-buttons-sliders-and-other-boards-pin-names"></a>[The board panel: NeoPixels, buttons, sliders and other boards' pin names](docs/board-panel.md#the-board-panel-neopixels-buttons-sliders-and-other-boards-pin-names)
  - <a id="the-panels-lines"></a>[The panel's lines](docs/board-panel.md#the-panels-lines)
  - <a id="a-midi-keyboard-and-cc-sliders"></a>[A MIDI keyboard and CC sliders](docs/board-panel.md#a-midi-keyboard-and-cc-sliders)
  - <a id="virtual-i2c-devices"></a>[Virtual I2C devices](docs/board-panel.md#virtual-i2c-devices)
  - <a id="1-wire-thermometers"></a>[1-Wire thermometers](docs/board-panel.md#1-wire-thermometers)
  - <a id="displays-on-the-buses"></a>[Displays on the buses](docs/board-panel.md#displays-on-the-buses)
  - <a id="e-paper"></a>[E-paper](docs/board-panel.md#e-paper)
  - <a id="touchscreens"></a>[Touchscreens](docs/board-panel.md#touchscreens)
  - <a id="plugging-parts-in-from-python"></a>[Plugging parts in from Python](docs/board-panel.md#plugging-parts-in-from-python)
  - <a id="wi-fi"></a>[Wi-Fi](docs/board-panel.md#wi-fi)
  - <a id="airlift"></a>[AirLift](docs/board-panel.md#airlift)
- **[Real pins](docs/real-pins.md)**: An FT232H, an MCP2221A, an MCP2222, a Raspberry Pi's GPIO or a Pico; a serial port; the bus trace.
  - <a id="real-pins-with-an-ft232h"></a>[Real pins with an FT232H](docs/real-pins.md#real-pins-with-an-ft232h)
  - <a id="real-pins-with-an-mcp2221a"></a>[Real pins with an MCP2221A](docs/real-pins.md#real-pins-with-an-mcp2221a)
  - <a id="real-pins-with-an-mcp2222"></a>[Real pins with an MCP2222](docs/real-pins.md#real-pins-with-an-mcp2222)
  - <a id="real-pins-on-a-raspberry-pi---board-gpiochip"></a>[Real pins on a Raspberry Pi: --board gpiochip](docs/real-pins.md#real-pins-on-a-raspberry-pi---board-gpiochip)
  - <a id="real-pins-with-a-pico---board-pico"></a>[Real pins with a Pico: --board pico](docs/real-pins.md#real-pins-with-a-pico---board-pico)
  - <a id="a-serial-port-as-busiouart"></a>[A serial port as busio.UART](docs/real-pins.md#a-serial-port-as-busiouart)
  - <a id="the-trace"></a>[The trace](docs/real-pins.md#the-trace)
- **[Bluetooth LE](docs/bluetooth.md)**: The computer's Bluetooth adapter, pairing, the BLE workflow.
  - <a id="bluetooth-le"></a>[Bluetooth LE](docs/bluetooth.md#bluetooth-le)
  - <a id="the-phone-and-the-devices-around-the-program"></a>[The phone, and the devices around the program](docs/bluetooth.md#the-phone-and-the-devices-around-the-program)
  - <a id="pairing-and-bonds"></a>[Pairing and bonds](docs/bluetooth.md#pairing-and-bonds)
  - <a id="the-ble-workflow-files-and-the-repl-over-bluetooth"></a>[The BLE workflow: files and the REPL over Bluetooth](docs/bluetooth.md#the-ble-workflow-files-and-the-repl-over-bluetooth)
- **[Debugging](docs/debugging.md)**: VS Code, a crash's backtrace, comparing two builds.
  - <a id="debugging"></a>[Debugging](docs/debugging.md#debugging)
  - <a id="bugs-in-the-core-the-debug-and-32-bit-packages"></a>[Bugs in the core: the debug and 32-bit packages](docs/debugging.md#bugs-in-the-core-the-debug-and-32-bit-packages)
- **[Controlling the program from outside](docs/automation.md)**: The control API, `cpapi.py`, the `lab` module, faults, playbooks, fast time.
  - <a id="controlling-the-program---api"></a>[Controlling the program: --api](docs/automation.md#controlling-the-program---api)
  - <a id="the-lab-module"></a>[The lab module](docs/automation.md#the-lab-module)
  - <a id="faults"></a>[Faults](docs/automation.md#faults)
  - <a id="the-playbook"></a>[The playbook](docs/automation.md#the-playbook)
  - <a id="what-a-run-leaves-behind"></a>[What a run leaves behind](docs/automation.md#what-a-run-leaves-behind)
  - <a id="fast-time"></a>[Fast time](docs/automation.md#fast-time)
- **[AI assistants: the MCP server](docs/ai-assistants.md)**: An assistant runs and checks the code it writes.
  - <a id="for-ai-agents-an-mcp-server"></a>[For AI agents: an MCP server](docs/ai-assistants.md#for-ai-agents-an-mcp-server)
- **[Measuring the RAM of a library](docs/measuring-ram.md)**: How much RAM an import takes on a board, without the board.
  - <a id="measuring-the-ram-of-a-library"></a>[Measuring the RAM of a library](docs/measuring-ram.md#measuring-the-ram-of-a-library)
- **[Building the lab](docs/building.md)**: From source on Linux, macOS and for Windows.
  - <a id="build"></a>[Build](docs/building.md#build)
- **[What Learning Guide code runs](docs/learning-guide-survey.md)**: A survey of 200 Learning Guide programs.

## Not yet

- Native `.mpy` files (turbo): loading them needs executable memory.
- On Windows: `audiomp3` (its decoder's inline assembly is for MSVC).
- mDNS over IPv6; CircuitPython's own use of an AirLift (`_airlift`, the web workflow over it).
- Bluetooth LE: pairing as a central, numeric comparison and passkeys, long writes.
- `touchio`, `rgbmatrix`, `picodvi` and the SD card on the virtual board only (`pwmio`, `pulseio`
  and `countio` on it and a Pico); `usb` (USB host) and `espcamera` not at all; `alarm` without touch alarms.
- Builds and packages for handhelds: the port needs a cross compiler with the device's SDL2
  (PortMaster for Anbernic and others, the OnionOS toolchain for the Miyoo Mini).

To build the program from source: [Building the lab](docs/building.md).
