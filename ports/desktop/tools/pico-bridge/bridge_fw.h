// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "protocol.h"

#define PB_PIN_COUNT 30

// A request's handler: writes the reply's payload (status first) to out, returns its length.
// out has room for PB_PAYLOAD_MAX bytes.
typedef size_t (*pb_handler_t)(uint8_t cmd, const uint8_t *in, size_t len, uint8_t *out);

size_t pb_handle_gpio(uint8_t cmd, const uint8_t *in, size_t len, uint8_t *out);
size_t pb_handle_i2c(uint8_t cmd, const uint8_t *in, size_t len, uint8_t *out);
size_t pb_handle_spi(uint8_t cmd, const uint8_t *in, size_t len, uint8_t *out);
size_t pb_handle_adc(uint8_t cmd, const uint8_t *in, size_t len, uint8_t *out);
size_t pb_handle_pwm(uint8_t cmd, const uint8_t *in, size_t len, uint8_t *out);
size_t pb_handle_neopixel(uint8_t cmd, const uint8_t *in, size_t len, uint8_t *out);
size_t pb_handle_uart(uint8_t cmd, const uint8_t *in, size_t len, uint8_t *out);
size_t pb_handle_encoder(uint8_t cmd, const uint8_t *in, size_t len, uint8_t *out);
size_t pb_handle_pulse(uint8_t cmd, const uint8_t *in, size_t len, uint8_t *out);
size_t pb_handle_onewire(uint8_t cmd, const uint8_t *in, size_t len, uint8_t *out);
size_t pb_handle_counter(uint8_t cmd, const uint8_t *in, size_t len, uint8_t *out);
// countio takes a whole PWM slice: false when a PWM pin has it.
bool pb_pwm_claim_slice(uint8_t slice);
void pb_pwm_release_slice(uint8_t slice);
void pb_counter_off(void);
// A peripheral off, its pins back to inputs.
void pb_i2c_off(void);
void pb_spi_off(void);
struct spi_inst *pb_spi_bus(void);      // NULL when SPI is off
void pb_spi_finish(void);

// spi_z.c: PB_SPI_WRITE_Z.
void pb_z_init(void);
void pb_z_pump(void);                   // from the main loop
void pb_z_drain(void);                  // before any other request
uint8_t pb_z_take_error(void);
size_t pb_z_write(const uint8_t *in, size_t len, uint8_t *out);
void pb_pwm_off(void);
void pb_uart_off(void);
void pb_encoder_off(void);
void pb_pulse_off(void);

// Start-up of what needs it once: the ADC, NeoPixel's PIO program, the GPIO edge interrupt.
void pb_adc_init(void);
void pb_neopixel_init(void);
void pb_edges_init(void);
// A GPIO edge on a pin the encoders or PulseIn watch (edges.c calls them from the interrupt).
void pb_encoder_edge(unsigned pin);
void pb_pulse_edge(unsigned pin);
bool pb_pulse_owns(unsigned pin);
bool pb_encoder_owns(unsigned pin);
// After a too fast signal: the interrupt is back, the next edge starts afresh.
void pb_edges_poll(void);
void pb_pulse_resync(unsigned pin);
void pb_encoder_resync(unsigned pin);

// Bluetooth on CDC 1 (W boards): start the CYW43 (false = it did not), then serve it in the loop.
bool pb_ble_init(void);
void pb_ble_task(void);

// A pin free for a peripheral: allowed and not held by another one.
bool pb_pin_free(uint8_t pin);

// A pin a program may use: under 30, and on a W board not one the CYW43 holds (23, 24, 25, 29).
bool pb_pin_ok(uint8_t pin);
// The pins the buses hold, one bit each: GPIO refuses them.
extern uint32_t pb_bus_pins;
// Every pin outside keep_mask back to an input with no pull.
void pb_gpio_reset(uint32_t keep_mask);
