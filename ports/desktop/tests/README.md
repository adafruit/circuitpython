# Tests of the port

`harness.py` holds what the tests share: `check()` and its PASS/FAIL line, a fresh drive, the
program started through the control API (`tools/cpapi.py`, found beside the tests or in
`../tools`) and driven by panel lines that each wait for the program's answer, the display's
picture, a start that should fail, `Run`, the program as a process of its own for what the
API does not show (a drive's first start, a reload, a reset), and `Chip`, the runs of the two
USB-adapter tests.

Test-only hooks, for these tests and not a stable interface of the lab: `CIRCUITPY_TEST_HARD_FAULT`
(the program crashes on purpose), `CIRCUITPY_TEST_BLE_FAULT` (another virtual controller),
`CIRCUITPY_TEST_KEYS` (the key script) and `GET /api/ble/test-crypto`.

Each script takes the program and works in its own directory, so run them from a scratch copy:

    cp -r ports/desktop/tests /tmp/cplt && cp ports/desktop/tools/cpapi.py ports/desktop/tools/cp_mcp.py /tmp/cplt && cd /tmp/cplt
    B=/path/to/build-linux/circuitpython          # or build-windows/circuitpython.exe on Windows
    for t in test_*.py; do python3 $t $B; done
    FT232H_LOOP=D4,D5 FT232H_SPI_LOOP=1 FT232H_BME280=0x76 python3 test_ft232h.py $B   # with an FT232H
    MCP2221_LOOP=G2,G3 MCP2221_UART_LOOP=1 MCP2221_PCF8523=0x68 python3 test_mcp2221.py $B   # with an MCP2221A
    MCP2222_LOOP=G0,G1 MCP2222_UART_LOOP=1 MCP2222_SPI_LOOP=1 MCP2222_PCF8523=0x68 python3 test_mcp2222.py $B   # with an MCP2222

- `test_lab.py` also checks the drive's edge: `..`, a link out of the drive, `lab.screenshot`
  and a dump from `lab.panel` refused outside the start directory, and `--host-files`.
- `test_lib.py`: `--lib` (a bundle's `lib/` or the folder itself, after the drive's `lib/`,
  read-only to Python and the web workflow, `..` and links inside it, an image drive, a reload).
- `test_board_epaper.py`: a board file's `[board] display = "epaper ..."` (board.DISPLAY an
  EPaperDisplay: `Refresh too soon`, `time_to_refresh`, busy, the panel's picture, DISPLAY in
  the API; the window without it; wrong lines).
- `test_folder.py`: the directory drive (defaults, auto-reload on host edits, read-only Python
  and `storage.remount`, `os` functions and their errors, imports, `storage.map_file`,
  settings.toml, the web workflow on 127.0.0.1 only and on the network with `--web-host 0.0.0.0`
  (skipped without a network address), reset).
- `test_image.py`: the FAT image drive (`DEMO_IMAGE=path.img` also boots an existing image).
- `test_nvm.py`: `microcontroller.nvm` in `CIRCUITPY.nvm` beside the drive or `--nvm PATH`:
  0xFF when new, kept for the next process, not on the drive.
- `test_erase.py`: `storage.erase_filesystem()` leaves a directory alone.
- `test_ble.py`: Bluetooth LE: `_bleio`'s adapter, `--ble`, the virtual controller and the phone
  of the control API and cpapi; `CIRCUITPY_TEST_BLE_FAULT=no-public-address` gives the virtual
  controller no public address, as Zephyr's on an nRF, `=small-buffers` ACL buffers of 27 bytes;
  `CIRCUITPY_LIB` (or `frozen/Adafruit_CircuitPython_BLE` fetched) gives it `adafruit_ble`.
- `test_ble_smp.py`: pairing (Just Works, LE Legacy and LE Secure Connections), bonds and
  `CIRCUITPY.bonds`, encryption, with cpapi's phone; the crypto on the Bluetooth Core's sample
  data and RFC 4493's; `CIRCUITPY_TEST_BLE_FAULT=no-sc` leaves the host without P-256,
  `no-static-address` gives the virtual controller neither a public
  nor a static address; `CIRCUITPY_LIB` with `adafruit_ble` adds an HID keyboard.
- `test_ble_workflow.py`: the BLE workflow (`--ble-workflow`): its advertisement and services,
  the file transfer on a folder and an image, reloads that keep the phone connected, BLE serial,
  discovery, pairing through cpapi's phone and what a bond changes (private advertising from an
  RPA, new centrals refused outside discovery, the subscriptions back).
- `test_code.py`: `--code FILE` runs a file of the drive in place of `code.py`, from its own
  directory, every run; `cpapi run --code`.
- `test_record.py`: `--record`, a video of the display with the sound, read back with ffmpeg:
  the colours at their times and the tone where it played, in fast and real time, a long sleep in
  fast time, a board file's display as a GIF, `cpapi run --record`; without ffmpeg only the
  refusal to start (status 2).
- `test_lvgl.py`: the `make LVGL=1` build (skips on others): board.DISPLAY, an ST7789, two
  displays at once and reloads, picodvi at 8 bits, a 1-bit display; what does not work yet (the LVGL
  core or the lab's glue) is a SKIP line, a PASS once it does.
- `test_closed_file.py`: a closed file on a directory drive fails as on FAT, and a refresh survives it.
- `test_dap.py`: the debugger over the Debug Adapter Protocol, like an editor: first what the
  debug port refuses (an HTTP POST, other headers, requests before `initialize` or `launch`, a
  wrong token, broken framing) and the token printed when none is given; then breakpoints,
  stack, scopes, locals, evaluate, step into a library file, step out, step over, Stop, the
  reconnect after a saved file, and the report of an exception that ended `code.py`; then
  conditions, hit counts, logpoints, a moved and an unverified breakpoint, one in `lib/`,
  expanding dicts, lists and objects, step over a call, the uncaught and raised exception
  filters with `exceptionInfo`, pause in a sleeping loop, disconnect and terminate.
- `test_board_option.py`: `--board`: an unknown name, the virtual board's names, `busio` refusing
  to construct without an FT232H.
- `test_ft232h.py`: real pins through an FT232H; skips without one. Tiers by what is wired:
  always (the board, inputs, outputs, `Pull.DOWN`, reloads and resets, a second program refused),
  `FT232H_LOOP=D4,D5` (a wire between two pins), `FT232H_SPI_LOOP=1` (D1 tied to D2, as the
  board's I2C switch does), `FT232H_BME280=0x76` (a BME280 on SCL/SDA, read with
  `adafruit_bme280` fetched by pip into `libcache/` beside the script).
- `test_mcp2221.py`: real pins through an MCP2221A; skips without one. Always: the board, `digitalio`
  refusing the bus pins, pulls and open drain, outputs, reloads and resets, a second program
  refused, SPI refused, an absent I2C address, a clean second run after `analogio`;
  `MCP2221_LOOP=G2,G3` (digital loopback, `AnalogIn` following the driven pin, `AnalogOut` read
  back); `MCP2221_UART_LOOP=1` (TX wired to RX: `busio.UART` and `board.UART()` on the chip's own
  serial port); `MCP2221_PCF8523=0x68` (a PCF8523 clock on the chip's bus, e.g. on STEMMA QT:
  registers, long reads and writes, `adafruit_pcf8523`). Both chip tests check `--trace` too.
- `test_mcp2222.py`: real pins through an MCP2222; skips without one. Always: the board's names,
  `digitalio` (refusals, pull-up, read back, IO3 and IO5), a reload and a reset, SPI with `G4` as
  the chip select, I2C to an absent address and its trace. With wires: two GPIO and open drain,
  the UART, SPI loopback; with a PCF8523, write-read, a long read and write and its library.
- `test_uart.py`: `busio.UART` on `--uart` with a socat pseudo-terminal pair (Linux; skips
  without socat): both directions and their trace, a timeout, `in_waiting`, the baud rate, the
  refusals.
- `test_mdns.py`: `mdns` on the computer's network, with raw sockets: a program's service asked
  for (PTR, SRV, TXT, A) and found by a second program, the goodbye at a reload, `--mdns off` and
  `[board] mdns` sending nothing, the boards' errors, the web workflow's `_circuitpython._tcp`.

`tools/survey_learning_guides.py` is not a test: it runs Learning Guide programs and counts how
many work on the port.

The scripts were written on Linux; on Windows they run with Python for Windows against the
`.exe`, minus the Linux-only memory-map checks. A reset on
Windows starts a child process and waits for it, so a crash at start-up once nested 947
processes and the machine ran out of memory: run a new build with a process limit or a watchful
eye, and when killing leftovers never match the program by a substring that the test's own
command line contains.
