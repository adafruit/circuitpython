// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

#pragma once

// The measuring build: a name built into a board's firmware costs no RAM there, so the names
// this program finds are those of the board (a file of NUL-terminated names, sorted by bytes).

#include <stdbool.h>
#include <stddef.h>

#include "py/qstr.h"

// The pool of the board's names this program lacks, or NULL. Called by qstr_reset().
qstr_pool_t *measure_names_pool(const qstr_pool_t *const_pool);

// The names made at run time: the heap bytes their table and strings hold, or (exact) need.
size_t measure_names_bytes(bool exact);

// Writes the blocks the program can reach, their words and what it takes to read them, to a file.
size_t measure_list(void);

// True for a name of this program's own that the board does not have.
bool measure_name_hidden(const char *str, size_t len);
