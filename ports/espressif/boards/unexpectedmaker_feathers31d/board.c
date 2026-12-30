// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2020 Scott Shawcroft for Adafruit Industries
// SPDX-FileCopyrightText: Copyright (c) 2026 Seon Rozenblum, Unexpected Maker
//
// SPDX-License-Identifier: MIT

#include "supervisor/board.h"
#include "mpconfigboard.h"
#include "shared-bindings/microcontroller/Pin.h"

#include "driver/gpio.h"
#include "esp_attr.h"
#include "esp_rom_sys.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hal/usb_serial_jtag_ll.h"
#include "soc/usb_serial_jtag_struct.h"
#include "tusb.h"

// The USB-C connector is muxed to either USB OTG (CircuitPython's USB) or
// USB Serial JTAG (USJ) by a MAX16054 latch, which also drives the mode LED.
// The latch toggles when IN (IO40, shared with the USB switch button) is held
// low longer than its debounce time (99ms worst case). It powers up in OTG.
//
// The LED is lit in OTG even on battery, so when 5V goes away the latch is
// switched to USJ, and switched back to OTG when 5V returns. A USJ choice
// made while plugged in is left alone. The latch output isn't readable, so
// the mode is tracked from USB activity while 5V is present.
//
// Later board revisions power the LED from USB 5V and have a pull-up on IO12.
// On those boards none of this runs.

#define VBUS_SENSE_PIN      GPIO_NUM_0
#define USB_SW_PIN          GPIO_NUM_40
#define BOARD_REV_PIN       GPIO_NUM_12

#define CHECK_PERIOD_US     (20 * 1000)
#define PULSE_LOW_US        (100 * 1000)    // > 99ms worst case latch debounce
#define PULSE_GAP_US        (150 * 1000)    // IN must be high a debounce time between pulses
#define SETTLE_US           (1000 * 1000)   // let the host see a switch before reading USB again

#define USB_SW_MAGIC        0x55534257  // 'USBW'

enum {
    USB_MODE_OTG = 0,
    USB_MODE_USJ = 1,
};

// In RTC memory: kept through resets and deep sleep, lost on power down,
// the same as the latch.
typedef struct {
    uint32_t magic;
    uint8_t mode;
    uint8_t fw_switched;    // we switched to USJ because 5V went away
} usb_sw_state_t;

static RTC_NOINIT_ATTR usb_sw_state_t usb_sw_state;

static esp_timer_handle_t usb_sw_timer = NULL;
static volatile bool pulsing = false;
static int64_t pulse_start_us = 0;
static int64_t last_release_us = 0;
static uint32_t last_frame_index = 0;
// On battery: the USB switch button is held down.
static bool button_down = false;
// On battery: the button moved the latch to OTG, so switch it back to USJ.
static bool undo_press = false;
// The current pulse puts the latch back after a button press, so it ends in
// the remembered mode.
static bool undo_pulse = false;

// End a pulse: IO40 back to an input. The latch has toggled, so flip the
// remembered mode, unless the pulse was undoing a button press.
static void usb_sw_release(void) {
    gpio_set_direction(USB_SW_PIN, GPIO_MODE_INPUT);
    pulsing = false;
    last_release_us = esp_timer_get_time();
    if (undo_pulse) {
        undo_pulse = false;
    } else {
        usb_sw_state.mode = (usb_sw_state.mode == USB_MODE_OTG) ? USB_MODE_USJ : USB_MODE_OTG;
    }
}

// Drive IO40 low. usb_sw_check() releases it after PULSE_LOW_US.
static void usb_sw_start_pulse(void) {
    gpio_set_level(USB_SW_PIN, 0);
    gpio_set_direction(USB_SW_PIN, GPIO_MODE_OUTPUT);
    pulse_start_us = esp_timer_get_time();
    pulsing = true;
}

// Changes every 1ms while a host is talking to USJ.
static uint32_t usj_frame_index(void) {
    if (!usb_serial_jtag_ll_module_is_enabled()) {
        return 0;
    }
    return USB_SERIAL_JTAG.fram_num.sof_frame_index;
}

// Timer callback. Finishes a pulse, tracks the mode while 5V is present,
// switches to USJ on battery and back to OTG when 5V returns, and undoes
// button presses on battery.
static void usb_sw_check(void *arg) {
    (void)arg;
    int64_t now = esp_timer_get_time();

    if (pulsing) {
        if (now - pulse_start_us >= PULSE_LOW_US) {
            usb_sw_release();
        }
        return;
    }

    bool vbus = gpio_get_level(VBUS_SENSE_PIN);
    uint32_t frame_index = usj_frame_index();
    bool usj_active = frame_index != last_frame_index;
    last_frame_index = frame_index;

    // On battery the latch belongs in USJ. IO40 low while we aren't pulsing
    // is the USB switch button, and a press toggles the latch.
    if (!vbus) {
        if (!gpio_get_level(USB_SW_PIN)) {
            button_down = true;
            return;
        }
        if (button_down) {
            button_down = false;
            last_release_us = now;
            if (usb_sw_state.mode == USB_MODE_USJ) {
                // The press moved it to OTG and lit the LED: switch it back.
                undo_press = true;
            } else {
                // Just unplugged and not switched yet: the press moved it to
                // USJ, so treat it as our switch.
                usb_sw_state.mode = USB_MODE_USJ;
                usb_sw_state.fw_switched = true;
            }
        }
        if (undo_press) {
            if (now - last_release_us >= PULSE_GAP_US) {
                undo_press = false;
                undo_pulse = true;
                usb_sw_start_pulse();
            }
            return;
        }
    } else {
        button_down = false;
        undo_press = false;
    }

    if (now - last_release_us < SETTLE_US) {
        return;
    }

    // With 5V present the mode can be seen from USB, including a switch made
    // with the button or from code.
    if (vbus) {
        if (tud_ready()) {
            usb_sw_state.mode = USB_MODE_OTG;
        } else if (usj_active) {
            usb_sw_state.mode = USB_MODE_USJ;
        }
    }

    if (now - last_release_us < PULSE_GAP_US) {
        return;
    }

    if (!vbus && usb_sw_state.mode == USB_MODE_OTG) {
        // On battery: switch to USJ so the LED is off.
        usb_sw_state.fw_switched = true;
        usb_sw_start_pulse();
    } else if (vbus && usb_sw_state.fw_switched && usb_sw_state.mode == USB_MODE_USJ) {
        // 5V is back: undo our switch.
        usb_sw_state.fw_switched = false;
        usb_sw_start_pulse();
    }
}

// Plain inputs: IO0 has an external divider, and the latch pulls IN up.
static void usb_sw_pins_init(void) {
    gpio_config_t config = {
        .pin_bit_mask = BIT64(VBUS_SENSE_PIN) | BIT64(USB_SW_PIN),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&config);
}

// IO0 and IO40 stay free for user code. When user code releases them, put
// them back to plain inputs instead of the default pulled-up reset.
bool espressif_board_reset_pin_number(gpio_num_t pin_number) {
    if (pin_number == USB_SW_PIN && pulsing) {
        return true;
    }
    if (pin_number == VBUS_SENSE_PIN || pin_number == USB_SW_PIN) {
        gpio_config_t config = {
            .pin_bit_mask = BIT64(pin_number),
            .mode = GPIO_MODE_INPUT,
            .pull_up_en = GPIO_PULLUP_DISABLE,
            .pull_down_en = GPIO_PULLDOWN_DISABLE,
            .intr_type = GPIO_INTR_DISABLE,
        };
        gpio_config(&config);
        return true;
    }
    return false;
}

// True on later revisions, which have an external pull-up on IO12. IO12 is
// unconnected on the first revision, so the internal pull-down reads it low.
// The pull-down is only on for the read, so the external pull-up draws no
// current afterwards.
static bool board_has_rev_pullup(void) {
    gpio_config_t config = {
        .pin_bit_mask = BIT64(BOARD_REV_PIN),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_ENABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&config);
    esp_rom_delay_us(10);
    bool high = gpio_get_level(BOARD_REV_PIN);
    gpio_set_pull_mode(BOARD_REV_PIN, GPIO_FLOATING);
    return high;
}

// Restore or reset the latch state, set up the pins and start the timer.
// Does nothing on later revisions, where the LED is off without 5V.
void board_init(void) {
    if (board_has_rev_pullup()) {
        return;
    }

    // Only a power up resets the latch to OTG. Any other reset keeps both
    // the latch and RTC memory.
    if (esp_reset_reason() == ESP_RST_POWERON || usb_sw_state.magic != USB_SW_MAGIC) {
        usb_sw_state.magic = USB_SW_MAGIC;
        usb_sw_state.mode = USB_MODE_OTG;
        usb_sw_state.fw_switched = false;
    }

    usb_sw_pins_init();
    last_frame_index = usj_frame_index();
    button_down = false;
    undo_press = false;
    undo_pulse = false;

    // board_init() also runs after a fake deep sleep.
    if (usb_sw_timer == NULL) {
        const esp_timer_create_args_t args = {
            .callback = usb_sw_check,
            .name = "usb_sw",
        };
        if (esp_timer_create(&args, &usb_sw_timer) != ESP_OK) {
            usb_sw_timer = NULL;
            return;
        }
    }
    if (!esp_timer_is_active(usb_sw_timer)) {
        esp_timer_start_periodic(usb_sw_timer, CHECK_PERIOD_US);
    }
}

// Before deep sleep: stop the timer, and finish a pulse in progress so the
// latch is in the expected mode.
void board_deinit(void) {
    if (usb_sw_timer != NULL) {
        esp_timer_stop(usb_sw_timer);
    }
    if (pulsing) {
        int64_t remaining_us = PULSE_LOW_US - (esp_timer_get_time() - pulse_start_us);
        if (remaining_us > 0) {
            vTaskDelay(pdMS_TO_TICKS(remaining_us / 1000) + 1);
        }
        usb_sw_release();
    }
}

// Use the MP_WEAK supervisor/shared/board.c versions of routines not defined here.
