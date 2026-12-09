// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

// The virtual I2C bus's Python models: a transfer waits on the VM thread for a CPython client
// that takes it through the control API (POST /api/i2c/serve) and answers.

#include "i2c_model.h"

#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "py/mperrno.h"
#include "py/mpstate.h"

#include "control_api.h"
#if CIRCUITPY_SDL
#include "sdl_host.h"
#endif

// The one transfer in flight; the VM thread owns it while it waits.
typedef struct {
    bool pending;               // posted, not yet answered or given up
    bool taken;                 // a client has it
    bool answered;
    bool nack;
    int id;                     // the device's slot
    uint32_t seq;
    char op;
    const uint8_t *out;
    uint8_t *in;
    size_t len;
} transfer_t;

static pthread_mutex_t _lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t _changed = PTHREAD_COND_INITIALIZER;
static transfer_t _t;
static uint32_t _seq;

static struct timespec _after_ms(int ms) {
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    t.tv_sec += ms / 1000;
    t.tv_nsec += (long)(ms % 1000) * 1000000L;
    if (t.tv_nsec >= 1000000000L) {
        t.tv_sec++;
        t.tv_nsec -= 1000000000L;
    }
    return t;
}

static int64_t _now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

int i2c_model_transfer(i2c_virtual_device_t *dev, char op, const uint8_t *out, size_t len, uint8_t *in) {
    pthread_mutex_lock(&_lock);
    memset(&_t, 0, sizeof(_t));
    _t.pending = true;
    _t.id = i2c_virtual_device_index(dev);
    _t.seq = ++_seq;
    _t.op = op;
    _t.out = out;
    _t.in = in;
    _t.len = len;
    pthread_cond_broadcast(&_changed);
    int64_t end = _now_ms() + I2C_MODEL_ANSWER_MS;
    bool interrupted = false;
    // In short slices: the API's VM requests (a registration, panel lines) and the window go on.
    while (!_t.answered && _now_ms() < end) {
        struct timespec slice = _after_ms(10);
        pthread_cond_timedwait(&_changed, &_lock, &slice);
        if (_t.answered) {
            break;
        }
        pthread_mutex_unlock(&_lock);
        control_api_vm_task();
        #if CIRCUITPY_SDL
        desktop_sdl_task();
        #endif
        interrupted = MP_STATE_THREAD(mp_pending_exception) != MP_OBJ_NULL;
        pthread_mutex_lock(&_lock);
        if (interrupted) {
            break;
        }
    }
    bool answered = _t.answered, nack = _t.nack;
    _t.pending = false;
    pthread_mutex_unlock(&_lock);
    if (!answered) {
        if (!interrupted) {
            fprintf(stderr, "virtual: I2C model %s did not answer in %d s\r\n", dev->name, I2C_MODEL_ANSWER_MS / 1000);
        }
        return -MP_ETIMEDOUT;
    }
    return nack ? -MP_EIO : 0;
}
