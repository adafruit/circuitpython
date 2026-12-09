// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2018 Dan Halbert for Adafruit Industries
// SPDX-FileCopyrightText: Copyright (c) 2018 Artur Pacholec
// SPDX-FileCopyrightText: Copyright (c) 2016 Glenn Ruben Bakke
//
// SPDX-License-Identifier: MIT

#include <string.h>

#include "py/runtime.h"
#include "shared-bindings/_bleio/__init__.h"
#include "shared-bindings/_bleio/Adapter.h"
#include "shared-bindings/_bleio/Characteristic.h"
#include "shared-bindings/_bleio/Connection.h"
#include "shared-bindings/_bleio/Descriptor.h"
#include "shared-bindings/_bleio/Service.h"
#include "shared-bindings/_bleio/UUID.h"
#include "supervisor/shared/bluetooth/bluetooth.h"

#include "common-hal/_bleio/__init__.h"
#include "common-hal/_bleio/bonding.h"

void check_nrf_error(uint32_t err_code) {
    if (err_code == NRF_SUCCESS) {
        return;
    }
    switch (err_code) {
        case NRF_ERROR_NO_MEM:
            mp_raise_msg(&mp_type_MemoryError, MP_ERROR_TEXT("Nordic system firmware out of memory"));
            return;
        case NRF_ERROR_TIMEOUT:
            mp_raise_msg(&mp_type_TimeoutError, NULL);
            return;
        case NRF_ERROR_INVALID_PARAM:
            mp_raise_ValueError(MP_ERROR_TEXT("Invalid BLE parameter"));
            return;
        case NRF_ERROR_INVALID_STATE:
            mp_raise_bleio_BluetoothError(MP_ERROR_TEXT("Invalid state"));
            return;
        case BLE_ERROR_INVALID_CONN_HANDLE:
            mp_raise_ConnectionError(MP_ERROR_TEXT("Not connected"));
            return;
        default:
            mp_raise_bleio_BluetoothError(MP_ERROR_TEXT("Unknown system firmware error: %04x"), err_code);
            break;
    }
}

void check_gatt_status(uint16_t gatt_status) {
    if (gatt_status == BLE_GATT_STATUS_SUCCESS) {
        return;
    }
    switch (gatt_status) {
        case BLE_GATT_STATUS_ATTERR_READ_NOT_PERMITTED:
            mp_raise_bleio_BluetoothError(MP_ERROR_TEXT("%q not permitted"), MP_QSTR_read);
            return;
        case BLE_GATT_STATUS_ATTERR_WRITE_NOT_PERMITTED:
            mp_raise_bleio_BluetoothError(MP_ERROR_TEXT("%q not permitted"), MP_QSTR_write);
            return;
        case BLE_GATT_STATUS_ATTERR_INSUF_AUTHENTICATION:
            mp_raise_bleio_SecurityError(MP_ERROR_TEXT("Insufficient authentication"));
            return;
        case BLE_GATT_STATUS_ATTERR_INSUF_AUTHORIZATION:
            mp_raise_bleio_SecurityError(MP_ERROR_TEXT("Insufficient authorization"));
            return;
        case BLE_GATT_STATUS_ATTERR_INSUF_ENCRYPTION:
        case BLE_GATT_STATUS_ATTERR_INSUF_ENC_KEY_SIZE:
            mp_raise_bleio_SecurityError(MP_ERROR_TEXT("Insufficient encryption"));
            return;
        case BLE_GATT_STATUS_ATTERR_INVALID_ATT_VAL_LENGTH:
            mp_arg_error_invalid(MP_QSTR_length);
            return;
        default:
            if (gatt_status > BLE_GATT_STATUS_ATTERR_INVALID &&
                gatt_status <= BLE_GATT_STATUS_ATTERR_CPS_OUT_OF_RANGE) {
                // Some other ATT error from the peer.
                mp_raise_bleio_BluetoothError(MP_ERROR_TEXT("Unknown gatt error: 0x%04x"), gatt_status);
            }
            // Not an ATT error, e.g. BLE_GATT_STATUS_UNKNOWN.
            mp_raise_bleio_BluetoothError(MP_ERROR_TEXT("Unknown BLE error: 0x%04x"), gatt_status);
    }
}

void check_sec_status(uint8_t sec_status) {
    if (sec_status == BLE_GAP_SEC_STATUS_SUCCESS) {
        return;
    }

    switch (sec_status) {
        case BLE_GAP_SEC_STATUS_UNSPECIFIED:
            mp_raise_bleio_SecurityError(MP_ERROR_TEXT("Unspecified issue. The pairing request on the other device may have been declined or ignored."));
            return;
        default:
            mp_raise_bleio_SecurityError(MP_ERROR_TEXT("Unknown security error: 0x%04x"), sec_status);
    }
}

uint16_t bleio_gatts_min_handle = 0xFFFF;
uint16_t bleio_gatts_max_handle;

void common_hal_bleio_init(void) {
}

void bleio_user_reset(void) {
    if (common_hal_bleio_adapter_get_enabled(&common_hal_bleio_adapter_obj)) {
        // Stop any user scanning or advertising.
        common_hal_bleio_adapter_stop_scan(&common_hal_bleio_adapter_obj);
        _common_hal_bleio_adapter_stop_advertising(&common_hal_bleio_adapter_obj);

        // Disconnect the connections that user code initiated or accepted with its
        // own advertising. The BLE workflow connection is not user-owned and stays up.
        //
        // Clear each connection's pointers into the VM heap first: the heap is about
        // to go away, and a disconnect completes asynchronously, possibly after it
        // has. The disconnect event handler dereferences connection_obj unless it is
        // mp_const_none.
        for (size_t i = 0; i < BLEIO_TOTAL_CONNECTION_COUNT; i++) {
            bleio_connection_internal_t *connection = &bleio_connections[i];
            connection->connection_obj = mp_const_none;
            connection->remote_service_list = NULL;
            if (connection->conn_handle != BLE_CONN_HANDLE_INVALID && connection->user_owned) {
                common_hal_bleio_connection_disconnect(connection);
            }
        }

        // Clear the adapter's remaining pointers into the VM heap. The full stack
        // reset in bleio_reset() used to do this implicitly, but it no longer always
        // runs. The adapter struct is a GC root, so a pointer left over from this
        // heap would be scanned as a live object in the next VM's heap.
        common_hal_bleio_adapter_obj.connection_objs = NULL;
        common_hal_bleio_adapter_obj.advertising_data = NULL;
        common_hal_bleio_adapter_obj.scan_response_data = NULL;
    }

    ble_drv_remove_heap_handlers();

    // Maybe start advertising the BLE workflow.
    supervisor_bluetooth_background();
}

// Turn off BLE on a reset or reload.
void bleio_reset(void) {
    // Set this explicitly to save data.
    common_hal_bleio_adapter_obj.base.type = &bleio_adapter_type;
    if (!common_hal_bleio_adapter_get_enabled(&common_hal_bleio_adapter_obj)) {
        return;
    }

    // The SoftDevice cannot remove individual services from its GATT table: the
    // disable/enable cycle below is the only way to clear them, and it drops every
    // connection, the BLE workflow's included. So run it only when user code created
    // services. All other user BLE state has already been torn down individually by
    // bleio_user_reset().
    if (!bleio_get_user_services_created()) {
        return;
    }
    bleio_clear_user_services_created();

    supervisor_stop_bluetooth();
    bleio_adapter_reset(&common_hal_bleio_adapter_obj);
    common_hal_bleio_adapter_set_enabled(&common_hal_bleio_adapter_obj, false);
    bonding_reset();
    supervisor_start_bluetooth();
}

// The singleton _bleio.Adapter object, bound to _bleio.adapter
// It currently only has properties and no state. Inited by bleio_reset
bleio_adapter_obj_t common_hal_bleio_adapter_obj;

void bleio_check_connected(uint16_t conn_handle) {
    if (conn_handle == BLE_CONN_HANDLE_INVALID) {
        mp_raise_ConnectionError(MP_ERROR_TEXT("Not connected"));
    }
}

// GATTS read of a Characteristic or Descriptor.
size_t bleio_gatts_read(uint16_t handle, uint16_t conn_handle, uint8_t *buf, size_t len) {
    // conn_handle is ignored unless this is a system attribute.
    // If we're not connected, that's OK, because we can still read and write the local value.

    ble_gatts_value_t gatts_value = {
        .p_value = buf,
        .len = len,
    };

    check_nrf_error(sd_ble_gatts_value_get(conn_handle, handle, &gatts_value));

    return gatts_value.len;
}

void bleio_gatts_write(uint16_t handle, uint16_t conn_handle, mp_buffer_info_t *bufinfo) {
    // conn_handle is ignored unless this is a system attribute.
    // If we're not connected, that's OK, because we can still read and write the local value.

    ble_gatts_value_t gatts_value = {
        .p_value = bufinfo->buf,
        .len = bufinfo->len,
    };

    check_nrf_error(sd_ble_gatts_value_set(conn_handle, handle, &gatts_value));
}

typedef struct {
    uint8_t *buf;
    size_t len;
    size_t final_len;
    uint16_t conn_handle;
    volatile uint16_t status;
    volatile bool done;
} read_info_t;

static bool _on_gattc_read_rsp_evt(ble_evt_t *ble_evt, void *param) {
    read_info_t *read = param;
    switch (ble_evt->header.evt_id) {

        // More events may be handled later, so keep this as a switch.

        case BLE_GATTC_EVT_READ_RSP: {
            ble_gattc_evt_t *evt = &ble_evt->evt.gattc_evt;
            ble_gattc_evt_read_rsp_t *response = &evt->params.read_rsp;
            if (read && evt->conn_handle == read->conn_handle) {
                read->status = evt->gatt_status;
                size_t len = MIN(read->len, response->len);
                memcpy(read->buf, response->data, len);
                read->final_len = len;
                // Indicate to busy-wait loop that we've read the attribute value.
                read->done = true;
            }
            break;
        }
        case BLE_GAP_EVT_DISCONNECTED: {
            read->conn_handle = BLE_CONN_HANDLE_INVALID;
            read->done = true;
            return false;
            break;
        }
        default:
            // For debugging.
            // mp_printf(&mp_plat_print, "Unhandled characteristic event: 0x%04x\n", ble_evt->header.evt_id);
            return false;
            break;
    }
    return true;
}

size_t bleio_gattc_read(uint16_t handle, uint16_t conn_handle, uint8_t *buf, size_t len) {
    bleio_check_connected(conn_handle);

    read_info_t read_info;
    read_info.buf = buf;
    read_info.len = len;
    read_info.final_len = 0;
    read_info.conn_handle = conn_handle;
    // Set to true by the event handler.
    read_info.done = false;
    ble_drv_add_event_handler(_on_gattc_read_rsp_evt, &read_info);

    uint32_t nrf_error = NRF_ERROR_BUSY;
    while (nrf_error == NRF_ERROR_BUSY) {
        nrf_error = sd_ble_gattc_read(conn_handle, handle, 0);
    }
    if (nrf_error != NRF_SUCCESS) {
        ble_drv_remove_event_handler(_on_gattc_read_rsp_evt, &read_info);
        check_nrf_error(nrf_error);
    }

    while (!read_info.done) {
        RUN_BACKGROUND_TASKS;
    }
    // Remove the handler before anything can raise: it points at read_info on this stack frame.
    ble_drv_remove_event_handler(_on_gattc_read_rsp_evt, &read_info);

    // Test if we were disconnected while reading
    bleio_check_connected(read_info.conn_handle);
    check_gatt_status(read_info.status);
    return read_info.final_len;
}

typedef struct {
    uint16_t handle;
    uint16_t conn_handle;
    volatile uint16_t status;
    volatile bool done;
} write_info_t;

static bool _on_gattc_write_rsp_evt(ble_evt_t *ble_evt, void *param) {
    write_info_t *write = param;
    switch (ble_evt->header.evt_id) {
        case BLE_GATTC_EVT_WRITE_RSP: {
            ble_gattc_evt_t *evt = &ble_evt->evt.gattc_evt;
            // Another write request (e.g. a CCCD write) may still have been in progress
            // when this one started, so match the handle as well as the connection.
            uint16_t rsp_handle = evt->gatt_status == BLE_GATT_STATUS_SUCCESS
                ? evt->params.write_rsp.handle
                : evt->error_handle;
            if (evt->conn_handle != write->conn_handle || rsp_handle != write->handle) {
                return false;
            }
            write->status = evt->gatt_status;
            write->done = true;
            break;
        }
        case BLE_GAP_EVT_DISCONNECTED:
            if (ble_evt->evt.gap_evt.conn_handle == write->conn_handle) {
                write->conn_handle = BLE_CONN_HANDLE_INVALID;
                write->done = true;
            }
            return false;
        default:
            return false;
    }
    return true;
}

void bleio_gattc_write(uint16_t handle, uint16_t conn_handle, mp_buffer_info_t *bufinfo, bool write_no_response) {
    bleio_check_connected(conn_handle);

    ble_gattc_write_params_t write_params = {
        .write_op = write_no_response ? BLE_GATT_OP_WRITE_CMD: BLE_GATT_OP_WRITE_REQ,
        .handle = handle,
        .p_value = bufinfo->buf,
        .len = bufinfo->len,
    };

    // A write with response waits for the response, so that errors from the peer are reported.
    write_info_t write_info = {
        .handle = handle,
        .conn_handle = conn_handle,
        .status = BLE_GATT_STATUS_SUCCESS,
        .done = false,
    };
    if (!write_no_response) {
        ble_drv_add_event_handler(_on_gattc_write_rsp_evt, &write_info);
    }

    while (1) {
        uint32_t err_code = sd_ble_gattc_write(conn_handle, &write_params);
        if (err_code == NRF_SUCCESS) {
            break;
        }

        // Write with response will return NRF_ERROR_BUSY if another write request is in progress.
        // Write without response will return NRF_ERROR_RESOURCES if too many writes are pending.
        if (err_code == NRF_ERROR_BUSY || err_code == NRF_ERROR_RESOURCES) {
            MICROPY_VM_HOOK_LOOP;
            continue;
        }

        // Some real error occurred.
        ble_drv_remove_event_handler(_on_gattc_write_rsp_evt, &write_info);
        check_nrf_error(err_code);
    }

    if (write_no_response) {
        return;
    }

    while (!write_info.done) {
        RUN_BACKGROUND_TASKS;
    }
    ble_drv_remove_event_handler(_on_gattc_write_rsp_evt, &write_info);

    // Test if we were disconnected while writing.
    bleio_check_connected(write_info.conn_handle);
    check_gatt_status(write_info.status);
}

void bleio_background(void) {
    bonding_background();
}

void common_hal_bleio_gc_collect(void) {
    bleio_adapter_gc_collect(&common_hal_bleio_adapter_obj);
    ble_drv_gc_collect();
}
