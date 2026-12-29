# SPDX-FileCopyrightText: 2026 Adafruit Industries
#
# SPDX-License-Identifier: MIT
# A board whose DVI display is built at start-up (Fruit Jam, Metro RP2350,
# Feather RP2350), with a monitor attached, CIRCUITPY_PICODVI_ENABLE unset or
# "detect" or "always" in settings.toml, after a hard reset.
# Checks that the built-in display is board.DISPLAY, that it can be made the
# primary display again after it is replaced, and that releasing it frees its
# pins.
#
# By hand, before running this: in the REPL, set
# supervisor.runtime.display = None, then press ctrl-D. The terminal stops
# showing on the monitor, and board.DISPLAY is still truthy in the new REPL.
# supervisor.runtime.display = board.DISPLAY brings the terminal back.
#
# By hand, with no display built: CIRCUITPY_PICODVI_ENABLE = "never", or no
# monitor attached with "detect", or safe mode, then reset. board.DISPLAY is
# falsy, using it raises ValueError, and board.DISPLAY.deinit() does nothing.
import board
import framebufferio
import picodvi
import supervisor

display = board.DISPLAY
assert display, "no built-in display: attach a monitor and do a hard reset"
assert supervisor.runtime.display is display
print("board.DISPLAY", display.width, display.height)

# Clearing the primary display stops the terminal but keeps the display.
supervisor.runtime.display = None
assert display
supervisor.runtime.display = board.DISPLAY
assert supervisor.runtime.display is display

# Releasing it works while it is not the primary display, and repeating it
# does nothing.
supervisor.runtime.display = None
display.deinit()
assert not board.DISPLAY
display.deinit()
try:
    supervisor.runtime.display = board.DISPLAY
    raise AssertionError("released display assigned")
except ValueError:
    pass

# Its pins are free again.
fb = picodvi.Framebuffer(
    320,
    240,
    clk_dp=board.CKP,
    clk_dn=board.CKN,
    red_dp=board.D0P,
    red_dn=board.D0N,
    green_dp=board.D1P,
    green_dn=board.D1N,
    blue_dp=board.D2P,
    blue_dn=board.D2N,
    color_depth=8,
)
supervisor.runtime.display = framebufferio.FramebufferDisplay(fb)
print("board_display ok")
