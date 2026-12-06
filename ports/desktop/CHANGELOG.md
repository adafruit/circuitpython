# Changelog

## Unreleased (1.0)

Built on CircuitPython 11.0.0. 1.0 freezes the lab's interfaces: the command line, the board
file, the panel's language, the `lab` module, the control API, `cpapi`, the MCP server and the
trace. Nothing renamed below keeps its old name; a script that uses one needs the new one.

### Pico bridge protocol

- The program takes a bridge of protocol version 3 (`PB_VERSION_OLDEST`) or newer, no longer
  exactly its own version. What a bridge has comes from HELLO's capability bits (`PB_CAP_*`): a
  module the bridge's firmware lacks raises `NotImplementedError` asking for the new
  `pico-bridge-<board>.uf2`, and the bridge stays usable. A newer bridge only adds commands and
  capability bits.

### Control API, cpapi and the MCP server

- `GET /api/info`: new `api_version` (1); `board_file` (the first file only) -> `board_files`
  (every `--board-file`, in order).
- A time to wait is `timeout_ms` everywhere in the HTTP API, and `wait` is always a text:
  `/api/console` and `/api/trace` `timeout=MS` -> `timeout_ms=MS`; `/api/ble/events`,
  `/api/ble/att` and `/api/ble/smp` `wait=MS` -> `timeout_ms=MS`. `cpapi` and MCP keep seconds.
- `/api/state` part fields as `lab.parts` names them: button `on` -> `pressed`, touch pad `on` ->
  `touched`, LED `on` -> `value`, LED and PWM `colour` -> `color`, speaker `sample_rate` ->
  `rate`, mic `value` -> `level`, mic source `"host"` -> `"mic"`, CC `cc` -> `number`; new
  `pin_name` (the board's name of the pin) beside `pin`.
- `/api/ble` and `/api/state` BLE workflow state `discovery` -> `discover` (as `--ble-workflow
  discover` and `POST /api/ble/discover`).
- `GET /api/ble/crypto` -> `GET /api/ble/test-crypto`, marked test-only.
- `cpapi`: `Board.tap(x, y)` -> `Board.touch_tap(x, y)` (the panel's `tap` is a MIDI note);
  new `cpapi.API_VERSION`; `Board.launch` takes a list of board files and `profile`, `heap_kb`,
  `sockets`.
- MCP: server name `circuitpython` -> `cp-desktop-lab`, `serverInfo.version` `"1.0"` -> the API
  version (`"1"`); `panel`'s argument `commands` -> `lines`; `launch`'s `board_file` takes a list;
  `launch`'s `sockets` minimum 0 -> 1 (the command line refuses 0).
