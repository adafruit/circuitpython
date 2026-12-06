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
