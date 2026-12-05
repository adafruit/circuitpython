// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

// One USB device: CDC 0 (interfaces 0-1) for the fast protocol and, on W boards, CDC 1
// (interfaces 2-3) for Bluetooth. The serial number is the flash's unique ID.

#include <string.h>

#include "pico/unique_id.h"
#include "tusb.h"

#include "protocol.h"

enum {
    ITF_CDC0, ITF_CDC0_DATA,
    #if CFG_TUD_CDC > 1
    ITF_CDC1, ITF_CDC1_DATA,
    #endif
    ITF_COUNT
};

static const tusb_desc_device_t _device = {
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0200,
    // Interface association: one function per CDC.
    .bDeviceClass = TUSB_CLASS_MISC,
    .bDeviceSubClass = MISC_SUBCLASS_COMMON,
    .bDeviceProtocol = MISC_PROTOCOL_IAD,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor = PB_VID,
    .idProduct = PB_PID,
    .bcdDevice = 0x0100 | PB_VERSION,
    .iManufacturer = 1,
    .iProduct = 2,
    .iSerialNumber = 3,
    .bNumConfigurations = 1,
};

const uint8_t *tud_descriptor_device_cb(void) {
    return (const uint8_t *)&_device;
}

#define CONFIG_LEN (TUD_CONFIG_DESC_LEN + CFG_TUD_CDC * TUD_CDC_DESC_LEN)

static const uint8_t _config[] = {
    TUD_CONFIG_DESCRIPTOR(1, ITF_COUNT, 0, CONFIG_LEN, 0, 100),
    TUD_CDC_DESCRIPTOR(ITF_CDC0, 4, 0x81, 8, 0x02, 0x82, 64),
    #if CFG_TUD_CDC > 1
    TUD_CDC_DESCRIPTOR(ITF_CDC1, 5, 0x83, 8, 0x04, 0x84, 64),
    #endif
};

const uint8_t *tud_descriptor_configuration_cb(uint8_t index) {
    (void)index;
    return _config;
}

static const char *const _strings[] = {
    NULL,
    "CircuitPython desktop port",
    PB_PRODUCT,
    NULL,                               // the serial number
    "Pico bridge",
    "Pico bridge Bluetooth",
};

static uint16_t _utf16[1 + 32];

const uint16_t *tud_descriptor_string_cb(uint8_t index, uint16_t langid) {
    (void)langid;
    char serial[2 * PICO_UNIQUE_BOARD_ID_SIZE_BYTES + 1];
    const char *text;
    size_t len;
    if (index == 0) {
        _utf16[1] = 0x0409;
        len = 1;
    } else {
        if (index >= sizeof(_strings) / sizeof(_strings[0])) {
            return NULL;
        }
        text = _strings[index];
        if (index == 3) {
            pico_get_unique_board_id_string(serial, sizeof(serial));
            text = serial;
        }
        len = strlen(text);
        if (len > 32) {
            len = 32;
        }
        for (size_t i = 0; i < len; i++) {
            _utf16[1 + i] = (uint8_t)text[i];
        }
    }
    _utf16[0] = (uint16_t)((TUSB_DESC_STRING << 8) | (2 * len + 2));
    return _utf16;
}
