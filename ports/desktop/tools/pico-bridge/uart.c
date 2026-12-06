// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

// busio.UART: one UART on the pins the program picks (TX GPn with n % 4 == 0, RX n % 4 == 1;
// UART (n + 4) / 8 % 2). What arrives goes to a ring from the interrupt, so nothing is lost while
// the loop is busy; the host reads what has arrived.

#include "hardware/gpio.h"
#include "hardware/irq.h"
#include "hardware/uart.h"

#include "bridge_fw.h"

#define RING 4096

static uart_inst_t *_uart;
static uint8_t _tx, _rx;
static uint8_t _ring[RING];
static volatile uint16_t _head, _tail;

static void _rx_irq(void) {
    while (uart_is_readable(_uart)) {
        uint8_t c = uart_getc(_uart);
        uint16_t next = (_head + 1) % RING;
        if (next != _tail) {
            _ring[_head] = c;
            _head = next;
        }
    }
}

static uint8_t _index(uint8_t pin) {
    return (pin + 4) / 8 % 2;
}

void pb_uart_off(void) {
    if (_uart == NULL) {
        return;
    }
    uint irq = _uart == uart0 ? UART0_IRQ : UART1_IRQ;
    uart_set_irq_enables(_uart, false, false);
    irq_set_enabled(irq, false);
    irq_remove_handler(irq, _rx_irq);
    uart_deinit(_uart);
    uint8_t pins[2] = { _tx, _rx };
    for (int i = 0; i < 2; i++) {
        if (pins[i] != PB_NO_PIN) {
            gpio_init(pins[i]);
            pb_bus_pins &= ~(1u << pins[i]);
        }
    }
    _uart = NULL;
    _head = _tail = 0;
}

size_t pb_handle_uart(uint8_t cmd, const uint8_t *in, size_t len, uint8_t *out) {
    out[0] = PB_OK;
    switch (cmd) {
        case PB_UART_START: {
            if (len != 9) {
                out[0] = PB_BAD_ARG;
                return 1;
            }
            uint8_t tx = in[0], rx = in[1];
            uint32_t baud = in[2] | in[3] << 8 | in[4] << 16 | (uint32_t)in[5] << 24;
            uint8_t bits = in[6], parity = in[7], stop = in[8];
            if ((tx == PB_NO_PIN && rx == PB_NO_PIN)
                || (tx != PB_NO_PIN && (!pb_pin_ok(tx) || tx % 4 != 0))
                || (rx != PB_NO_PIN && (!pb_pin_ok(rx) || rx % 4 != 1))
                || (tx != PB_NO_PIN && rx != PB_NO_PIN && _index(tx) != _index(rx))) {
                out[0] = PB_BAD_PIN;
                return 1;
            }
            if (baud == 0 || bits < 5 || bits > 8 || parity > PB_PARITY_ODD || stop < 1 || stop > 2) {
                out[0] = PB_BAD_ARG;
                return 1;
            }
            if (_uart != NULL || (tx != PB_NO_PIN && !pb_pin_free(tx)) || (rx != PB_NO_PIN && !pb_pin_free(rx))) {
                out[0] = PB_PIN_IN_USE;
                return 1;
            }
            _uart = _index(tx != PB_NO_PIN ? tx : rx) ? uart1 : uart0;
            _tx = tx;
            _rx = rx;
            _head = _tail = 0;
            // Pins first: a UART enabled on a low RX line receives a 0x00.
            uint8_t pins[2] = { tx, rx };
            for (int i = 0; i < 2; i++) {
                if (pins[i] != PB_NO_PIN) {
                    gpio_set_function(pins[i], GPIO_FUNC_UART);
                    pb_bus_pins |= 1u << pins[i];
                }
            }
            uint32_t actual = uart_init(_uart, baud);
            uart_parity_t p = parity == PB_PARITY_EVEN ? UART_PARITY_EVEN : parity == PB_PARITY_ODD ? UART_PARITY_ODD : UART_PARITY_NONE;
            uart_set_format(_uart, bits, stop, p);
            if (rx != PB_NO_PIN) {
                uint irq = _uart == uart0 ? UART0_IRQ : UART1_IRQ;
                irq_set_exclusive_handler(irq, _rx_irq);
                irq_set_enabled(irq, true);
                uart_set_irq_enables(_uart, true, false);
            }
            for (int i = 0; i < 4; i++) {
                out[1 + i] = actual >> (8 * i);
            }
            return 5;
        }
        case PB_UART_WRITE:
            if (_uart == NULL || _tx == PB_NO_PIN) {
                out[0] = PB_BAD_ARG;
                return 1;
            }
            uart_write_blocking(_uart, in, len);
            return 1;
        case PB_UART_READ: {
            if (_uart == NULL || len != 2) {
                out[0] = PB_BAD_ARG;
                return 1;
            }
            size_t most = in[0] | in[1] << 8;
            if (most > PB_PAYLOAD_MAX - 1) {
                most = PB_PAYLOAD_MAX - 1;
            }
            size_t n = 0;
            while (n < most && _tail != _head) {
                out[1 + n++] = _ring[_tail];
                _tail = (_tail + 1) % RING;
            }
            return 1 + n;
        }
        case PB_UART_STOP:
            pb_uart_off();
            return 1;
        default:
            out[0] = PB_BAD_COMMAND;
            return 1;
    }
}
