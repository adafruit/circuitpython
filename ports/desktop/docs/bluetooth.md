# Bluetooth LE

[All pages](../README.md)

## Bluetooth LE

`_bleio` is the HCI host stack the AirLift boards use (`devices/ble_hci`), and `_bleio.adapter` is
there when `code.py` starts, as on a CLUE, so `BLERadio()` code runs unchanged; it is enabled on
first use and stays across reloads. Its controller:

| option | `_bleio.adapter` is |
|---|---|
| (none), `--ble on`, `--ble virtual` | the virtual controller inside the lab |
| `--ble PORT` (`COM48`, `/dev/ttyACM0`) | a real controller on that serial port (H4 over USB CDC) |
| `--ble off` | `None`, as on a board without Bluetooth |

A Pico W or Pico 2 W with the Pico bridge (`pico-bridge-picow.uf2`, `pico-bridge-pico2w.uf2`;
with `--board pico` it needs no `--ble`) or an nRF52840 board with Zephyr's `hci_uart` makes a
controller for `--ble PORT`; [tools/hci-bridge](https://github.com/MakerClassCZ/cp-desktop-lab/blob/desktop/ports/desktop/tools/hci-bridge/README.md) also lists
what to try by hand with real phones and browsers. A board file of a board without Bluetooth says
`[board] ble = "off"`; `--ble` wins over it. AirLift code that builds its own
`_bleio.Adapter(uart=...)` over `--uart` runs with `--ble off` (there is one adapter).
`--fast-time` refuses `--ble PORT`: a real controller keeps real time.

What works: the program as a peripheral (advertising, services, notifications) and as a central
(scanning, connecting, the GATT client), pairing and bonds, and the BLE workflow (files and the
REPL over Bluetooth). The ATT MTU is up to 247 (244 bytes a notification or a write); there are no
long writes. Each drive has its own address (02:dc and a hash of its path; `CIRCUITPY_BLE_ADDRESS`
sets it). The trace shows each step (`BLE ADV`, `SCAN`, `REPORT`, `CONNECT`, `ATT`, `PAIR`,
`ENCRYPTED`, `BOND`, `FT`, `DISCONNECT`), never a key; `--ble-log PATH` writes every HCI packet as
btsnoop, which Wireshark opens (keys included, as a real HCI log has them). The board panel has a
BLE row.

### The phone, and the devices around the program

With the virtual controller a test or an agent plays the other side, through the control API
([`/api/ble`](automation.md#controlling-the-program---api)), `cpapi` or the MCP server. The phone connects to what the program advertises,
as Bluefruit Connect or nRF Connect would:

```python
with cpapi.Board.launch("circuitpython", "CIRCUITPY") as b:
    b.wait("ready")
    print(b.ble.scan())                       # Advertisement(name='CLUE', services=[...])
    p = b.ble.connect()                       # the MTU exchanged
    print(p.services())                       # GAP, GATT and the program's
    p.uart_write(cpapi.bluefruit.color(255, 0, 0))   # a Bluefruit Connect colour packet
    print(p.uart_read(timeout=2))             # what the program wrote to its Nordic UART
    p.write(0x1235, b"on")                    # by UUID; read(), subscribe(), notifications() too
```

For a program that scans and connects, `cpapi.Air` fills the air with devices:
`cpapi.devices` has a heart rate sensor, a Nordic UART device and a beacon, and
`cpapi.Peripheral` makes others (services, characteristics, values, errors). `cpapi.Air(a, b)`
puts two labs on one air, CLUE to CLUE (by hand: `python tools/cpapi.py air 8765 8766` for two
labs started with `--api 8765` and `--api 8766` and the same `CIRCUITPY_API_TOKEN`).

```python
with cpapi.Board.launch("circuitpython", "CIRCUITPY") as b, cpapi.Air(b) as air:
    hrm = air.add(cpapi.devices.heart_rate(bpm=72))   # advertises 0x180D as "HRM"
    b.wait("connected")                       # code.py scans and connects with adafruit_ble
    hrm.beat(80)                              # a measurement the program reads
```

The MCP server has `ble_scan`, `ble_connect`, `ble_services`, `ble_read`, `ble_write`,
`ble_notifications`, `ble_disconnect`, `ble_pair`, `ble_bonds`, `ble_erase_bonds`, and
`ble_device_add`, `ble_device_notify`, `ble_device_written`, `ble_device_remove` for the devices.
`CIRCUITPY_TEST_BLE_FAULT` (test-only, for the lab's own tests, not a stable interface) makes the
virtual controller a different one: `no-public-address`
(as Zephyr's on an nRF), `no-static-address`, `extended` (extended advertising only, as an
nRF52840's) or `small-buffers` (27-byte ACL packets); `no-sc` takes P-256 from the host, which
then pairs as a port without it does: LE Legacy only.

### Pairing and bonds

The program pairs as a CLUE does, "Just Works" (no code to compare or type): with LE Secure
Connections when the phone asks for them (Windows does, and pairs with nothing less), else with
LE Legacy pairing (an iPhone takes either). A characteristic with `Attribute.ENCRYPT_NO_MITM`
needs an encrypted link: a phone is refused (ATT error 0x05) and pairs by itself, so a BLE
keyboard (`adafruit_ble`'s `HIDService`) works. The
program can ask: `connection.pair()` waits until the link is encrypted or raises
`SecurityError`; `pair(bond=False)` keeps nothing; `connection.paired` says whether the link is
encrypted. A bonded phone comes back without pairing again and gets its subscriptions back; if
the program's services changed meanwhile, it is told (Service Changed). As a central the program
does not pair yet: `connection.pair()` raises `NotImplementedError`.

Bonds are kept in `CIRCUITPY.bonds` beside the drive (or `--ble-bonds PATH`), the bytes a board
keeps in flash, for each controller apart; they survive a restart. `_bleio.adapter.erase_bonding()`
forgets them; remove the board on the phone too ("Forget this device"), or its next connection
fails. Not there: numeric comparison and passkeys, so `*_WITH_MITM` attributes stay refused and
`connection.authenticated` is `False`. Secure Connections protect a link from a listener, even
one that heard the pairing; legacy pairing only from a later one. Neither, being Just Works,
protects from a man in the middle.

`cpapi`'s phone pairs as a phone does (`auto_pair=False` shows the bare refusals), with LE Legacy
pairing, or with LE Secure Connections as Windows asks for them (`connect(sc=True)`,
`pair(sc=True)`):

```python
p = b.ble.connect(identity=cpapi.Identity())  # from a resolvable private address of its own
print(p.read(0x2A4B))                         # refused, so it pairs, then reads; or p.pair()
bond = p.bond                                 # the keys and identities exchanged
p.disconnect()
p = b.ble.connect(bond=bond)                  # back from a new address, encrypted at once
print(b.ble.bonds())                          # the program's bond store
```

### The BLE workflow: files and the REPL over Bluetooth

A CLUE without USB lets code.circuitpython.org, Glider or the Adafruit apps edit CIRCUITPY and use
the REPL over Bluetooth. The lab does the same with `--ble-workflow`:

| option | at start |
|---|---|
| `--ble-workflow off` (default) | nothing: the lab behaves as without it, and keeps its bonds |
| `--ble-workflow on` | the workflow's services; no bond: discovery mode (advertised as `CIRCUITPYxxxx` with the 0xFEBB service); bonded: private advertising, from an address only a bonded phone recognises |
| `--ble-workflow discover` | as reset with the boot button held: bonds erased, then discovery mode; once (a later reset boots as `on`) |

The workflow's files and serial service need an encrypted link: a new phone pairs in discovery
mode only; outside it only bonded phones come back (the program's own services pair any phone,
as above). A board file says `[board] ble_workflow = "on"`; the option wins.
`CIRCUITPY_BLE_WORKFLOW = false` in `settings.toml` turns it off as on a board. The panel's BLE row
shows `workflow: discover "CIRCUITPY3a7f"` and has a Discover button; `POST /api/ble/discover` (and
`b.ble.discover()`) does the same: the lab resets into discovery mode. Saving a file from the phone
reloads `code.py` and the phone stays connected, as on a CLUE; a program with services of its own
restarts the stack at its reload, and the phone connects again. The host and the phone can both
edit the drive, with no lock between them: the last one to write wins.

On Windows, pair the board in Settings (Bluetooth > Add device > `CIRC`) before connecting from
code.circuitpython.org in Chrome or Edge: Windows asks the user to confirm a Just Works pairing,
and Web Bluetooth answers no (Pairing Failed 0x0c).

```python
with cpapi.Board.launch("circuitpython", "CIRCUITPY", args=["--ble-workflow", "on"]) as b:
    p = b.ble.connect()                       # pairs at the first refusal
    print(p.files.listdir("/"))               # [FileEntry('code.py', 22), FileEntry('lib/', 0)]
    p.files.write("/code.py", 'print("hi")\n')  # the lab reloads; the phone stays connected
    p.console.write("print(6 * 7)\r")         # the REPL over BLE (Ctrl-C: p.console.interrupt())
    print(p.console.read(timeout=1))
```

`read`, `write`, `delete` (recursive), `mkdir`, `move` and `version` too; a status other than ok
raises `FileTransferError` (`e.status`: `error_no_file`, `error_readonly` ...). The trace shows
each command and answer: `BLE FT <- WRITE /code.py 412 bytes`, `BLE FT -> WRITE_PACING ok 0/412`.
With a real controller and a browser: `--ble COM48 --ble-workflow discover`, then in Chrome at
code.circuitpython.org choose Bluetooth, pick `CIRCUITPYxxxx` and pair when asked.

Next: [Controlling the program](automation.md)
