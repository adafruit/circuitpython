// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

#include "hardware/dma.h"
#include "hardware/gpio.h"
#include "hardware/spi.h"
#include "tusb.h"

#include "bridge_fw.h"

static spi_inst_t *_bus;
static uint8_t _pins[3];                // sck, mosi, miso (PB_NO_PIN for none)

static uint32_t _mask(void) {
    uint32_t mask = 0;
    for (int i = 0; i < 3; i++) {
        if (_pins[i] != PB_NO_PIN) {
            mask |= 1u << _pins[i];
        }
    }
    return mask;
}

void pb_spi_off(void) {
    if (_bus == NULL) {
        return;
    }
    spi_deinit(_bus);
    for (int i = 0; i < 3; i++) {
        if (_pins[i] != PB_NO_PIN) {
            gpio_init(_pins[i]);
        }
    }
    pb_bus_pins &= ~_mask();
    _bus = NULL;
}

// GPn carries SPI(n / 8 % 2); n % 4 is its role: 0 MISO, 2 SCK, 3 MOSI.
static bool _role_ok(uint8_t pin, uint8_t role, uint8_t block) {
    return pin == PB_NO_PIN || (pb_pin_ok(pin) && pin % 4 == role && pin / 8 % 2 == block);
}

// The bytes go out by DMA while USB is serviced, so the next frame arrives during this one.
static void _write(const uint8_t *data, size_t len) {
    static int channel = -1;
    if (channel < 0) {
        channel = dma_claim_unused_channel(true);
    }
    dma_channel_config c = dma_channel_get_default_config(channel);
    channel_config_set_transfer_data_size(&c, DMA_SIZE_8);
    channel_config_set_dreq(&c, spi_get_dreq(_bus, true));
    dma_channel_configure(channel, &c, &spi_get_hw(_bus)->dr, data, len, true);
    while (dma_channel_is_busy(channel)) {
        tud_task();
    }
    pb_spi_finish();
}

spi_inst_t *pb_spi_bus(void) {
    return _bus;
}

// After a DMA write: the last bytes leave the FIFO, and what came back in is dropped as
// spi_write_blocking does.
void pb_spi_finish(void) {
    if (_bus == NULL) {
        return;
    }
    while (spi_is_busy(_bus)) {
    }
    while (spi_is_readable(_bus)) {
        (void)spi_get_hw(_bus)->dr;
    }
    spi_get_hw(_bus)->icr = SPI_SSPICR_RORIC_BITS;
}

size_t pb_handle_spi(uint8_t cmd, const uint8_t *in, size_t len, uint8_t *out) {
    out[0] = PB_OK;
    switch (cmd) {
        case PB_SPI_CONFIG: {
            if (len != 9) {
                out[0] = PB_BAD_ARG;
                return 1;
            }
            uint8_t sck = in[0], mosi = in[1], miso = in[2];
            uint32_t hz = in[3] | in[4] << 8 | in[5] << 16 | (uint32_t)in[6] << 24;
            uint8_t mode = in[7], bits = in[8];
            // Everything is checked before the bus in use is touched, so a refused request leaves it working.
            uint8_t block = sck / 8 % 2;
            if (sck == PB_NO_PIN || (mosi == PB_NO_PIN && miso == PB_NO_PIN)
                || !_role_ok(sck, 2, block) || !_role_ok(mosi, 3, block) || !_role_ok(miso, 0, block)) {
                out[0] = PB_BAD_PIN;
                return 1;
            }
            if (bits != 8 || mode > 3 || hz == 0) {
                out[0] = PB_BAD_ARG;
                return 1;
            }
            uint32_t actual;
            if (_bus != NULL && _pins[0] == sck && _pins[1] == mosi && _pins[2] == miso) {
                // The same pins: only the clock and mode change; the pins never float.
                actual = spi_set_baudrate(_bus, hz);
                spi_set_format(_bus, 8, mode >> 1, mode & 1, SPI_MSB_FIRST);
                for (int i = 0; i < 4; i++) {
                    out[1 + i] = actual >> (8 * i);
                }
                return 5;
            }
            uint32_t own = _bus != NULL ? _mask() : 0;
            uint8_t want[3] = { sck, mosi, miso };
            uint32_t want_mask = 0;
            for (int i = 0; i < 3; i++) {
                if (want[i] != PB_NO_PIN) {
                    want_mask |= 1u << want[i];
                }
            }
            if (pb_bus_pins & ~own & want_mask) {
                out[0] = PB_PIN_IN_USE;
                return 1;
            }
            pb_spi_off();
            _pins[0] = sck;
            _pins[1] = mosi;
            _pins[2] = miso;
            _bus = block ? spi1 : spi0;
            actual = spi_init(_bus, hz);
            spi_set_format(_bus, 8, mode >> 1, mode & 1, SPI_MSB_FIRST);
            for (int i = 0; i < 3; i++) {
                if (_pins[i] != PB_NO_PIN) {
                    gpio_set_function(_pins[i], GPIO_FUNC_SPI);
                }
            }
            pb_bus_pins |= _mask();
            for (int i = 0; i < 4; i++) {
                out[1 + i] = actual >> (8 * i);
            }
            return 5;
        }
        case PB_SPI_WRITE:
            if (_bus == NULL) {
                out[0] = PB_BAD_ARG;
                return 1;
            }
            _write(in, len);
            return 1;
        case PB_SPI_TRANSFER: {
            size_t want = len >= 3 ? (size_t)(in[1] | in[2] << 8) : 0;
            if (_bus == NULL || len < 3 || (len != 3 && len - 3 != want)) {
                out[0] = PB_BAD_ARG;
                return 1;
            }
            if (want > PB_PAYLOAD_MAX - 1) {
                out[0] = PB_TOO_LONG;
                return 1;
            }
            if (len == 3) {
                spi_read_blocking(_bus, in[0], out + 1, want);
            } else {
                spi_write_read_blocking(_bus, in + 3, out + 1, want);
            }
            return 1 + want;
        }
        case PB_SPI_WRITE_Z:
            return pb_z_write(in, len, out);
        case PB_SPI_STOP:
            pb_spi_off();
            out[0] = pb_z_take_error();
            return 1;
        default:
            out[0] = PB_BAD_COMMAND;
            return 1;
    }
}
