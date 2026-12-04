// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

#pragma once

#include "py/obj.h"

// The names are copies: the program's strings go with its heap, the web workflow's Server stays.
typedef struct {
    mp_obj_base_t base;
    char hostname[64];          // RFC 6762 Appendix A - 63 bytes for label + 1 for NUL
    char instance_name[64];     // RFC 6763 Section 7.2 - 63 bytes + 1 for NUL
    bool inited;                // this one has the responder
    bool workflow;              // the web workflow's, also circuitpython.local
} mdns_server_obj_t;

// After a program (reset_port, while its heap is still there): its Server stops, the web
// workflow's stays.
void mdns_server_reset(void);
