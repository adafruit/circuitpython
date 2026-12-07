// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

// With --debug, the debug adapter (python/debugadapter.py, kept beside the program) is loaded
// into the fresh VM as a module and waits for the editor before the user's code runs, so a
// breakpoint on the first line of code.py is hit too. The adapter installs sys.settrace and
// returns. The editor presents a token (CIRCUITPY_DEBUG_TOKEN, else one made and printed here)
// before the adapter takes any other request.

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "py/compile.h"
#include "py/lexer.h"
#include "py/nlr.h"
#include "py/objmodule.h"
#include "py/runtime.h"
#include "shared-bindings/os/__init__.h"
#include "supervisor/port.h"

#include "desktop_port.h"
#include "platform.h"
#include "midi_in.h"
#include "playbook.h"

// The adapter's source, read from beside the program: the VM's own filesystem is the drive.
static char *read_adapter(size_t *len) {
    char path[PATH_MAX];
    snprintf(path, sizeof(path), "%s/debugadapter.py", desktop_options.exe_dir);
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        fprintf(stderr, "circuitpython: %s is missing\r\n", path);
        return NULL;
    }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *source = size > 0 ? malloc(size) : NULL;
    if (source == NULL || fread(source, 1, size, f) != (size_t)size) {
        fprintf(stderr, "circuitpython: cannot read %s\r\n", path);
        free(source);
        fclose(f);
        return NULL;
    }
    fclose(f);
    *len = size;
    return source;
}

#define DEBUG_TOKEN_ENV "CIRCUITPY_DEBUG_TOKEN"

// The process's token, the same after every reload; kept in the environment for a reset's process.
static const char *debug_token(void) {
    static char token[65];
    if (token[0] != '\0') {
        return token;
    }
    const char *given = getenv(DEBUG_TOKEN_ENV);
    if (given != NULL && given[0] != '\0') {
        if (strlen(given) >= sizeof(token)) {
            fprintf(stderr, "circuitpython: %s: at most %d characters\r\n", DEBUG_TOKEN_ENV, (int)sizeof(token) - 1);
            return NULL;
        }
        strcpy(token, given);
        return token;
    }
    uint8_t bytes[16];
    if (!common_hal_os_urandom(bytes, sizeof(bytes))) {
        fprintf(stderr, "circuitpython: no random numbers for a debug token\r\n");
        return NULL;
    }
    for (size_t i = 0; i < sizeof(bytes); i++) {
        snprintf(token + 2 * i, 3, "%02x", bytes[i]);
    }
    platform_set_env(DEBUG_TOKEN_ENV, token);
    fprintf(stderr, "circuitpython: debug port %d token %s\r\n", desktop_options.debug_port, token);
    return token;
}

void port_before_user_code(void) {
    // What was played while no program ran (after "Code done running") is not this run's.
    midi_in_reset();
    playbook_start();
    // For the tests of the fault report: a real fault, which no Python program should be able to cause.
    if (getenv("CIRCUITPY_TEST_HARD_FAULT") != NULL) {
        volatile int *volatile nowhere = NULL;
        *nowhere = 1;
    }
    if (desktop_options.debug_port <= 0) {
        return;
    }
    const char *token = debug_token();
    if (token == NULL) {
        fprintf(stderr, "circuitpython: the debug adapter did not start; running without it\r\n");
        return;
    }
    size_t len;
    char *source = read_adapter(&len);
    if (source == NULL) {
        return;
    }
    // The source is freed once, on the way that compiled it: a local changed after nlr_push()
    // is stale after an exception, so the failure path must not touch it.
    nlr_buf_t nlr;
    if (nlr_push(&nlr) == 0) {
        // The source becomes the module debugadapter, as an import would make it.
        mp_obj_t module = mp_obj_new_module(MP_QSTR_debugadapter);
        mp_obj_dict_t *globals = mp_obj_module_get_globals(module);
        mp_lexer_t *lex = mp_lexer_new_from_str_len(MP_QSTR_debugadapter_dot_py, source, len, 0);
        mp_parse_compile_execute(lex, MP_PARSE_FILE_INPUT, globals, globals);
        free(source);
        mp_obj_t start = mp_load_attr(module, MP_QSTR_start);
        const char *drive = desktop_options.drive_path;
        mp_obj_t start_args[3] = {
            MP_OBJ_NEW_SMALL_INT(desktop_options.debug_port),
            mp_obj_new_str(drive, strlen(drive)),
            mp_obj_new_str(token, strlen(token)),
        };
        mp_call_function_n_kw(start, 3, 0, start_args);
        nlr_pop();
    } else {
        mp_obj_print_exception(&mp_plat_print, MP_OBJ_FROM_PTR(nlr.ret_val));
        fprintf(stderr, "circuitpython: the debug adapter did not start; running without it\r\n");
    }
}
