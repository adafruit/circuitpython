// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

// busio.UART: both UARTs on the pins the program picks (TX GPn with n % 4 == 0, RX n % 4 == 1,
// on an RP2350 also TX 2 and RX 3 through UART_AUX; UART (n + 4) / 8 % 2). What arrives goes to a
// ring from the interrupt, so nothing is lost while the loop is busy; the host reads what has
// arrived.

#include "hardware/gpio.h"
#include "hardware/irq.h"
#include "hardware/uart.h"

#include "bridge_fw.h"

#define RING 4096

typedef struct {
    bool on;
    uint8_t tx, rx;
    uint8_t ring[RING];
    volatile uint16_t head, tail;
} port_t;

static port_t _ports[2];

static uart_inst_t *_inst(int u) {
    return u == 0 ? uart0 : uart1;
}

static void _take(int u) {
    port_t *p = &_ports[u];
    while (uart_is_readable(_inst(u))) {
        uint8_t c = uart_getc(_inst(u));
        uint16_t next = (p->head + 1) % RING;
        if (next != p->tail) {
            p->ring[p->head] = c;
            p->head = next;
        }
    }
}

static void _rx_irq0(void) {
    _take(0);
}

static void _rx_irq1(void) {
    _take(1);
}

// The pin's UART for its role (0 TX, 1 RX), or -1.
static int _uart_of(uint8_t pin, int role) {
    if (!pb_pin_ok(pin)) {
        return -1;
    }
    bool aux = false;
    #if PICO_RP2350
    aux = pin % 4 == role + 2;
    #endif
    if (pin % 4 != role && !aux) {
        return -1;
    }
    return (pin + 4) / 8 % 2;
}

static void _off(int u) {
    port_t *p = &_ports[u];
    if (!p->on) {
        return;
    }
    uint irq = u == 0 ? UART0_IRQ : UART1_IRQ;
    uart_set_irq_enables(_inst(u), false, false);
    irq_set_enabled(irq, false);
    irq_remove_handler(irq, u == 0 ? _rx_irq0 : _rx_irq1);
    uart_deinit(_inst(u));
    uint8_t pins[2] = { p->tx, p->rx };
    for (int i = 0; i < 2; i++) {
        if (pins[i] != PB_NO_PIN) {
            gpio_init(pins[i]);
            pb_bus_pins &= ~(1u << pins[i]);
        }
    }
    p->on = false;
    p->head = p->tail = 0;
}

void pb_uart_off(void) {
    _off(0);
    _off(1);
}

static size_t _start(const uint8_t *in, size_t len, uint8_t *out) {
    if (len != 10 || in[0] > 1) {
        out[0] = PB_BAD_ARG;
        return 1;
    }
    int u = in[0];
    uint8_t tx = in[1], rx = in[2];
    uint32_t baud = in[3] | in[4] << 8 | in[5] << 16 | (uint32_t)in[6] << 24;
    uint8_t bits = in[7], parity = in[8], stop = in[9];
    if ((tx == PB_NO_PIN && rx == PB_NO_PIN)
        || (tx != PB_NO_PIN && _uart_of(tx, 0) != u)
        || (rx != PB_NO_PIN && _uart_of(rx, 1) != u)) {
        out[0] = PB_BAD_PIN;
        return 1;
    }
    if (baud == 0 || bits < 5 || bits > 8 || parity > PB_PARITY_ODD || stop < 1 || stop > 2) {
        out[0] = PB_BAD_ARG;
        return 1;
    }
    port_t *p = &_ports[u];
    if (p->on || (tx != PB_NO_PIN && !pb_pin_free(tx)) || (rx != PB_NO_PIN && !pb_pin_free(rx))) {
        out[0] = PB_PIN_IN_USE;
        return 1;
    }
    p->on = true;
    p->tx = tx;
    p->rx = rx;
    p->head = p->tail = 0;
    // Pins first: a UART enabled on a low RX line receives a 0x00.
    uint8_t pins[2] = { tx, rx };
    for (int i = 0; i < 2; i++) {
        if (pins[i] != PB_NO_PIN) {
            gpio_function_t f = GPIO_FUNC_UART;
            #if PICO_RP2350
            if (pins[i] % 4 >= 2) {
                f = GPIO_FUNC_UART_AUX;
            }
            #endif
            gpio_set_function(pins[i], f);
            pb_bus_pins |= 1u << pins[i];
        }
    }
    uint32_t actual = uart_init(_inst(u), baud);
    uart_parity_t par = parity == PB_PARITY_EVEN ? UART_PARITY_EVEN : parity == PB_PARITY_ODD ? UART_PARITY_ODD : UART_PARITY_NONE;
    uart_set_format(_inst(u), bits, stop, par);
    if (rx != PB_NO_PIN) {
        uint irq = u == 0 ? UART0_IRQ : UART1_IRQ;
        irq_set_exclusive_handler(irq, u == 0 ? _rx_irq0 : _rx_irq1);
        irq_set_enabled(irq, true);
        uart_set_irq_enables(_inst(u), true, false);
    }
    for (int i = 0; i < 4; i++) {
        out[1 + i] = actual >> (8 * i);
    }
    return 5;
}

size_t pb_handle_uart(uint8_t cmd, const uint8_t *in, size_t len, uint8_t *out) {
    out[0] = PB_OK;
    if (cmd == PB_UART_START) {
        return _start(in, len, out);
    }
    if (len < 1 || in[0] > 1) {
        out[0] = PB_BAD_ARG;
        return 1;
    }
    if (cmd == PB_UART_STOP) {
        _off(in[0]);
        return 1;
    }
    if (!_ports[in[0]].on) {
        out[0] = PB_BAD_ARG;
        return 1;
    }
    int u = in[0];
    port_t *p = &_ports[u];
    switch (cmd) {
        case PB_UART_WRITE:
            if (p->tx == PB_NO_PIN) {
                out[0] = PB_BAD_ARG;
                return 1;
            }
            uart_write_blocking(_inst(u), in + 1, len - 1);
            return 1;
        case PB_UART_READ: {
            if (len != 3) {
                out[0] = PB_BAD_ARG;
                return 1;
            }
            size_t most = in[1] | in[2] << 8;
            if (most > PB_PAYLOAD_MAX - 1) {
                most = PB_PAYLOAD_MAX - 1;
            }
            size_t n = 0;
            while (n < most && p->tail != p->head) {
                out[1 + n++] = p->ring[p->tail];
                p->tail = (p->tail + 1) % RING;
            }
            return 1 + n;
        }
        default:
            out[0] = PB_BAD_COMMAND;
            return 1;
    }
}
