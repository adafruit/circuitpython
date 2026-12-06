// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2018 Dan Halbert for Adafruit Industries
// SPDX-FileCopyrightText: Copyright (c) 2016 Glenn Ruben Bakke
// SPDX-FileCopyrightText: Copyright (c) 2018 Artur Pacholec
//
// SPDX-License-Identifier: MIT

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "py/gc.h"
#include "py/objstr.h"
#include "py/runtime.h"
#include "supervisor/shared/bluetooth/bluetooth.h"
#include "supervisor/shared/safe_mode.h"
#include "supervisor/shared/tick.h"
#include "shared-bindings/_bleio/__init__.h"
#include "shared-bindings/_bleio/Adapter.h"
#include "shared-bindings/_bleio/Address.h"
#include "shared-bindings/nvm/ByteArray.h"
#include "shared-bindings/_bleio/Connection.h"
#include "shared-bindings/_bleio/ScanEntry.h"
#include "shared-bindings/time/__init__.h"
#include "shared/runtime/interrupt_char.h"

#include "controller/ble_ll_adv.h"
#include "nimble/hci_common.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_gap.h"
#include "host/ble_gatt.h"
#include "host/ble_sm.h"
#include "host/util/util.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

#include "bindings/espidf/__init__.h"
#include "common-hal/_bleio/Connection.h"

#include "esp_bt.h"
#include "esp_mac.h"
#include "esp_nimble_hci.h"
#include "nvs_flash.h"

// Status variables used while busy-waiting for events.
static volatile bool _nimble_sync;
static volatile int _connection_status;

bleio_connection_internal_t bleio_connections[BLEIO_TOTAL_CONNECTION_COUNT];

static void nimble_host_task(void *param) {
    nimble_port_run();
    nimble_port_freertos_deinit();
}


static void _on_sync(void) {
    int rc __attribute__((unused)) = ble_hs_util_ensure_addr(false);
    assert(rc == 0);

    _nimble_sync = true;
}

// All examples have this. It'd make sense in a header.
void ble_store_config_init(void);

// NimBLE sizes its client characteristic configuration (CCCD) pool once, in
// ble_gatts_start(), from the services counted by ble_gatts_count_cfg().
// But every CircuitPython service is registered afterwards, using
// ble_gatts_add_dynamic_svcs(), which does not do its own counting,
// and does not resize the CCCD pool.
//
// So services added at runtime get no CCCDs of their own added to the pool.
// The CCCDs themselves can allocate on the NimBLE heap if needed,
// but ble_gatts_conn_can_alloc() still tests the CCCD pool size, and NimBLE refuses
// connectable advertising once the pool is empty. This is an oversight in the API.
// NimBLE returns BLE_HS_ENOMEM, which is reported as a MemoryError from
// start_advertising() as soon as the BLE workflow, a user service, and a
// connection together need more CCCDs than the built-in services reserved.
//
// To get around this, we'll make the CCCD pool larger, by calling ble_gatts_count_cfg()
// on a bulky dummy service that is never registered, just to force the pool to a
// good size. Two of the reserved CCCDs cover the BLE workflow's own notifying
// characteristics; the rest are for user services.
#define RESERVED_CCCD_COUNT (18)

// Never called: the definition below is counted, not registered. NimBLE only
// requires that the callback not be NULL.
static int _reserved_cccd_access_cb(uint16_t conn_handle, uint16_t attr_handle,
    struct ble_gatt_access_ctxt *ctxt, void *arg) {
    return BLE_ATT_ERR_UNLIKELY;
}

// Likewise unused, but must not be NULL.
static const ble_uuid16_t _reserved_cccd_uuid = BLE_UUID16_INIT(0xffff);

// Reserve CCCDs for the services registered at runtime. NimBLE needs one CCCD
// per subscribable characteristic per connection, plus one for its cache;
// ble_gatts_count_cfg() applies that multiplier itself.
//
// Call this before nimble_port_freertos_init(): ble_gatts_start() sizes the pool
// on the nimble_host task, and counting afterwards is too late.
static void _reserve_cccds(void) {
    // ble_gatts_count_cfg() only reads these definitions and keeps no pointers
    // into them, so they can live on the stack and then be discarded.
    struct ble_gatt_chr_def chr_defs[RESERVED_CCCD_COUNT + 1] = { 0 };
    for (size_t i = 0; i < RESERVED_CCCD_COUNT; i++) {
        chr_defs[i].uuid = &_reserved_cccd_uuid.u;
        chr_defs[i].access_cb = _reserved_cccd_access_cb;
        // Only NOTIFY or INDICATE characteristics get a CCCD.
        chr_defs[i].flags = BLE_GATT_CHR_F_NOTIFY;
    }

    struct ble_gatt_svc_def svc_defs[2] = { 0 };
    svc_defs[0].type = BLE_GATT_SVC_TYPE_PRIMARY;
    svc_defs[0].uuid = &_reserved_cccd_uuid.u;
    svc_defs[0].characteristics = chr_defs;

    CHECK_NIMBLE_ERROR(ble_gatts_count_cfg(svc_defs));
}

void common_hal_bleio_adapter_set_enabled(bleio_adapter_obj_t *self, bool enabled) {
    const bool is_enabled = common_hal_bleio_adapter_get_enabled(self);

    // Don't enable or disable twice
    if (is_enabled == enabled) {
        return;
    }

    if (enabled) {
        CHECK_ESP_RESULT(nimble_port_init());

        // ble_hs_cfg.reset_cb = blecent_on_reset;
        ble_hs_cfg.sync_cb = _on_sync;
        ble_hs_cfg.store_status_cb = ble_store_util_status_rr;

        ble_hs_cfg.sm_io_cap = BLE_SM_IO_CAP_NO_IO;
        ble_hs_cfg.sm_bonding = 1;
        /* Enable the appropriate bit masks to make sure the keys
         * that are needed are exchanged
         */
        ble_hs_cfg.sm_our_key_dist |= BLE_SM_PAIR_KEY_DIST_ENC;
        ble_hs_cfg.sm_their_key_dist |= BLE_SM_PAIR_KEY_DIST_ENC;

        ble_hs_cfg.sm_mitm = 0;
        // LE Secure Connections is always offered. It's negotiated per pairing (a peer
        // that only does legacy pairing still works) and is strictly better crypto, so
        // there's no downside for existing "Just Works" users. Numeric-comparison pairing
        // needs it. IO capability and the MITM requirement stay at the legacy defaults
        // above until an attribute is constructed with a *_WITH_MITM permission, which
        // raises them - see bleio_adapter_enable_mitm_pairing().
        ble_hs_cfg.sm_sc = 1;
        /* Stores the IRK */
        ble_hs_cfg.sm_our_key_dist |= BLE_SM_PAIR_KEY_DIST_ID;
        ble_hs_cfg.sm_their_key_dist |= BLE_SM_PAIR_KEY_DIST_ID;

        ble_svc_gap_init();
        ble_svc_gatt_init();
        // Grow the CCCD pool so it's not too small.
        _reserve_cccds();

        // Clear all of the internal connection objects.
        for (size_t i = 0; i < BLEIO_TOTAL_CONNECTION_COUNT; i++) {
            bleio_connection_internal_t *connection = &bleio_connections[i];
            // Reset connection.
            connection->conn_handle = BLEIO_HANDLE_INVALID;
        }

        ble_store_config_init();

        _nimble_sync = false;
        nimble_port_freertos_init(nimble_host_task);
        // Wait for sync from nimble task.
        const uint64_t timeout_time_ms = common_hal_time_monotonic_ms() + 200;
        while (!_nimble_sync && (common_hal_time_monotonic_ms() < timeout_time_ms)) {
            RUN_BACKGROUND_TASKS;
            if (mp_hal_is_interrupted()) {
                // Return prematurely. Then the interrupt will be raised.
                return;
            }
        }

        if (!_nimble_sync) {
            mp_raise_RuntimeError(MP_ERROR_TEXT("Update failed"));
        }

        bleio_adapter_reset_name(self);
    } else {
        int ret = nimble_port_stop();
        while (xTaskGetHandle("nimble_host") != NULL && !mp_hal_is_interrupted()) {
            RUN_BACKGROUND_TASKS;
            common_hal_time_delay_ms(2);
        }
        if (ret == 0) {
            nimble_port_deinit();
        }
    }
}

bool common_hal_bleio_adapter_get_enabled(bleio_adapter_obj_t *self) {
    return xTaskGetHandle("nimble_host") != NULL;
}

void bleio_adapter_enable_mitm_pairing(void) {
    // ble_hs_cfg is a plain global read by the SM code at pairing time, so bumping it
    // here (from Characteristic / Descriptor construction, after the adapter is up) takes
    // effect for every subsequent pairing. Idempotent and one-way for the lifetime of
    // the adapter - a characteristic that needs authentication doesn't stop needing it.
    ble_hs_cfg.sm_io_cap = BLE_SM_IO_CAP_DISP_YES_NO;
    ble_hs_cfg.sm_mitm = 1;
}

bleio_address_obj_t *common_hal_bleio_adapter_get_address(bleio_adapter_obj_t *self) {
    uint8_t address_bytes[6];
    uint8_t address_type = BLE_ADDR_RANDOM;
    ble_hs_id_infer_auto(0, &address_type);
    int result = ble_hs_id_copy_addr(address_type, address_bytes, NULL);
    if (result != 0) {
        return NULL;
    }

    // The cached address is refreshed on every call.
    common_hal_bleio_address_construct(&self->address, address_bytes, BLEIO_ADDRESS_TYPE_RANDOM_STATIC);
    self->address.base.type = &bleio_address_type;
    return &self->address;
}

bool common_hal_bleio_adapter_set_address(bleio_adapter_obj_t *self, bleio_address_obj_t *address) {
    if (address->type != BLEIO_ADDRESS_TYPE_RANDOM_STATIC) {
        return false;
    }
    int result = ble_hs_id_set_rnd(address->bytes);
    return result == 0;
}

uint16_t bleio_adapter_get_name(char *buf, uint16_t len) {
    const char *name = ble_svc_gap_device_name();
    uint16_t full_len = strlen(name);
    memcpy(buf, name, MIN(full_len, len));

    return full_len;
}

mp_obj_str_t *common_hal_bleio_adapter_get_name(bleio_adapter_obj_t *self) {
    const char *name = ble_svc_gap_device_name();

    return mp_obj_new_str(name, strlen(name));
}

void common_hal_bleio_adapter_set_name(bleio_adapter_obj_t *self, const char *name) {
    ble_svc_gap_device_name_set(name);
}

static int _scan_event(struct ble_gap_event *event, void *scan_results_in) {
    bleio_scanresults_obj_t *scan_results = (bleio_scanresults_obj_t *)scan_results_in;

    if (event->type == BLE_GAP_EVENT_DISC_COMPLETE) {
        shared_module_bleio_scanresults_set_done(scan_results, true);
        return 0;
    }

    if (event->type != BLE_GAP_EVENT_DISC && event->type != BLE_GAP_EVENT_EXT_DISC) {
        #if CIRCUITPY_VERBOSE_BLE
        mp_printf(&mp_plat_print, "Unsupported scan event %d\n", event->type);
        #endif
        return 0;
    }

    if (event->type == BLE_GAP_EVENT_DISC) {
        // Legacy advertisement
        struct ble_gap_disc_desc *disc = &event->disc;
        bool connectable = disc->event_type == BLE_HCI_ADV_RPT_EVTYPE_ADV_IND ||
            disc->event_type == BLE_HCI_ADV_RPT_EVTYPE_DIR_IND;
        shared_module_bleio_scanresults_append(scan_results,
            supervisor_ticks_ms64(),
            connectable,
            disc->event_type == BLE_HCI_ADV_RPT_EVTYPE_SCAN_RSP,
            disc->rssi,
            disc->addr.val,
            disc->addr.type,
            disc->data,
            disc->length_data);
    } else {
        #if MYNEWT_VAL(BLE_EXT_ADV)
        // Extended advertisement
        struct ble_gap_ext_disc_desc *disc = &event->ext_disc;
        shared_module_bleio_scanresults_append(scan_results,
            supervisor_ticks_ms64(),
            (disc->props & BLE_HCI_ADV_CONN_MASK) != 0,
            (disc->props & BLE_HCI_ADV_SCAN_RSP_MASK) != 0,
            disc->rssi,
            disc->addr.val,
            disc->addr.type,
            disc->data,
            disc->length_data);
        #endif
    }

    return 0;
}

mp_obj_t common_hal_bleio_adapter_start_scan(bleio_adapter_obj_t *self, uint8_t *prefixes,
    size_t prefix_length, bool extended, mp_int_t buffer_size, mp_float_t timeout,
    mp_float_t interval, mp_float_t window, mp_int_t minimum_rssi, bool active) {
    if (self->scan_results != NULL) {
        if (!shared_module_bleio_scanresults_get_done(self->scan_results)) {
            mp_raise_bleio_BluetoothError(MP_ERROR_TEXT("Scan already in progress. Stop with stop_scan."));
        }
        self->scan_results = NULL;
    }

    self->scan_results = shared_module_bleio_new_scanresults(buffer_size, prefixes, prefix_length, minimum_rssi);
    // size_t max_packet_size = extended ? BLE_HCI_MAX_EXT_ADV_DATA_LEN : BLE_HCI_MAX_ADV_DATA_LEN;

    uint8_t own_addr_type;
    struct ble_gap_disc_params disc_params = {
        .itvl = interval / 0.625,
        .window = window / 0.625,
        .filter_policy = 0,
        .limited = 0,
        .passive = !active,
        .filter_duplicates = 0,
        // Report all advertisements. When this is 1, NimBLE drops any advertisement
        // whose Flags don't say it is discoverable.
        .disable_observer_mode = 0,
    };

    /* Figure out address to use while advertising (no privacy for now) */
    int privacy = 0;
    CHECK_NIMBLE_ERROR(ble_hs_id_infer_auto(privacy, &own_addr_type));

    size_t duration_ms = timeout * 1000;
    if (duration_ms == 0) {
        duration_ms = BLE_HS_FOREVER;
    }

    int tries = 5;
    int status;
    // BLE_HS_EBUSY may occasionally occur, indicating something has not finished. Retry a few times if so.
    do {
        status = ble_gap_disc(own_addr_type, duration_ms, &disc_params,
            _scan_event, self->scan_results);
        if (status != BLE_HS_EBUSY) {
            break;
        }
        common_hal_time_delay_ms(50);
        RUN_BACKGROUND_TASKS;
    } while (tries-- > 0);
    CHECK_NIMBLE_ERROR(status);

    return MP_OBJ_FROM_PTR(self->scan_results);
}

void common_hal_bleio_adapter_stop_scan(bleio_adapter_obj_t *self) {
    if (self->scan_results == NULL) {
        return;
    }
    ble_gap_disc_cancel();
    shared_module_bleio_scanresults_set_done(self->scan_results, true);
    self->scan_results = NULL;
}

static void _convert_address(const bleio_address_obj_t *address, ble_addr_t *nimble_address) {
    nimble_address->type = address->type;
    memcpy(nimble_address->val, address->bytes, NUM_BLEIO_ADDRESS_BYTES);
}

static int _mtu_reply(uint16_t conn_handle,
    const struct ble_gatt_error *error,
    uint16_t mtu, void *arg) {
    bleio_connection_internal_t *connection = (bleio_connection_internal_t *)arg;
    if (conn_handle != connection->conn_handle) {
        return 0;
    }
    if (error->status == 0) {
        connection->mtu = mtu;
    }
    // Set status var to connection handle to report that connection is now established.
    // Another routine is waiting for this.
    _connection_status = conn_handle;
    return 0;
}

static bleio_connection_internal_t *_new_connection(uint16_t conn_handle, bool user_owned) {
    // Set the tx_power for the connection higher than the advertisement.
    esp_ble_tx_power_set(conn_handle, ESP_PWR_LVL_N0);

    // Find an empty connection. One should always be available because the SD has the same
    // total connection limit.
    bleio_connection_internal_t *connection = NULL;
    for (size_t i = 0; i < BLEIO_TOTAL_CONNECTION_COUNT; i++) {
        connection = &bleio_connections[i];
        if (connection->conn_handle == BLEIO_HANDLE_INVALID) {
            break;
        }
    }

    // Shouldn't happen, but just return if no connection available.
    if (!connection) {
        return NULL;
    }

    connection->conn_handle = conn_handle;
    connection->connection_obj = mp_const_none;
    connection->pair_status = PAIR_NOT_PAIRED;
    connection->indicate_outstanding = false;
    // The peer may have started the MTU exchange already: NimBLE answers it before this runs,
    // and its BLE_GAP_EVENT_MTU went to the old callback, which drops it. Get the MTU now.
    // A peripheral leaves the exchange to the central: an unrequested one collides with
    // Chrome on Android's own requestMtu().
    connection->mtu = ble_att_mtu(conn_handle);
    connection->user_owned = user_owned;

    // Change the callback for the connection.
    ble_gap_set_event_cb(conn_handle, bleio_connection_event_cb, connection);
    return connection;
}

static int _connect_event(struct ble_gap_event *event, void *self_in) {
    bleio_adapter_obj_t *self = (bleio_adapter_obj_t *)self_in;

    #if CIRCUITPY_VERBOSE_BLE
    mp_printf(&mp_plat_print, "Connect event: %d\n", event->type);
    #endif
    switch (event->type) {
        case BLE_GAP_EVENT_CONNECT:
            if (event->connect.status == 0) {
                // Only user code connects in the central role.
                // The MTU exchange's reply will exit the loop waiting for a connection.
                bleio_connection_internal_t *connection =
                    _new_connection(event->connect.conn_handle, true);
                if (connection != NULL &&
                    ble_gattc_exchange_mtu(event->connect.conn_handle,
                        _mtu_reply, connection) != 0) {
                    // _mtu_reply() won't be called, so end the wait here.
                    // This is the usual case with a peer that starts the MTU exchange itself,
                    // such as Zephyr: NimBLE refuses to start a second exchange.
                    // _new_connection() already got the MTU.
                    _connection_status = event->connect.conn_handle;
                }
                // Set connections objs back to NULL since we have a new
                // connection and need a new tuple.
                self->connection_objs = NULL;
            } else {
                // The loop waiting for the connection to be completed will stop when _connection_status changes.
                _connection_status = -event->connect.status;
            }
            break;

        case BLE_GAP_EVENT_DISCONNECT:
            // The link failed before NimBLE reported the connection, e.g. with 0x3E (connection
            // failed to be established) once its automatic reattempts were used up. No
            // BLE_GAP_EVENT_CONNECT follows, so end the wait here. No connection slot was
            // taken yet: that only happens on BLE_GAP_EVENT_CONNECT.
            #if CIRCUITPY_VERBOSE_BLE
            mp_printf(&mp_plat_print, "Disconnected while connecting: reason 0x%04x\n",
                event->disconnect.reason);
            #endif
            _connection_status = event->disconnect.reason > 0
                ? -event->disconnect.reason
                : -BLE_HS_ENOTCONN;
            break;

        #if MYNEWT_VAL(BLE_ENABLE_CONN_REATTEMPT)
        case BLE_GAP_EVENT_REATTEMPT_COUNT:
            // NimBLE is retrying a link that failed to be established. Keep waiting.
            #if CIRCUITPY_VERBOSE_BLE
            mp_printf(&mp_plat_print, "Connect reattempt %d\n", event->reattempt_cnt.count);
            #endif
            break;
        #endif

        default:
            #if CIRCUITPY_VERBOSE_BLE
            // For debugging.
            mp_printf(&mp_plat_print, "Unhandled connect event: %d\n", event->type);
            #endif
            break;
    }
    return 0;
}

mp_obj_t common_hal_bleio_adapter_connect(bleio_adapter_obj_t *self, bleio_address_obj_t *address, mp_float_t timeout) {
    // Stop any active scan.
    if (self->scan_results != NULL) {
        common_hal_bleio_adapter_stop_scan(self);
    }

    struct ble_gap_conn_params conn_params = {
        .scan_itvl = MSEC_TO_UNITS(100, UNIT_0_625_MS),
        .scan_window = MSEC_TO_UNITS(100, UNIT_0_625_MS),
        .itvl_min = MSEC_TO_UNITS(15, UNIT_1_25_MS),
        .itvl_max = MSEC_TO_UNITS(300, UNIT_1_25_MS),
        .latency = 0,
        .supervision_timeout = MSEC_TO_UNITS(4000, UNIT_10_MS),
        .min_ce_len = BLE_GAP_INITIAL_CONN_MIN_CE_LEN,
        .max_ce_len = BLE_GAP_INITIAL_CONN_MAX_CE_LEN
    };

    uint8_t own_addr_type;
    // TODO: Use a resolvable address if the peer has our key.
    CHECK_NIMBLE_ERROR(ble_hs_id_infer_auto(false, &own_addr_type));

    ble_addr_t addr;
    _convert_address(address, &addr);

    // _connection_status gets set to either a positive connection handle or a negative error code.
    // Reset it before connecting, so an early event isn't lost.
    _connection_status = BLEIO_HANDLE_INVALID;

    const int timeout_ms = SEC_TO_UNITS(timeout, UNIT_1_MS) + 0.5f;
    CHECK_NIMBLE_ERROR(
        ble_gap_connect(own_addr_type, &addr,
            timeout_ms,
            &conn_params,
            _connect_event, self));

    // NimBLE ends a connection attempt with a BLE_GAP_EVENT_CONNECT, including when timeout_ms
    // expires, or with a BLE_GAP_EVENT_DISCONNECT if the link fails before the connection is
    // reported. Wait for one of those instead of keeping a separate deadline here.
    // If we stopped waiting first, NimBLE would still be connecting, and the next connect()
    // would fail.
    while (_connection_status == BLEIO_HANDLE_INVALID) {
        RUN_BACKGROUND_TASKS;
        if (mp_hal_is_interrupted()) {
            // Stop connecting, and wait for the cancellation event, so NimBLE is ready
            // for the next connect(). The interrupt exception is raised after we return.
            if (ble_gap_conn_cancel() == 0) {
                while (_connection_status == BLEIO_HANDLE_INVALID) {
                    RUN_BACKGROUND_TASKS;
                }
            }
            return mp_const_none;
        }
    }

    // Negative values are error codes, connection handle otherwise.
    if (_connection_status == -BLE_HS_ETIMEOUT) {
        mp_raise_bleio_BluetoothError(MP_ERROR_TEXT("Failed to connect: timeout"));
    }
    if (_connection_status < 0) {
        CHECK_BLE_ERROR(-_connection_status);
    }
    const uint16_t conn_handle = _connection_status;

    // TODO: If we have keys, then try and encrypt the connection.

    // TODO: Negotiate for better PHY and data lengths since we are the central. These are
    // nice-to-haves so ignore any errors.

    // Make the connection object and return it.
    for (size_t i = 0; i < BLEIO_TOTAL_CONNECTION_COUNT; i++) {
        bleio_connection_internal_t *connection = &bleio_connections[i];
        if (connection->conn_handle == conn_handle) {
            connection->is_central = true;
            return bleio_connection_new_from_internal(connection);
        }
    }

    mp_raise_bleio_BluetoothError(MP_ERROR_TEXT("Failed to connect: internal error"));

    return mp_const_none;
}

#if MYNEWT_VAL(BLE_EXT_ADV)
typedef struct {
    struct os_mbuf mbuf;
    struct os_mbuf_pkthdr hdr;
} os_mbuf_t;

static void _wrap_in_mbuf(const uint8_t *data, uint16_t len, os_mbuf_t *buf) {
    struct os_mbuf *mbuf = &buf->mbuf;
    mbuf->om_data = (uint8_t *)data,
    mbuf->om_flags = 0;
    mbuf->om_pkthdr_len = 0;
    mbuf->om_len = len;
    mbuf->om_next.sle_next = NULL;

    buf->hdr.omp_len = len;

    // Setting the pool to NULL will cause frees to fail. Hopefully that failure
    // is ignored.
    mbuf->om_omp = NULL;
}
#endif

static int _advertising_event(struct ble_gap_event *event, void *self_in) {
    bleio_adapter_obj_t *self = (bleio_adapter_obj_t *)self_in;
    switch (event->type) {
        case BLE_GAP_EVENT_CONNECT:
            // Spurious connect events can happen.

            #if !MYNEWT_VAL(BLE_EXT_ADV)
            if (event->connect.status == NIMBLE_OK) {
                // The connection belongs to whoever started the advertising it answered.
                _new_connection(event->connect.conn_handle, self->user_advertising);
                // Set connections objs back to NULL since we have a new
                // connection and need a new tuple.
                self->connection_objs = NULL;
            }
            common_hal_bleio_adapter_stop_advertising(self);
            #endif

            break;

        case BLE_GAP_EVENT_ADV_COMPLETE:
            #if MYNEWT_VAL(BLE_EXT_ADV)
            if (event->adv_complete.reason == NIMBLE_OK) {
                // The connection belongs to whoever started the advertising it answered.
                _new_connection(event->adv_complete.conn_handle, self->user_advertising);
                // Set connections objs back to NULL since we have a new
                // connection and need a new tuple.
                self->connection_objs = NULL;
            }
            #endif
            // Other statuses indicate timeout or preemption.
            common_hal_bleio_adapter_stop_advertising(self);
            break;

        default:
            #if CIRCUITPY_VERBOSE_BLE
            // For debugging.
            mp_printf(&mp_plat_print, "Unhandled advertising event: %d\n", event->type);
            #endif
            break;
    }
    return 0;
}

uint32_t _common_hal_bleio_adapter_start_advertising(bleio_adapter_obj_t *self,
    bool connectable, bool anonymous, uint32_t timeout, float interval,
    const uint8_t *advertising_data, uint16_t advertising_data_len,
    const uint8_t *scan_response_data, uint16_t scan_response_data_len,
    mp_int_t tx_power, const bleio_address_obj_t *directed_to) {

    if (ble_gap_adv_active() && !self->user_advertising) {
        return BLE_HS_EBUSY;
    }
    // Override anonymous because it isn't working with the ESP-IDF.
    anonymous = false;

    uint32_t rc;

    ble_addr_t peer;
    if (directed_to != NULL) {
        _convert_address(directed_to, &peer);
    }

    uint8_t own_addr_type;
    // Anonymous addresses are still resolvable. (Following what the NRF
    // implementation does.)
    rc = ble_hs_id_infer_auto(anonymous, &own_addr_type);
    if (rc != NIMBLE_OK) {
        return rc;
    }

    bool high_duty_directed = directed_to != NULL && interval <= 3.5 && timeout <= 1; // Really 1.3, but it's an int

    uint32_t timeout_ms = timeout * 1000;

    #if MYNEWT_VAL(BLE_EXT_ADV)
    bool extended = advertising_data_len > BLE_ADV_LEGACY_DATA_MAX_LEN ||
        scan_response_data_len > BLE_ADV_LEGACY_DATA_MAX_LEN;

    bool scannable = scan_response_data_len > 0;
    bool legacy_pdu = !extended && !anonymous;
    if (legacy_pdu && connectable) {
        // Connectable legacy advertisements are always scannable too.
        scannable = true;
    }

    struct ble_gap_ext_adv_params adv_params = {
        .connectable = connectable,
        .scannable = scannable,
        .directed = directed_to != NULL,
        .high_duty_directed = high_duty_directed,
        .legacy_pdu = legacy_pdu,
        .anonymous = anonymous,
        .include_tx_power = extended,
        .scan_req_notif = false,
        .itvl_min = SEC_TO_UNITS(interval, UNIT_0_625_MS) + 0.5f,
        .itvl_max = SEC_TO_UNITS(interval, UNIT_0_625_MS) + 0.5f,
        .channel_map = 0,
        .own_addr_type = own_addr_type,
        .peer = peer,
        .filter_policy = BLE_HCI_CONN_FILT_NO_WL,
        .primary_phy = BLE_HCI_LE_PHY_1M,
        // An extended advertisement sends its data in a second part, on the
        // secondary PHY. Use 2M there, because iOS doesn't receive the data on 1M.
        // Legacy advertisements have no second part.
        .secondary_phy = extended ? BLE_HCI_LE_PHY_2M : BLE_HCI_LE_PHY_1M,
        .tx_power = tx_power,
        .sid = 0,
    };

    // Remove advertising set 0 so that the next configuration starts with no
    // data. The ESP32-C6 controller rejects legacy parameters while the set
    // still holds more than 31 bytes of data from an earlier advertisement.
    rc = ble_gap_ext_adv_remove(0);
    if (rc != NIMBLE_OK && rc != BLE_HS_EALREADY) {
        return rc;
    }

    // Configure must come before setting payloads.
    rc = ble_gap_ext_adv_configure(0,
        &adv_params,
        NULL,
        _advertising_event, self);
    if (rc != NIMBLE_OK) {
        return rc;
    }

    os_mbuf_t buf;
    _wrap_in_mbuf(advertising_data, advertising_data_len, &buf);
    // This copies the advertising data into buffers to send to the controller.
    // Therefore, we don't need to worry about the lifetime of our copy.
    rc = ble_gap_ext_adv_set_data(0, &buf.mbuf);
    if (rc != NIMBLE_OK) {
        return rc;
    }

    if (scan_response_data_len > 0) {
        _wrap_in_mbuf(scan_response_data, scan_response_data_len, &buf);
        // This copies the advertising data into buffers to send to the controller.
        // Therefore, we don't need to worry about the lifetime of our copy.
        rc = ble_gap_ext_adv_rsp_set_data(0, &buf.mbuf);
        if (rc != NIMBLE_OK) {
            return rc;
        }
    }

    // If timeout_ms is zero, it means advertise forever. This is different than ble_gap_adv_start().
    rc = ble_gap_ext_adv_start(0, timeout_ms, 0);

    #else
    // Extended advertising not enabled.

    uint8_t conn_mode = connectable ? BLE_GAP_CONN_MODE_UND : BLE_GAP_CONN_MODE_NON;
    if (directed_to != NULL) {
        conn_mode = BLE_GAP_CONN_MODE_DIR;
    }

    struct ble_gap_adv_params adv_params = {
        .conn_mode = conn_mode,
        .disc_mode = BLE_GAP_DISC_MODE_GEN,
        .itvl_min = SEC_TO_UNITS(interval, UNIT_0_625_MS) + 0.5f,
        .itvl_max = SEC_TO_UNITS(interval, UNIT_0_625_MS) + 0.5f,
        .channel_map = 0,
        .filter_policy = BLE_HCI_CONN_FILT_NO_WL,
        .high_duty_cycle = high_duty_directed,
    };

    rc = ble_gap_adv_set_data(advertising_data, advertising_data_len);
    if (rc != NIMBLE_OK) {
        return rc;
    }

    if (scan_response_data_len > 0) {
        rc = ble_gap_adv_rsp_set_data(scan_response_data, scan_response_data_len);
        if (rc != NIMBLE_OK) {
            return rc;
        }
    }
    // If timeout_ms is BLE_HS_FOREVER, it means advertise forever. This is different than ble_gap_ext_adv_start().
    rc = ble_gap_adv_start(own_addr_type,
        directed_to != NULL ? &peer: NULL,
        timeout_ms == 0 ? BLE_HS_FOREVER : timeout_ms,
        &adv_params,
        _advertising_event, self);
    #endif

    return rc;
}

static void check_data_fit(size_t data_len, bool connectable) {
    if (data_len > MYNEWT_VAL(BLE_EXT_ADV_MAX_SIZE) ||
        (connectable && data_len > MYNEWT_VAL(BLE_EXT_ADV_MAX_SIZE))) {
        mp_raise_ValueError(MP_ERROR_TEXT("Data too large for advertisement packet"));
    }
}

void common_hal_bleio_adapter_start_advertising(bleio_adapter_obj_t *self, bool connectable,
    bool anonymous, uint32_t timeout, mp_float_t interval,
    mp_buffer_info_t *advertising_data_bufinfo, mp_buffer_info_t *scan_response_data_bufinfo,
    mp_int_t tx_power, const bleio_address_obj_t *directed_to) {
    if (self->user_advertising) {
        mp_raise_bleio_BluetoothError(MP_ERROR_TEXT("Already advertising."));
    } else {
        // If the user isn't advertising, then the background is. So, stop the
        // background advertising so the user can.
        common_hal_bleio_adapter_stop_advertising(self);
    }
    // interval value has already been validated.

    check_data_fit(advertising_data_bufinfo->len, connectable);
    check_data_fit(scan_response_data_bufinfo->len, connectable);

    if (advertising_data_bufinfo->len > 31 && scan_response_data_bufinfo->len > 0) {
        mp_raise_bleio_BluetoothError(MP_ERROR_TEXT("Extended advertisements with scan response not supported."));
    }


    if (advertising_data_bufinfo->len > 0 && directed_to != NULL) {
        mp_raise_bleio_BluetoothError(MP_ERROR_TEXT("Data not supported with directed advertising"));
    }

    if (anonymous) {
        mp_raise_NotImplementedError(NULL);
    }

    if ((uint64_t)timeout * 1000ll >= BLE_HS_FOREVER) {
        mp_raise_bleio_BluetoothError(MP_ERROR_TEXT("Timeout is too long: Maximum timeout length is %d seconds"),
            BLE_HS_FOREVER / 1000 - 1);
    }

    CHECK_NIMBLE_ERROR(_common_hal_bleio_adapter_start_advertising(self, connectable, anonymous, timeout, interval,
        advertising_data_bufinfo->buf,
        advertising_data_bufinfo->len,
        scan_response_data_bufinfo->buf,
        scan_response_data_bufinfo->len,
        tx_power,
        directed_to));
    self->user_advertising = true;
}

void common_hal_bleio_adapter_stop_advertising(bleio_adapter_obj_t *self) {
    self->user_advertising = false;
    if (!common_hal_bleio_adapter_get_advertising(self)) {
        return;
    }
    #if MYNEWT_VAL(BLE_EXT_ADV)
    int err_code = ble_gap_ext_adv_stop(0);
    #else
    int err_code = ble_gap_adv_stop();
    #endif

    if ((err_code != NIMBLE_OK) &&
        (err_code != BLE_HS_EALREADY) &&
        (err_code != BLE_HS_EINVAL)) {
        CHECK_NIMBLE_ERROR(err_code);
    }
}

bool common_hal_bleio_adapter_get_advertising(bleio_adapter_obj_t *self) {
    return common_hal_bleio_adapter_get_enabled(self) && ble_gap_adv_active();
}

bool common_hal_bleio_adapter_get_connected(bleio_adapter_obj_t *self) {
    for (size_t i = 0; i < BLEIO_TOTAL_CONNECTION_COUNT; i++) {
        bleio_connection_internal_t *connection = &bleio_connections[i];
        if (connection->conn_handle != BLEIO_HANDLE_INVALID) {
            return true;
        }
    }
    return false;
}

mp_obj_t common_hal_bleio_adapter_get_connections(bleio_adapter_obj_t *self) {
    if (self->connection_objs != NULL) {
        return self->connection_objs;
    }
    size_t total_connected = 0;
    mp_obj_t items[BLEIO_TOTAL_CONNECTION_COUNT];
    for (size_t i = 0; i < BLEIO_TOTAL_CONNECTION_COUNT; i++) {
        bleio_connection_internal_t *connection = &bleio_connections[i];
        if (connection->conn_handle != BLEIO_HANDLE_INVALID) {
            if (connection->connection_obj == mp_const_none) {
                connection->connection_obj = bleio_connection_new_from_internal(connection);
            }
            items[total_connected] = connection->connection_obj;
            total_connected++;
        }
    }
    self->connection_objs = mp_obj_new_tuple(total_connected, items);
    return self->connection_objs;
}

#define NIMBLE_NVS_PEER_SEC_KEY                  "peer_sec"
#define NIMBLE_NVS_OUR_SEC_KEY                   "our_sec"
#define NIMBLE_NVS_CCCD_SEC_KEY                  "cccd_sec"
#define NIMBLE_NVS_PEER_RECORDS_KEY              "p_dev_rec"
#define NIMBLE_NVS_NAMESPACE                     "nimble_bond"

// Implement bonding control ourselves when the adapter isn't enabled so that it
// can run when BLE is off.
void common_hal_bleio_adapter_erase_bonding(bleio_adapter_obj_t *self) {
    if (common_hal_bleio_adapter_get_enabled(self)) {
        ble_store_clear();
    } else {
        nvs_handle_t nimble_handle;
        esp_err_t err = nvs_open(NIMBLE_NVS_NAMESPACE, NVS_READWRITE, &nimble_handle);
        if (err != ESP_OK) {
            return;
        }
        nvs_erase_all(nimble_handle);
        nvs_commit(nimble_handle);
        nvs_close(nimble_handle);
    }
}

bool common_hal_bleio_adapter_is_bonded_to_central(bleio_adapter_obj_t *self) {
    if (common_hal_bleio_adapter_get_enabled(self)) {
        int count;
        ble_store_util_count(BLE_STORE_OBJ_TYPE_PEER_SEC, &count);
        return count > 0;
    }
    nvs_handle_t nimble_handle;
    esp_err_t err = nvs_open(NIMBLE_NVS_NAMESPACE, NVS_READONLY, &nimble_handle);
    if (err != ESP_OK) {
        return false;
    }
    err = nvs_find_key(nimble_handle, "peer_sec_1", NULL);
    nvs_close(nimble_handle);
    if (err == ESP_OK) {
        return true;
    }
    return false;
}

void bleio_adapter_gc_collect(bleio_adapter_obj_t *adapter) {
    // We divide by size_t so that we can scan each 32-bit aligned value to see
    // if it is a pointer. This allows us to change the structs without worrying
    // about collecting new pointers.
    gc_collect_root((void **)adapter, sizeof(bleio_adapter_obj_t) / (sizeof(size_t)));
    gc_collect_root((void **)bleio_connections, sizeof(bleio_connections) / (sizeof(size_t)));
}

void bleio_adapter_reset(bleio_adapter_obj_t *adapter) {
    if (!common_hal_bleio_adapter_get_enabled(&common_hal_bleio_adapter_obj)) {
        return;
    }
    common_hal_bleio_adapter_stop_scan(adapter);
    common_hal_bleio_adapter_stop_advertising(adapter);

    adapter->connection_objs = NULL;
    for (size_t i = 0; i < BLEIO_TOTAL_CONNECTION_COUNT; i++) {
        bleio_connection_internal_t *connection = &bleio_connections[i];
        // Disconnect all connections cleanly.
        if (connection->conn_handle != BLEIO_HANDLE_INVALID) {
            common_hal_bleio_connection_disconnect(connection);
        }
        connection->connection_obj = mp_const_none;
    }

    // Wait up to 125 ms (128 ticks) for disconnect to complete. This should be
    // greater than most connection intervals.
    bool any_connected;
    uint64_t start_ticks = supervisor_ticks_ms64();
    do {
        any_connected = false;
        for (size_t i = 0; i < BLEIO_TOTAL_CONNECTION_COUNT; i++) {
            bleio_connection_internal_t *connection = &bleio_connections[i];
            any_connected |= connection->conn_handle != BLEIO_HANDLE_INVALID;
        }
    } while (any_connected && supervisor_ticks_ms64() - start_ticks < 128);
}
