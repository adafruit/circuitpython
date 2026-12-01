USB_VID = 0x303A
USB_PID = 0x700B
USB_PRODUCT = "ESP32-S3-USB-OTG-N8"
USB_MANUFACTURER = "Espressif"

IDF_TARGET = esp32s3

CIRCUITPY_ESP_FLASH_MODE = qio
CIRCUITPY_ESP_FLASH_FREQ = 80m
CIRCUITPY_ESP_FLASH_SIZE = 8MB

# USB host on the USB-A socket: create usb_host.Port(board.IO20, board.IO19) in boot.py.
# The MAX3421E host can't be used on this board anyway, and it excludes the native host.
CIRCUITPY_USB_HOST = 1
CIRCUITPY_MAX3421E = 0
