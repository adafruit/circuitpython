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
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "py/mperrno.h"
#include "py/mpstate.h"

#include "control_api.h"
#include "desktop_port.h"
#include "platform.h"
#include "panel.h"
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
    // The device's channels as they were when posted, and the model's moves of them.
    int count;
    char names[I2C_VIRTUAL_CHANNELS][16];
    double values[I2C_VIRTUAL_CHANNELS];
    char set[160];
} transfer_t;

static pthread_mutex_t _lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t _changed = PTHREAD_COND_INITIALIZER;
static transfer_t _t;
static bool _ended(const char *name, int *status);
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
    _t.count = dev->model->channel_count;
    for (int c = 0; c < _t.count; c++) {
        snprintf(_t.names[c], sizeof(_t.names[c]), "%s", dev->model->channels[c].name);
        _t.values[c] = dev->value[c];
    }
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
    char set[sizeof(_t.set)];
    memcpy(set, _t.set, sizeof(set));
    _t.pending = false;
    pthread_mutex_unlock(&_lock);
    // "temperature=30.5;humidity=40": the model moves its own sliders.
    for (char *item = strtok(set, ";"); answered && item != NULL; item = strtok(NULL, ";")) {
        char *eq = strchr(item, '=');
        for (int c = 0; eq != NULL && c < dev->model->channel_count; c++) {
            if (strncmp(item, dev->model->channels[c].name, (size_t)(eq - item)) == 0
                && dev->model->channels[c].name[eq - item] == '\0') {
                i2c_virtual_set(dev, c, strtod(eq + 1, NULL));
                panel_changed();
            }
        }
    }
    if (!answered) {
        if (!interrupted) {
            int status;
            if (_ended(dev->name, &status)) {
                fprintf(stderr, "virtual: I2C model %s did not answer in %d s: its model process ended (status %d), "
                    "see its message above\r\n", dev->name, I2C_MODEL_ANSWER_MS / 1000, status);
            } else {
                fprintf(stderr, "virtual: I2C model %s did not answer in %d s\r\n", dev->name, I2C_MODEL_ANSWER_MS / 1000);
            }
        }
        return -MP_ETIMEDOUT;
    }
    return nack ? -MP_EIO : 0;
}

// ---- the control API's side ----

int i2c_model_register(const char *lines, api_buf_t *out) {
    char name[16] = "";
    unsigned address = 0;
    i2c_virtual_channel_t channels[I2C_VIRTUAL_CHANNELS];
    char text[I2C_VIRTUAL_CHANNELS][2][16];
    int count = 0;
    const char *why = NULL;
    const char *p = lines;
    while (*p != '\0' && why == NULL) {
        char line[160];
        size_t n = strcspn(p, "\r\n");
        snprintf(line, sizeof(line), "%.*s", (int)(n < sizeof(line) - 1 ? n : sizeof(line) - 1), p);
        p += n;
        p += strspn(p, "\r\n");
        char word[16];
        if (sscanf(line, "%15s", word) != 1) {
            continue;
        }
        if (strcmp(word, "name") == 0) {
            if (sscanf(line, "name %15s", name) != 1 || strlen(line) > 5 + 11) {
                why = "a name of 1 to 11 characters";
            }
        } else if (strcmp(word, "address") == 0) {
            address = (unsigned)strtoul(line + 7, NULL, 0);
        } else if (strcmp(word, "channel") == 0 && count < I2C_VIRTUAL_CHANNELS) {
            i2c_virtual_channel_t *ch = &channels[count];
            int decimals = 2;
            if (sscanf(line, "channel %15s %15s %lf %lf %lf %d", text[count][0], text[count][1], &ch->min, &ch->max,
                &ch->initial, &decimals) < 5) {
                why = "a channel is: channel NAME UNIT MIN MAX INITIAL [DECIMALS]";
            }
            ch->name = text[count][0];
            ch->unit = strcmp(text[count][1], "-") == 0 ? "" : text[count][1];
            ch->decimals = decimals;
            count++;
        } else if (strcmp(word, "channel") == 0) {
            why = "4 channels at most";
        } else {
            why = "unknown line (name, address, channel)";
        }
    }
    int id = why == NULL ? i2c_virtual_python_register(name, address, channels, count, &why) : -1;
    if (id < 0) {
        api_buf_add(out, "{\"error\": ", 10);
        api_buf_json_string(out, why, strlen(why));
        api_buf_add(out, "}", 1);
        return 400;
    }
    api_buf_printf(out, "{\"id\": %d}", id);
    return 200;
}

int i2c_model_detach(int id, api_buf_t *out) {
    i2c_virtual_device_t *dev = i2c_virtual_device(id);
    if (dev == NULL || !i2c_virtual_is_python(dev)) {
        api_buf_add(out, "{\"error\": \"no such model\"}", 26);
        return 404;
    }
    i2c_virtual_detach(dev);
    api_buf_add(out, "{}", 2);
    return 200;
}

static int _hexval(char c) {
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

// The answer to the transfer a client took; one for another seq (given up on) is dropped.
static void _take_answer(const char *body) {
    double id, seq, nack = 0;
    if (!control_api_json_field(body, "id", NULL, &id) || !control_api_json_field(body, "seq", NULL, &seq)) {
        return;
    }
    control_api_json_field(body, "nack", NULL, &nack);
    char *data = NULL, *set = NULL;
    control_api_json_field(body, "data", &data, NULL);
    control_api_json_field(body, "set", &set, NULL);
    pthread_mutex_lock(&_lock);
    if (_t.pending && _t.taken && !_t.answered && (uint32_t)seq == _t.seq && (int)id == _t.id) {
        _t.nack = (int)nack != 0;
        if (_t.op == 'r' && !_t.nack) {
            memset(_t.in, 0, _t.len);
            for (size_t i = 0; data != NULL && i < _t.len && data[2 * i] != '\0' && data[2 * i + 1] != '\0'; i++) {
                int hi = _hexval(data[2 * i]), lo = _hexval(data[2 * i + 1]);
                if (hi < 0 || lo < 0) {
                    break;
                }
                _t.in[i] = (uint8_t)(hi << 4 | lo);
            }
        }
        snprintf(_t.set, sizeof(_t.set), "%s", set != NULL ? set : "");
        _t.answered = true;
        pthread_cond_broadcast(&_changed);
    }
    pthread_mutex_unlock(&_lock);
    free(data);
    free(set);
}

// Whether slot id is in the list "0,3,5" (URL-encoded commas too).
static bool _wanted(const char *ids, int id) {
    for (const char *p = ids; *p != '\0';) {
        char *end;
        long n = strtol(p, &end, 10);
        if (end == p) {
            p++;
            continue;
        }
        if (n == id) {
            return true;
        }
        p = end;
    }
    return false;
}

int i2c_model_serve(const char *body, const char *ids, api_buf_t *out) {
    if (body[0] != '\0') {
        _take_answer(body);
    }
    struct timespec end = _after_ms(I2C_MODEL_SERVE_MS);
    pthread_mutex_lock(&_lock);
    while (!(_t.pending && !_t.taken && _wanted(ids, _t.id))) {
        if (pthread_cond_timedwait(&_changed, &_lock, &end) != 0) {
            break;
        }
    }
    if (!(_t.pending && !_t.taken && _wanted(ids, _t.id))) {
        pthread_mutex_unlock(&_lock);
        return 204;
    }
    _t.taken = true;
    api_buf_printf(out, "{\"id\": %d, \"seq\": %lu, \"boot\": \"%s\", \"op\": \"%s\", ", _t.id,
        (unsigned long)_t.seq, control_api_boot(), _t.op == 'r' ? "read" : "write");
    if (_t.op == 'r') {
        api_buf_printf(out, "\"len\": %lu", (unsigned long)_t.len);
    } else {
        api_buf_add(out, "\"data\": \"", 9);
        for (size_t i = 0; i < _t.len; i++) {
            api_buf_printf(out, "%02x", _t.out[i]);
        }
        api_buf_add(out, "\"", 1);
    }
    api_buf_add(out, ", \"values\": {", 13);
    for (int c = 0; c < _t.count; c++) {
        if (c > 0) {
            api_buf_add(out, ", ", 2);
        }
        api_buf_json_string(out, _t.names[c], strlen(_t.names[c]));
        api_buf_printf(out, ": %.6g", _t.values[c]);
    }
    api_buf_add(out, "}}", 2);
    pthread_mutex_unlock(&_lock);
    return 200;
}

// ---- the board file's model processes ----

#define PLANNED_MAX 12

static struct {
    char name[12];
    unsigned address;
    char path[512];
} _planned[PLANNED_MAX];
static int _planned_count;
static platform_child_t *_child;    // serves them all
static bool _child_ended;
static int _child_status;

bool i2c_model_plan(const char *name, const char *spec, const char *path, const char **why) {
    unsigned address = 0;
    if (sscanf(spec, "%*s %i", &address) != 1) {
        *why = "model= needs an address before it (python 0x53 model=FILE)";
        return false;
    }
    if (_planned_count == PLANNED_MAX) {
        *why = "more than 12 models";
        return false;
    }
    snprintf(_planned[_planned_count].name, sizeof(_planned[0].name), "%s", name);
    _planned[_planned_count].address = address;
    snprintf(_planned[_planned_count].path, sizeof(_planned[0].path), "%s", path);
    _planned_count++;
    // The model processes reach the program through the API: on, at a port of its own.
    if (desktop_options.api_port < 0) {
        desktop_options.api_port = 0;
    }
    return true;
}

static void _stop_models(void) {
    if (_child != NULL && !_child_ended) {
        platform_child_kill(_child);
    }
    _child = NULL;
}

// A planned model's process has ended: said with a transfer's timeout.
static bool _ended(const char *name, int *status) {
    bool planned = false;
    for (int i = 0; i < _planned_count; i++) {
        planned = planned || strcmp(_planned[i].name, name) == 0;
    }
    if (!planned || _child == NULL) {
        return false;
    }
    if (!_child_ended && platform_child_ended(_child, &_child_status)) {
        _child_ended = true;
    }
    *status = _child_status;
    return _child_ended;
}

// Python as given, else CIRCUITPY_PYTHON, else python3 or python in PATH: one that runs.
static const char *_python(void) {
    const char *given = desktop_options.python != NULL ? desktop_options.python : getenv("CIRCUITPY_PYTHON");
    const char *tries[] = { given, given == NULL || *given == '\0' ? "python3" : NULL, given == NULL || *given == '\0' ? "python" : NULL };
    for (size_t i = 0; i < sizeof(tries) / sizeof(tries[0]); i++) {
        if (tries[i] == NULL || *tries[i] == '\0') {
            continue;
        }
        const char *probe[] = { tries[i], "--version", NULL };
        platform_child_t *child = platform_spawn(probe, NULL, true);
        if (child != NULL && platform_child_wait(child) == 0) {
            return tries[i];
        }
    }
    return NULL;
}

// cpapi.py beside the program (a release), else in tools/ of the source tree (build-*/..).
static bool _cpapi(char *out, size_t len) {
    char dir[512];
    platform_exe_dir(dir, sizeof(dir));
    const char *tries[] = { "%s/cpapi.py", "%s/../tools/cpapi.py" };
    for (size_t i = 0; i < 2; i++) {
        snprintf(out, len, tries[i], dir);
        FILE *f = fopen(out, "r");
        if (f != NULL) {
            fclose(f);
            return true;
        }
    }
    return false;
}

bool i2c_model_start(void) {
    if (_planned_count == 0) {
        return true;
    }
    const char *python = _python();
    if (python == NULL) {
        fprintf(stderr, "circuitpython: no Python for %s's model (--python PATH, or CIRCUITPY_PYTHON)\n", _planned[0].name);
        return false;
    }
    char cpapi[600];
    if (!_cpapi(cpapi, sizeof(cpapi))) {
        fprintf(stderr, "circuitpython: no cpapi.py for %s's model, beside the program or in ../tools\n", _planned[0].name);
        return false;
    }
    char url[64], address[PLANNED_MAX][8];
    snprintf(url, sizeof(url), "http://127.0.0.1:%d/", control_api_port());
    #ifdef _WIN32
    _putenv_s("CIRCUITPY_API_TOKEN", control_api_token());
    #else
    setenv("CIRCUITPY_API_TOKEN", control_api_token(), 1);
    #endif
    // One process serves them all: cpapi.py model URL --owned --serve NAME ADDRESS FILE ...
    const char *argv[6 + 4 * PLANNED_MAX];
    int n = 0;
    argv[n++] = python;
    argv[n++] = cpapi;
    argv[n++] = "model";
    argv[n++] = url;
    argv[n++] = "--owned";
    for (int i = 0; i < _planned_count; i++) {
        snprintf(address[i], sizeof(address[i]), "0x%02x", _planned[i].address);
        argv[n++] = "--serve";
        argv[n++] = _planned[i].name;
        argv[n++] = address[i];
        argv[n++] = _planned[i].path;
    }
    argv[n] = NULL;
    _child = platform_spawn(argv, NULL, false);
    if (_child == NULL) {
        fprintf(stderr, "circuitpython: %s's model did not start (%s %s)\n", _planned[0].name, python, cpapi);
        return false;
    }
    for (int i = 0; i < _planned_count; i++) {
        fprintf(stderr, "virtual: I2C model %s: %s (pid %d)\r\n", _planned[i].name, _planned[i].path, platform_child_pid(_child));
    }
    atexit(_stop_models);
    return true;
}
