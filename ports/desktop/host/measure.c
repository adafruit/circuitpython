// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

#include "py/mpconfig.h"

#if CIRCUITPY_MEASURE

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "py/gc.h"
#include "py/mpstate.h"
#include "measure.h"

static const char **_names;
static size_t _count;
static qstr_pool_t *_extra;
static bool _loaded;

static bool _board_has(const char *str, size_t len) {
    size_t low = 0;
    size_t high = _count;
    while (low < high) {
        size_t mid = (low + high) / 2;
        int cmp = strncmp(_names[mid], str, len);
        if (cmp == 0 && _names[mid][len] != 0) {
            cmp = 1;
        }
        if (cmp == 0) {
            return true;
        }
        if (cmp < 0) {
            low = mid + 1;
        } else {
            high = mid;
        }
    }
    return false;
}

bool measure_name_hidden(const char *str, size_t len) {
    return _count != 0 && !_board_has(str, len);
}

static void _load(const char *path, const qstr_pool_t *const_pool) {
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        fprintf(stderr, "measure: cannot open %s\n", path);
        exit(1);
    }
    fseek(f, 0, SEEK_END);
    size_t size = ftell(f);
    rewind(f);
    char *buf = malloc(size + 1);
    size = fread(buf, 1, size, f);
    fclose(f);
    buf[size] = 0;
    size_t count = 0;
    for (size_t i = 0; i < size; i++) {
        count += buf[i] == 0;
    }
    const char **names = malloc((count + 1) * sizeof(char *));
    count = 0;
    for (char *p = buf; p < buf + size; p += strlen(p) + 1) {
        names[count++] = p;
    }
    // Nothing is hidden yet, so this finds every name of the program.
    qstr_pool_t *pool = calloc(1, sizeof(qstr_pool_t) + count * sizeof(char *));
    pool->lengths = malloc((count + 1) * sizeof(qstr_len_t));
    #if MICROPY_QSTR_BYTES_IN_HASH
    pool->hashes = malloc((count + 1) * sizeof(qstr_hash_t));
    #endif
    for (size_t i = 0; i < count; i++) {
        size_t len = strlen(names[i]);
        if (len == 0 || qstr_find_strn(names[i], len) != MP_QSTRnull) {
            continue;
        }
        pool->qstrs[pool->len] = names[i];
        pool->lengths[pool->len] = len;
        #if MICROPY_QSTR_BYTES_IN_HASH
        pool->hashes[pool->len] = qstr_compute_hash((const byte *)names[i], len);
        #endif
        pool->len++;
    }
    pool->prev = const_pool;
    pool->total_prev_len = const_pool->total_prev_len + const_pool->len;
    pool->is_sorted = 1;
    pool->alloc = const_pool->alloc;
    if (pool->len > 0) {
        _extra = pool;
    }
    _names = names;
    _count = count;
}

size_t measure_names_bytes(bool exact) {
    size_t total = 0;
    for (const qstr_pool_t *pool = MP_STATE_VM(last_pool); pool != NULL; pool = pool->prev) {
        if (!gc_ptr_on_heap((void *)pool)) {
            break; // the board's names
        }
        if (!exact) {
            total += gc_nbytes(pool);
        }
        for (size_t i = 0; i < pool->len; i++) {
            const char *str = pool->qstrs[i];
            bool on_heap = gc_ptr_on_heap((void *)str); // not in a mapped .mpy
            if (exact) {
                total += sizeof(char *) + sizeof(qstr_len_t) + (on_heap ? pool->lengths[i] + 1u : 0u);
                #if MICROPY_QSTR_BYTES_IN_HASH
                total += sizeof(qstr_hash_t);
                #endif
            } else if (on_heap && ((uintptr_t)str & (MICROPY_BYTES_PER_GC_BLOCK - 1)) == 0) {
                // Strings share a chunk; only its first one starts a block that has a size.
                total += gc_nbytes(str);
            }
        }
    }
    return total;
}

qstr_pool_t *measure_names_pool(const qstr_pool_t *const_pool) {
    if (!_loaded) {
        _loaded = true;
        const char *path = getenv("CIRCUITPY_MEASURE_NAMES");
        if (path != NULL) {
            _load(path, const_pool);
        }
    }
    return _extra;
}

#endif
