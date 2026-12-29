// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2021 Lucian Copeland for Adafruit Industries
//
// SPDX-License-Identifier: MIT

#include "py/runtime.h"

#include "shared-bindings/alarm/__init__.h"
#include "shared-bindings/alarm/time/TimeAlarm.h"
#include "shared-bindings/time/__init__.h"

#include "hardware/gpio.h"
#include "pico/aon_timer.h"
#include "pico/util/datetime.h"

static bool woke_up = false;
static bool _timealarm_set = false;
#if PICO_RP2350
static uint64_t _wakeup_ms;
#endif

static void timer_callback(void) {
    woke_up = true;
}

void common_hal_alarm_time_timealarm_construct(alarm_time_timealarm_obj_t *self, mp_float_t monotonic_time) {
    self->monotonic_time = monotonic_time;
}

mp_float_t common_hal_alarm_time_timealarm_get_monotonic_time(alarm_time_timealarm_obj_t *self) {
    return self->monotonic_time;
}

mp_obj_t alarm_time_timealarm_find_triggered_alarm(size_t n_alarms, const mp_obj_t *alarms) {
    for (size_t i = 0; i < n_alarms; i++) {
        if (mp_obj_is_type(alarms[i], &alarm_time_timealarm_type)) {
            return alarms[i];
        }
    }
    return mp_const_none;
}

mp_obj_t alarm_time_timealarm_record_wake_alarm(void) {
    alarm_time_timealarm_obj_t *const alarm = &alarm_wake_alarm.time_alarm;

    alarm->base.type = &alarm_time_timealarm_type;
    // TODO: Set monotonic_time based on the RTC state.
    alarm->monotonic_time = 0.0f;
    return alarm;
}

bool alarm_time_timealarm_woke_this_cycle(void) {
    return woke_up;
}

void alarm_time_timealarm_reset(void) {
    aon_timer_disable_alarm();
    woke_up = false;
}

void alarm_time_timealarm_set_alarms(bool deep_sleep, size_t n_alarms, const mp_obj_t *alarms) {
    bool timealarm_set = false;
    alarm_time_timealarm_obj_t *timealarm = MP_OBJ_NULL;

    for (size_t i = 0; i < n_alarms; i++) {
        if (!mp_obj_is_type(alarms[i], &alarm_time_timealarm_type)) {
            continue;
        }
        if (timealarm_set) {
            mp_raise_ValueError(MP_ERROR_TEXT("Only one alarm.time alarm can be set."));
        }
        timealarm = MP_OBJ_TO_PTR(alarms[i]);
        timealarm_set = true;
    }
    if (!timealarm_set) {
        return;
    }
    if (deep_sleep) {
        _timealarm_set = true;
    }

    // Compute how long to actually sleep, considering the time now.
    mp_float_t mono_seconds_to_date = uint64_to_float(common_hal_time_monotonic_ms()) / 1000.0f;
    mp_float_t wakeup_in_secs = MAX(0.0f, timealarm->monotonic_time - mono_seconds_to_date);
    struct timespec t;

    aon_timer_get_time(&t);

    #if PICO_RP2350
    // The RP2350 timer counts milliseconds. Add 1 to make up for the dropped fractions.
    _wakeup_ms = timespec_to_ms(&t) + (uint64_t)(wakeup_in_secs * 1000.0f) + 1;
    ms_to_timespec(_wakeup_ms, &t);
    #else
    // The RP2040 RTC only counts whole seconds.
    // The float value is always slightly under, so add 1 to compensate
    t.tv_sec += (uint32_t)wakeup_in_secs + 1;
    t.tv_nsec = 0;
    #endif

    // Clear this first, because the alarm may fire as soon as it is enabled.
    woke_up = false;

    // On RP2350 the last argument makes the alarm a powman wakeup source.
    aon_timer_enable_alarm(&t, &timer_callback, deep_sleep);

    #if PICO_RP2040
    // The RTC alarm only fires when the clock ticks over to the alarm time. If that
    // happened before the alarm was enabled, it will never fire, so wake up now.
    struct timespec now;
    aon_timer_get_time(&now);
    if (now.tv_sec >= t.tv_sec) {
        woke_up = true;
    }
    #endif
}

bool alarm_time_timealarm_is_set(void) {
    return _timealarm_set;
}

#if PICO_RP2350
uint64_t alarm_time_timealarm_get_wakeup_ms(void) {
    return _wakeup_ms;
}
#endif
