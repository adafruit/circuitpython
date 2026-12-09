# Controlling the program from outside

[All pages](../README.md)

## Controlling the program: --api

`--api [PORT]` opens a local HTTP interface for other programs (an editor, tests, an AI agent's
tools): the console as a stream and as input, code run in the REPL, the board panel's parts, the
displays as PNG and the trace. The default port is 8765; `--api 0` takes a free one. The
program says where on stderr:

```
circuitpython: api http://127.0.0.1:54321/ token 3f9c...
```

Every request carries `Authorization: Bearer TOKEN`. The token is `CIRCUITPY_API_TOKEN` when set
(a program that starts this one chooses it), else a random one. The interface listens on
127.0.0.1 only; `--api-host ADDR` listens elsewhere and needs `CIRCUITPY_API_TOKEN`. A request
naming another `Host`, or a browser's preflight, is refused, so a web page cannot reach it.
`exec` runs any code with the computer's files and network: the token is the key to that.

| endpoint | does |
|---|---|
| `GET /api/info` | `api_version` (this table's version, 1), `version` (CircuitPython's), `machine`, board, `board_files` (a list, in order), `profile`, `heap_limit`, `sockets`, drive, process id, `boot` (new after a reset), `status`: `code.py`, `REPL`, `Done` ...; `fast_time`, `skipped_ms` |
| `GET /api/console?since=N&wait=TEXT&timeout_ms=MS&max=BYTES` | the console's output from offset N; with `wait`, when TEXT has come (`matched`), waiting up to `timeout_ms`; `next` is where to read on; `max` caps the bytes returned (default 64 KB) |
| `POST /api/console` | the body, as typed (Ctrl-C included) |
| `POST /api/interrupt`, `POST /api/reload`, `POST /api/quit` | Ctrl-C; Ctrl-D (stopping code.py first); end the program |
| `POST /api/exec` | `{"code": ..., "timeout_ms": 10000, "interrupt": false}` → `{ok, output, value, error}`; `value` is the repr of an expression, or of the code's last line when that is one |
| `GET /api/state` | the panel's parts, NeoPixels, displays and gamepad buttons, as JSON; a part's fields have the names `lab.parts` gives them (`pressed`, `touched`, `on`, `value`, `color`, `level`, `rate`, `number`), and a part on a pin has `pin` (`GPIOn`) and `pin_name` (the board's name) |
| `POST /api/panel` | panel lines, one a line (`set ENV.temperature 24.5`, `press A`, `turn ENC 2`, `send IR_RX`, `down Z`; [the verbs](board-panel.md#the-panels-lines)), applied before the answer |
| `POST /api/i2c/model` | an I2C model in Python on the virtual bus, as lines: `name ACC`, `address 0x1d`, `channel NAME UNIT MIN MAX INITIAL DECIMALS` (up to 4, `-` for no unit) → `{"id": N}` ([Models in Python](board-panel.md#models-in-python)); the same name and address again keep its values |
| `POST /api/i2c/model/detach?id=N` | pulls it out, as `lab.detach` |
| `POST /api/i2c/serve?ids=0,3` | the body answers the last transfer taken (`{"id", "seq", "data": hex}` for a read, `{"id", "seq"}` for a write, `"nack": true`, `"set": "x=0.5;y=0"` moves its sliders); the answer is the next transfer to one of the models `ids` names (`{"id", "seq", "boot", "op": "read", "len", "values": {...}}` or `"op": "write"` with `"data"`), or 204 after 5 s with none |
| `GET /api/display?name=NAME` | the window (`DISPLAY`), or a board file's display, as PNG |
| `GET /api/trace?since=N&wait=TEXT&timeout_ms=MS&max=BYTES` | the trace, as the console; with or without `--trace` |
| `GET /api/faults` | the fault rules (`rule`, `inside`: set by the run, `hits`, `fired`) and the faults fired in this run |
| `GET /api/claimed` | the pins claimed now, by the board's names |
| `GET /api/heap` | the VM's heap by type: `total`, `used`, `free`, `largest_free`, `types` (`{name: [count, bytes]}`, the largest first; `bytes` for blocks that are no object); `{}` between runs |
| `GET /api/after-run` | what the last run left behind once its VM ended: `result` (what it reported with `lab.result`, or null), `faults_fired`, `leaked_pins`, `outside_heap` and `outside_heap_change` (bytes), `runs` (VMs seen ending), `vm_running` |
| `GET /api/audio`, `POST /api/audio/start`, `/stop` | the recordings of the audio outputs (`pin`, `rate`, `channels`, `frames`, `underruns`, `dropped`, and the first channel's `peak`, `rms`, `frequency`, `silences`); start clears them and records from then on |
| `GET /api/audio/wav?index=N` | a recording as a WAV file |
| `GET /api/ble` | the Bluetooth controller (`virtual`, `serial`, `off`), what is advertised (`data`, `scan_response` in hex, `name`, `connectable`), the address, the connection, whether it is `scanning`; `links`: each connection's `handle`, `peer`, the program's `role` and whether it is `encrypted`; `encrypted` and `key_size` of the first encrypted one; `bonds`, their number for this controller; the BLE workflow's state (`workflow`: `off`, `discover`, `reconnecting`, `connected`, `on`) and `bonded` |
| `POST /api/ble/discover` | the BLE workflow's discovery mode: the lab resets, bonds erased, advertised as `CIRCUITPYxxxx` (409 when the workflow is off) |
| `POST /api/ble/connect`, `/disconnect` | the phone joins what the program advertises, or leaves (409 with a real controller); `{"address": "4a:...", "type": "random"}`: the phone connects from that address; with `{"address": ...}` alone (and `"random"`) a peer of that address does, as a central, or that peer's link ends |
| `POST /api/ble/peer` | a peer in the air: `{"address", "random", "data", "scan_response", "connectable", "rssi"}` (hex data) advertises; `{"address", "advertising": false}` is silent, its link kept; `{"address", "gone": true}` leaves, its link ended |
| `POST /api/ble/l2cap` | an L2CAP frame to the program on any channel: `{"address", "cid", "data"}` (hex) from that peer, from the phone without `"address"` |
| `GET /api/ble/events?since=N&timeout_ms=MS` | what happens in the air, in one order (`next`, `lost`, `events`): `adv` (the program's advertising, on or off), `scan`, `connected` and `disconnected` (`peer`, the program's `role`, `handle`, `reason`), every `l2cap` frame the program sends on any link and channel, the phone's too (`peer`, `cid`, `data`) |
| `POST /api/ble/att` | an ATT PDU from the phone to the program, as hex |
| `GET /api/ble/att?timeout_ms=MS` | the ATT PDUs the program sent the phone since the last call (`pdus`, hex), waiting for the first |
| `POST /api/ble/smp`, `GET /api/ble/smp?timeout_ms=MS` | the same for SMP (pairing, channel 6) |
| `POST /api/ble/encrypt` | `{"ltk": hex, "ediv": N, "rand": hex}`: the phone encrypts its link (with `"address"`, that peer its own); `{"status": 0}`, or 6 (the program has no such key), or 0x3d (another key: the link ends) |
| `GET /api/ble/bonds?keys=1`, `POST /api/ble/bonds/erase` | the bond store (`bonds`: our identity, `role`, the `peer`'s identity; the keys with `keys=1`), and `erase_bonding()`; with a real controller too |
| `GET /api/ble/test-crypto` | test-only, not part of the stable API: the host's `c1`, `s1` and `ah` on the Bluetooth Core's sample data, a self-check for the lab's own tests |

`wait` is always a text to wait for; a time to wait is always `timeout_ms`, in milliseconds, in the
query and in `exec`'s body. The Python client (`cpapi`) and the MCP server take seconds
(`timeout=`). `api_version` goes up when an endpoint, a parameter or a field changes or goes;
`cpapi.API_VERSION` is the version a `cpapi` speaks and the MCP server's `serverInfo.version`.

`exec` types the code into the REPL as one line, so it runs as a person typing would: after
`code.py` has ended, in the REPL's variables, which last from one `exec` to the next. While
`code.py` runs it answers 409 unless `interrupt` is true. `value` is what the REPL would print
for an expression. A running program is the debugger's (`--debug`); a program that wants to be
watched prints, and the console stream has it. `state`, `panel` and `display` exist on the
virtual board. After `microcontroller.reset()` the program listens on the same port with the
same token; a console or trace read that gives the `boot` its offset came from (`&boot=ID`), or an
offset past the end, reads the new run from its start.

`tools/cpapi.py` is a client with no dependencies beyond Python's own library:

```python
from cpapi import Board
with Board.launch("./circuitpython", "CIRCUITPY", board_file="feather.toml") as b:
    b.wait("ready")                     # the console, no sleeping
    b.press("BUTTON_A")
    b.wait("pressed")
    assert b.part("LED")["value"]
    b.set("ENV.temperature", 29.5)
    print(b.eval("6 * 7", interrupt=True))   # '42'
    open("screen.png", "wb").write(b.display())
    p = b.pixels()                      # the same picture as pixels
    print(p.width, p.height, hex(p[10, 20]))     # 320 240 0xff0000
    print(p.count_colors())             # {0xff0000: 76700, 0xffffff: 100}
    print(p.diff(lambda x, y: 0xFF0000 if y < 10 else None))  # [(x, y, here, expected), ...]
```

`pixels(name)` is a `Picture`: `width`, `height`, `rgb` (three bytes a pixel, rows from the
top) and `p[x, y]` as `0xRRGGBB`. `count_colors()` counts the pixels of each colour; `diff()`
lists the pixels that differ from another `Picture` of the same size, or from a function of
`(x, y)` that gives the colour expected there, or `None` where any colour will do.
`Picture.from_png()` reads a saved `display()`.

`python3 tools/cpapi.py run PROGRAM CODE` runs a script once from the command line, with no
Python of one's own: CODE (a `.py` file as `code.py`, or a directory as the drive) headless until
`code.py` ends or `--wait TEXT` comes, its console printed without the terminal's escapes.
`--colors` adds the display's pixels per colour, `--png PATH` saves it, `--runs N` runs `code.py`
N times in one process (Ctrl-D between), `--code FILE` runs a file of a drive directory in
place of `code.py`, `--record FILE` makes a video of the run ([Recording a video](running.md#recording-a-video)), and `--board-file`, `--board`, `--display`, `--fast-time` and `--timeout` are
as above. The exit status is 0; 1 when it did not end in time
or the program ended; 2 after a hard fault, whose backtrace comes last; 3 when `code.py` ended in
an exception; 4 when it reported a fail with `lab.result`; 64 for wrong arguments.

`--wav FILE` records the audio outputs, prints a line per recording and saves the first. After
each run it prints the pins its objects left claimed and, from the second run on, a change of
the memory outside the heap (see "What a run leaves behind" below).

`b.attach_model(model, name=None, address=None, reload=False)` puts an `I2CModel` on the
virtual I2C bus and serves it on a thread; it stays through reloads and is registered again
after a reset (the program then starts once more). `python3 tools/cpapi.py model PORT FILE`
serves the model class in FILE to a running program until Ctrl-C or the program's end
([Models in Python](board-panel.md#models-in-python)).

`tests/test_api.py` and the button and encoder cases of `tests/test_panel.py` use it.

### The lab module

`import lab` is the program's own view of the lab; on a board there is no `lab`, so code for
both imports it in a `try`. `board` has what a board has (pins, buses, `DISPLAY`), and the
lab's own things are here:

- `lab.parts`, `lab.attach`, `lab.detach`, `lab.attached`: parts on the virtual board (see
  [Plugging parts in from Python](board-panel.md#plugging-parts-in-from-python)).
- `lab.panel(*lines)`: panel lines, as `POST /api/panel` and `b.panel()` take them
  (`press A`, `set ENV.temperature 30`, `fault sd.write error once`); a line that is not one raises
  `ValueError`. `lab.fired()`: the faults fired in this run, `(point, action, times)`.
- `lab.result(status, detail="")`: the run's result, `"pass"`, `"fail"` or `"skip"`; a
  later call replaces it. The after-run report has it (`b.result()` in `cpapi`), `cpapi.py run`
  exits 4 on a fail and `ab` counts it. A run that ends in an exception has failed whatever it
  reported.
- `lab.trace(since=0)`: the trace from an offset, and the offset to read on from:
  `(text, next)`. The lines are kept from the first call (from the start with `--api`), so a
  program takes an offset first: `mark = lab.trace()[1]`, then `lab.trace(mark)`.
- `lab.claimed()`, `lab.heap()`, `lab.audio()`, `lab.info()`: the pins claimed now, the heap by
  type (`gc.collect()` first: `lab.heap()["types"]["Point"]` is `[count, bytes]`), the audio
  recordings with their peak, rms, frequency and silences (`--audio-capture`), and the lab
  (board, profile, limits, fast time). Each is the control API's answer (`/api/claimed`,
  `/api/heap`, `/api/audio`, `/api/info`) read as JSON, so the program and `cpapi`
  (`b.claimed()`, `b.heap()`, `b.audio()`, `b.info()`) see the same.
- `lab.screenshot(path=None, display="DISPLAY")`: saves what a display shows now and returns
  the file's path. A path ending in `.png` is a PNG, `.bmp` a BMP; without a path it is
  `screenshot-NNN.bmp`, as F12 names it. The path is relative to the directory the lab started
  in and stays in it: an absolute path, `..` or another ending raises `ValueError`
  (`--host-files` takes any path).
  `display` names a board file's display. With `auto_refresh` off, call `refresh()` first.
- `lab.exit(status=0)`: ends the process.

```python
try:
    import lab
except ImportError:
    lab = None
...
if lab:
    lab.result("pass" if ok else "fail", detail)
```

### Faults

A fault is a panel line: at a named point a call fails, on a count, never at random, so a run
repeats exactly and `ab` compares two programs on the same failure.

```
fault POINT ACTION [ARG] [FILTER=VALUE] [after=N] [count=N|once]
fault clear [POINT]
```

| point | actions | filters | what the program sees |
|---|---|---|---|
| `sd.read` | `error`, `timeout` | `block=` | the card's error token, or no data token: sdcardio's `OSError` |
| `sd.write` | `error`, `timeout` | `block=` | the write refused, or the card busy for good (until a new `SDCard` resets it) |
| `i2c` | `nack`, `hold` | `address=` | the address not acknowledged (`ENODEV`), or SDA held low (`ETIMEDOUT`) |
| `wifi.connect` | `fail`, `auth`, `noap` | `ssid=` | `ConnectionError`: `Unknown failure 205` (as a Pico W says it), `Authentication failure`, `No network with that ssid` |
| `wifi.link` | `drop` | | the link gone at the next network call: `wifi.radio.connected` false, open connections reset, lookups fail, until `wifi.radio.connect()` |
| `net.dns` | `fail` | `host=` | `gaierror`, `Name or service not known` |
| `net.socket` | `full` | | `RuntimeError: Out of sockets` |
| `net.connect` | `refuse`, `timeout` | `host=`, `port=` | `OSError` `ECONNREFUSED`; `ETIMEDOUT` after the socket's timeout (10 s without one) |
| `net.send` | `error`, `cut N` | `host=`, `port=` | `OSError` `EIO`; the peer gets N more bytes and then the end, the program `ECONNRESET` |
| `net.recv` | `reset`, `cut N`, `stall` | `host=`, `port=` | `OSError` `ECONNRESET`; N more bytes, then the end (`0`); nothing comes, as from a silent peer, until the socket's timeout |

`after=N` lets the first N matching calls through, `count=N` fires N times (`once`: one),
without either every time; a filter narrows a rule to a block, an address, a network, a host or
a port (the host as the program named it). Rules are checked in the order given, and the first
that fires decides. `net.recv` counts the receives that bring data, `wifi.link` each network
call and each wait inside a receive, the other points their calls. The waits run on the program's clock, so `--fast-time` takes no real time for them.

The network's points act on both of the lab's networks: `wifi` and `socketpool` on the
computer's, and an AirLift's, where nina-fw's answers (a status, a failed start, no socket)
reach the program as `adafruit_esp32spi` raises them. Only the program's TCP sockets meet
`net.send` and `net.recv`; UDP and the web workflow's sockets do not. Rules from the program
(`lab.panel`) end with its run and its `fault clear` clears only those; rules from the API or
the test key script stay, counting on across reloads, until a `fault clear` from outside. Each
firing is in the trace (`FAULT i2c 0x18: nack`), `lab.fired()` and `b.fired()` list this
run's, the after-run report has the last run's (`faults_fired`), `cpapi.py run` prints them and
`ab` adds a row.

Some states are not calls but a part's: `set SD present 0` pulls the board file's SD card out
(it answers nothing) and `set SD present 1` pushes it in again, as a new card; `set EPD busy
stuck` holds an e-paper panel's BUSY from now, `set EPD busy auto` lets it follow the refresh
again.

```python
import lab
lab.panel("fault sd.write error after=3 once")
...                          # the fourth block written fails
print(lab.fired())           # [('sd.write', 'error', 1)]
```

### The playbook

`--playbook FILE` (`playbook=` in `cpapi`'s `launch` and the MCP `launch`, `--playbook` for
`cpapi.py run` and `ab`) drives a run from outside without a line of Python: panel lines,
faults among them, and four lines of its own.

```
# a comment
sleep MS            the program's time
wait "TEXT" [MS]    until the program prints TEXT (10 s of program time when no MS)
expect "TEXT"       TEXT came since the last wait's match, else the playbook fails here
expect-not "TEXT"   it did not
```

```
wait "connected"
fault i2c nack address=0x44 once
wait "Traceback" 5000
expect "OSError"
```

It plays on the VM thread, on the program's clock: a line after a `wait` applies before the
program's next statement, and `sleep` and `wait` mean the same with `--fast-time`, whose jumps
stop at the playbook's times. It starts from its top at each `code.py` run, `ab`'s and
`--runs`' reloads included, and its faults end with the run. Its outcome joins the run's
result: `pass` when it reached its end, else `fail` with the line and why (`playbook line 4:
"OSError" was not printed`; also when the run ended while it waited). Its fail outranks a pass
the program reported with `lab.result`; its pass is the result when the program reported
none. A program that hangs without sleeping never moves the program's clock, and its run ends
as it does without a playbook: not in time.

### What a run leaves behind

The objects free their pins themselves when a run ends (their finalizers), as on the boards'
ports, which no longer reset every pin. A pin that no object
released stays claimed into the next run, which gets `ValueError: GPIO5 in use` as a board would,
and the program says so on stderr: `still claimed after the run: GPIO5`. `GET /api/after-run`
(`after_run()` in `cpapi`, `after_run` in MCP) has it after each VM: the pins (a display kept
for the terminal keeps its own, which is no leak), the bytes allocated outside the VM's heap and
their change since the VM before. A change that repeats from run to run is memory a board loses
on every reload. `tests/test_after_run.py` makes every kind of object without `deinit()` and
makes them again.

The board's buses, `board.I2C()`, `board.SPI()`, `board.UART()` and `board.STEMMA_I2C()`, stay up
from one run to the next, as on a board since CircuitPython 11: the next run's `board.I2C()`
gets the same bus, ready to use. A later run's `busio.I2C(board.SCL, board.SDA)` finds the pins
taken and gets `ValueError: SCL in use` until a reset (`microcontroller.reset()`) or a new start.
Use `board.I2C()` in every run, or `busio` in every run. The lab says which bus holds the pin,
just before the error:

```
board.I2C() from an earlier run holds SCL: use board.I2C() again, or reset
```

### Fast time

`--fast-time` (`fast_time=True` in `cpapi`, `fast_time` in the MCP `launch`) is for tests of
programs that wait: a game whose enemy takes eight seconds to cross the screen, an animation
slowed down for the eye, a loop that reads a sensor every five seconds. A sleep returns at once
and moves the program's clock on by its length, so the program sees the time it expects and runs
as fast as the computer allows. The test waits for events (console text, a part's state, the
display), not for time; `GET /api/info` says `fast_time` and how much has been skipped.

What skips: `time.sleep`, `asyncio.sleep` and `select.poll` timeouts, every core delay,
`display.refresh(target_frames_per_second=...)`, in `code.py`, `boot.py` and the REPL alike.
`time.monotonic`, `supervisor.ticks_ms`, `time.time`, `rtc.RTC` and a board file's DS3231 all read
the program's clock. Sound is silent but plays by that clock, so `while audio.playing:` ends when
the sample would have; the virtual board's UART timeouts skip too. What does not skip: busy loops
on `time.monotonic()`, socket timeouts, the autoreload delay and the API's own timeouts. Input from the panel, the test key script
(its `sleep MS` included) and the API arrives in the computer's time, so its moment in the game
is not exact. The window shows at most 60 pictures a second of the computer's time; the API's
display picture is always the latest. Output written faster than a test reads it can fall off the
console ring.

Real hardware runs in real time: `--fast-time` is refused on the `ft232h`, `mcp2221`, `mcp2222`,
`pico` and `gpiochip` boards, with `--uart`, with `--ble PORT` and with the computer's microphone
(`[mic]` `"mic"`).

Next: [AI assistants](ai-assistants.md) · [Measuring the RAM of a library](measuring-ram.md)
