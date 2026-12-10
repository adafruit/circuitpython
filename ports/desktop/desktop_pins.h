// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "shared-bindings/digitalio/DigitalInOut.h"

// A bus a backend offers: the pins are checked and claimed by common-hal/busio before these run.
#define DESKTOP_BUS_ANY_PIN 0xff          // a virtual bus: on any pins
#define DESKTOP_BUS_CHOSEN_PIN 0xfe       // a real bus on the pins the program picks (use_pins says which may)
typedef struct {
    uint8_t scl, sda;                   // the pin numbers the bus is on, or one of the two above
    bool (*construct)(uint32_t frequency, uint32_t *actual_hz);
    void (*deinit)(void);
    int (*write)(uint16_t address, const uint8_t *data, size_t len, bool stop);   // 0 or -MP_E*
    int (*read)(uint16_t address, uint8_t *data, size_t len);                     // after write(stop=false): a repeated start
    // DESKTOP_BUS_CHOSEN_PIN: the pins, before construct(); false = not a pair this bus can use.
    bool (*use_pins)(uint8_t scl, uint8_t sda);
} desktop_i2c_ops_t;

typedef enum {
    DESKTOP_SPI_OK,
    DESKTOP_SPI_BAD_BITS,                 // busio returns False, as the API asks
    DESKTOP_SPI_BAD_MODE,                 // the clock phase or polarity: a ValueError
    DESKTOP_SPI_FAILED,                   // the device refused the settings: an OSError
} desktop_spi_result_t;

typedef struct {
    uint8_t sck, mosi, miso;            // the pin numbers the bus is on, or DESKTOP_BUS_ANY_PIN / _CHOSEN_PIN
    bool (*construct)(bool has_mosi, bool has_miso);    // false = the device is lost
    void (*deinit)(void);
    desktop_spi_result_t (*configure)(uint32_t hz, uint8_t polarity, uint8_t phase, uint8_t bits, uint32_t *actual_hz);
    // len bytes: out (or fill when NULL) goes out, in (when not NULL) comes in. false = failed.
    bool (*transfer)(const uint8_t *out, uint8_t fill, uint8_t *in, size_t len);
    // DESKTOP_BUS_CHOSEN_PIN: the pins (0xff for none), before construct(); false = not usable.
    bool (*use_pins)(uint8_t sck, uint8_t mosi, uint8_t miso);
} desktop_spi_ops_t;

// What a backend's peripheral answered: the exception common-hal raises follows from it.
typedef enum {
    DESKTOP_HW_OK,
    DESKTOP_HW_BAD_PIN,                 // not a pin this can use: ValueError
    DESKTOP_HW_BAD_ARG,                 // a setting it cannot have (a frequency): ValueError
    DESKTOP_HW_IN_USE,                  // its hardware is taken: RuntimeError or ValueError
    DESKTOP_HW_LOST,                    // the device is gone: OSError
} desktop_hw_result_t;

typedef struct {
    desktop_hw_result_t (*start)(uint8_t pin, uint32_t hz, uint16_t duty, bool variable, uint32_t *actual_hz);
    bool (*duty)(uint8_t pin, uint16_t duty);                   // false = device lost
    desktop_hw_result_t (*frequency)(uint8_t pin, uint32_t hz, uint16_t duty, uint32_t *actual_hz);
    void (*stop)(uint8_t pin);
    // PulseOut on a started pin: durations in us, on (at duty) and off in turn.
    bool (*pulses)(uint8_t pin, uint16_t duty, const uint16_t *durations, size_t count);
} desktop_pwm_ops_t;

// A backend's UARTs, by number. use_pins: the UART these pins (0xff for none) belong to, or
// DESKTOP_UART_BAD_PINS, or DESKTOP_UART_IN_USE when that UART is running.
#define DESKTOP_UART_BAD_PINS -1
#define DESKTOP_UART_IN_USE -2
typedef struct {
    int (*use_pins)(uint8_t tx, uint8_t rx);
    desktop_hw_result_t (*start)(int uart, uint8_t tx, uint8_t rx, uint32_t baud, uint8_t bits, char parity, uint8_t stop,
        uint32_t *actual);
    void (*stop)(int uart);
    bool (*write)(int uart, const uint8_t *data, size_t len);   // false = device lost
    int (*available)(int uart);                                 // bytes arrived; -1 = device lost
    size_t (*read)(int uart, uint8_t *data, size_t len);        // of those, up to len
    void (*clear)(int uart);
} desktop_uart_ops_t;

typedef struct {
    desktop_hw_result_t (*start)(uint8_t pin_a, uint8_t pin_b);
    bool (*read)(uint8_t pin_a, int32_t *quarter_steps);       // false = device lost
    void (*stop)(uint8_t pin_a);
} desktop_encoder_ops_t;

typedef struct {
    desktop_hw_result_t (*start)(uint8_t pin, bool idle_state, uint16_t trigger_us);
    int (*read)(uint16_t *durations, size_t cap);               // what has arrived; -1 = device lost
    void (*stop)(void);
} desktop_pulsein_ops_t;

// [board] onewire = "internal-pullup": 1-Wire on the Pico's own pull-up, sampled late (out of spec).
extern bool desktop_onewire_internal_pullup;
bool desktop_set_onewire(const char *value);

// A reset's line stayed low: no pull-up, or a short to ground.
#define DESKTOP_ONEWIRE_LINE_LOW 2
// onewireio, timed where the pin is. -1 = device lost, -2 = the pin refused (in use).
typedef struct {
    int (*reset)(uint8_t pin);                                  // 1 = nothing answered, as reset() returns; | LINE_LOW
    int (*read_bit)(uint8_t pin);
    int (*write_bit)(uint8_t pin, bool bit);                    // 0 = sent
} desktop_onewire_ops_t;

// countio, counted where the pin is. BAD_PIN: not a pin it counts on; BAD_ARG: an edge it cannot.
typedef struct {
    desktop_hw_result_t (*start)(uint8_t pin, uint8_t edge, uint8_t pull);   // countio_edge_t, digitalio_pull_t
    bool (*read)(uint8_t pin, uint32_t *edges);                // since the start; false = device lost
    void (*stop)(uint8_t pin);
} desktop_counter_ops_t;

// What a backend may lack (a Pico bridge with older firmware).
typedef enum {
    DESKTOP_FEATURE_I2C,
    DESKTOP_FEATURE_SPI,
    DESKTOP_FEATURE_ADC,
    DESKTOP_FEATURE_PWM,
    DESKTOP_FEATURE_NEOPIXEL,
    DESKTOP_FEATURE_UART,
    DESKTOP_FEATURE_ENCODER,
    DESKTOP_FEATURE_PULSE,
    DESKTOP_FEATURE_ONEWIRE,
    DESKTOP_FEATURE_COUNT,
} desktop_feature_t;

// What is behind the pins: the virtual pins the console's buttons drive, or a transport to real
// GPIO. No entry raises: reset runs outside any exception handler.
typedef struct {
    const char *name;
    bool (*present)(void);              // the adapter is plugged in (not opened); NULL = always there
    bool (*open)(void);                 // at start-up; false = cannot start, the cause is printed
    void (*close)(void);
    void (*reset)(uint32_t keep_mask);  // every pin outside keep_mask becomes an input
    digitalinout_result_t (*configure)(uint8_t pin, bool output, bool open_drain, digitalio_pull_t pull);
    bool (*write)(uint8_t pin, bool value);    // false = device lost
    bool (*read)(uint8_t pin, bool *level);    // false = device lost
    bool (*lost)(void);                        // NULL = never
    void (*flush)(void);                       // sends writes it holds back; NULL = none held
    bool (*pin_ok)(uint8_t pin);               // digitalio may take this pin; NULL = every pin
    // A pin given up (a deinit): back to how the board had it, without taking it over when it was
    // never ours. NULL = configure it as an input.
    void (*release)(uint8_t pin);
    const desktop_i2c_ops_t *i2c;                // NULL = no I2C on this backend
    const desktop_spi_ops_t *spi;                // NULL = no SPI on this backend
    bool accepts_drive;                        // desktop_pin_drive() (the console's buttons) applies
    // NeoPixel (WS2812) data on a pin, as neopixel_write gives it: NULL where none goes out
    // (the panel shows them); false with *why set when this pin cannot carry it.
    bool (*neopixel)(uint8_t pin, const uint8_t *pixels, size_t len, const char **why);
    // Optional peripherals on real pins (NULL = none here; the virtual board has its parts).
    bool (*analog_pin)(uint8_t pin);                            // analogio may use this pin
    bool (*analog_read)(uint8_t pin, uint16_t *value);          // 16 bits; false = device lost
    const desktop_pwm_ops_t *pwm;
    const desktop_uart_ops_t *uart;
    const desktop_encoder_ops_t *encoder;
    const desktop_pulsein_ops_t *pulsein;
    const desktop_onewire_ops_t *onewire;
    const desktop_counter_ops_t *counter;
    // Why the device cannot do this feature, NULL when it can; NULL = it has every one it has ops for.
    const char *(*lacks)(desktop_feature_t feature);
} desktop_pin_backend_t;

extern const desktop_pin_backend_t *desktop_pin_backend;
// Why a bus's construct() failed, for busio's exception; empty when it did not say.
extern char desktop_bus_error[96];
// A bus that would not construct: OSError with the backend's reason, or EIO.
NORETURN void desktop_raise_bus_error(void);
extern const desktop_pin_backend_t desktop_virtual_backend;

bool desktop_pin_backend_lost(void);
// Writes the backend holds back go out (before a delay, from the background task).
void desktop_pin_backend_flush(void);
// OSError("FT232H lost; restart the program") when it is.
void desktop_pin_backend_raise_if_lost(void);
// NotImplementedError with the backend's reason when it lacks the feature.
void desktop_pin_backend_need(desktop_feature_t feature);
// Raises what a peripheral's result means on a board (nothing for DESKTOP_HW_OK).
void desktop_hw_raise(desktop_hw_result_t result);

// The pin object of a GPIO number, and a bus pin the way busio takes it: board.I2C() and
// board.SPI() pass placeholders (pin_BUS_SCL ...) that stand for the chosen board's bus pins.
const mcu_pin_obj_t *desktop_pin_obj(uint8_t number);
const mcu_pin_obj_t *desktop_bus_pin(const mcu_pin_obj_t *pin);
// The pins claimed now that are not kept for the supervisor (never_reset), one bit per number.
uint64_t desktop_pins_claimed(void);
// A pin's first name in board, else GPIOn; safe outside a VM.
void desktop_pin_name(uint8_t number, char *out, size_t cap);

// A host button sets the level a virtual pin reads.
void desktop_pin_drive(uint8_t number, bool level);
// And lets it go: the pin reads its pull again.
void desktop_pin_release(uint8_t number);
// A virtual pin's direction and level, for the board panel; false off the virtual board.
bool desktop_virtual_pin(uint8_t number, bool *output, bool *level);
