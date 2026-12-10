// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

// A Pico as the desktop port's pins: requests come in frames on CDC 0 (protocol.h), each is done
// at once and answered in order. A plain loop: USB, then whatever has arrived.

#include "pico/bootrom.h"
#include "pico/stdlib.h"
#include "tusb.h"

#include "bridge_fw.h"
#include "frame.h"

#define CDC_PROTOCOL 0

static pb_reader_t _reader;
static uint8_t _reply[PB_HEADER + PB_PAYLOAD_MAX];

static bool _ble_up;

static uint32_t _capabilities(void) {
    return PB_CAP_GPIO | PB_CAP_I2C | PB_CAP_SPI | PB_CAP_ADC | PB_CAP_PWM | PB_CAP_NEOPIXEL
           | PB_CAP_UART | PB_CAP_ENCODER | PB_CAP_PULSE | PB_CAP_ONEWIRE | PB_CAP_COUNT | PB_CAP_SPI_Z | (_ble_up ? PB_CAP_BLE : 0);
}

static size_t _handle_system(uint8_t cmd, const uint8_t *in, size_t len, uint8_t *out) {
    if (cmd == PB_HELLO) {
        uint32_t caps = _capabilities();
        out[0] = PB_OK;
        out[1] = PB_VERSION;
        out[2] = PB_BOARD;
        for (int i = 0; i < 4; i++) {
            out[3 + i] = caps >> (8 * i);
        }
        return 7;
    }
    if (cmd == PB_RESET && len == 4) {
        pb_i2c_off();
        pb_spi_off();
        pb_pwm_off();
        pb_uart_off();
        pb_encoder_off();
        pb_pulse_off();
        pb_counter_off();
        pb_gpio_reset(in[0] | in[1] << 8 | in[2] << 16 | (uint32_t)in[3] << 24);
        out[0] = PB_OK;
        return 1;
    }
    out[0] = cmd == PB_RESET ? PB_BAD_ARG : PB_BAD_COMMAND;
    return 1;
}

static pb_handler_t _handler(uint8_t cmd) {
    switch (cmd >> 4) {
        case 0:
            return _handle_system;
        case 1:
            return pb_handle_gpio;
        case 2:
            return pb_handle_i2c;
        case 3:
            return pb_handle_spi;
        case 4:
            return pb_handle_adc;
        case 5:
            return pb_handle_pwm;
        case 6:
            return pb_handle_neopixel;
        case 7:
            return pb_handle_uart;
        case 8:
            return pb_handle_encoder;
        case 9:
            // PulseOut runs on a PWM pin.
            return cmd == PB_PULSE_OUT ? pb_handle_pwm : pb_handle_pulse;
        case 10:
            return pb_handle_onewire;
        case 11:
            return pb_handle_counter;
        default:
            return NULL;
    }
}

// The whole reply goes out, USB serviced while the buffer is full.
static void _send(const uint8_t *data, size_t len) {
    while (len > 0) {
        if (!tud_cdc_n_connected(CDC_PROTOCOL) && !tud_mounted()) {
            return;
        }
        uint32_t n = tud_cdc_n_write(CDC_PROTOCOL, data, len);
        data += n;
        len -= n;
        if (len > 0) {
            tud_task();
        }
    }
    tud_cdc_n_write_flush(CDC_PROTOCOL);
}

static void _serve(void) {
    uint8_t seq = pb_frame_seq(&_reader);
    uint8_t cmd = pb_frame_cmd(&_reader);
    if (cmd != PB_SPI_WRITE_Z) {
        pb_z_drain();
    }
    pb_handler_t handler = _handler(cmd);
    size_t n;
    if (handler == NULL) {
        _reply[PB_HEADER] = PB_BAD_COMMAND;
        n = 1;
    } else {
        n = handler(cmd, pb_frame_payload(&_reader), pb_frame_payload_len(&_reader), _reply + PB_HEADER);
    }
    // The payload is in place already: only the header is written around it.
    _reply[0] = (n + 2) & 0xff;
    _reply[1] = (n + 2) >> 8;
    _reply[2] = seq;
    _reply[3] = cmd;
    _send(_reply, PB_HEADER + n);
}

// The Pico convention: CDC 0 opened at 1200 baud restarts into the UF2 bootloader.
void tud_cdc_line_coding_cb(uint8_t itf, cdc_line_coding_t const *coding) {
    if (itf == CDC_PROTOCOL && coding->bit_rate == 1200) {
        reset_usb_boot(0, 0);
    }
}

// A host opening the port starts afresh: half a frame from a program that died is dropped.
void tud_cdc_line_state_cb(uint8_t itf, bool dtr, bool rts) {
    (void)rts;
    if (itf == CDC_PROTOCOL && dtr) {
        pb_reader_next(&_reader);
        tud_cdc_n_read_flush(CDC_PROTOCOL);
    }
}

// Half a frame with nothing more for this long is left over from a program that died.
#define PARTIAL_FRAME_US 200000

int main(void) {
    pb_gpio_reset(0);
    pb_adc_init();
    pb_neopixel_init();
    pb_edges_init();
    #if PB_HAS_BLE
    _ble_up = pb_ble_init();
    #endif
    pb_z_init();
    tusb_init();
    uint8_t chunk[512];
    uint64_t last_byte = 0;
    for (;;) {
        tud_task();
        pb_z_pump();
        pb_edges_poll();
        if (_reader.have > 0 && time_us_64() - last_byte > PARTIAL_FRAME_US) {
            pb_reader_next(&_reader);
        }
        while (tud_cdc_n_available(CDC_PROTOCOL)) {
            last_byte = time_us_64();
            uint32_t got = tud_cdc_n_read(CDC_PROTOCOL, chunk, sizeof(chunk));
            size_t at = 0;
            while (at < got) {
                size_t used;
                int r = pb_reader_feed(&_reader, chunk + at, got - at, &used);
                at += used;
                if (r == 1) {
                    _serve();
                    pb_reader_next(&_reader);
                }
            }
        }
        #if PB_HAS_BLE
        pb_ble_task();
        #endif
    }
}
