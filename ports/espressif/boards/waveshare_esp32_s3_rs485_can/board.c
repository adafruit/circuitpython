// This file is part of the CircuitPython project: https://circuitpython.org
//
//
// SPDX-License-Identifier: MIT

#include "supervisor/board.h"
#include "common-hal/microcontroller/Pin.h"

// DE and /RE of the RS485 transceiver. The board pulls this line high, which
// turns the transmitter on and disturbs everything else on the bus. Keep it low,
// so the transceiver only receives unless a program drives the pin.
#define RS485_DE_NUMBER 21

// A constructor runs before app_main(). board_init() would be far too late: the
// safe mode window and mounting the filesystem come before it.
static void __attribute__((constructor)) rs485_receive_early(void) {
    config_pin_as_output_with_level(RS485_DE_NUMBER, false);
}

bool espressif_board_reset_pin_number(gpio_num_t pin_number) {
    if (pin_number == RS485_DE_NUMBER) {
        config_pin_as_output_with_level(pin_number, false);
        return true;
    }
    return false;
}

// Use the MP_WEAK supervisor/shared/board.c versions of routines not defined here.
