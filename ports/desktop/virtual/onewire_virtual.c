// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

#include "onewire_virtual.h"

#include <math.h>
#include <string.h>

#define BUSES 32                        // one per pin

typedef enum {
    BUS_IDLE,                           // after a reset: a ROM command comes
    BUS_MATCH,                          // MATCH ROM: 64 bits of a ROM come
    BUS_SEARCH,                         // SEARCH ROM: bit, complement, the master's choice
    BUS_FUNCTION,                       // the devices left take a function command
    BUS_WRITE_SCRATCH,                  // WRITE SCRATCHPAD: TH, TL, configuration come
    BUS_SEND,                           // the selected device sends; reads take its bits
    BUS_DONE,                           // nothing more until a reset
} bus_state_t;

typedef struct {
    bool used;
    uint8_t pin;
    bus_state_t state;
    part_t *dev[ONEWIRE_VIRTUAL_DEVICES];   // on the pin at the reset
    int count;
    uint32_t selected;                  // bit i: dev[i] still listens (if still on the pin)
    uint8_t octet, bits;                // a byte the master is writing
    uint8_t rom_at;                     // MATCH: bits of the ROM compared so far
    uint8_t search_bit, search_step;    // SEARCH: the ROM bit, and 0 bit / 1 complement / 2 choice
    uint8_t out[ONEWIRE_VIRTUAL_DEVICES][9];    // what each device sends in BUS_SEND
    uint8_t out_len, out_at;            // out_len in bytes, out_at in bits
} bus_t;

static bus_t _buses[BUSES];

uint8_t onewire_virtual_crc8(const uint8_t *data, int len) {
    uint8_t crc = 0;
    for (int i = 0; i < len; i++) {
        uint8_t b = data[i];
        for (int k = 0; k < 8; k++) {
            uint8_t mix = (crc ^ b) & 1;
            crc >>= 1;
            if (mix) {
                crc ^= 0x8c;
            }
            b >>= 1;
        }
    }
    return crc;
}

void onewire_virtual_init(part_t *part) {
    // FNV-1a of the name: the same name, the same serial number in every run.
    uint32_t h = 2166136261u;
    for (const char *c = part->name; *c; c++) {
        h = (h ^ (uint8_t)*c) * 16777619u;
    }
    uint32_t h2 = (h ^ 0x5bd1e995u) * 16777619u;
    part->rom[0] = 0x28;
    for (int i = 0; i < 4; i++) {
        part->rom[1 + i] = h >> (8 * i);
    }
    part->rom[5] = h2;
    part->rom[6] = h2 >> 8;
    part->rom[7] = onewire_virtual_crc8(part->rom, 7);
    part->th = part->ee_th = 75;
    part->tl = part->ee_tl = 70;
    part->config = part->ee_config = 0x7f;      // 12 bits
    part->raw = 85 * 16;
}

// The bus on a pin; a reset makes one.
static bus_t *_bus(uint8_t pin, bool make) {
    bus_t *free_slot = NULL;
    for (int i = 0; i < BUSES; i++) {
        if (_buses[i].used && _buses[i].pin == pin) {
            return &_buses[i];
        }
        if (free_slot == NULL && !_buses[i].used) {
            free_slot = &_buses[i];
        }
    }
    if (!make || free_slot == NULL) {
        return NULL;
    }
    memset(free_slot, 0, sizeof(*free_slot));
    free_slot->used = true;
    free_slot->pin = pin;
    return free_slot;
}

static int _bit(const uint8_t *data, int i) {
    return (data[i / 8] >> (i % 8)) & 1;
}

static int16_t _raw(const part_t *p) {
    double c = p->celsius;
    if (c < -55) {
        c = -55;
    }
    if (c > 125) {
        c = 125;
    }
    int16_t raw = (int16_t)lround(c * 16);
    int unused = 3 - ((p->config >> 5) & 3);      // 9 bits: three low bits undefined, here 0
    return (int16_t)(raw & ~((1 << unused) - 1));
}

// Device i is still on the bus (not detached or moved since the reset) and listening.
static bool _listening(const bus_t *b, int i) {
    const part_t *p = b->dev[i];
    return (b->selected & (1u << i)) && !p->detached && p->kind == PART_DS18B20 && p->pin == b->pin;
}

// Each listening device sends its out[i]: the line is their wired AND.
static void _send(bus_t *b, uint8_t len) {
    b->out_len = len;
    b->out_at = 0;
    b->state = BUS_SEND;
}

int onewire_virtual_reset(uint8_t pin) {
    bus_t *b = _bus(pin, true);
    if (b == NULL) {
        return 1;
    }
    b->count = 0;
    for (int i = 0; i < parts_count() && b->count < ONEWIRE_VIRTUAL_DEVICES; i++) {
        part_t *p = parts_at(i);
        if (p->kind == PART_DS18B20 && p->pin == pin) {
            b->dev[b->count++] = p;
        }
    }
    b->state = BUS_IDLE;
    b->octet = 0;
    b->bits = 0;
    b->selected = 0;
    if (b->count == 0) {
        b->used = false;                // the slot is free for another pin
        return 1;
    }
    return 0;
}

static void _rom_command(bus_t *b, uint8_t cmd) {
    uint32_t all = b->count >= 32 ? 0xffffffffu : (1u << b->count) - 1;
    switch (cmd) {
        case 0x33:                      // READ ROM: right with one device, a wired AND with more
            for (int i = 0; i < b->count; i++) {
                memcpy(b->out[i], b->dev[i]->rom, 8);
            }
            b->selected = all;
            _send(b, 8);
            return;
        case 0x55:                      // MATCH ROM
            b->selected = all;
            b->rom_at = 0;
            b->state = BUS_MATCH;
            return;
        case 0xcc:                      // SKIP ROM
            b->selected = all;
            b->state = BUS_FUNCTION;
            return;
        case 0xf0:                      // SEARCH ROM
        case 0xec:                      // ALARM SEARCH
            b->selected = 0;
            for (int i = 0; i < b->count; i++) {
                if (cmd == 0xf0 || b->dev[i]->alarm) {
                    b->selected |= 1u << i;
                }
            }
            b->search_bit = 0;
            b->search_step = 0;
            b->state = BUS_SEARCH;
            return;
        default:
            b->state = BUS_DONE;
    }
}

static void _function(bus_t *b, uint8_t cmd) {
    bool any = false;
    for (int i = 0; i < b->count; i++) {
        any |= _listening(b, i);
    }
    if (!any) {
        b->state = BUS_DONE;
        return;
    }
    switch (cmd) {
        case 0x44:                      // CONVERT T: at once; reads after it say done
            for (int i = 0; i < b->count; i++) {
                if (_listening(b, i)) {
                    part_t *p = b->dev[i];
                    p->raw = _raw(p);
                    // The alarm flag: T <= TL or T >= TH, in whole degrees.
                    int t = p->raw >> 4;
                    p->alarm = t >= (int8_t)p->th || t <= (int8_t)p->tl;
                }
            }
            b->state = BUS_DONE;
            return;
        case 0xbe:                      // READ SCRATCHPAD: with several selected they collide
            for (int i = 0; i < b->count; i++) {
                part_t *p = b->dev[i];
                uint8_t s[9] = {
                    (uint8_t)p->raw, (uint8_t)(p->raw >> 8), p->th, p->tl, p->config, 0xff, 0x0c, 0x10, 0,
                };
                s[8] = onewire_virtual_crc8(s, 8);
                memcpy(b->out[i], s, 9);
            }
            _send(b, 9);
            return;
        case 0x4e:                      // WRITE SCRATCHPAD
            b->out_at = 0;
            b->state = BUS_WRITE_SCRATCH;
            return;
        case 0x48:                      // COPY SCRATCHPAD
            for (int i = 0; i < b->count; i++) {
                if (_listening(b, i)) {
                    part_t *p = b->dev[i];
                    p->ee_th = p->th;
                    p->ee_tl = p->tl;
                    p->ee_config = p->config;
                }
            }
            b->state = BUS_DONE;
            return;
        case 0xb8:                      // RECALL E2
            for (int i = 0; i < b->count; i++) {
                if (_listening(b, i)) {
                    part_t *p = b->dev[i];
                    p->th = p->ee_th;
                    p->tl = p->ee_tl;
                    p->config = p->ee_config;
                }
            }
            b->state = BUS_DONE;
            return;
        case 0xb4:                      // READ POWER SUPPLY: powered, not parasitic
            b->state = BUS_DONE;
            return;
        default:
            b->state = BUS_DONE;
    }
}

static void _byte_written(bus_t *b, uint8_t octet) {
    switch (b->state) {
        case BUS_IDLE:
            _rom_command(b, octet);
            return;
        case BUS_FUNCTION:
            _function(b, octet);
            return;
        case BUS_WRITE_SCRATCH: {
            for (int i = 0; i < b->count; i++) {
                if (_listening(b, i)) {
                    part_t *p = b->dev[i];
                    if (b->out_at == 0) {
                        p->th = octet;
                    } else if (b->out_at == 1) {
                        p->tl = octet;
                    } else {
                        p->config = (octet & 0x60) | 0x1f;
                    }
                }
            }
            if (++b->out_at == 3) {
                b->state = BUS_DONE;
            }
            return;
        }
        default:
            return;
    }
}

int onewire_virtual_write_bit(uint8_t pin, bool bit) {
    bus_t *b = _bus(pin, false);
    if (b == NULL) {
        return 0;
    }
    if (b->state == BUS_SEARCH) {
        if (b->search_step != 2) {
            b->state = BUS_DONE;        // a write where a read belongs: the devices give up
            return 0;
        }
        for (int i = 0; i < b->count; i++) {
            if (_bit(b->dev[i]->rom, b->search_bit) != bit) {
                b->selected &= ~(1u << i);
            }
        }
        b->search_step = 0;
        if (++b->search_bit == 64) {
            b->state = BUS_FUNCTION;
        }
        return 0;
    }
    if (b->state == BUS_MATCH) {
        for (int i = 0; i < b->count; i++) {
            if (_bit(b->dev[i]->rom, b->rom_at) != bit) {
                b->selected &= ~(1u << i);
            }
        }
        if (++b->rom_at == 64) {
            b->state = BUS_FUNCTION;
        }
        return 0;
    }
    if (b->state == BUS_SEND || b->state == BUS_DONE) {
        return 0;
    }
    b->octet |= (uint8_t)(bit << b->bits);
    if (++b->bits == 8) {
        uint8_t octet = b->octet;
        b->octet = 0;
        b->bits = 0;
        _byte_written(b, octet);
    }
    return 0;
}

int onewire_virtual_read_bit(uint8_t pin) {
    bus_t *b = _bus(pin, false);
    if (b == NULL) {
        return 1;                       // the pull-up
    }
    if (b->state == BUS_SEARCH) {
        int all = 1, all_inverse = 1;
        for (int i = 0; i < b->count; i++) {
            if (_listening(b, i)) {
                int v = _bit(b->dev[i]->rom, b->search_bit);
                all &= v;
                all_inverse &= !v;
            }
        }
        if (b->search_step == 0) {
            b->search_step = 1;
            return all;
        }
        if (b->search_step == 1) {
            b->search_step = 2;
            return all_inverse;
        }
        return 1;
    }
    if (b->state == BUS_SEND) {
        int v = 1;
        for (int i = 0; i < b->count; i++) {
            if (_listening(b, i)) {
                v &= _bit(b->out[i], b->out_at);
            }
        }
        if (++b->out_at == b->out_len * 8) {
            // READ ROM is followed by a function command; a scratchpad by nothing
            b->state = b->out_len == 8 ? BUS_FUNCTION : BUS_DONE;
        }
        return v;
    }
    return 1;                           // idle, a conversion done, external power
}

const desktop_onewire_ops_t onewire_virtual_ops = {
    .reset = onewire_virtual_reset,
    .read_bit = onewire_virtual_read_bit,
    .write_bit = onewire_virtual_write_bit,
};
