// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2022 Scott Shawcroft for Adafruit Industries
//
// SPDX-License-Identifier: MIT

#pragma once

#include "py/obj.h"

typedef struct {
    mp_obj_base_t base;
    const mcu_pin_obj_t *dp;
    const mcu_pin_obj_t *dm;
} usb_host_port_obj_t;

// Called by usb_host.Port before it starts the USB PHY in host mode. Boards that
// need to route the USB pins to a host socket or power it (VBUS) do that here.
void espressif_board_usb_host_init(void);
