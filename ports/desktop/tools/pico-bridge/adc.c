// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

#include "hardware/adc.h"
#include "hardware/gpio.h"

#include "bridge_fw.h"

#define ADC_FIRST_PIN 26
#define ADC_LAST_PIN 28

void pb_adc_init(void) {
    adc_init();
}

size_t pb_handle_adc(uint8_t cmd, const uint8_t *in, size_t len, uint8_t *out) {
    if (cmd != PB_ADC_READ) {
        out[0] = PB_BAD_COMMAND;
        return 1;
    }
    if (len != 1) {
        out[0] = PB_BAD_ARG;
        return 1;
    }
    uint8_t pin = in[0];
    if (pin < ADC_FIRST_PIN || pin > ADC_LAST_PIN || !pb_pin_ok(pin)) {
        out[0] = PB_BAD_PIN;
        return 1;
    }
    if (!pb_pin_free(pin)) {
        out[0] = PB_PIN_IN_USE;
        return 1;
    }
    // The pad stays analog until GPIO_CONFIG or RESET makes it a digital pin again.
    adc_gpio_init(pin);
    adc_select_input(pin - ADC_FIRST_PIN);
    uint16_t value = adc_read();
    out[0] = PB_OK;
    out[1] = value & 0xff;
    out[2] = value >> 8;
    return 3;
}
