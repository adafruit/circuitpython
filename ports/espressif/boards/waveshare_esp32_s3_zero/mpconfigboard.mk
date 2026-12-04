USB_VID = 0x303a
USB_PID = 0x81B4
USB_PRODUCT = "Waveshare ESP32-S3-Zero"
USB_MANUFACTURER = "Waveshare Electronics"

IDF_TARGET = esp32s3

CIRCUITPY_ESP_FLASH_MODE = qio
CIRCUITPY_ESP_FLASH_FREQ = 80m
CIRCUITPY_ESP_FLASH_SIZE = 4MB

CIRCUITPY_ESP_PSRAM_SIZE = 2MB
CIRCUITPY_ESP_PSRAM_MODE = qio
CIRCUITPY_ESP_PSRAM_FREQ = 80m

# Include these Python libraries in firmware.
FROZEN_MPY_DIRS += $(TOP)/frozen/Adafruit_CircuitPython_NeoPixel

# USB host on the native USB port, selected at startup from boot.py (device mode stays the default).
CIRCUITPY_USB_HOST = 1
# No MAX3421E on this board: with it enabled, usb_host.Port() panics in hcd_init (see espressif_esp32s3_usb_otg_n8).
CIRCUITPY_MAX3421E = 0
