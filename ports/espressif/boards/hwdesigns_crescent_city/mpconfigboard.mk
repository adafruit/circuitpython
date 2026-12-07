# HW Designs Crescent City ESP32-S3 OLED dev board (board rev V2.0, also V1.0)
# Module: ESP32-S3-WROOM-1-N8 -- 8 MB quad flash, no PSRAM

# TODO: replace with the PID allocated by espressif/usb-pids before upstreaming.
# 0x303A is Espressif's VID; the PID below is a PLACEHOLDER for local builds only.
USB_VID = 0x303A
USB_PID = 0x8436
USB_PRODUCT = "Crescent City"
USB_MANUFACTURER = "HW Designs"

IDF_TARGET = esp32s3

CIRCUITPY_ESP_FLASH_MODE = qio
CIRCUITPY_ESP_FLASH_FREQ = 80m
CIRCUITPY_ESP_FLASH_SIZE = 8MB

# No PSRAM on the N8 module, so no CIRCUITPY_ESP_PSRAM_* settings.

# Include these Python libraries in firmware (frozen = no RAM cost for bytecode).
# Since 11.0.0 compiled mpy's bytecode runs from flash so no need -- Neopixel for convenience
# The OLED is already set up as board.DISPLAY in board.c, so no SSD1306 driver is needed.
#FROZEN_MPY_DIRS += $(TOP)/frozen/Adafruit_CircuitPython_Display_Text
#FROZEN_MPY_DIRS += $(TOP)/frozen/Adafruit_CircuitPython_Bitmap_Font
#FROZEN_MPY_DIRS += $(TOP)/frozen/Adafruit_CircuitPython_MiniMQTT
#FROZEN_MPY_DIRS += $(TOP)/frozen/Adafruit_CircuitPython_AdafruitIO
#FROZEN_MPY_DIRS += $(TOP)/frozen/Adafruit_CircuitPython_ConnectionManager
#FROZEN_MPY_DIRS += $(TOP)/frozen/Adafruit_CircuitPython_Requests
#FROZEN_MPY_DIRS += $(TOP)/frozen/Adafruit_CircuitPython_NTP
#FROZEN_MPY_DIRS += $(TOP)/frozen/Adafruit_CircuitPython_HDC302x
#FROZEN_MPY_DIRS += $(TOP)/frozen/Adafruit_CircuitPython_SHT4x
#FROZEN_MPY_DIRS += $(TOP)/frozen/Adafruit_CircuitPython_Ticks
#FROZEN_MPY_DIRS += $(TOP)/frozen/Adafruit_CircuitPython_PixelBuf
FROZEN_MPY_DIRS += $(TOP)/frozen/Adafruit_CircuitPython_NeoPixel
#FROZEN_MPY_DIRS += $(TOP)/frozen/Adafruit_CircuitPython_SSD1306
#FROZEN_MPY_DIRS += $(TOP)/frozen/Adafruit_CircuitPython_framebuf
