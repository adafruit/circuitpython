// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2020 Scott Shawcroft for Adafruit Industries
// SPDX-FileCopyrightText: Copyright (c) 2020 Dan Halbert for Adafruit Industries
//
// SPDX-License-Identifier: MIT

#include "py/gc.h"
#include "py/obj.h"
#include "py/objtuple.h"
#include "py/runtime.h"

#include "shared-bindings/alarm/__init__.h"
#include "shared-bindings/alarm/SleepMemory.h"
#include "shared-bindings/alarm/pin/PinAlarm.h"
#include "shared-bindings/alarm/time/TimeAlarm.h"
#include "shared-bindings/alarm/touch/TouchAlarm.h"

#include "shared-bindings/wifi/__init__.h"
#include "shared-bindings/microcontroller/__init__.h"

#if CIRCUITPY_ESPULP
#include "bindings/espulp/ULPAlarm.h"
#endif

#include "common-hal/digitalio/DigitalInOut.h"

#include "supervisor/port.h"
#include "supervisor/shared/workflow.h"
#include "supervisor/shared/serial.h"

#include "esp_sleep.h"
#include "esp_pm.h"

#include "driver/gpio.h"
#include "driver/uart.h"

#if CIRCUITPY_TINYUSB && CIRCUITPY_USB_DEVICE
#include "tusb.h"
#if defined(CONFIG_IDF_TARGET_ESP32S2) || defined(CONFIG_IDF_TARGET_ESP32S3)
#include "soc/usb_pins.h"
// USB can't wake us itself on these chips. D+ is pulled up while the bus is idle, and goes
// low when a host resumes or resets the bus, so use it as a wakeup pin.
#define USB_WAKEUP_PIN (USBPHY_DP_NUM)
#endif
#elif CIRCUITPY_ESP_USB_SERIAL_JTAG
#include "driver/usb_serial_jtag.h"
#endif

#if CIRCUITPY_CONSOLE_UART
#include "common-hal/busio/UART.h"
extern busio_uart_obj_t console_uart;
#endif

// Singleton instance of SleepMemory.
const alarm_sleep_memory_obj_t alarm_sleep_memory_obj = {
    .base = {
        .type = &alarm_sleep_memory_type,
    },
};

// Non-heap alarm object recording alarm (if any) that woke up CircuitPython after light or deep sleep.
// This object lives across VM instantiations, so none of these objects can contain references to the heap.
alarm_wake_alarm_union_t alarm_wake_alarm;

void alarm_reset(void) {
    alarm_sleep_memory_reset();
    alarm_pin_pinalarm_reset();
    alarm_time_timealarm_reset();
    #if CIRCUITPY_ALARM_TOUCH
    alarm_touch_touchalarm_reset();
    #endif
    #if CIRCUITPY_ESPULP
    espulp_ulpalarm_reset();
    #endif
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
}

static uint32_t _get_wakeup_causes(bool deep_sleep) {
    // First check if the modules remember what last woke up
    if (alarm_pin_pinalarm_woke_this_cycle()) {
        return 1 << ESP_SLEEP_WAKEUP_GPIO;
    }
    if (alarm_time_timealarm_woke_this_cycle()) {
        return 1 << ESP_SLEEP_WAKEUP_TIMER;
    }
    #if CIRCUITPY_ALARM_TOUCH
    if (alarm_touch_touchalarm_woke_this_cycle()) {
        return 1 << ESP_SLEEP_WAKEUP_TOUCHPAD;
    }
    #endif
    #if CIRCUITPY_ESPULP
    if (espulp_ulpalarm_woke_this_cycle()) {
        return 1 << ESP_SLEEP_WAKEUP_ULP;
    }
    #endif
    // If waking from true deep sleep, modules will have lost their state,
    // so check the deep wakeup cause manually
    if (deep_sleep) {
        return esp_sleep_get_wakeup_causes();
    }
    return 0;
}

bool common_hal_alarm_woken_from_sleep(void) {
    return _get_wakeup_causes(false) != 0;
}

mp_obj_t common_hal_alarm_record_wake_alarm(void) {
    // If woken from deep sleep, create a copy alarm similar to what would have
    // been passed in originally. Otherwise, just return none
    uint32_t causes = _get_wakeup_causes(true);

    if (causes & (1 << ESP_SLEEP_WAKEUP_TIMER)) {
        return alarm_time_timealarm_record_wake_alarm();
    }

    if (causes & ((1 << ESP_SLEEP_WAKEUP_GPIO) | (1 << ESP_SLEEP_WAKEUP_EXT0) | (1 << ESP_SLEEP_WAKEUP_EXT1))) {
        return alarm_pin_pinalarm_record_wake_alarm();
    }

    #if CIRCUITPY_ALARM_TOUCH
    if (causes & (1 << ESP_SLEEP_WAKEUP_TOUCHPAD)) {
        return alarm_touch_touchalarm_record_wake_alarm();
    }
    #endif

    #if CIRCUITPY_ESPULP
    if (causes & (1 << ESP_SLEEP_WAKEUP_ULP)) {
        return espulp_ulpalarm_record_wake_alarm();
    }
    #endif

    return mp_const_none;
}

// Set up light sleep or deep sleep alarms.
static void _setup_sleep_alarms(bool deep_sleep, size_t n_alarms, const mp_obj_t *alarms) {
    alarm_pin_pinalarm_set_alarms(deep_sleep, n_alarms, alarms);
    alarm_time_timealarm_set_alarms(deep_sleep, n_alarms, alarms);
    #if CIRCUITPY_ALARM_TOUCH
    alarm_touch_touchalarm_set_alarm(deep_sleep, n_alarms, alarms);
    #endif
    #if CIRCUITPY_ESPULP
    espulp_ulpalarm_set_alarm(deep_sleep, n_alarms, alarms);
    #endif
}

#ifdef CONFIG_PM_ENABLE
// How often to recheck whether we can light sleep, in 1/1024 second ticks.
#define LIGHT_SLEEP_RECHECK_TICKS (128)

// Rising edges on the console RX pin that wake us. 3 is the smallest value the IDF allows.
#define CONSOLE_UART_WAKEUP_EDGES (3)

// How long to stay awake after console input or USB activity, in 1/1024 second ticks.
// Console characters that wake us are lost, so this gives the user time to type more, such
// as another ctrl-C. It also gives a USB host time to enumerate us.
#define ACTIVITY_AWAKE_TICKS (5 * 1024)

extern TaskHandle_t circuitpython_task;
static volatile bool _activity_woke_us;

// Called from the idle task with interrupts disabled, so don't block or yield.
static esp_err_t _light_sleep_exit_cb(int64_t sleep_time_us, void *arg) {
    if (esp_sleep_get_wakeup_causes() & ((1 << ESP_SLEEP_WAKEUP_UART) | (1 << ESP_SLEEP_WAKEUP_GPIO))) {
        _activity_woke_us = true;
        vTaskNotifyGiveFromISR(circuitpython_task, NULL);
    }
    return ESP_OK;
}

// USB stops working in light sleep, and a host that gets no answer may reset or
// power cycle the board. So, only sleep when no host is using the bus.
static bool _usb_host_active(void) {
    #if CIRCUITPY_TINYUSB && CIRCUITPY_USB_DEVICE
    return tud_connected() && !tud_suspended();
    #elif CIRCUITPY_ESP_USB_SERIAL_JTAG
    return usb_serial_jtag_is_connected();
    #else
    return false;
    #endif
}
#endif // CONFIG_PM_ENABLE

mp_obj_t common_hal_alarm_light_sleep_until_alarms(size_t n_alarms, const mp_obj_t *alarms) {
    _setup_sleep_alarms(false, n_alarms, alarms);

    mp_obj_t wake_alarm = mp_const_none;

    #ifdef CONFIG_PM_ENABLE
    // Slow the CPU when idle, and let the IDF enter light sleep automatically when
    // nothing needs to stay awake. APB peripherals run at full speed down to 80 MHz.
    esp_pm_config_t old_pm;
    esp_pm_get_configuration(&old_pm);
    esp_pm_config_t pm = old_pm;
    pm.min_freq_mhz = MIN(80, pm.max_freq_mhz);
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_pm_configure(&pm));

    #if CIRCUITPY_CONSOLE_UART
    uart_set_wakeup_threshold(console_uart.uart_num, CONSOLE_UART_WAKEUP_EDGES);
    esp_sleep_enable_uart_wakeup(console_uart.uart_num);
    #endif
    #ifdef USB_WAKEUP_PIN
    gpio_input_enable(USB_WAKEUP_PIN);
    gpio_sleep_sel_dis(USB_WAKEUP_PIN);
    gpio_wakeup_enable(USB_WAKEUP_PIN, GPIO_INTR_LOW_LEVEL);
    esp_sleep_enable_gpio_wakeup();
    #endif
    esp_pm_sleep_cbs_register_config_t callbacks = { .exit_cb = _light_sleep_exit_cb };
    esp_pm_light_sleep_register_cbs(&callbacks);
    _activity_woke_us = false;
    uint64_t awake_until = 0;
    #endif // CONFIG_PM_ENABLE

    // We cannot esp_light_sleep_start() here because it shuts down all non-RTC peripherals.
    while (!mp_hal_is_interrupted()) {
        RUN_BACKGROUND_TASKS;
        // Detect if interrupt was alarm or ctrl-C interrupt.
        if (common_hal_alarm_woken_from_sleep()) {
            uint32_t causes = _get_wakeup_causes(false);
            if (causes & (1 << ESP_SLEEP_WAKEUP_TIMER)) {
                wake_alarm = alarm_time_timealarm_find_triggered_alarm(n_alarms, alarms);
            } else if (causes & (1 << ESP_SLEEP_WAKEUP_GPIO)) {
                wake_alarm = alarm_pin_pinalarm_find_triggered_alarm(n_alarms, alarms);
            }
            #if CIRCUITPY_ALARM_TOUCH
            else if (causes & (1 << ESP_SLEEP_WAKEUP_TOUCHPAD)) {
                wake_alarm = alarm_touch_touchalarm_find_triggered_alarm(n_alarms, alarms);
            }
            #endif
            #if CIRCUITPY_ESPULP
            else if (causes & (1 << ESP_SLEEP_WAKEUP_ULP)) {
                wake_alarm = espulp_ulpalarm_find_triggered_alarm(n_alarms, alarms);
            }
            #endif
            shared_alarm_save_wake_alarm(wake_alarm);
            break;
        }
        #ifdef CONFIG_PM_ENABLE
        // The host may suspend the bus or go away while we wait, so recheck.
        const uint64_t now = port_get_raw_ticks(NULL);
        if (_activity_woke_us) {
            _activity_woke_us = false;
            awake_until = now + ACTIVITY_AWAKE_TICKS;
        }
        const bool allow_light_sleep = !_usb_host_active() && now >= awake_until;
        if (pm.light_sleep_enable != allow_light_sleep) {
            pm.light_sleep_enable = allow_light_sleep;
            ESP_ERROR_CHECK_WITHOUT_ABORT(esp_pm_configure(&pm));
        }
        if (!allow_light_sleep) {
            port_interrupt_after_ticks(LIGHT_SLEEP_RECHECK_TICKS);
        }
        #endif
        port_idle_until_interrupt();
    }

    #ifdef CONFIG_PM_ENABLE
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_pm_configure(&old_pm));
    esp_pm_light_sleep_unregister_cbs(&callbacks);
    #ifdef USB_WAKEUP_PIN
    gpio_wakeup_disable(USB_WAKEUP_PIN);
    #endif
    #endif // CONFIG_PM_ENABLE

    if (mp_hal_is_interrupted()) {
        return mp_const_none; // Shouldn't be given to python code because exception handling should kick in.
    }

    alarm_reset();
    return wake_alarm;
}

void common_hal_alarm_set_deep_sleep_alarms(size_t n_alarms, const mp_obj_t *alarms, size_t n_dios, digitalio_digitalinout_obj_t *preserve_dios[]) {
    digitalio_digitalinout_preserve_for_deep_sleep(n_dios, preserve_dios);
    _setup_sleep_alarms(true, n_alarms, alarms);
}

void MP_NORETURN common_hal_alarm_enter_deep_sleep(void) {
    alarm_pin_pinalarm_prepare_for_deep_sleep();
    #if CIRCUITPY_ALARM_TOUCH
    alarm_touch_touchalarm_prepare_for_deep_sleep();
    #endif
    #if CIRCUITPY_ESPULP
    espulp_ulpalarm_prepare_for_deep_sleep();
    #endif

    // We no longer need to remember the pin preservations, since any pin resets are all done.
    common_hal_alarm_clear_pin_preservations();

    // The ESP-IDF caches the deep sleep settings and applies them before sleep.
    // We don't need to worry about resetting them in the interim.
    esp_deep_sleep_start();

    reset_into_safe_mode(SAFE_MODE_HARD_FAULT);
}

void common_hal_alarm_gc_collect(void) {
    gc_collect_ptr(shared_alarm_get_wake_alarm());
}
