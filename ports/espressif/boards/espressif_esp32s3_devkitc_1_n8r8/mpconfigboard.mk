USB_VID = 0x303A
USB_PID = 0x7003
USB_PRODUCT = "ESP32-S3-DevKitC-1-N8R8"
USB_MANUFACTURER = "Espressif"

IDF_TARGET = esp32s3

CIRCUITPY_ESP_FLASH_SIZE = 8MB
CIRCUITPY_ESP_FLASH_MODE = qio
CIRCUITPY_ESP_FLASH_FREQ = 80m

CIRCUITPY_ESP_PSRAM_SIZE = 8MB
CIRCUITPY_ESP_PSRAM_MODE = opi
CIRCUITPY_ESP_PSRAM_FREQ = 80m

# USB host on the native USB port, selected at startup from boot.py (device mode stays the default).
CIRCUITPY_USB_HOST = 1
# No MAX3421E on this board: with it enabled, usb_host.Port() panics in hcd_init (see espressif_esp32s3_usb_otg_n8).
CIRCUITPY_MAX3421E = 0
