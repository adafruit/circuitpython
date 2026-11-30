// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

#include "mcp2222.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "py/mperrno.h"
#include "shared-bindings/digitalio/Pull.h"

#include "usb_host.h"
#include "desktop_port.h"

// The vendor interface and its endpoint pairs, OUT n and IN 0x80 | n (datasheet DS40002695A, 2.3).
#define INTERFACE 2
#define EP_SPI 0x06
#define EP_I2C 0x03
#define EP_GPIO 0x04
#define EP_CONFIG 0x05
#define EP_IN 0x80
#define PACKET 64

// The commands (chapters 3, 5, 6 and 7).
#define CMD_SPI_CONFIG 0x20
#define CMD_SPI_WRITE 0x24
#define CMD_SPI_EXCHANGE 0x2C
#define CMD_I2C_CONFIG 0x40
#define CMD_I2C_WRITE 0x44
#define CMD_I2C_READ 0x48
#define CMD_I2C_WRITE_READ 0x4A
#define CMD_I2C_RECOVER 0x4E
#define CMD_IO_SET 0x60
#define CMD_GPIO_WRITE 0x64
#define CMD_GPIO_READ 0x68
#define CMD_GET_IO_CONFIG 0xA3
#define CMD_GET_REVISION 0xB1

#define NEXT_PACKET 0xA0        // the second byte of a command's later packets
#define SPI_EXTENSION 0xAF      // the second byte of an SPI command's first packet

// The answer's second byte.
#define ST_DONE 0x20
#define ST_DATA 0x21
#define ST_STARTED 0x22
#define ST_LOCKED 0x64          // for IO_SetConfiguration; busy for the buses
#define ST_FULL 0x68            // the chip's buffer is full: the same packet again
#define ST_NO_CS 0x6C           // SPI_Config: no pin is the chip select it names
#define ST_ADDRESS_NACK 0x80
#define ST_STRETCH_TIMEOUT 0x88

// A pin's setting byte: bit 7 the output level, 4 open drain, 3 pull-up, 2 input, 1-0 function.
#define IO_INPUT 0x04
#define IO_PULL_UP 0x08
#define IO_OPEN_DRAIN 0x10
#define IO_HIGH 0x80
#define IO_CS 0x82              // the SPI chip select, active low

#define TIMEOUT_MS 1000
#define FULL_TRIES 1000
#define CHUNK 65535             // the most one command moves

static bool _open;
static bool _lost;
static uint8_t _saved[MCP2222_IO_COUNT];        // the pins' settings at open, given back
static uint8_t _setting[MCP2222_IO_COUNT];
static uint8_t _gpio;           // IO0-IO5 as bits: digitalio has the pin
static uint8_t _level;
static uint8_t _output;
static uint32_t _i2c_hz;
static int _spi_cs = -1;        // the IO the SPI engine's chip select is on
static uint8_t _spi_cs_code;
static uint8_t _spi_speed;
static uint8_t _spi_mode;
static uint32_t _spi_hz;
// A write without stop, sent with the read that follows it as one write-read (a repeated start).
static uint8_t *_held;
static size_t _held_len;
static uint16_t _held_address;
static bool _holding;

bool mcp2222_lost(void) {
    return _lost;
}

static bool _fail(const char *why) {
    if (!_lost) {
        fprintf(stderr, "circuitpython: MCP2222 lost: %s\n", why);
        _lost = true;
    }
    return false;
}

static bool _send(uint8_t ep, const uint8_t *packet, size_t len) {
    if (_lost) {
        return false;
    }
    int n = usb_host_bulk_out(ep, packet, len, TIMEOUT_MS);
    if (n != (int)len) {
        return _fail(n < 0 ? usb_host_strerror(n) : "short write");
    }
    return true;
}

// One answer to cmd on the endpoint's IN side: its length, or -1 = lost.
static int _recv(uint8_t ep, uint8_t cmd, uint8_t reply[PACKET], unsigned timeout_ms) {
    if (_lost) {
        return -1;
    }
    int n = usb_host_bulk_in(EP_IN | ep, reply, PACKET, timeout_ms);
    if (n < 2 || reply[0] != cmd) {
        _fail(n < 0 ? usb_host_strerror(n) : n < 2 ? "short answer" : "wrong answer");
        return -1;
    }
    return n;
}

// Answers nobody waits for any more (a run that ended mid-command, a failed transfer's last one)
// thrown away, so the next command gets its own.
static void _drain(uint8_t ep) {
    uint8_t reply[PACKET];
    for (int i = 0; i < 16 && !_lost && usb_host_bulk_in(EP_IN | ep, reply, PACKET, 10) > 0; i++) {
    }
}

// A one-packet command: the answer's status, or -1 = lost.
static int _command(uint8_t ep, const uint8_t *cmd, size_t len, uint8_t reply[PACKET]) {
    if (!_send(ep, cmd, len)) {
        return -1;
    }
    return _recv(ep, cmd[0], reply, TIMEOUT_MS) < 0 ? -1 : reply[1];
}

// A command with data: head and the data that fits in the first packet, then packets of the
// rest, each answered; a full buffer gets the same packet again. ST_STARTED when everything went
// out, else the status that stopped it, or -1 = lost.
static int _stream_out(uint8_t ep, const uint8_t *head, size_t head_len, const uint8_t *data, size_t len) {
    uint8_t packet[PACKET];
    uint8_t reply[PACKET];
    size_t done = 0;
    do {
        size_t at = head_len;
        if (done == 0) {
            memcpy(packet, head, head_len);
        } else {
            packet[0] = head[0];
            packet[1] = NEXT_PACKET;
            at = 2;
        }
        size_t take = len - done < PACKET - at ? len - done : PACKET - at;
        memcpy(packet + at, data + done, take);
        int status = ST_FULL;
        for (int i = 0; i < FULL_TRIES && status == ST_FULL; i++) {
            if (i > 0) {
                desktop_host_sleep_ms(1);
            }
            status = _command(ep, packet, at + take, reply);
        }
        if (status == ST_FULL) {
            _fail("its buffer stays full");     // halfway through a command: no way back
            return -1;
        }
        if (status != ST_STARTED) {
            return status;
        }
        done += take;
    } while (done < len);
    return ST_STARTED;
}

// Read data from a data packet into in: the first one has the length before the data.
static size_t _take(const uint8_t *reply, int n, bool *first, uint8_t *in, size_t got, size_t len) {
    size_t at = *first ? 4 : 2;
    *first = false;
    if ((size_t)n <= at) {
        return 0;
    }
    size_t count = (size_t)n - at;
    if (count > len - got) {
        count = len - got;
    }
    if (in != NULL) {
        memcpy(in + got, reply + at, count);
    }
    return count;
}

// The data packets of a read: 0 when len bytes came, else the status that ended it, -1 = lost.
static int _stream_in(uint8_t ep, uint8_t cmd, uint8_t *in, size_t len, unsigned timeout_ms) {
    uint8_t reply[PACKET];
    bool first = true;
    size_t got = 0;
    while (got < len) {
        int n = _recv(ep, cmd, reply, timeout_ms);
        if (n < 0) {
            return -1;
        }
        if (reply[1] != ST_DATA) {
            return reply[1];
        }
        got += _take(reply, n, &first, in, got, len);
    }
    return 0;
}

// ---- pins ----

static bool _pin_ok(uint8_t pin) {
    return pin >= MCP2222_PIN_IO0 && pin < MCP2222_PIN_IO0 + MCP2222_IO_COUNT;
}

static bool _io_set(uint8_t io, uint8_t setting) {
    uint8_t cmd[] = { CMD_IO_SET, (uint8_t)(io << 4), setting };
    uint8_t reply[PACKET];
    int status = _command(EP_GPIO, cmd, sizeof(cmd), reply);
    if (status == ST_LOCKED) {
        fprintf(stderr, "circuitpython: MCP2222 refused IO%u's setting: its configuration is locked\n", io);
    }
    if (status != ST_DONE) {
        return false;
    }
    _setting[io] = setting;
    return true;
}

// A pin back to its setting at open.
static void _io_restore(uint8_t io) {
    if (_setting[io] != _saved[io]) {
        _io_set(io, _saved[io]);
    }
}

static bool _backend_present(void) {
    return usb_host_present(MCP2222_VID, MCP2222_PID);
}

static bool _backend_open(void) {
    if (_open) {
        return true;
    }
    char err[256];
    if (!usb_host_load(err, sizeof(err)) || !usb_host_open(MCP2222_VID, MCP2222_PID, INTERFACE, "MCP2222", err, sizeof(err))) {
        fprintf(stderr, "circuitpython: %s\n", err);
        #if !defined(_WIN32) && !defined(__APPLE__)
        fprintf(stderr, "  udev rule: SUBSYSTEM==\"usb\", ATTR{idVendor}==\"04d8\", ATTR{idProduct}==\"0b15\", MODE=\"0666\"\n");
        #endif
        return false;
    }
    _lost = false;
    _gpio = 0;
    _level = 0;
    _output = 0;
    _spi_cs = -1;
    _spi_hz = 0;
    _holding = false;
    _drain(EP_I2C);
    _drain(EP_GPIO);
    _drain(EP_CONFIG);
    _drain(EP_SPI);
    uint8_t revision[] = { CMD_GET_REVISION };
    uint8_t settings[] = { CMD_GET_IO_CONFIG, 0x00 };
    uint8_t reply[PACKET];
    if (_command(EP_CONFIG, revision, sizeof(revision), reply) != ST_DATA
        || !_send(EP_CONFIG, settings, sizeof(settings))
        || _recv(EP_CONFIG, CMD_GET_IO_CONFIG, reply, TIMEOUT_MS) < 2 + MCP2222_IO_COUNT
        || reply[1] != ST_DATA) {
        fprintf(stderr, "circuitpython: MCP2222 setup failed\n");
        usb_host_close();
        return false;
    }
    memcpy(_saved, reply + 2, MCP2222_IO_COUNT);
    memcpy(_setting, _saved, MCP2222_IO_COUNT);
    _open = true;
    return true;
}

static void _backend_close(void) {
    if (!_open) {
        return;
    }
    for (uint8_t io = 0; io < MCP2222_IO_COUNT && !_lost; io++) {
        _io_restore(io);
    }
    free(_held);
    _held = NULL;
    _holding = false;
    usb_host_close();
    _open = false;
}

static void _backend_reset(uint32_t keep_mask) {
    uint8_t keep = (uint8_t)(keep_mask >> MCP2222_PIN_IO0) & 0x3F;
    for (uint8_t io = 0; io < MCP2222_IO_COUNT; io++) {
        if (((_gpio >> io) & 1) && !((keep >> io) & 1)) {
            _gpio &= ~(1u << io);
            _level &= ~(1u << io);
            _output &= ~(1u << io);
            _io_restore(io);
        }
    }
}

static void _backend_release(uint8_t pin) {
    if (!_pin_ok(pin)) {
        return;
    }
    uint8_t io = pin - MCP2222_PIN_IO0;
    if ((_gpio >> io) & 1) {
        _gpio &= ~(1u << io);
        _level &= ~(1u << io);
        _output &= ~(1u << io);
        _io_restore(io);
    }
}

static digitalinout_result_t _backend_configure(uint8_t pin, bool output, bool open_drain, digitalio_pull_t pull) {
    if (pull == PULL_DOWN) {
        return DIGITALINOUT_INVALID_PULL;
    }
    if (!_pin_ok(pin)) {
        return DIGITALINOUT_OK;         // the buses' pins belong to the chip's engines
    }
    uint8_t io = pin - MCP2222_PIN_IO0;
    uint8_t setting;
    if (output) {
        bool high = (_level >> io) & 1;
        // An open-drain output let go also has the pull-up bit, as Microchip's library sets it.
        setting = (uint8_t)((high ? IO_HIGH : 0) | (open_drain ? IO_OPEN_DRAIN : 0) | (open_drain && high ? IO_PULL_UP : 0));
    } else {
        setting = (uint8_t)(IO_INPUT | (pull == PULL_UP ? IO_PULL_UP : 0));
    }
    if (!_io_set(io, setting)) {
        // A lost device raises on its own; a refused setting (a locked chip) leaves the pin as it was.
        return _lost ? DIGITALINOUT_OK : DIGITALINOUT_PIN_BUSY;
    }
    if (io == _spi_cs) {
        _spi_cs = -1;                   // SPI takes another pin for its chip select
    }
    _gpio |= 1u << io;
    if (output) {
        _output |= 1u << io;
    } else {
        _output &= ~(1u << io);
    }
    return DIGITALINOUT_OK;
}

static bool _backend_write(uint8_t pin, bool value) {
    if (!_pin_ok(pin)) {
        return false;
    }
    uint8_t io = pin - MCP2222_PIN_IO0;
    if (value) {
        _level |= 1u << io;
    } else {
        _level &= ~(1u << io);
    }
    uint8_t cmd[] = { CMD_GPIO_WRITE, (uint8_t)((io << 4) | (value ? 1 : 0)) };
    uint8_t reply[PACKET];
    int status = _command(EP_GPIO, cmd, sizeof(cmd), reply);
    if (status > 0 && status != ST_DONE && ((_output >> io) & 1)) {
        fprintf(stderr, "circuitpython: MCP2222 refused to set IO%u (status 0x%02x)\n", io, status);
    }
    return status >= 0;
}

static bool _backend_read(uint8_t pin, bool *level) {
    if (!_pin_ok(pin)) {
        return false;
    }
    uint8_t cmd[] = { CMD_GPIO_READ, (uint8_t)((pin - MCP2222_PIN_IO0) << 4) };
    uint8_t reply[PACKET];
    if (!_send(EP_GPIO, cmd, sizeof(cmd))) {
        return false;
    }
    int n = _recv(EP_GPIO, CMD_GPIO_READ, reply, TIMEOUT_MS);
    if (n < 0) {
        return false;
    }
    uint8_t io = pin - MCP2222_PIN_IO0;
    if (n > 2 && reply[1] == ST_DATA) {
        *level = reply[2] != 0;
    } else {
        *level = ((_output & _level) >> io) & 1;       // an output the chip does not read back
    }
    return true;
}

// ---- I2C through the chip's engine ----

#define I2C_STRETCH_MS 25

// A device may stretch each byte's clock as long as the engine waits.
static unsigned _i2c_timeout_ms(size_t len) {
    uint64_t clock_ms = (uint64_t)len * 9 * 1000 / (_i2c_hz != 0 ? _i2c_hz : 100000);
    return TIMEOUT_MS + (unsigned)(clock_ms + (uint64_t)len * I2C_STRETCH_MS);
}

// A failed transfer may still have its last answer to come; a clock held too long gets the bus
// recovered.
static int _i2c_errno(int status) {
    if (status < 0) {
        return -MP_EIO;
    }
    _drain(EP_I2C);
    if (status == ST_STRETCH_TIMEOUT) {
        uint8_t cmd[] = { CMD_I2C_RECOVER };
        uint8_t reply[PACKET];
        _command(EP_I2C, cmd, sizeof(cmd), reply);
    }
    return status == ST_ADDRESS_NACK ? -MP_ENODEV : -MP_EIO;
}

static bool _i2c_construct(uint32_t frequency, uint32_t *actual_hz) {
    // The engine's three speeds: the fastest not above the one asked for, at least 100 kHz.
    uint8_t code = 0x70;
    uint32_t hz = 100000;
    if (frequency >= 1000000) {
        code = 0x04;
        hz = 1000000;
    } else if (frequency >= 400000) {
        code = 0x16;
        hz = 400000;
    }
    uint8_t cmd[] = { CMD_I2C_CONFIG, code, I2C_STRETCH_MS };
    uint8_t reply[PACKET];
    int status = _command(EP_I2C, cmd, sizeof(cmd), reply);
    for (int i = 0; i < 5 && status == ST_LOCKED; i++) {
        // Busy: a transfer still running, or one a crashed run left behind.
        _drain(EP_I2C);
        desktop_host_sleep_ms(50);
        status = _command(EP_I2C, cmd, sizeof(cmd), reply);
    }
    if (status != ST_DONE) {
        return false;
    }
    _i2c_hz = hz;
    *actual_hz = hz;
    _holding = false;
    return true;
}

static void _i2c_deinit(void) {
    _holding = false;
}

static int _i2c_write_now(uint16_t address, const uint8_t *data, size_t len) {
    uint8_t head[] = { CMD_I2C_WRITE, (uint8_t)address, (uint8_t)(len & 0xFF), (uint8_t)(len >> 8) };
    int status = _stream_out(EP_I2C, head, sizeof(head), data, len);
    if (status == ST_STARTED) {
        uint8_t reply[PACKET];
        status = _recv(EP_I2C, CMD_I2C_WRITE, reply, _i2c_timeout_ms(len)) < 0 ? -1 : reply[1];
    }
    return status == ST_DONE ? 0 : _i2c_errno(status);
}

static int _i2c_read_now(uint16_t address, uint8_t *data, size_t len) {
    uint8_t cmd[] = { CMD_I2C_READ, (uint8_t)address, (uint8_t)(len & 0xFF), (uint8_t)(len >> 8) };
    uint8_t reply[PACKET];
    int status = _command(EP_I2C, cmd, sizeof(cmd), reply);
    if (status == ST_STARTED) {
        status = _stream_in(EP_I2C, CMD_I2C_READ, data, len, _i2c_timeout_ms(len));
    }
    return status == 0 ? 0 : _i2c_errno(status);
}

// A held write goes out on its own, with a stop.
static int _i2c_flush(void) {
    if (!_holding) {
        return 0;
    }
    _holding = false;
    return _held_len == 0 ? 0 : _i2c_write_now(_held_address, _held, _held_len);
}

static int _i2c_write(uint16_t address, const uint8_t *data, size_t len, bool stop) {
    if (_lost) {
        _holding = false;
        return -MP_EIO;
    }
    if (address > 0x7F) {
        return -MP_EINVAL;
    }
    int status = _i2c_flush();
    if (status != 0) {
        return status;
    }
    if (len > CHUNK) {
        return -MP_EINVAL;
    }
    if (!stop) {
        // The chip has no write without stop: the write waits for its read.
        uint8_t *held = realloc(_held, len > 0 ? len : 1);
        if (held == NULL) {
            return -MP_ENOMEM;
        }
        _held = held;
        if (len > 0) {
            memcpy(_held, data, len);
        }
        _held_len = len;
        _held_address = address;
        _holding = true;
        return 0;
    }
    if (len == 0) {
        // No address-only write either: a probe reads a byte instead.
        uint8_t one;
        return _i2c_read_now(address, &one, 1);
    }
    return _i2c_write_now(address, data, len);
}

static int _i2c_read(uint16_t address, uint8_t *data, size_t len) {
    if (_lost) {
        _holding = false;
        return -MP_EIO;
    }
    if (len > CHUNK || address > 0x7F) {
        _holding = false;
        return -MP_EINVAL;
    }
    if (!_holding || _held_address != address || _held_len == 0) {
        int status = _i2c_flush();
        if (status != 0 || len == 0) {
            return status;
        }
        return _i2c_read_now(address, data, len);
    }
    _holding = false;
    if (len == 0) {
        return _i2c_write_now(address, _held, _held_len);
    }
    uint8_t head[] = { CMD_I2C_WRITE_READ, (uint8_t)address, (uint8_t)(_held_len & 0xFF), (uint8_t)(_held_len >> 8),
                       (uint8_t)(len & 0xFF), (uint8_t)(len >> 8) };
    int status = _stream_out(EP_I2C, head, sizeof(head), _held, _held_len);
    if (status == ST_STARTED) {
        status = _stream_in(EP_I2C, CMD_I2C_WRITE_READ, data, len, _i2c_timeout_ms(_held_len + len));
    }
    return status == 0 ? 0 : _i2c_errno(status);
}

// ---- SPI through the chip's engine ----

// The engine wants one of IO4, IO2, IO1 and IO0 as its own chip select (CS0-CS3), though a program
// selects its device with a pin of digitalio: the first of them digitalio does not have.
static bool _spi_apply(void) {
    static const uint8_t cs_io[] = { 4, 2, 1, 0 };
    uint8_t reply[PACKET];
    uint8_t refused = 0;
    for (int attempt = 0; attempt < 2; attempt++) {
        if (_spi_cs < 0) {
            for (uint8_t i = 0; i < sizeof(cs_io) && _spi_cs < 0; i++) {
                if (!(((_gpio | refused) >> cs_io[i]) & 1) && _io_set(cs_io[i], IO_CS)) {
                    _spi_cs = cs_io[i];
                    _spi_cs_code = (uint8_t)(i << 6);
                }
            }
            if (_spi_cs < 0) {
                fprintf(stderr, "circuitpython: MCP2222 SPI needs one of G4, G2, G1 and G0 for its own chip select\n");
                return false;
            }
        }
        uint8_t cmd[] = { CMD_SPI_CONFIG, _spi_speed, _spi_mode, _spi_cs_code, 0, 0 };
        int status = _command(EP_SPI, cmd, sizeof(cmd), reply);
        if (status == ST_DONE) {
            return true;
        }
        if (status != ST_NO_CS) {
            return false;
        }
        refused |= 1u << _spi_cs;
        _io_restore((uint8_t)_spi_cs);
        _spi_cs = -1;
    }
    return false;
}

static bool _spi_construct(bool has_mosi, bool has_miso) {
    (void)has_mosi;
    (void)has_miso;
    _spi_cs = -1;
    _spi_hz = 0;
    return !_lost;
}

static void _spi_deinit(void) {
    if (_spi_cs >= 0 && !((_gpio >> _spi_cs) & 1)) {
        _io_restore((uint8_t)_spi_cs);
    }
    _spi_cs = -1;
    _spi_hz = 0;
}

static desktop_spi_result_t _spi_configure(uint32_t hz, uint8_t polarity, uint8_t phase, uint8_t bits, uint32_t *actual_hz) {
    if (bits != 8) {
        return DESKTOP_SPI_BAD_BITS;
    }
    if (polarity > 1 || phase > 1) {
        return DESKTOP_SPI_BAD_MODE;
    }
    // The engine's seven speeds, fastest first; the fastest not above the one asked for.
    static const struct { uint32_t hz;
                          uint8_t code;
    } speeds[] = {
        { 12000000, 0x30 }, { 6000000, 0x20 }, { 3000000, 0x32 }, { 1500000, 0x22 },
        { 750000, 0x34 }, { 375000, 0x24 }, { 187500, 0x26 },
    };
    size_t i = 0;
    while (i + 1 < sizeof(speeds) / sizeof(speeds[0]) && speeds[i].hz > hz) {
        i++;
    }
    uint8_t mode = (uint8_t)(0x44 + (polarity << 1) + phase);
    *actual_hz = speeds[i].hz;
    if (_spi_cs >= 0 && _spi_hz == speeds[i].hz && _spi_mode == mode) {
        return DESKTOP_SPI_OK;          // a driver configures before each transaction
    }
    _spi_speed = speeds[i].code;
    _spi_hz = speeds[i].hz;
    _spi_mode = mode;
    if (!_spi_apply()) {
        _spi_hz = 0;
        return DESKTOP_SPI_FAILED;
    }
    return DESKTOP_SPI_OK;
}

static unsigned _spi_timeout_ms(size_t len) {
    return TIMEOUT_MS + (unsigned)((uint64_t)len * 8 * 1000 / (_spi_hz != 0 ? _spi_hz : 187500));
}

static bool _spi_write(const uint8_t *out, size_t len) {
    uint8_t head[] = { CMD_SPI_WRITE, SPI_EXTENSION, (uint8_t)(len & 0xFF), (uint8_t)(len >> 8) };
    if (_stream_out(EP_SPI, head, sizeof(head), out, len) != ST_STARTED) {
        return false;
    }
    uint8_t reply[PACKET];
    return _recv(EP_SPI, CMD_SPI_WRITE, reply, _spi_timeout_ms(len)) >= 0 && reply[1] == ST_DONE;
}

// Full duplex: each packet out is answered with an acknowledgement or with data read meanwhile,
// and the rest of the data follows.
static bool _spi_exchange(const uint8_t *out, uint8_t *in, size_t len) {
    uint8_t packet[PACKET];
    uint8_t reply[PACKET];
    unsigned timeout = _spi_timeout_ms(len);
    bool first = true;
    size_t sent = 0;
    size_t got = 0;
    while (sent < len) {
        size_t at = 2;
        packet[0] = CMD_SPI_EXCHANGE;
        if (sent == 0) {
            packet[1] = SPI_EXTENSION;
            packet[2] = (uint8_t)(len & 0xFF);
            packet[3] = (uint8_t)(len >> 8);
            at = 4;
        } else {
            packet[1] = NEXT_PACKET;
        }
        size_t take = len - sent < PACKET - at ? len - sent : PACKET - at;
        memcpy(packet + at, out + sent, take);
        int n = -1;
        for (int i = 0; i < FULL_TRIES; i++) {
            if (i > 0) {
                desktop_host_sleep_ms(1);
            }
            if (!_send(EP_SPI, packet, at + take) || (n = _recv(EP_SPI, CMD_SPI_EXCHANGE, reply, timeout)) < 0) {
                return false;
            }
            if (reply[1] != ST_FULL) {
                break;
            }
        }
        if (reply[1] == ST_DATA) {
            got += _take(reply, n, &first, in, got, len);
        } else if (reply[1] == ST_FULL) {
            return _fail("its buffer stays full");
        } else if (reply[1] != ST_STARTED) {
            _drain(EP_SPI);
            return false;
        }
        sent += take;
    }
    while (got < len) {
        // Data, or an acknowledgement that came late.
        int n = _recv(EP_SPI, CMD_SPI_EXCHANGE, reply, timeout);
        if (n < 0) {
            return false;
        }
        if (reply[1] == ST_DATA) {
            got += _take(reply, n, &first, in, got, len);
        } else if (reply[1] != ST_STARTED) {
            _drain(EP_SPI);
            return false;
        }
    }
    return true;
}

static bool _spi_transfer(const uint8_t *out, uint8_t fill, uint8_t *in, size_t len) {
    if (len == 0) {
        return !_lost;
    }
    if (_lost || (_spi_cs < 0 && !_spi_apply())) {
        return false;
    }
    uint8_t *fills = NULL;
    if (out == NULL) {
        fills = malloc(len < CHUNK ? len : CHUNK);
        if (fills == NULL) {
            return false;
        }
        memset(fills, fill, len < CHUNK ? len : CHUNK);
    }
    bool ok = true;
    for (size_t done = 0; done < len && ok; done += CHUNK) {
        size_t take = len - done < CHUNK ? len - done : CHUNK;
        const uint8_t *chunk = out != NULL ? out + done : fills;
        ok = in == NULL ? _spi_write(chunk, take) : _spi_exchange(chunk, in + done, take);
    }
    free(fills);
    return ok;
}

static const desktop_i2c_ops_t _i2c_ops = {
    .scl = MCP2222_PIN_SCL,
    .sda = MCP2222_PIN_SDA,
    .construct = _i2c_construct,
    .deinit = _i2c_deinit,
    .write = _i2c_write,
    .read = _i2c_read,
};

static const desktop_spi_ops_t _spi_ops = {
    .sck = MCP2222_PIN_SCK,
    .mosi = MCP2222_PIN_MOSI,
    .miso = MCP2222_PIN_MISO,
    .construct = _spi_construct,
    .deinit = _spi_deinit,
    .configure = _spi_configure,
    .transfer = _spi_transfer,
};

const desktop_pin_backend_t desktop_mcp2222_backend = {
    .name = "MCP2222",
    .present = _backend_present,
    .open = _backend_open,
    .close = _backend_close,
    .reset = _backend_reset,
    .configure = _backend_configure,
    .write = _backend_write,
    .read = _backend_read,
    .lost = mcp2222_lost,
    .pin_ok = _pin_ok,
    .release = _backend_release,
    #if CIRCUITPY_BUSIO_I2C
    .i2c = &_i2c_ops,
    #else
    .i2c = NULL,
    #endif
    #if CIRCUITPY_BUSIO_SPI
    .spi = &_spi_ops,
    #else
    .spi = NULL,
    #endif
    .accepts_drive = false,
};
