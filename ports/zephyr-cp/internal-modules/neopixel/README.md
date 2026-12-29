# neopixel

A Zephyr module that transmits NeoPixel (WS2812-style) LED data on a pin
chosen at runtime. Callers hand it pixel bytes in the strip's byte order and
a package pin, which they must not hold claimed during the call; the SoC
implementation picks the transmit hardware per call and allocates it, with
the pin, from the [iobroker](../iobroker/README.md) module for the duration
of the transfer. On nRF that is a PWM instance's DMA sequence playback, with
a bit-bang fallback when every instance is busy or none can
reach the pin (nRF54L PWMs drive only their own power domain's pads),
except where the CPU's GPIO access is too slow to bit-bang (nRF54L P0, whose
pins raise `ValueError`). On CH32V the waveform is bit-banged through
the GPIO port's atomic set/reset registers, timed by SysTick with interrupts
locked; on CH32V4x7 PA15 the ARGB peripheral generates it instead, fed
by DMA.
Native_sim transmits through `gpio_emul`, using time-scaled pulses
(1 us high for zero, 2 us for one, and a 3 us bit period) because its
busy-wait clock has microsecond resolution. Tests decode the GPIO Perfetto
trace.

## Status

Implemented for nRF and WCH CH32V SoCs, with a time-scaled native_sim
emulator for tests. On other SoCs the module compiles but `neopixel_send()`
returns `-ENOSYS`.

## Source layout

```
include/neopixel/neopixel.h    # public API
src/
  neopixel.c                   # -ENOSYS stubs when no SoC implementation
  neopixel_bitbang.h           # shared MSB-first waveform and retry loop
  emul/
    neopixel_emul.c            # native_sim time-scaled gpio_emul bit-bang
  nordic/
    nrf/
      neopixel_nrf.c           # PWM sequence playback + bit-bang fallback
  wch/
    ch32v/
      neopixel_ch32v.c         # SysTick-timed GPIO bit-bang + V4x7 ARGB on PA15
```

Each vendor adds a `src/<vendor>/<soc>/` directory with an implementation of
`neopixel_send()`, its `NEOPIXEL_PATTERN_BUFFER_SIZE()` formula in the public
header when it needs a pattern buffer, a corresponding source line in
`CMakeLists.txt`, and its platform symbol in `CONFIG_NEOPIXEL`'s `depends on`
list in `Kconfig`. When that symbol is disabled, only the `-ENOSYS` stub is
built.

The three bit-bang implementations share `neopixel_bitbang.h`. It provides the
MSB-first data loop, zero/one pulse selection, GPIO error handling and optional
preemption retries. Each platform supplies GPIO set/clear, delay and counter
operations as macros, so direct register stores and timer reads still inline on
hardware; there are no runtime callback calls in the timing loop.

## Enabling

The module is registered by the CircuitPython Zephyr application
(`ports/zephyr-cp/CMakeLists.txt`) via `ZEPHYR_EXTRA_MODULES`, so it works
without west manifest changes. The `CONFIG_NEOPIXEL` dependency list in this
module's `Kconfig` defines every supported platform; the CircuitPython build
uses that symbol to provide `neopixel_write`, without a second platform list in
`zephyr2cp.py`. The module depends on iobroker for peripheral allocation and
package pin resolution.

## Public API

See `include/neopixel/neopixel.h`. `NEOPIXEL_PATTERN_BUFFER_SIZE()` tells the
caller how large a pattern buffer (the waveform built from the pixel bytes) a
transfer of a given length needs, as a constant expression, so the caller
decides where that memory lives; `neopixel_send()` transmits. The caller
configures the pin as an output driving low before the call and paces
successive calls so that the strip's reset (latch) period elapses between
them.
