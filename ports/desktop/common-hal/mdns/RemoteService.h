// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

#pragma once

#include "py/obj.h"

#include "mdns_host.h"

// A service find() saw: a copy of what came, as the espressif port keeps it.
typedef struct {
    mp_obj_base_t base;
    mdns_host_found_t found;
} mdns_remoteservice_obj_t;
