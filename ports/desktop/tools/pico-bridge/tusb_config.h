// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

#pragma once

#define CFG_TUSB_RHPORT0_MODE OPT_MODE_DEVICE
#define CFG_TUD_ENABLED 1
#define CFG_TUD_ENDPOINT0_SIZE 64

// CDC 0: the fast protocol; CDC 1 on W boards: Bluetooth H4.
#if PB_BOARD == 1 || PB_BOARD == 3
#define CFG_TUD_CDC 2
#else
#define CFG_TUD_CDC 1
#endif
#define CFG_TUD_CDC_RX_BUFSIZE 16384
#define CFG_TUD_CDC_TX_BUFSIZE 2048
#define CFG_TUD_CDC_EP_BUFSIZE 512
