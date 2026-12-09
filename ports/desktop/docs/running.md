# Running the lab

[All pages](../README.md)

## Run

```
build-linux/circuitpython [OPTION]...
```

`--help` lists every option. An option's value follows it (`--board ft232h`) or joins it with `=`
(`--board=ft232h`); a size takes `K`, `M` or `G` (`--heap 512K`, `--ram 64M`), and without one is
in the option's unit (`--ram` and `--drive-size` MB, `--heap` KB). A wrong option or value stops
the start with a line that names it, exit status 2.

`--board` is `virtual` (the default: the window, the keyboard and game controllers as buttons),
`ft232h`, `mcp2221`, `mcp2222` or `pico` (real pins through that chip or board on USB; `pico=SERIAL`
picks one of several), or `gpiochip` (this computer's own GPIO, as on a Raspberry Pi); see [Real pins](real-pins.md).
`--list-boards` lists them and whether each one's adapter is plugged in, and `--list-usb
VID:PID:IF` the serial ports of a USB device's interface with their serial numbers.

The heap may take all of `--ram` (16 MB), far more than a board has. `--profile NAME` lets it grow
only as large as a board's, so a program runs out of memory where it would there: `rp2040`
(a PicoPad), `samd51` (a PyBadge), `esp32s3` (a Feather ESP32-S3 TFT, 2 MB PSRAM) and `rp2350`
(a Fruit Jam, 8 MB PSRAM), each set so that as many 4 KB buffers fit as at the board's REPL.
Pointers are 8 bytes here, so small objects (lists, dicts, instances) take up to twice the room;
the i386 program has the board's object sizes. `--heap SIZE` sets the limit directly.

A profile limits the sockets too: `rp2040`, `esp32s3` and `rp2350` let the program open 8 at
once, as their ports do, and the ninth raises `RuntimeError: Out of sockets`; `--sockets N` sets
the limit directly. Without either the program opens as many as it likes.

CIRCUITPY is a directory, `./CIRCUITPY` by default. A missing directory is created on first start
with what a blank board has: `code.py`, `settings.toml` and `lib/`. Edit the files with any editor
or copy a project in, and `code.py` reloads after each change, as when a computer saves to a
board's drive. Hidden files such as editor swap files and `.git` do not trigger a reload.

Python sees the directory read-only, as on a board whose drive is connected to a computer.
`storage.remount("/", readonly=False)` in `boot.py` gives it to Python instead: Python can write,
and host edits stop reloading `code.py`. Unlike FAT, file names are case-sensitive, and
`storage.erase_filesystem()` leaves the directory as it is. `storage.map_file()` maps a file of
the directory straight into memory.

The directory is the program's whole filesystem, as the drive is a board's: `open("/../x")`,
`../x` from the top and a link that leads out of the directory raise `OSError` (ENOENT), so an
example or a library from the internet cannot read or write your other files.
`lab.screenshot(path)` and `lab.panel("dump NAME PATH")` write a picture (`.png`/`.bmp`, `.ppm`)
in the directory the lab started in, under a relative path without `..`. `--host-files` lifts
all of this, as before 1.0 (a `lib/` that is a link to a folder elsewhere needs it; `--lib`
below keeps the edge). What you pass on the command line (`--trace`, `--record`, `--ble-log`
...), a playbook and the control API are yours and take any path.

`--lib DIR` imports from a folder outside the drive, such as an unpacked library bundle, so the
drive holds only the program and many drives share one copy. DIR is the folder of libraries
or a bundle's top folder with `lib/` inside. Python sees it read-only at `/.lablib`, last on
`sys.path`: a library on the drive's own `lib/` wins, as `/lib` does on a board, and the drive's
edge holds as before (`..` and links stay inside DIR). An `.mpy` bundle must match the lab's
CircuitPython version; the `.py` bundle works with any. The drive's free space does not count
the libraries, so check on the board whether a project fits.

On Windows the drive is `.\CIRCUITPY` by default and any path works, `C:\Users\me\game` as well
as a relative one.

`--code FILE` runs a file of the drive in place of `code.py`, `--code games/snake.py`, from its
own directory (its imports and `open()` find what lies beside it), every run of the process: after
a reload, after it ends and after Ctrl-D, as `supervisor.set_next_code_file()` with every sticky
option. A file that is not on the drive stops the start; a program that calls
`supervisor.set_next_code_file()` itself has the last word.

`--drive` can also name a FAT image file. A missing path ending in `.img` becomes a new image of
`--drive-size` MB, formatted like a blank board. The host reads and writes an image with mtools or
a loop mount, but only while CircuitPython is not running:

```
mcopy -i CIRCUITPY.img -o code.py ::code.py
mcopy -i CIRCUITPY.img -s -o mygame/* ::/
```

`microcontroller.nvm` is 4 KB, as on a raspberrypi board, kept in a file beside the drive and not
on it, as a board keeps it in flash outside CIRCUITPY: `CIRCUITPY.nvm` for `CIRCUITPY` (or
`CIRCUITPY.img`), or `--nvm PATH`. A new one reads `0xFF`, as erased flash does; each write is in
the file when it returns, so the next process, a reset or another run of the same drive reads it.

The console works as on a board: Ctrl-C interrupts, Ctrl-D reloads, any key enters the REPL.
Ctrl-\, closing the window or `lab.exit()` (from code or the REPL, with an optional exit
status) ends the program. `microcontroller.reset()` restarts the process, and a
crash restarts it in safe mode with a backtrace on stderr; `addr2line -f -e
build-linux/circuitpython 0x...` turns its `circuitpython(+0x...)` lines into function names. A
second crash right after such a restart ends the program instead. On Windows a reset starts a new
process and the old one waits for it, so after sixteen resets in a row the program ends.

A desktop runs Python a hundred times faster than a microcontroller, and a virtual sensor answers
at once. A program that relies on its board's slowness for its pace runs too fast: a loop without
`time.sleep()` that plots a sensor (the CLUE's sensor plotter) samples every few microseconds and
draws a flat line. Such a program needs the sleep it should have had on the board too.

## Display, buttons and sound

`supervisor.runtime.display` is a `framebufferio.FramebufferDisplay` over an `sdl.Framebuffer`
(`board.DISPLAY` is the same object, for older code), so the console appears on screen and
`displayio`, `terminalio` and `picogame` draw into it. SDL2 picks the window system on a desktop
and KMS/DRM or fbdev on a handheld. `settings.toml` sets it up:

| key | default | meaning |
|---|---|---|
| `CIRCUITPY_DISPLAY_WIDTH`, `CIRCUITPY_DISPLAY_HEIGHT` | 320, 240 | the picture in pixels |
| `CIRCUITPY_DISPLAY_SCALE` | 2 | window size as a multiple of the picture |
| `CIRCUITPY_DISPLAY_FULLSCREEN` | false | fill the screen, whole-pixel scaling |
| `CIRCUITPY_DISPLAY_ROTATION` | 0 | 0, 90, 180 or 270 |

The virtual board is neutral: `board.GPIO0` to `board.GPIO27`, the buses and the display, no
buttons. A board file brings a real board's names and buttons. `--board-file
boards/files/picopad.toml` gives it the PicoPad's, `board.SW_UP` to `board.SW_MENU`, low while
pressed, so `keypad.Keys` and code written for the PicoPad work unchanged. A gamepad's buttons
follow a game controller, which is how SDL reports a handheld's own buttons, or the keyboard:

| button | key | button | key |
|---|---|---|---|
| UP, DOWN, LEFT, RIGHT | arrows | START | Enter |
| A, B | Z, X | SELECT | Backspace |
| X, Y | A, S | L, R | Q, W |
| MENU | Esc | | |

A `[gamepad]` section in a [board file](board-panel.md) puts a button on a pin and shows the gamepad on
the board panel as the PicoPad's face, the D-pad, SELECT and START, Y X over B A, to click, each
with its key. `keys=` gives a button keys of its own, by their SDL names, in place of its
defaults (a key named leaves the button it had). A button the section does not name is not
there:

```
[pins]
SW_A = "GPIO4"
SW_UP = "GPIO0"
[gamepad]
A = "pin=SW_A keys=Space, Z"
UP = "pin=SW_UP"
```

A button without `pin=` is for a `[shiftreg]` to read. A single button that is not a handheld's
takes a key in `[button]`: `BUTTON = "key=Z"`. The keys work in the panel's window as in the
display's. `examples/gamepad` flies a ship with them, and `examples/picogame` the same ship in
`picogame`, with a flame and sparks.

`audioio.AudioOut(board.SPEAKER)` plays through SDL2 audio: samples, `audiomixer` and `synthio`.

F12 or `kill -USR1` saves a screenshot, `screenshot-NNN.bmp` or the file named by
`CIRCUITPY_SCREENSHOT`. The program saves one with `lab.screenshot()`.

## Network

The host's network is a network interface like `wifi.radio`:

```
import hostnetwork, socketpool, ssl
pool = socketpool.SocketPool(hostnetwork.HostNetwork())
context = ssl.create_default_context()     # for adafruit_requests and other TLS code
```

TCP, UDP, DNS and TLS with the usual root certificates work. An accepted socket starts
non-blocking, as on the ESP32 port.

With `CIRCUITPY_WEB_API_PASSWORD` in `settings.toml` the web workflow serves the drive, the
serial console and the file editor at `http://127.0.0.1:8080` when
`CIRCUITPY_WEB_API_PORT = 8080` is set too (port 80 needs root). It listens on 127.0.0.1 only,
so a browser on this computer reaches it and nothing else does. `--web-host 0.0.0.0` (or one
address of the computer) puts it on the network, as a board on Wi-Fi is. Then the password gives
whatever `code.py` can do: anyone who has it saves a `code.py` that runs at once, with the drive's
files and the network as this computer, and with `--host-files` with all your files. The password
crosses the network in clear text (HTTP Basic), so use this only on a network you trust.

## Sleep and the watchdog

`alarm` sleeps as a board does. `alarm.light_sleep_until_alarms()` waits in the program for a
`TimeAlarm` or a `PinAlarm` (a button on the panel, a key, a pin of a USB adapter) and returns the
one that fired. `alarm.exit_and_deep_sleep_until_alarms()` ends the program; the process waits,
and when an alarm fires starts again from `boot.py`, `alarm.wake_alarm` telling which,
`alarm.sleep_memory` kept and `microcontroller.cpu.reset_reason` `DEEP_SLEEP_ALARM`. A key on the
console during a deep sleep is the reset button: the board starts again with no wake alarm. With
`--fast-time` a sleep with only time alarms is over at once.

`microcontroller.watchdog` counts on the program's clock: in `WatchDogMode.RAISE` a program that
stops feeding it gets `watchdog.WatchDogTimeout`, in `RESET` the board resets.

## Without a screen

`SDL_VIDEODRIVER=dummy` runs without a display and `SDL_AUDIODRIVER=disk` writes the sound to a
file. `--playbook FILE` drives a program headless with panel lines, waits and checks (see
[The playbook](automation.md#the-playbook)). `CIRCUITPY_TEST_KEYS` (test-only, for the lab's own tests, not a
stable interface) names a file or FIFO of panel lines and `sleep MS` (real time) played once a
window opens.

## Recording the sound

`--audio-capture` (`audio_capture=True` in `cpapi`'s `launch`, in the MCP `launch` too) keeps
what `AudioOut`, `I2SOut` and `PWMAudioOut` play, as 16-bit samples, one recording per output
pin; `POST /api/audio/start` clears them and records from then on. `audio()` in `cpapi` gives a
`Recording` per output: `samples`, `rate`, `channels`, `seconds`, `peak()` and `rms()` (0 to 1),
`frequency()` of a tone, `silences(min_ms, level)` (gaps and drop-outs), `underruns` (the output
ran dry with more to play, in real time) and `save(path)` as WAV; each takes a `start` and an
`end` in seconds. With `--fast-time` the recording is what the program's clock played, made
as fast as the computer allows: a looped sample is kept whole, not skipped as when silent.
`audiocore.get_buffer()` and `reset_buffer()` are there too, as in the unix coverage build.
`tests/test_audio_capture.py` checks a tone's frequency, length and level and a gap.

## Recording a video

`--record FILE` makes a video of what the display shows, with the sound of the audio outputs:
`.mp4` (and `.mkv`, `.mov`: H.264 and AAC), `.webm` (VP9 and Opus) or `.gif` (no sound). It is
`record=` in `cpapi`'s `launch` and in the MCP `launch`, and `--record` for `cpapi.py run`, whose
`--display` is then the display recorded. ffmpeg encodes it and is needed: the program looks for
it at the start (`--ffmpeg PATH`, else `CIRCUITPY_FFMPEG`, else `ffmpeg` in `PATH`) and ends
with status 2 when there is none.

The video runs on the program's clock, from the program's start to its end, 30 frames a second
(`--record-fps N`): each frame is the display as it was at its time, and the sound is put at the
time it plays. With `--fast-time` a ten-minute wait is ten minutes of video, made in seconds,
and the program's clock is not slowed by the encoding. `--record-display NAME` records a board
file's display (`TFT`, `OLED`) instead of `board.DISPLAY`; the video keeps the size the display
had when it first showed, each pixel `--record-scale N` times larger (default: whole pixels to
about 480 high, 240x240 becomes 480x480). An off display is black, and `board.DISPLAY` dims with
its `brightness`. The frames go to ffmpeg as they come; at the end ffmpeg adds the sound, so the
file is there once the program has ended (`close()` in `cpapi` waits for it). Beside it while
recording are `FILE.part.mkv` and `FILE.part.pcm`. After `microcontroller.reset()` the next
process records into `FILE-2.mp4`, and after a hard fault the video up to it stays in
`FILE.part.mkv`. Only the display is recorded, not the board panel (its NeoPixels and parts).
`tests/test_record.py` reads a video back with ffmpeg: its colours at their times, the tone where
it played, and a long sleep in fast time.

Next: [The board panel](board-panel.md) · [Real pins](real-pins.md) · [Debugging](debugging.md)
