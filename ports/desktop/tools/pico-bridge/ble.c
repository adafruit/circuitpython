// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

// On a W board, CDC 1 is a Bluetooth controller for the desktop port's _bleio: the H4 packets that
// come on it go to the CYW43439's Bluetooth core, and the core's events and data go back the same
// way, unchanged. The core is reached through the raspberrypi port's cyw43_hci.c, the code its
// _bleio uses.

#include "pico/cyw43_arch.h"
#include "tusb.h"

#include "bridge_fw.h"
#include "cyw43_hci.h"

#define CDC_BLE 1
#define H4_COMMAND 0x01
#define H4_ACL 0x02
#define PACKET_MAX 1024

// The packet coming from the host, its type byte first (0 while a type byte is awaited), and how
// many bytes after the type are in.
static uint8_t _packet[1 + PACKET_MAX];
static size_t _have;
static bool _up;

// A packet's whole length after its type byte; 0 while its header is not all there.
static size_t _length(void) {
    const uint8_t *p = _packet + 1;
    if (_packet[0] == H4_COMMAND) {
        return _have >= 3 ? 3 + (size_t)p[2] : 0;
    }
    return _have >= 4 ? 4 + (size_t)(p[2] | p[3] << 8) : 0;
}

static void _from_host(uint8_t byte) {
    if (_packet[0] == 0) {
        // Anything but a command or ACL data is not H4 from a host, and is dropped.
        if (byte == H4_COMMAND || byte == H4_ACL) {
            _packet[0] = byte;
            _have = 0;
        }
        return;
    }
    _packet[1 + _have++] = byte;
    size_t len = _length();
    if (len > PACKET_MAX) {
        _packet[0] = 0;
    } else if (len != 0 && _have == len) {
        cyw43_hci_send(_packet, 1 + len);
        _packet[0] = 0;
    }
}

bool pb_ble_init(void) {
    _up = cyw43_arch_init() == 0 && cyw43_hci_init() == 0;
    if (_up) {
        // Lit: the core is up.
        cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 1);
    }
    return _up;
}

void pb_ble_task(void) {
    if (!_up) {
        return;
    }
    uint8_t chunk[64];
    while (tud_cdc_n_available(CDC_BLE)) {
        uint32_t n = tud_cdc_n_read(CDC_BLE, chunk, sizeof(chunk));
        for (uint32_t i = 0; i < n; i++) {
            _from_host(chunk[i]);
        }
    }
    // The driver's poll reads the core's packets into cyw43_hci.c's queue when it has some.
    cyw43_arch_poll();
    static uint8_t in[1 + PACKET_MAX];
    size_t len;
    while ((len = cyw43_hci_receive(in, sizeof(in))) != 0) {
        const uint8_t *at = in;
        // Nobody listening: the packet is dropped, as a controller's would be with no host.
        while (len > 0 && tud_cdc_n_connected(CDC_BLE)) {
            uint32_t n = tud_cdc_n_write(CDC_BLE, at, len);
            at += n;
            len -= n;
            if (len > 0) {
                tud_task();
            }
        }
        tud_cdc_n_write_flush(CDC_BLE);
    }
}
