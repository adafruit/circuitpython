// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2021 Scott Shawcroft for Adafruit Industries
//
// SPDX-License-Identifier: MIT

#include <string.h>

#include "supervisor/shared/bluetooth/bluetooth.h"

#include "shared-bindings/_bleio/__init__.h"
#include "shared-bindings/_bleio/Adapter.h"
#include "shared-bindings/microcontroller/Processor.h"
#include "shared-bindings/microcontroller/ResetReason.h"
#include "shared-module/storage/__init__.h"

#include "common-hal/_bleio/__init__.h"

#include "supervisor/port.h"
#include "supervisor/shared/serial.h"
#include "supervisor/shared/status_leds.h"
#include "supervisor/shared/tick.h"
#include "supervisor/shared/translate/translate.h"

#include "py/mpstate.h"

#if CIRCUITPY_BLE_FILE_SERVICE
#include "supervisor/shared/bluetooth/file_transfer.h"
#endif

#if CIRCUITPY_BLE_SERIAL_SERVICE
#include "supervisor/shared/bluetooth/serial.h"
#endif

// BLE workflow exists if either or both of these are turned on.
#define BLE_WORKFLOW (CIRCUITPY_BLE_FILE_SERVICE || CIRCUITPY_BLE_SERIAL_SERVICE)

#if BLE_WORKFLOW
#include "shared-bindings/_bleio/Characteristic.h"
#include "shared-bindings/_bleio/Service.h"
#include "shared-bindings/_bleio/UUID.h"
#endif

#if CIRCUITPY_STATUS_BAR
#include "supervisor/shared/status_bar.h"
#endif

#if (BLE_WORKFLOW || (CIRCUITPY_WEB_WORKFLOW && CIRCUITPY_WIFI)) && CIRCUITPY_SETTINGS_TOML
#include "supervisor/shared/settings.h"
#endif


// This standard advertisement advertises the CircuitPython editing service and a CIRCUITPY short name.
const uint8_t public_advertising_data[] = {
    0x02, 0x01, 0x06, // 0-2 Flags
    0x02, 0x0a, 0xec,  // 3-5 TX power level -20
    #if CIRCUITPY_BLE_FILE_SERVICE
    0x03, 0x02, 0xbb, 0xfe,  // 6 - 9 Incomplete service list (File Transfer service)
    #endif
    0x0e, 0xff, 0x22, 0x08,  // 10 - 13 Adafruit Manufacturer Data
    0x0a, 0x04, 0x00,        // 14 - 16 Creator ID / Creation ID
    CIRCUITPY_CREATOR_ID & 0xff,              // 17 - 20 Creator ID
    (CIRCUITPY_CREATOR_ID >> 8) & 0xff,
    (CIRCUITPY_CREATOR_ID >> 16) & 0xff,
    (CIRCUITPY_CREATOR_ID >> 24) & 0xff,
    CIRCUITPY_CREATION_ID & 0xff,              // 21 - 24 Creation ID
    (CIRCUITPY_CREATION_ID >> 8) & 0xff,
    (CIRCUITPY_CREATION_ID >> 16) & 0xff,
    (CIRCUITPY_CREATION_ID >> 24) & 0xff,
    0x05, 0x08, 0x43, 0x49, 0x52, 0x43  // 25 - 31 - Short name
};
const uint8_t private_advertising_data[] = {
    0x02, 0x01, 0x06, // 0-2 Flags
    0x02, 0x0a, 0x00 // 3-5 TX power level 0
};
// This scan response advertises the full device name (if it fits.)
uint8_t circuitpython_scan_response_data[31];

#if BLE_WORKFLOW
static bool boot_in_discovery_mode = false;
static bool advertising = false;
static bool _private_advertising = false;
static bool ble_started = false;

#define WORKFLOW_UNSET 0
#define WORKFLOW_ENABLED 1
#define WORKFLOW_DISABLED 2

// Value of CIRCUITPY_BLE_WORKFLOW in settings.toml. Defaults to true.
static bool ble_workflow_setting = true;

// Has BLE workflow been enabled, because it was allow and we've bonded to the workflow host?
// Also controlled by supervisor.runtime.ble_workflow.
static uint8_t workflow_state = WORKFLOW_UNSET;
static bool was_connected = false;

#if CIRCUITPY_STATUS_BAR
// To detect when the title bar changes.
static bool _last_connected = false;
static bool _last_advertising = false;
#endif

#if CIRCUITPY_STATUS_BAR
// Title bar status
bool supervisor_bluetooth_status_dirty(void) {
    return _last_advertising != advertising ||
           _last_connected != was_connected;
}
#endif

#if CIRCUITPY_STATUS_BAR
void supervisor_bluetooth_status(void) {
    serial_write("BLE:");
    if (advertising) {
        if (_private_advertising) {
            serial_write_compressed(MP_ERROR_TEXT("Reconnecting"));
        } else {
            const char *name = (char *)circuitpython_scan_response_data + 2;
            int len = MIN(strlen(name), sizeof(circuitpython_scan_response_data) - 2);
            serial_write_substring(name, len);
        }
    } else if (was_connected) {
        serial_write_compressed(MP_ERROR_TEXT("Ok"));
    } else {
        serial_write_compressed(MP_ERROR_TEXT("Off"));
    }

    _last_connected = was_connected;
    _last_advertising = advertising;
}
#endif

static void supervisor_bluetooth_start_advertising(void) {
    if (workflow_state != WORKFLOW_ENABLED) {
        return;
    }
    bool is_connected = common_hal_bleio_adapter_get_connected(&common_hal_bleio_adapter_obj);
    if (is_connected) {
        return;
    }
    bool bonded = common_hal_bleio_adapter_is_bonded_to_central(&common_hal_bleio_adapter_obj);
    #if CIRCUITPY_USB_DEVICE
    // Don't advertise when we have USB instead of BLE.
    if (!bonded && !boot_in_discovery_mode) {
        return;
    }
    #endif
    const uint32_t timeout = 0;  // 0 means advertise forever.
    const float interval = 0.1f;
    int tx_power = 0;
    const uint8_t *adv = private_advertising_data;
    size_t adv_len = sizeof(private_advertising_data);
    const uint8_t *scan_response = NULL;
    size_t scan_response_len = 0;
    _private_advertising = true;
    // Advertise with less power when doing so publicly to reduce who can hear us. This will make it
    // harder for someone with bad intentions to pair from a distance.
    if (!bonded && boot_in_discovery_mode) {
        tx_power = -20;
        adv = public_advertising_data;
        adv_len = sizeof(public_advertising_data);
        scan_response = circuitpython_scan_response_data;
        scan_response_len = sizeof(circuitpython_scan_response_data);
        uint16_t max_name_len = sizeof(circuitpython_scan_response_data) - 2;
        uint16_t name_len = bleio_adapter_get_name((char *)circuitpython_scan_response_data + 2,
            max_name_len);
        if (name_len > max_name_len) {
            circuitpython_scan_response_data[0] = max_name_len + 1;
            circuitpython_scan_response_data[1] = 0x8;
        } else {
            circuitpython_scan_response_data[0] = name_len + 1;
            circuitpython_scan_response_data[1] = 0x9;
        }
        scan_response_len = circuitpython_scan_response_data[0] + 1;
        _private_advertising = false;
    }
    uint32_t status = _common_hal_bleio_adapter_start_advertising(&common_hal_bleio_adapter_obj,
        true,
        _private_advertising, // Advertise anonymously if we are privately advertising
        timeout,
        interval,
        adv,
        adv_len,
        scan_response,
        scan_response_len,
        tx_power,
        NULL);
    // This may fail if we are already advertising.
    advertising = status == 0;
}

#endif  // BLE_WORKFLOW

#define BLE_DISCOVERY_DATA_GUARD 0xbb0000bb
#define BLE_DISCOVERY_DATA_GUARD_MASK 0xff0000ff

void supervisor_bluetooth_init(void) {
    #if BLE_WORKFLOW

    #if CIRCUITPY_SETTINGS_TOML
    // Check if the user disabled BLE workflow in settings.toml. The default is that it's enabled.
    ble_workflow_setting = true;
    settings_get_bool("CIRCUITPY_BLE_WORKFLOW", &ble_workflow_setting);
    if (!ble_workflow_setting) {
        return;
    }
    #endif // CIRCUITPY_SETTINGS_TOML

    // A port that switched the workflow off before this (port_init()) gets none of what follows:
    // without USB and without a bond, discovery mode would erase the bonds at every boot.
    if (workflow_state == WORKFLOW_DISABLED) {
        return;
    }

    uint32_t reset_state = port_get_saved_word();
    uint32_t ble_mode = 0;
    if ((reset_state & BLE_DISCOVERY_DATA_GUARD_MASK) == BLE_DISCOVERY_DATA_GUARD) {
        ble_mode = (reset_state & ~BLE_DISCOVERY_DATA_GUARD_MASK) >> 8;
    }
    const mcu_reset_reason_t reset_reason = common_hal_mcu_processor_get_reset_reason();
    boot_in_discovery_mode = false;

    // These are error resets reflecting a problem and should not initiate discovery mode.
    if (reset_reason == MCU_RESET_REASON_BROWNOUT ||
        reset_reason == MCU_RESET_REASON_WATCHDOG ||
        reset_reason == MCU_RESET_REASON_RESCUE_DEBUG) {
        return;
    }

    // Same as what is done by `import _bleio`.
    common_hal_bleio_init();

    if (ble_mode == 0) {
        port_set_saved_word(BLE_DISCOVERY_DATA_GUARD | (0x01 << 8));
    }
    // Wait for a while to allow for reset.

    #if CIRCUITPY_STATUS_LED
    status_led_init();
    #endif
    if (ble_mode != 0) {
        boot_in_discovery_mode = true;
        reset_state = 0x0;
    }
    bool bonded = common_hal_bleio_adapter_is_bonded_to_central(&common_hal_bleio_adapter_obj);
    uint64_t start_ticks = supervisor_ticks_ms64();
    uint64_t diff = 0;

    // Don't go into discovery mode when waking from deep sleep. But if we're already bonded,
    // BLE workflow can continue after deep sleep.
    if (reset_reason != MCU_RESET_REASON_DEEP_SLEEP_ALARM) {
        #if !CIRCUITPY_USB_DEVICE
        // Boot into discovery if USB isn't available and we aren't bonded already.
        // Checking here allows us to have the status LED solidly on even if no button was
        // pressed.

        bool wifi_workflow_active = false;
        #if CIRCUITPY_WEB_WORKFLOW && CIRCUITPY_WIFI && CIRCUITPY_SETTINGS_TOML
        char _api_password[64];
        const size_t api_password_len = sizeof(_api_password) - 1;
        settings_err_t result = settings_get_str("CIRCUITPY_WEB_API_PASSWORD", _api_password + 1, api_password_len);
        wifi_workflow_active = result == SETTINGS_OK;
        #endif

        if (!bonded && !wifi_workflow_active) {
            boot_in_discovery_mode = true;
        }
        #endif // !CIRCUITPY_USB_DEVICE

        // A press must begin inside this interval. The safe mode interval just before
        // this one also uses the boot button, and a press meant for safe mode can
        // still be held down when this interval starts; entering discovery mode from
        // it would erase bonding unasked. Require a release first.
        bool button_released = !port_boot_button_pressed();
        while (CIRCUITPY_BLE_DISCOVERY_WAIT && diff < 1000) {
            #if CIRCUITPY_STATUS_LED
            // Blink on for 50 and off for 100
            bool led_on = boot_in_discovery_mode || (diff % 150) <= 50;
            if (led_on) {
                new_status_color(0x0000ff);
            } else {
                new_status_color(BLACK);
            }
            #endif
            if (!port_boot_button_pressed()) {
                button_released = true;
            } else if (button_released && !boot_in_discovery_mode) {
                boot_in_discovery_mode = true;
                // Restart the interval so the LED shows solid blue for the full
                // 1000 ms, as feedback that the press was accepted and bonding
                // will be erased.
                start_ticks = supervisor_ticks_ms64();
            }
            diff = supervisor_ticks_ms64() - start_ticks;
        }
        if (boot_in_discovery_mode) {
            common_hal_bleio_adapter_erase_bonding(&common_hal_bleio_adapter_obj);
        }
    }

    if (boot_in_discovery_mode || bonded) {
        workflow_state = WORKFLOW_ENABLED;
    } else {
        workflow_state = WORKFLOW_DISABLED;
    }
    #if CIRCUITPY_STATUS_LED
    new_status_color(BLACK);
    status_led_deinit();
    #endif
    port_set_saved_word(reset_state);
    #endif
}

void supervisor_bluetooth_background(void) {
    #if BLE_WORKFLOW
    if (!ble_started) {
        return;
    }
    bool is_connected = common_hal_bleio_adapter_get_connected(&common_hal_bleio_adapter_obj);
    if (was_connected && !is_connected) {
        #if CIRCUITPY_BLE_FILE_SERVICE
        supervisor_bluetooth_file_transfer_disconnected();
        #endif
    }

    #if CIRCUITPY_STATUS_BAR
    if (was_connected != is_connected) {
        supervisor_status_bar_request_update(false);
    }
    #endif

    was_connected = is_connected;
    if (!is_connected) {
        supervisor_bluetooth_start_advertising();
        return;
    } else {
        advertising = false;
    }

    #if CIRCUITPY_BLE_FILE_SERVICE
    supervisor_bluetooth_file_transfer_background();
    #endif
    #endif
}

#if BLE_WORKFLOW
// adafXXXX-4369-7263-7569-74507974686e, stored little-endian. The XXXX bytes are
// filled in by common_hal_bleio_uuid_construct().
const uint8_t circuitpython_base_uuid[16] = {0x6e, 0x68, 0x74, 0x79, 0x50, 0x74, 0x69, 0x75, 0x63, 0x72, 0x69, 0x43, 0x00, 0x00, 0xaf, 0xad };

static bleio_service_obj_t guard_service;
static bleio_uuid_obj_t guard_service_uuid;
static bleio_characteristic_obj_t guard_characteristic;
static bleio_uuid_obj_t guard_characteristic_uuid;
static mp_obj_list_t guard_characteristic_list;
static mp_obj_t guard_characteristic_list_items[1];
#endif

void supervisor_start_bluetooth(void) {
    #if BLE_WORKFLOW

    if (ble_started) {
        // Called on a VM reset too: run a file command that waited for the VM to stop.
        supervisor_bluetooth_background();
        return;
    }
    if (workflow_state != WORKFLOW_ENABLED) {
        return;
    }

    common_hal_bleio_adapter_set_enabled(&common_hal_bleio_adapter_obj, true);

    #if CIRCUITPY_BLE_FILE_SERVICE
    supervisor_start_bluetooth_file_transfer();
    #endif

    #if CIRCUITPY_BLE_SERIAL_SERVICE
    supervisor_start_bluetooth_serial();
    #endif

    // Create an unused service that will be in the GATT table immediately after
    // the BLE workflow services. This protects the workflow services from being
    // invalidated if user code creates services.
    //
    // A peripheral reports its last primary service with End Group Handle 0xffff,
    // and hosts cache that literally. So a service that user code adds later lands
    // inside the cached range of whichever service was last, and hosts treat the
    // addition as a change to that service: Chrome invalidates the page's object
    // for it (and has no event to report that to JavaScript), and BlueZ drops it
    // from its cache entirely. This guard is created last so that it,
    // not a workflow service, is the one affected, and file transfer and serial
    // keep working. Costs three attribute handles.
    guard_service_uuid.base.type = &bleio_uuid_type;
    common_hal_bleio_uuid_construct(&guard_service_uuid, 0x0004, circuitpython_base_uuid);
    guard_characteristic_list.base.type = &mp_type_list;
    guard_characteristic_list.alloc = 1;
    guard_characteristic_list.len = 0;
    guard_characteristic_list.items = guard_characteristic_list_items;
    guard_characteristic_list_items[0] = MP_OBJ_NULL;
    guard_service.base.type = &bleio_service_type;
    _common_hal_bleio_service_construct(&guard_service, &guard_service_uuid, false /* is secondary */, &guard_characteristic_list);

    // One read-only characteristic: we need at least one because on espressif
    // a service is not registered with NimBLE until its first characteristic is added.
    guard_characteristic_uuid.base.type = &bleio_uuid_type;
    common_hal_bleio_uuid_construct(&guard_characteristic_uuid, 0x0005, circuitpython_base_uuid);
    guard_characteristic.base.type = &bleio_characteristic_type;
    common_hal_bleio_characteristic_construct(&guard_characteristic,
        &guard_service,
        0,                                       // handle (for remote only)
        &guard_characteristic_uuid,
        CHAR_PROP_READ,
        SECURITY_MODE_ENC_NO_MITM,
        SECURITY_MODE_NO_ACCESS,
        1,                                       // max length
        true,                                    // fixed length
        NULL,                                    // no initial value
        NULL);

    // Mark as started so that the background call does something.
    ble_started = true;

    // Kick off advertisements
    supervisor_bluetooth_background();

    #if CIRCUITPY_STATUS_BAR
    supervisor_status_bar_request_update(false);
    #endif

    #endif
}

void supervisor_stop_bluetooth(void) {
    #if BLE_WORKFLOW

    if (!ble_started && workflow_state != WORKFLOW_ENABLED) {
        return;
    }

    ble_started = false;

    #if CIRCUITPY_BLE_FILE_SERVICE
    supervisor_stop_bluetooth_file_transfer();
    #endif

    #if CIRCUITPY_BLE_SERIAL_SERVICE
    supervisor_stop_bluetooth_serial();
    #endif

    // Tear down the guard service too.
    common_hal_bleio_characteristic_deinit(&guard_characteristic);
    common_hal_bleio_service_deinit(&guard_service);

    #endif
}

void supervisor_bluetooth_enable_workflow(void) {
    #if BLE_WORKFLOW
    if (!ble_workflow_setting || workflow_state == WORKFLOW_DISABLED) {
        return;
    }
    workflow_state = WORKFLOW_ENABLED;
    #endif
}

void supervisor_bluetooth_disable_workflow(void) {
    #if BLE_WORKFLOW
    workflow_state = WORKFLOW_DISABLED;
    #endif
}

bool supervisor_bluetooth_workflow_is_enabled(void) {
    #if BLE_WORKFLOW
    if (workflow_state == WORKFLOW_ENABLED) {
        return true;
    }
    #endif
    return false;
}

bool supervisor_bluetooth_discovery_mode(void) {
    #if BLE_WORKFLOW
    return boot_in_discovery_mode;
    #else
    return false;
    #endif
}
