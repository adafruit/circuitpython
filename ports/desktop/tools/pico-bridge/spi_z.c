// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

// PB_SPI_WRITE_Z: compressed SPI writes. A request is copied into a slot and answered at once;
// both cores inflate slots, core 0 sends them in order by DMA. Any other request first waits until
// every slot has gone out (pb_z_drain), so a pin set after a write is set after its bytes.

#include <string.h>

#include "hardware/dma.h"
#include "hardware/spi.h"
#include "hardware/sync.h"
#include "pico/multicore.h"
#include "tusb.h"
#include "uzlib.h"

#include "bridge_fw.h"

// 1 for core 0 alone (to measure what core 1 adds).
#ifndef PB_Z_CORES
#define PB_Z_CORES 2
#endif

#define SLOTS 6
#define OUT_MAX 4096
// Core 0 inflates this much at a time, then serves USB.
#define CORE0_STEP 512

enum { EMPTY, FILLED, BUSY, READY, SENDING };

typedef struct {
    uint8_t in[PB_PAYLOAD_MAX];
    uint8_t out[OUT_MAX] __attribute__((aligned(4)));
    uint16_t in_len, want, out_len;
    volatile uint8_t state;
} slot_t;

static slot_t _slot[SLOTS];
static unsigned _head, _tail;           // the next slot to fill, the next to send
static int _sending = -1;
static int _dma = -1;
static spin_lock_t *_lock;
static volatile uint8_t _error = PB_OK;
static TINF_DATA _d[2];                 // per core
#if PB_Z_CORES > 1
static uint32_t _core1_stack[2048];
#endif

static void _send_next(void);

static int _no_more(struct uzlib_uncomp *d) {
    (void)d;
    return -1;
}

static int _claim(void) {
    uint32_t save = spin_lock_blocking(_lock);
    int found = -1;
    for (unsigned i = 0; i < SLOTS; i++) {
        unsigned k = (_tail + i) % SLOTS;
        if (_slot[k].state == FILLED) {
            _slot[k].state = BUSY;
            found = k;
            break;
        }
    }
    spin_unlock(_lock, save);
    return found;
}

static void _inflate(int k, int core) {
    slot_t *s = &_slot[k];
    TINF_DATA *d = &_d[core];
    memset(d, 0, sizeof(*d));
    d->source = s->in;
    d->source_limit = s->in + s->in_len;
    d->source_read_cb = _no_more;
    uzlib_uncompress_init(d, NULL, 0);
    d->dest_start = d->dest = s->out;
    uint8_t *end = s->out + s->want;
    unsigned step = core == 0 ? CORE0_STEP : OUT_MAX;
    int res;
    for (;;) {
        d->dest_limit = d->dest + step < end ? d->dest + step : end;
        res = uzlib_uncompress(d);
        if (res != TINF_OK || d->dest >= end) {
            break;
        }
        if (core == 0) {
            tud_task();
            _send_next();
        }
    }
    s->out_len = d->dest - s->out;
    if (res < 0 || s->out_len != s->want) {
        _error = PB_BAD_ARG;
    }
    __dmb();
    s->state = READY;
}

#if PB_Z_CORES > 1
static void _core1(void) {
    for (;;) {
        int k = _claim();
        if (k >= 0) {
            _inflate(k, 1);
        }
    }
}
#endif

void pb_z_init(void) {
    _lock = spin_lock_init(spin_lock_claim_unused(true));
    _dma = dma_claim_unused_channel(true);
    #if PB_Z_CORES > 1
    multicore_launch_core1_with_stack(_core1, _core1_stack, sizeof(_core1_stack));
    #endif
}

static void _send_next(void) {
    spi_inst_t *bus = pb_spi_bus();
    if (_sending >= 0 && !dma_channel_is_busy(_dma)) {
        _slot[_sending].state = EMPTY;
        _sending = -1;
    }
    if (_sending >= 0 || _slot[_tail].state != READY) {
        return;
    }
    slot_t *s = &_slot[_tail];
    __dmb();
    _sending = _tail;
    s->state = SENDING;
    _tail = (_tail + 1) % SLOTS;
    if (bus == NULL || s->out_len == 0) {
        return;
    }
    dma_channel_config c = dma_channel_get_default_config(_dma);
    channel_config_set_transfer_data_size(&c, DMA_SIZE_8);
    channel_config_set_dreq(&c, spi_get_dreq(bus, true));
    dma_channel_configure(_dma, &c, &spi_get_hw(bus)->dr, s->out, s->out_len, true);
}

void pb_z_pump(void) {
    _send_next();
    int k = _claim();
    if (k >= 0) {
        _inflate(k, 0);
        _send_next();
    }
}

static bool _idle(void) {
    for (unsigned i = 0; i < SLOTS; i++) {
        if (_slot[i].state != EMPTY) {
            return false;
        }
    }
    return true;
}

void pb_z_drain(void) {
    if (_idle()) {
        return;
    }
    while (!_idle()) {
        pb_z_pump();
        tud_task();
    }
    pb_spi_finish();
}

uint8_t pb_z_take_error(void) {
    uint8_t e = _error;
    _error = PB_OK;
    return e;
}

size_t pb_z_write(const uint8_t *in, size_t len, uint8_t *out) {
    size_t want = len >= 2 ? (size_t)(in[0] | in[1] << 8) : 0;
    if (pb_spi_bus() == NULL || len < 3 || want == 0 || want > OUT_MAX) {
        out[0] = PB_BAD_ARG;
        return 1;
    }
    while (_slot[_head].state != EMPTY) {
        pb_z_pump();
        tud_task();
    }
    slot_t *s = &_slot[_head];
    memcpy(s->in, in + 2, len - 2);
    s->in_len = len - 2;
    s->want = want;
    __dmb();
    s->state = FILLED;
    _head = (_head + 1) % SLOTS;
    out[0] = pb_z_take_error();
    return 1;
}
