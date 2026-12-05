# A Bluetooth controller on USB for `--ble PORT`

The desktop port's `_bleio` is the HCI host stack the AirLift boards use. With `--ble PORT` it talks
HCI (H4, as on a UART) to a real Bluetooth controller on a serial port of the computer, so a
program in the lab advertises to and serves a real phone, and every packet is in the trace and,
with `--ble-log PATH`, in a btsnoop file for Wireshark. Two boards make good controllers.

## A Pico W or a Pico 2 W

The Pico bridge (`../pico-bridge`, the release's `pico-bridge-picow.uf2` and
`pico-bridge-pico2w.uf2`) is a Bluetooth controller on its second serial port (CDC 1), next to
the board's pins on the first. With `--board pico` the lab uses it by itself. With any other
board, `--ble PORT` names that second port (the one `--list-usb CAFE:4005:2` prints). The
bridge reaches the Bluetooth core through `ports/raspberrypi/common-hal/_bleio/cyw43_hci.c`,
the code the raspberrypi port's own `_bleio` uses, and its address is the board's own
(28:CD:C1:... on a Raspberry Pi board). How to build it: `../pico-bridge/CMakeLists.txt`.

## An nRF52840 board with Zephyr's `hci_uart`

Zephyr's `samples/bluetooth/hci_uart` is such a controller as it is. For an Adafruit Feather
nRF52840 (or another nRF52840 board with the Adafruit UF2 bootloader and SoftDevice S140 6.1.1):

```
west build -b adafruit_feather_nrf52840/nrf52840/uf2 zephyr/samples/bluetooth/hci_uart \
    -- -DEXTRA_CONF_FILE=$PWD/ports/desktop/tools/hci-bridge/zephyr-nrf52840.conf
```

`zephyr-nrf52840.conf` links the program after the bootloader's MBR and SoftDevice. Without it the
UF2 starts at 0x0, and copying it would overwrite them: check that the UF2's first block is at
0x26000 before copying it to the `FTHR840BOOT` drive. The board is then a serial port named
"Feather HCI bridge" (USB 2FE3:0004). Its controller has no public address: the host takes the
chip's static random one (EC:AC:… on the one tried), the same at every start.

Either way, a board that opens its serial ports itself, such as a board manager, holds the port:
let it go first.

## What to try by hand: real phones, a browser, two radios

The lab's tests play the phone, the devices and the browser on the virtual controller. With real
controllers, before anything else: check that the controller answers LE Long Term Key Request Reply and
sends Encryption Change (`--ble-log` shows them; Zephyr's `hci_uart` has them with
`CONFIG_BT_CTLR_LE_ENC=y`, its default), and note what its Read Local Supported Commands says of
the P-256 commands (LE Secure Connections would need them). Then:

- Windows, Settings, "Add a device", to a program with `adafruit_ble`'s `HIDService` keyboard:
  it pairs, types; sleep and wake the PC; restart the lab; it reconnects without pairing.
- Windows, `bleak`: `await client.pair()`, then a read of an `ENCRYPT_NO_MITM` characteristic.
- An iPhone and an Android phone with the HID program (media keys): pair, use, come back after the
  phone's address changed (15 minutes or more); reload `code.py` with changed services and see
  that the phone discovers again; `erase_bonding()` and what the phone then shows, until it is
  removed there too.
- Central, over the real radio: lab A on a Pico 2 W (`--ble COM48`) as the central, lab B on a
  Feather nRF52840 (`--ble COM50`) as the peripheral, CLUE to CLUE; lab A's scan of the room;
  nRF Connect on a phone as a GATT server (its heart rate example) for the client. Each
  `--ble-log` opens in Wireshark.
- The BLE workflow: `--ble COM48 --ble-workflow discover`, then Chrome at code.circuitpython.org
  (Windows and Linux), Glider on iOS, the Adafruit app on Android: pick `CIRCUITPYxxxx`, pair when
  asked, list the files, open and save `code.py` (the lab reloads, the browser stays connected),
  open the REPL, Ctrl-C a loop, disconnect, restart the lab and reconnect with the bond (private
  advertising), and see that a second, unbonded phone cannot pair until discovery mode.
- An independent client of the file transfer: CPython with Adafruit's `adafruit_ble`,
  `adafruit_ble_file_transfer` and Blinka's `_bleio` over `bleak`, against the lab on a Pico 2 W:
  a listing and a write must match.
