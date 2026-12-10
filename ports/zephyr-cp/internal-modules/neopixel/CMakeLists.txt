# neopixel Zephyr module build.
#
# The core is always compiled so that callers can include
# <neopixel/neopixel.h> and call the module on every SoC. SoC-specific
# transmit implementations are added under src/<vendor>/<soc>/; without one
# the send function reports -ENOSYS.

zephyr_library()
# SoC-agnostic core: -ENOSYS stubs when no SoC implementation is built.
zephyr_library_sources(src/neopixel.c)

# SoC implementations live in src/<vendor>/<soc>/. Build one only when the
# module's Kconfig says NeoPixel is supported and enabled; otherwise the core
# above provides the -ENOSYS stub. The nRF implementation covers every nRF SoC
# with a PWM peripheral, so the <soc> level is the nRF family. The CH32V
# implementation bit-bangs on every WCH CH32V SoC. Other vendors add their own
# directories and a corresponding zephyr_library_sources() line here.
if(CONFIG_NEOPIXEL)
zephyr_library_sources_ifdef(CONFIG_SOC_FAMILY_NORDIC_NRF
  src/nordic/nrf/neopixel_nrf.c
)
zephyr_library_sources_ifdef(CONFIG_SOC_FAMILY_CH32V
  src/wch/ch32v/neopixel_ch32v.c
)
zephyr_library_sources_ifdef(CONFIG_BOARD_NATIVE_SIM
  src/emul/neopixel_emul.c
)
endif()

# Public header.
zephyr_include_directories(include)
