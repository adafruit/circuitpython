# Debugging

[All pages](../README.md)

## Debugging

`--debug [PORT]` loads the debug adapter (`debugadapter.py` beside the program) into the VM
before `code.py` and waits for an editor speaking the Debug Adapter Protocol on
`127.0.0.1:PORT` (default 5678). Then `code.py` runs under `sys.settrace`: breakpoints in
`code.py` and in `lib/*.py`, step into, over and out, the call stack, the local and global
variables of each frame, and expressions evaluated in a frame. The display keeps running in its
window while the program is stopped. `vscode/` is the VS Code extension: it starts the program
in a terminal and connects the editor (see `vscode/README.md`; it is CP Desktop Lab in the Visual
Studio Marketplace). Any other DAP client attaches the same way.

The debug port runs any code an editor sends it (a breakpoint condition is Python), so it takes
requests only from an editor that knows the program's token. Start the program with
`CIRCUITPY_DEBUG_TOKEN` in its environment (the VS Code extension does this for its launches),
or let it make one: it prints `circuitpython: debug port 5678 token 3f9a...` on stderr. The
editor's `launch` or `attach` request carries the token in its arguments as `"token"`, or
better as `"tokenProof"`: the hex SHA-256 of the `circuitpythonNonce` in the `initialize`
response followed by the token, which tells a program listening on the port in its place
nothing (the extension sends only this). A
connection must start with `initialize`, then `launch` or `attach`; anything else, a wrong token,
and anything but DAP's `Content-Length` framing (an HTTP request from a web page) close the
connection, and the program keeps waiting for the editor.

Breakpoints take a condition (`count > 3`), a hit count (`5` stops at the fifth hit, also
`>= 5` and `% 5`; counted only when the condition holds) and a log message (`count is
{count}`, written to the Debug Console instead of stopping). A condition that raises stops there
and says why once, as debugpy does. A breakpoint on a blank or comment line moves to the next line
with code; one after the last line is unverified. Lines are checked by compiling the file in the
program; a `.mpy` or a file that does not compile keeps its breakpoints where they were set.

Exception breakpoints:
- **Uncaught Exceptions** (on by default) stops where an exception is raised that no `except`
  clause of that frame or its callers covers, with its frames and variables, before `code.py`
  ends; after Continue it also goes to the Problems panel. A `with` or `finally` block does not
  count as catching. An `except` clause for another type does: the stop then comes where the
  exception leaves that clause, in that frame. An exception that C code catches (`hasattr()` on a
  property that raises, `getattr(x, name, default)`) stops although nothing in Python catches
  it; `StopIteration` never stops.
- **Raised Exceptions** (off by default) stops where any exception is raised, caught or not.

Either stops once per exception, not again in each frame it leaves, and shows its type and
message. MicroPython traces only `Exception` subclasses, so `KeyboardInterrupt`, `SystemExit`
and a reload never stop.

Pause stops at the next line Python runs: in `time.sleep(5)` that is when the sleep ends, as it
is in C code that does not return. Requests while the program runs (pause, new breakpoints) are
read every 50 ms of running Python. Disconnect lets the program run on without the debugger;
Stop reloads it, and it waits for the editor again.

A program under the debugger runs about three times slower. Python files compiled from source
show their locals; a `.mpy` keeps no variable names. After a reload (a file saved on the drive)
the program waits for the editor again.

## Bugs in the core: the debug and 32-bit packages

Besides the usual packages, stripped, a release has:

| package | what it is for |
|---|---|
| `circuitpython-linux-x86_64-debug`, `-aarch64-debug`, `-i386-debug`, `-macos-arm64-debug`, `-windows-x64-debug` | the same programs with their symbols |
| `circuitpython-linux-i386` | 32-bit, as the MCUs are: `size_t`, pointers and `mp_int_t` the width the shared code was written for |

A crash in the core prints `hard fault`, the command that reads its backtrace and the program's
addresses (others, in libc or a DLL, marked `outside the program`), then the program goes on in
safe mode, as a board does:

```
circuitpython: hard fault, signal 11; backtrace for addr2line -f -e circuitpython:
  0x7f3c1a242520 (outside the program)
  0x1129e5
  0x12ef7e
  addr2line -f -e /home/me/circuitpython 0x1129e5 0x12ef7e
```

On Linux the last line is that command for this program, to paste. The debug package's program
turns the addresses into functions, files and lines, also those a stripped program of the same
release printed, since the code is the same: `addr2line -f -e circuitpython 0x1129e5 0x12ef7e`
on Linux (with the debug program's path), `llvm-addr2line` (or
`x86_64-w64-mingw32-addr2line`) on Windows, `atos -o circuitpython` on macOS, where the lines are
in `circuitpython.dSYM` beside it.

## Comparing two builds

`python3 tools/cpapi.py ab PROGRAM_A PROGRAM_B CODE` runs CODE `--runs` times (5) on each of two
programs and prints a Markdown table for an issue or a PR: how many runs ended well, in an
exception (the most common one), a hard fault or not in time, the pins left claimed, each run's
outcome and the last line printed. A run that ended well and reported a result with
`lab.result` counts as `passed`, `failed` or `skipped`, with the detail it gave. `--names main,fix` names the columns; `--board-file`,
`--board`, `--wait`, `--timeout`, `--fast-time` and `--code` are as for `run`.
`tools/build-variant.sh NAME CHANGE...` builds the second program: a temporary worktree of
HEAD with the submodules of this checkout linked in, each CHANGE (a commit, a range `A..B`, or
a `.patch`/`.diff` file) applied, the program left in `build-variants/NAME/`. A fix on a branch
of adafruit/circuitpython applies as its commits or `gh pr diff N > fix.diff`:

```
gh pr diff 11808 -R adafruit/circuitpython > fix.diff
ports/desktop/tools/build-variant.sh fix ../../fix.diff
python3 ports/desktop/tools/cpapi.py ab ports/desktop/build-linux/circuitpython \
    ports/desktop/build-variants/fix/circuitpython repro.py --names main,fix
```

Next: [Controlling the program](automation.md) · [Building the lab](building.md)
