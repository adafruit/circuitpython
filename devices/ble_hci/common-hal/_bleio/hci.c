// This file is part of the CircuitPython project: https://circuitpython.org

// SPDX-FileCopyrightText: Copyright (c) 2020 Dan Halbert for Adafruit Industries
// SPDX-FileCopyrightText: Copyright (c) 2018 Arduino SA. All rights reserved.
//
// SPDX-License-Identifier: LGPL-2.1-or-later

//  This file is derived from the ArduinoBLE library. Its header is below.

/*
  This file is part of the ArduinoBLE library.
  Copyright (c) 2018 Arduino SA. All rights reserved.

  This library is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
  Lesser General Public License for more details.

  You should have received a copy of the GNU Lesser General Public
  License along with this library; if not, write to the Free Software
  Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
*/

#include "att.h"
#include "hci.h"
#include "smp.h"

#include "py/obj.h"
#include "py/mperrno.h"
#include "py/runtime.h"

// Zephyr include files to define HCI communication values and structs.
#include "hci_include/hci.h"
#include "hci_include/hci_err.h"
#include "hci_include/l2cap_internal.h"

#include <stddef.h>
#include <string.h>

#include "py/mphal.h"  // *****************************
#include "supervisor/shared/tick.h"
#include "shared-bindings/_bleio/__init__.h"
#include "common-hal/_bleio/Adapter.h"
#include "shared-bindings/microcontroller/__init__.h"

// Set to 1 for extensive HCI packet logging.
#define HCI_DEBUG 0

// HCI H4 protocol packet types: first byte in the packet.
#define H4_CMD 0x01
#define H4_ACL 0x02
#define H4_SCO 0x03
#define H4_EVT 0x04

#define RESPONSE_TIMEOUT_MSECS (1000)

// These are the headers of the full packets that are sent over the serial interface.
// They all have a one-byte type-field at the front, one of the H4_xxx packet types.

typedef struct __attribute__ ((packed)) {
    uint8_t pkt_type;
    uint16_t opcode;
    uint8_t param_len;
    uint8_t params[];
} h4_hci_cmd_pkt_t;

#define ACL_DATA_PB_FIRST_NON_FLUSH  0
#define ACL_DATA_PB_MIDDLE           1
#define ACL_DATA_PB_FIRST_FLUSH      2
#define ACL_DATA_PB_FULL             3

typedef struct __attribute__ ((packed)) {
    uint8_t pkt_type;
    // One type for the three, so the MS bitfield layout (MinGW) packs them into the same 16 bits.
    uint16_t handle : 12;
    uint16_t pb : 2;           // Packet boundary flag: ACL_DATA_PB values.
    uint16_t bc : 2;           // Broadcast flag: always 0b00 for BLE.
    uint16_t data_len;        // length of data[] in this packet.
    uint8_t data[];
}  h4_hci_acl_pkt_t;

// The ACL data in an h4_hci_acl_pkt_t may be fragmented across
// multiple ACL_DATA packets, and need to be recombined.  This is the
// structure of the combined packet or the first fragment.
typedef struct __attribute__ ((packed)) {
    uint16_t acl_data_len;  // Length of acl_data. Does not include this header.
    uint16_t cid;           // Channel ID.
    uint8_t acl_data[];     // Length is acl_data_len of full packet.
} acl_data_t;

typedef struct __attribute__ ((packed)) {
    uint8_t pkt_type;
    uint8_t evt;
    uint8_t param_len;
    uint8_t params[];
} h4_hci_evt_pkt_t;


//////////////////////////////////////////////////////////////////////
// Static storage:

// FIX size
#define RX_BUFFER_SIZE (3 + 255)
#define ACL_DATA_BUFFER_SIZE (255)

static uint8_t rx_buffer[RX_BUFFER_SIZE];
static size_t rx_idx;

static uint8_t acl_data_buffer[ACL_DATA_BUFFER_SIZE];
static size_t acl_data_len;

static size_t num_command_packets_allowed;
static volatile size_t pending_pkt;

// Results from parsing a command response packet.
static bool cmd_response_received;
static uint16_t cmd_response_opcode;
static uint8_t cmd_response_status;
static size_t cmd_response_len;
static uint8_t *cmd_response_data;

static volatile bool hci_poll_in_progress = false;
// Commands (and ACL credits) being waited for: the background's own commands (the timeouts',
// SMP's) wait until there are none.
static volatile uint8_t hci_waits;

// Frames sent while a packet is being handled (ATT's answers) when the controller's buffers for
// them are not free: their credits come back in packets queued behind the one being handled,
// which cannot be read before it is done. They go out, in order, when it is.
#define DEFERRED_MAX 2
typedef struct {
    uint16_t handle;
    uint8_t cid;
    uint16_t len;
    uint8_t data[BLEIO_HCI_MAX_MTU];
} deferred_frame_t;
static deferred_frame_t deferred[DEFERRED_MAX];
static uint8_t deferred_count;
static bool deferred_sending;

static void send_deferred(void);


//////////////////////////////////////////////////////////////////////

#if HCI_DEBUG
#include "hci_debug.c"
#endif // HCI_DEBUG

// The link to the controller (hci_transport.h).
#define TRANSPORT (common_hal_bleio_adapter_obj.hci_transport)
#define TRANSPORT_CTX (common_hal_bleio_adapter_obj.hci_transport_ctx)

// Whether the controller may send: a link with flow control holds it off while a packet is handled.
static void set_ready(bool ready) {
    if (TRANSPORT->ready != NULL) {
        TRANSPORT->ready(TRANSPORT_CTX, ready);
    }
}

// LE signaling's codes that answer or tell, never ask (Core Vol 3 Part A 4).
static bool l2cap_signal_is_answer(uint8_t code) {
    switch (code) {
        case 0x01:      // Command Reject
        case 0x07:      // Disconnection Response
        case 0x13:      // Connection Parameter Update Response
        case 0x15:      // LE Credit Based Connection Response
        case 0x16:      // Flow Control Credit Indication
        case 0x18:      // Credit Based Connection Response
        case 0x1a:      // Credit Based Reconfigure Response
            return true;
        default:
            return false;
    }
}

// An L2CAP frame on neither ATT nor SMP: a signaling request we do not serve is refused as not
// understood, a frame on a channel we do not have as for an invalid CID, so the peer is answered
// rather than left waiting. Sent from here, as ATT's answers are: data, not a command.
static void process_l2cap_other(uint16_t handle, uint16_t cid, const uint8_t *data, uint16_t len) {
    struct __packed {
        uint8_t code;
        uint8_t identifier;
        uint16_t length;
        uint16_t reason;
        uint16_t local_cid;
        uint16_t remote_cid;
    } reject = { .code = 0x01 };
    size_t reject_len;
    if (cid == BT_L2CAP_CID_LE_SIG) {
        if (len < 4 || l2cap_signal_is_answer(data[0])) {
            return;
        }
        reject.identifier = data[1];
        reject.length = 2;
        reject.reason = 0x0000;     // command not understood
        reject_len = 6;
    } else {
        reject.length = 6;
        reject.reason = 0x0002;     // invalid CID in request
        reject.local_cid = cid;
        reject.remote_cid = 0x0000;
        reject_len = 10;
    }
    hci_send_acl_pkt(handle, BT_L2CAP_CID_LE_SIG, reject_len, (uint8_t *)&reject);
}

static void process_acl_data_pkt(uint8_t pkt_len, uint8_t pkt_data[]) {
    h4_hci_acl_pkt_t *pkt = (h4_hci_acl_pkt_t *)pkt_data;

    // A frame longer than the buffer (a peer that ignores the MTU) is dropped, its fragments too.
    size_t from = pkt->pb != ACL_DATA_PB_MIDDLE ? 0 : acl_data_len;
    if (from + pkt->data_len > sizeof(acl_data_buffer)) {
        acl_data_len = 0;
        return;
    }
    if (pkt->pb != ACL_DATA_PB_MIDDLE) {
        // This is the start of a fragmented acl_data packet or is a full packet.
        memcpy(acl_data_buffer, pkt->data, pkt->data_len);
        acl_data_len = pkt->data_len;
    } else {
        // This is a middle or end fragment of acl data.
        // Append to the accumulated data so far.
        memcpy(&acl_data_buffer[acl_data_len], pkt->data, pkt->data_len);
        acl_data_len += pkt->data_len;
    }

    acl_data_t *acl = (acl_data_t *)&acl_data_buffer;
    if (acl_data_len != sizeof(*acl) + acl->acl_data_len) {
        // We don't have the full packet yet.
        return;
    }

    if (acl->cid == BT_L2CAP_CID_ATT) {
        att_process_data(pkt->handle, acl->acl_data_len, acl->acl_data);
    } else if (acl->cid == BT_L2CAP_CID_SMP) {
        smp_on_pdu(pkt->handle, acl->acl_data, acl->acl_data_len);
    } else {
        process_l2cap_other(pkt->handle, acl->cid, acl->acl_data, acl->acl_data_len);
    }
}

// Process number of completed packets. Reduce number of pending packets by reported
// number of completed.
static void process_num_comp_pkts(uint16_t handle, uint16_t num_pkts) {
    if (num_pkts && pending_pkt > num_pkts) {
        pending_pkt -= num_pkts;
    } else {
        pending_pkt = 0;
    }
}

static void remove_link(uint16_t handle, uint8_t reason) {
    smp_on_disconnect(handle);
    att_remove_connection(handle, reason);
    // The controller frees a link's buffers without Number of Completed Packets.
    if (!att_is_connected()) {
        pending_pkt = 0;
    }
}

// One advertising report, as a scanner gets it: into the scan's results.
static void process_advertising_report(uint8_t evt_type, const bt_addr_le_t *addr,
    const uint8_t *data, uint8_t data_len, int8_t rssi) {
    const bool connectable = evt_type == BT_HCI_ADV_IND || evt_type == BT_HCI_ADV_DIRECT_IND;
    bleio_adapter_scan_report(&common_hal_bleio_adapter_obj, connectable, evt_type == BT_HCI_ADV_SCAN_RSP,
        rssi, addr, data, data_len);
}

// LE Extended Advertising Report: each report's event type bits (connectable, scannable,
// directed, scan response, legacy), address, PHYs, SID, TX power, RSSI, periodic interval, direct
// address, then its data.
static void process_le_extended_advertising_report(const uint8_t *params, size_t len) {
    if (len < 1) {
        return;
    }
    size_t at = 1;
    for (uint8_t i = 0; i < params[0]; i++) {
        if (at + sizeof(struct bt_hci_evt_le_ext_advertising_info) > len) {
            return;
        }
        const struct bt_hci_evt_le_ext_advertising_info *info =
            (const struct bt_hci_evt_le_ext_advertising_info *)(params + at);
        const size_t data_at = at + sizeof(*info);
        if (data_at + info->length > len) {
            return;
        }
        const uint16_t type = info->evt_type;
        // Data status (bits 5-6): only a complete advertisement, not a fragment or a cut one.
        if ((type >> 5) & 0x3) {
            at = data_at + info->length;
            continue;
        }
        bleio_adapter_scan_report(&common_hal_bleio_adapter_obj, type & BT_HCI_LE_ADV_EVT_TYPE_CONN,
            type & BT_HCI_LE_ADV_EVT_TYPE_SCAN_RSP, info->rssi, &info->addr, params + data_at, info->length);
        at = data_at + info->length;
    }
}

// LE Advertising Report: the number of reports, then each one: its event type, the address (type
// and value), the data's length, the data, the RSSI after it. Read report by report as Zephyr
// does (controllers send one per event); a report that does not fit in the event ends it.
static void process_le_advertising_report(const uint8_t *params, size_t len) {
    if (len < sizeof(struct bt_hci_evt_le_advertising_report)) {
        return;
    }
    const struct bt_hci_evt_le_advertising_report *report =
        (const struct bt_hci_evt_le_advertising_report *)params;
    size_t at = sizeof(*report);
    for (uint8_t i = 0; i < report->num_reports; i++) {
        if (at + sizeof(struct bt_hci_evt_le_advertising_info) > len) {
            return;
        }
        const struct bt_hci_evt_le_advertising_info *info =
            (const struct bt_hci_evt_le_advertising_info *)(params + at);
        const size_t rssi_at = at + sizeof(*info) + info->length;
        if (rssi_at >= len) {
            return;
        }
        process_advertising_report(info->evt_type, &info->addr, info->data, info->length,
            (int8_t)params[rssi_at]);
        at = rssi_at + 1;
    }
}

static void process_evt_pkt(size_t pkt_len, uint8_t pkt_data[]) {
    h4_hci_evt_pkt_t *pkt = (h4_hci_evt_pkt_t *)pkt_data;

    switch (pkt->evt) {
        case BT_HCI_EVT_DISCONN_COMPLETE: {
            struct bt_hci_evt_disconn_complete *disconn_complete =
                (struct bt_hci_evt_disconn_complete *)pkt->params;
            (void)disconn_complete;

            remove_link(disconn_complete->handle, disconn_complete->reason);
            // FIX L2CAPSignaling.removeConnection(disconn_complete->handle, disconn_complete->reason);
            break;
        }

        case BT_HCI_EVT_ENCRYPT_CHANGE: {
            struct bt_hci_evt_encrypt_change *evt = (struct bt_hci_evt_encrypt_change *)pkt->params;
            smp_on_encryption(evt->handle & 0x0fff, evt->status, evt->encrypt != 0);
            break;
        }

        case BT_HCI_EVT_ENCRYPT_KEY_REFRESH_COMPLETE: {
            struct bt_hci_evt_encrypt_key_refresh_complete *evt =
                (struct bt_hci_evt_encrypt_key_refresh_complete *)pkt->params;
            smp_on_encryption(evt->handle & 0x0fff, evt->status, true);
            break;
        }

        case BT_HCI_EVT_CMD_COMPLETE: {
            struct cmd_complete_with_status {
                struct bt_hci_evt_cmd_complete cmd_complete;
                struct bt_hci_evt_cc_status cc_status;
            } __packed;

            struct cmd_complete_with_status *evt = (struct cmd_complete_with_status *)pkt->params;

            num_command_packets_allowed = evt->cmd_complete.ncmd;

            cmd_response_received = true;
            cmd_response_opcode = evt->cmd_complete.opcode;
            cmd_response_status = evt->cc_status.status;
            // All the bytes following cmd_complete, -including- the status byte, which is
            // included in all the _bt_hci_rp_* structs.
            cmd_response_data = (uint8_t *)&evt->cc_status;
            // Includes status byte.
            cmd_response_len = pkt->param_len - sizeof_field(struct cmd_complete_with_status, cmd_complete);

            break;
        }

        case BT_HCI_EVT_CMD_STATUS: {
            struct bt_hci_evt_cmd_status *evt = (struct bt_hci_evt_cmd_status *)pkt->params;

            num_command_packets_allowed = evt->ncmd;

            cmd_response_received = true;
            cmd_response_opcode = evt->opcode;
            cmd_response_status = evt->status;
            cmd_response_data = NULL;
            cmd_response_len = 0;

            break;
        }

        case BT_HCI_EVT_NUM_COMPLETED_PACKETS: {
            struct bt_hci_evt_num_completed_packets *evt =
                (struct bt_hci_evt_num_completed_packets *)pkt->params;

            // Start at zero-th pair: (conn handle, num completed packets).
            struct bt_hci_handle_count *handle_and_count = &(evt->h[0]);
            for (uint8_t i = 0; i < evt->num_handles; i++) {
                process_num_comp_pkts(handle_and_count->handle, handle_and_count->count);
                handle_and_count++;
            }
            break;
        }

        case BT_HCI_EVT_LE_META_EVENT: {
            struct bt_hci_evt_le_meta_event *meta_evt = (struct bt_hci_evt_le_meta_event *)pkt->params;
            uint8_t *le_evt = pkt->params + sizeof (struct bt_hci_evt_le_meta_event);

            if (meta_evt->subevent == BT_HCI_EVT_LE_CONN_COMPLETE ||
                meta_evt->subevent == BT_HCI_EVT_LE_ENH_CONN_COMPLETE) {
                // The enhanced event has the local and the peer's RPA after the peer's address,
                // then the rest as the other.
                struct bt_hci_evt_le_conn_complete conn_complete;
                const size_t head = offsetof(struct bt_hci_evt_le_conn_complete, interval);
                const size_t rest = meta_evt->subevent == BT_HCI_EVT_LE_ENH_CONN_COMPLETE
                    ? offsetof(struct bt_hci_evt_le_enh_conn_complete, interval) : head;
                memcpy(&conn_complete, le_evt, head);
                memcpy((uint8_t *)&conn_complete + head, le_evt + rest, sizeof(conn_complete) - head);
                struct bt_hci_evt_le_conn_complete *le_conn_complete = &conn_complete;

                // Advertising stops when a central connects to it; a connection we make as the
                // central leaves it on.
                // We don't tell the adapter to stop, because stopping advertising
                // when it's already stopped seems to exercise a bug in the ESP32 HCI code:
                // It doesn't return a response.
                // The program's link when it came from the program's own advertising.
                const bool program_advertising = common_hal_bleio_adapter_obj.now_advertising &&
                    !common_hal_bleio_adapter_obj.circuitpython_advertising;
                if (le_conn_complete->role == BT_HCI_ROLE_SLAVE) {
                    bleio_adapter_advertising_was_stopped(&common_hal_bleio_adapter_obj);
                }

                if (le_conn_complete->status == BT_HCI_ERR_SUCCESS) {
                    att_add_connection(
                        le_conn_complete->handle,
                        le_conn_complete->role,
                        &le_conn_complete->peer_addr,
                        le_conn_complete->interval,
                        le_conn_complete->latency,
                        le_conn_complete->supv_timeout,
                        le_conn_complete->clock_accuracy);
                    bleio_connection_internal_t *connection =
                        bleio_conn_handle_to_connection(le_conn_complete->handle);
                    // The program's: a link from its own advertising, or one it made as the
                    // central (the workflow never connects out).
                    if (connection != NULL &&
                        (program_advertising || le_conn_complete->role == BT_HCI_ROLE_MASTER)) {
                        connection->user_owned = true;
                    }

                    // Our address on the link, which pairing's c1 takes: as a peripheral the one we
                    // advertised from, as a central the one we connect from.
                    bleio_adapter_obj_t *adapter = &common_hal_bleio_adapter_obj;
                    bt_addr_le_t own = adapter->advertising_address;
                    if (le_conn_complete->role == BT_HCI_ROLE_MASTER) {
                        own.type = adapter->own_addr_type;
                        own.a = adapter->own_addr_type == BT_ADDR_LE_RANDOM
                            ? adapter->random_address : adapter->identity.a;
                    }
                    smp_on_connect(le_conn_complete->handle, &own);
                }
                // A connection the program asked for, made or not: connect() waits for it.
                if (le_conn_complete->role == BT_HCI_ROLE_MASTER) {
                    common_hal_bleio_adapter_obj.connect_status = le_conn_complete->status;
                }
            } else if (meta_evt->subevent == BT_HCI_EVT_LE_LTK_REQUEST) {
                struct bt_hci_evt_le_ltk_request *ltk_request = (struct bt_hci_evt_le_ltk_request *)le_evt;
                uint8_t rand[8];
                memcpy(rand, &ltk_request->rand, sizeof(rand));
                smp_on_ltk_request(ltk_request->handle, ltk_request->ediv, rand);
            } else if (meta_evt->subevent == BT_HCI_EVT_LE_ADVERTISING_REPORT) {
                process_le_advertising_report(le_evt,
                    pkt->param_len - sizeof(struct bt_hci_evt_le_meta_event));
            } else if (meta_evt->subevent == BT_HCI_EVT_LE_EXT_ADVERTISING_REPORT) {
                process_le_extended_advertising_report(le_evt,
                    pkt->param_len - sizeof(struct bt_hci_evt_le_meta_event));
            }
            break;
        }

        default:
            #if HCI_DEBUG
            mp_printf(&mp_plat_print, "process_evt_pkt: Unknown event: %02x\n", pkt->evt);
            #endif
            break;
    }
}

void bleio_hci_reset(void) {
    rx_idx = 0;
    pending_pkt = 0;
    hci_poll_in_progress = false;
    hci_waits = 0;
    deferred_count = 0;
    bleio_att_reset();
    smp_reset();
}

hci_result_t hci_poll_for_incoming_pkt(void) {
    common_hal_mcu_disable_interrupts();
    if (hci_poll_in_progress) {
        common_hal_mcu_enable_interrupts();
        return HCI_OK;
    }
    hci_poll_in_progress = true;
    common_hal_mcu_enable_interrupts();

    // Say we're ready to read data.
    set_ready(true);

    bool packet_is_complete = false;

    // Read bytes until we run out. There may be more than one packet in the input buffer.
    while (!packet_is_complete && TRANSPORT->available(TRANSPORT_CTX) > 0) {

        // Read just one character a a time, so we don't accidentally get part of a second
        // packet.
        size_t num_read = TRANSPORT->read(TRANSPORT_CTX, rx_buffer + rx_idx, 1);
        if (num_read == 0) {
            hci_poll_in_progress = false;
            return HCI_OK;
        }
        rx_idx++;
        if (rx_idx >= sizeof(rx_buffer)) {
            // Incoming packet is too large. Should not happen.
            rx_idx = 0;
            hci_poll_in_progress = false;
            return HCI_READ_ERROR;
        }

        switch (rx_buffer[0]) {
            case H4_ACL:
                if (rx_idx >= sizeof(h4_hci_acl_pkt_t)) {
                    const size_t total_len =
                        sizeof(h4_hci_acl_pkt_t) + ((h4_hci_acl_pkt_t *)rx_buffer)->data_len;
                    if (rx_idx == total_len) {
                        packet_is_complete = true;
                    }
                    if (rx_idx > total_len) {
                        rx_idx = 0;
                        hci_poll_in_progress = false;
                        return HCI_PACKET_SIZE_ERROR;
                    }
                }
                break;

            case H4_EVT:
                if (rx_idx >= sizeof(h4_hci_evt_pkt_t)) {
                    const size_t total_len =
                        sizeof(h4_hci_evt_pkt_t) + ((h4_hci_evt_pkt_t *)rx_buffer)->param_len;
                    if (rx_idx == total_len) {
                        packet_is_complete = true;
                    }
                    if (rx_idx > total_len) {
                        rx_idx = 0;
                        hci_poll_in_progress = false;
                        return HCI_PACKET_SIZE_ERROR;
                    }
                }
                break;

            default:
                // Unknown or bad packet type. Start over.
                rx_idx = 0;
                break;
        }
    } // end while

    if (packet_is_complete) {
        // Stop incoming data while processing packet.
        set_ready(false);
        size_t pkt_len = rx_idx;

        // Reset for next packet.
        rx_idx = 0;
        packet_is_complete = false;

        switch (rx_buffer[0]) {
            case H4_ACL:
                #if HCI_DEBUG
                dump_acl_pkt(false, pkt_len, rx_buffer);
                #endif
                process_acl_data_pkt(pkt_len, rx_buffer);
                break;

            case H4_EVT:
                #if HCI_DEBUG
                dump_evt_pkt(false, pkt_len, rx_buffer);
                #endif
                process_evt_pkt(pkt_len, rx_buffer);
                break;

            default:
                #if HCI_DEBUG
                mp_printf(&mp_plat_print, "Unknown HCI packet type: %d\n", rx_buffer[0]);
                #endif
                break;
        }

        // Let incoming bytes flow again.
        set_ready(true);
    }

    hci_poll_in_progress = false;
    if (deferred_count > 0) {
        send_deferred();
    }
    return HCI_OK;
}


static hci_result_t write_pkt(uint8_t *buffer, size_t len) {
    return TRANSPORT->write(TRANSPORT_CTX, buffer, len);
}

static hci_result_t send_command(uint16_t opcode, uint8_t params_len, void *params) {
    uint8_t cmd_pkt_len = sizeof(h4_hci_cmd_pkt_t) + params_len;
    uint8_t tx_buffer[cmd_pkt_len];

    // cmd header is at the beginning of tx_buffer
    h4_hci_cmd_pkt_t *cmd_pkt = (h4_hci_cmd_pkt_t *)tx_buffer;
    cmd_pkt->pkt_type = H4_CMD;
    cmd_pkt->opcode = opcode;
    cmd_pkt->param_len = params_len;

    memcpy(cmd_pkt->params, params, params_len);

    #if HCI_DEBUG
    dump_cmd_pkt(true, sizeof(tx_buffer), tx_buffer);
    #endif

    int result = write_pkt(tx_buffer, cmd_pkt_len);
    if (result != HCI_OK) {
        return result;
    }

    cmd_response_received = false;

    // Wait for a response. Note that other packets may be received that are not
    // command responses.
    result = HCI_RESPONSE_TIMEOUT;
    hci_waits++;
    uint64_t start = supervisor_ticks_ms64();
    while (supervisor_ticks_ms64() - start < RESPONSE_TIMEOUT_MSECS) {
        RUN_BACKGROUND_TASKS;
        // Polled here too: from a background task (the advertising timeout's stop, SMP) the
        // background tasks do not run again, and nothing else would read the answer.
        hci_poll_for_incoming_pkt();
        if (cmd_response_received && cmd_response_opcode == opcode) {
            // If this is definitely a response to the command that was sent,
            // return the status value, which will will be
            // BT_HCI_ERR_SUCCESS (0x00) if the command succeeded,
            // or a BT_HCI_ERR_x value (> 0x00) if there was a problem.
            result = cmd_response_status;
            break;
        }
    }
    hci_waits--;

    // HCI_RESPONSE_TIMEOUT: no I/O error, but no response sent back in time.
    return result;
}

bool hci_busy(void) {
    return hci_waits > 0 || hci_poll_in_progress;
}

static void send_deferred(void) {
    if (deferred_sending) {
        return;
    }
    deferred_sending = true;
    for (uint8_t i = 0; i < deferred_count; i++) {
        hci_send_acl_pkt(deferred[i].handle, deferred[i].cid, deferred[i].len, deferred[i].data);
    }
    deferred_count = 0;
    deferred_sending = false;
}

hci_result_t hci_send_acl_pkt(uint16_t handle, uint8_t cid, uint16_t data_len, uint8_t *data) {
    // The L2CAP frame, its header then the data, goes in ACL packets no longer than the
    // controller's buffers (LE Read Buffer Size): the first a start, the rest continuations.
    const size_t frame_len = sizeof(acl_data_t) + data_len;
    uint8_t frame[frame_len];
    acl_data_t *acl_data = (acl_data_t *)frame;
    acl_data->acl_data_len = data_len;
    acl_data->cid = cid;
    memcpy(&acl_data->acl_data, data, data_len);
    const size_t max_len = common_hal_bleio_adapter_obj.max_acl_buffer_len > 0
        ? common_hal_bleio_adapter_obj.max_acl_buffer_len : 27;

    // Buffers for all the fragments first, so the frame goes out whole: no other frame (an ATT
    // answer to what a poll reads) may come between its fragments. The MTU keeps a frame within
    // the controller's buffers (att_cap_max_mtu()). Waited for as long as a command's answer may
    // take: a controller that keeps the credits (gone, or never set up) fails the send, never
    // hangs it.
    const size_t fragments = (frame_len + max_len - 1) / max_len;
    const size_t buffers = common_hal_bleio_adapter_obj.max_acl_num_buffers;
    if (!deferred_sending) {
        if (hci_poll_in_progress &&
            (deferred_count > 0 || pending_pkt + MIN(fragments, buffers) > buffers)) {
            if (deferred_count == DEFERRED_MAX || data_len > BLEIO_HCI_MAX_MTU) {
                return HCI_WRITE_TIMEOUT;
            }
            deferred_frame_t *f = &deferred[deferred_count++];
            f->handle = handle;
            f->cid = cid;
            f->len = data_len;
            memcpy(f->data, data, data_len);
            return HCI_OK;
        }
        if (!hci_poll_in_progress) {
            send_deferred();    // what waited goes first
        }
    }
    uint64_t start = supervisor_ticks_ms64();
    while (pending_pkt + MIN(fragments, buffers) > buffers) {
        // The credits come back in Number Of Completed Packets, read here as in send_command().
        hci_waits++;
        RUN_BACKGROUND_TASKS;
        hci_poll_for_incoming_pkt();
        hci_waits--;
        if (supervisor_ticks_ms64() - start > RESPONSE_TIMEOUT_MSECS) {
            return HCI_WRITE_TIMEOUT;
        }
    }

    for (size_t at = 0; at < frame_len;) {

        const size_t n = MIN(frame_len - at, max_len);
        // buf_len is size of entire packet including header.
        const size_t buf_len = sizeof(h4_hci_acl_pkt_t) + n;
        uint8_t tx_buffer[buf_len];
        h4_hci_acl_pkt_t *acl_pkt = (h4_hci_acl_pkt_t *)tx_buffer;
        acl_pkt->pkt_type = H4_ACL;
        acl_pkt->handle = handle;
        // Host-to-controller LE data must use the non-flushable start flag; NimBLE
        // controllers (ESP32-C6) silently discard packets with ACL_DATA_PB_FIRST_FLUSH.
        acl_pkt->pb = at == 0 ? ACL_DATA_PB_FIRST_NON_FLUSH : ACL_DATA_PB_MIDDLE;
        acl_pkt->bc = 0;
        acl_pkt->data_len = (uint16_t)n;
        memcpy(acl_pkt->data, frame + at, n);

        #if HCI_DEBUG
        dump_acl_pkt(true, buf_len, tx_buffer);
        #endif

        pending_pkt++;

        hci_result_t result = write_pkt(tx_buffer, buf_len);
        if (result != HCI_OK) {
            // Not sent, so not to be completed: its credit is not spent.
            pending_pkt--;
            return result;
        }
        at += n;
    }
    return HCI_OK;
}

hci_result_t hci_reset(void) {
    return send_command(BT_HCI_OP_RESET, 0, NULL);
}

hci_result_t hci_read_local_version(uint8_t *hci_version, uint16_t *hci_revision, uint8_t *lmp_version, uint16_t *manufacturer, uint16_t *lmp_subversion) {
    hci_result_t result = send_command(BT_HCI_OP_READ_LOCAL_VERSION_INFO, 0, NULL);
    if (result == HCI_OK) {
        struct bt_hci_rp_read_local_version_info *response =
            (struct bt_hci_rp_read_local_version_info *)cmd_response_data;
        *hci_version = response->hci_version;
        *hci_revision = response->hci_revision;
        *lmp_version = response->lmp_version;
        *manufacturer = response->manufacturer;
        *lmp_subversion = response->lmp_subversion;
    }

    return result;
}

hci_result_t hci_read_bd_addr(bt_addr_t *addr) {
    int result = send_command(BT_HCI_OP_READ_BD_ADDR, 0, NULL);
    if (result == HCI_OK) {
        struct bt_hci_rp_read_bd_addr *response = (struct bt_hci_rp_read_bd_addr *)cmd_response_data;
        memcpy(addr->val, response->bdaddr.val, sizeof_field(bt_addr_t, val));
    }

    return result;
}

hci_result_t hci_read_rssi(uint16_t handle, int *rssi) {
    int result = send_command(BT_HCI_OP_READ_RSSI, sizeof(handle), &handle);
    if (result == HCI_OK) {
        struct bt_hci_rp_read_rssi *response = (struct bt_hci_rp_read_rssi *)cmd_response_data;
        *rssi = response->rssi;
    }

    return result;
}

hci_result_t hci_set_event_mask(uint64_t event_mask) {
    return send_command(BT_HCI_OP_SET_EVENT_MASK, sizeof(event_mask), &event_mask);
}

hci_result_t hci_le_read_buffer_size(uint16_t *le_max_len, uint8_t *le_max_num) {
    int result = send_command(BT_HCI_OP_LE_READ_BUFFER_SIZE, 0, NULL);
    if (result == HCI_OK) {
        struct bt_hci_rp_le_read_buffer_size *response =
            (struct bt_hci_rp_le_read_buffer_size *)cmd_response_data;
        *le_max_len = response->le_max_len;
        *le_max_num = response->le_max_num;
    }

    return result;
}

hci_result_t hci_read_buffer_size(uint16_t *acl_max_len, uint8_t *sco_max_len, uint16_t *acl_max_num, uint16_t *sco_max_num) {
    int result = send_command(BT_HCI_OP_READ_BUFFER_SIZE, 0, NULL);
    if (result == HCI_OK) {
        struct bt_hci_rp_read_buffer_size *response =
            (struct bt_hci_rp_read_buffer_size *)cmd_response_data;
        *acl_max_len = response->acl_max_len;
        *sco_max_len = response->sco_max_len;
        *acl_max_num = response->acl_max_num;
        *sco_max_num = response->sco_max_num;
    }

    return result;
}

hci_result_t hci_le_set_event_mask(uint64_t event_mask) {
    return send_command(BT_HCI_OP_LE_SET_EVENT_MASK, sizeof(event_mask), &event_mask);
}

hci_result_t hci_read_local_supported_commands(uint8_t commands[64]) {
    int result = send_command(BT_HCI_OP_READ_SUPPORTED_COMMANDS, 0, NULL);
    if (result == HCI_OK) {
        if (cmd_response_len < sizeof(struct bt_hci_rp_read_supported_commands)) {
            return HCI_PACKET_SIZE_ERROR;
        }
        struct bt_hci_rp_read_supported_commands *response =
            (struct bt_hci_rp_read_supported_commands *)cmd_response_data;
        memcpy(commands, response->commands, sizeof(response->commands));
    }
    return result;
}

hci_result_t hci_le_ltk_request_reply(uint16_t handle, const uint8_t ltk[16]) {
    struct bt_hci_cp_le_ltk_req_reply params = {
        .handle = handle,
    };
    memcpy(params.ltk, ltk, sizeof(params.ltk));
    return send_command(BT_HCI_OP_LE_LTK_REQ_REPLY, sizeof(params), &params);
}

hci_result_t hci_le_ltk_request_negative_reply(uint16_t handle) {
    struct bt_hci_cp_le_ltk_req_neg_reply params = {
        .handle = handle,
    };
    return send_command(BT_HCI_OP_LE_LTK_REQ_NEG_REPLY, sizeof(params), &params);
}

hci_result_t hci_le_start_encryption(uint16_t handle, const uint8_t rand[8], uint16_t ediv,
    const uint8_t ltk[16]) {
    struct bt_hci_cp_le_start_encryption params = {
        .handle = handle,
        .ediv = ediv,
    };
    memcpy(&params.rand, rand, sizeof(params.rand));
    memcpy(params.ltk, ltk, sizeof(params.ltk));
    return send_command(BT_HCI_OP_LE_START_ENCRYPTION, sizeof(params), &params);
}

hci_result_t hci_le_set_random_address(uint8_t addr[6]) {
    return send_command(BT_HCI_OP_LE_SET_RANDOM_ADDRESS, 6, addr);
}

hci_result_t hci_le_set_advertising_set_random_address(uint8_t handle, uint8_t addr[6]) {
    struct bt_hci_cp_le_set_adv_set_random_addr params = {
        .handle = handle,
    };
    memcpy(params.bdaddr.val, addr, sizeof(params.bdaddr.val));
    return send_command(BT_HCI_OP_LE_SET_ADV_SET_RANDOM_ADDR, sizeof(params), &params);
}

hci_result_t hci_le_rand(uint8_t rand[8]) {
    int result = send_command(BT_HCI_OP_LE_RAND, 0, NULL);
    if (result == HCI_OK) {
        struct bt_hci_rp_le_rand *response = (struct bt_hci_rp_le_rand *)cmd_response_data;
        memcpy(rand, response->rand, sizeof(response->rand));
    }
    return result;
}

// Zephyr's vendor command for the controller's static random address (an nRF's is in its FICR).
#define BT_HCI_OP_VS_READ_STATIC_ADDRS BT_OP(BT_OGF_VS, 0x0009)

hci_result_t hci_vs_read_static_address(bt_addr_t *addr) {
    int result = send_command(BT_HCI_OP_VS_READ_STATIC_ADDRS, 0, NULL);
    if (result == HCI_OK) {
        // Status, the number of addresses, then each address and its 16-byte identity root.
        if (cmd_response_len < 2 + sizeof(addr->val) || cmd_response_data[1] == 0) {
            return HCI_PACKET_SIZE_ERROR;
        }
        memcpy(addr->val, &cmd_response_data[2], sizeof(addr->val));
    }
    return result;
}

hci_result_t hci_le_set_advertising_parameters(uint16_t min_interval, uint16_t max_interval, uint8_t type, uint8_t own_addr_type, bt_addr_le_t *direct_addr, uint8_t channel_map, uint8_t filter_policy) {
    struct bt_hci_cp_le_set_adv_param params = {
        .min_interval = min_interval,
        .max_interval = max_interval,
        .type = type,
        .own_addr_type = own_addr_type,
        // .direct_addr set below.
        .channel_map = channel_map,
        .filter_policy = filter_policy,
    };
    params.direct_addr.type = direct_addr->type;
    memcpy(params.direct_addr.a.val, direct_addr->a.val, sizeof(params.direct_addr.a.val));

    return send_command(BT_HCI_OP_LE_SET_ADV_PARAM, sizeof(params), &params);
}

hci_result_t hci_le_set_extended_advertising_parameters(uint8_t handle, uint16_t props, uint32_t prim_min_interval, uint32_t prim_max_interval, uint8_t prim_channel_map, uint8_t own_addr_type, bt_addr_le_t *peer_addr, uint8_t filter_policy, int8_t tx_power, uint8_t prim_adv_phy, uint8_t sec_adv_max_skip, uint8_t sec_adv_phy, uint8_t sid, uint8_t scan_req_notify_enable) {
    struct bt_hci_cp_le_set_ext_adv_param params = {
        .handle = handle,
        .props = props,
        // .prim_min_interval and .prim_max_interval set below
        .prim_channel_map = prim_channel_map,
        .own_addr_type = own_addr_type,
        // .peer_addr set below.
        .filter_policy = filter_policy,
        .tx_power = tx_power,
        .prim_adv_phy = prim_adv_phy,
        .sec_adv_max_skip = sec_adv_max_skip,
        .sec_adv_phy = sec_adv_phy,
        .sid = sid,
        .scan_req_notify_enable = scan_req_notify_enable,
    };
    // Assumes little-endian.
    memcpy(params.prim_min_interval, (void *)&prim_min_interval,
        sizeof_field(struct bt_hci_cp_le_set_ext_adv_param, prim_min_interval));
    memcpy(params.prim_max_interval, (void *)&prim_max_interval,
        sizeof_field(struct bt_hci_cp_le_set_ext_adv_param, prim_max_interval));
    params.peer_addr.type = peer_addr->type;
    memcpy(params.peer_addr.a.val, peer_addr->a.val, sizeof_field(bt_addr_le_t, a.val));
    return send_command(BT_HCI_OP_LE_SET_EXT_ADV_PARAM, sizeof(params), &params);
}

hci_result_t hci_le_read_maximum_advertising_data_length(uint16_t *max_adv_data_len) {
    int result = send_command(BT_HCI_OP_LE_READ_MAX_ADV_DATA_LEN, 0, NULL);
    if (result == HCI_OK) {
        struct bt_hci_rp_le_read_max_adv_data_len *response =
            (struct bt_hci_rp_le_read_max_adv_data_len *)cmd_response_data;
        *max_adv_data_len = response->max_adv_data_len;
    }

    return result;
}

hci_result_t hci_le_read_local_supported_features(uint8_t features[8]) {
    int result = send_command(BT_HCI_OP_LE_READ_LOCAL_FEATURES, 0, NULL);
    if (result == HCI_OK) {
        struct bt_hci_rp_le_read_local_features *response =
            (struct bt_hci_rp_le_read_local_features *)cmd_response_data;
        memcpy(features, response->features,
            sizeof_field(struct bt_hci_rp_le_read_local_features, features));
    }

    return result;
}

hci_result_t hci_le_set_advertising_data(uint8_t len, uint8_t data[]) {
    struct bt_hci_cp_le_set_adv_data params = {
        // Zero out unused data bytes.
        .data = { 0 },
    };

    params.len = len;
    memcpy(params.data, data, len);

    // All data bytes are sent even if some are unused.
    return send_command(BT_HCI_OP_LE_SET_ADV_DATA, sizeof(params), &params);
}

hci_result_t hci_le_set_extended_advertising_data(uint8_t handle, uint8_t op, uint8_t frag_pref, uint8_t len, uint8_t data[]) {
    const uint8_t max_len = sizeof_field(struct bt_hci_cp_le_set_ext_adv_data, data);
    uint8_t valid_len = MIN(len, max_len);
    struct bt_hci_cp_le_set_ext_adv_data params = {
        .handle = handle,
        .op = op,
        .frag_pref = frag_pref,
        .len = valid_len,
    };
    memcpy(params.data, data, valid_len);
    return send_command(BT_HCI_OP_LE_SET_EXT_ADV_DATA, sizeof(params) - (max_len - valid_len), &params);
}

hci_result_t hci_le_set_extended_scan_response_data(uint8_t handle, uint8_t op, uint8_t frag_pref, uint8_t len, uint8_t data[]) {
    const uint8_t max_len = sizeof_field(struct bt_hci_cp_le_set_ext_scan_rsp_data, data);
    uint8_t valid_len = MIN(len, max_len);
    struct bt_hci_cp_le_set_ext_scan_rsp_data params = {
        .handle = handle,
        .op = op,
        .frag_pref = frag_pref,
        .len = valid_len,
    };
    memcpy(params.data, data, valid_len);
    return send_command(BT_HCI_OP_LE_SET_EXT_SCAN_RSP_DATA, sizeof(params) - (max_len - valid_len), &params);
}

hci_result_t hci_le_set_scan_response_data(uint8_t len, uint8_t data[]) {
    struct bt_hci_cp_le_set_scan_rsp_data params = {
        // Zero out unused data bytes.
        .data = { 0 },
    };
    params.len = len;
    memcpy(params.data, data, len);

    // All data bytes are sent even if some are unused.
    return send_command(BT_HCI_OP_LE_SET_SCAN_RSP_DATA, sizeof(params), &params);
}

hci_result_t hci_le_set_advertising_enable(uint8_t enable) {
    return send_command(BT_HCI_OP_LE_SET_ADV_ENABLE, sizeof(enable), &enable);
}

hci_result_t hci_le_set_extended_advertising_enable(uint8_t enable, uint8_t set_num, uint8_t handle[], uint16_t duration[], uint8_t max_ext_adv_evts[]) {
    uint8_t params[sizeof(struct bt_hci_cp_le_set_ext_adv_enable) +
                   set_num * (sizeof(struct bt_hci_ext_adv_set))];
    struct bt_hci_cp_le_set_ext_adv_enable *params_p = (struct bt_hci_cp_le_set_ext_adv_enable *)&params;
    params_p->enable = enable;
    params_p->set_num = set_num;
    for (size_t i = 0; i < set_num; i++) {
        params_p->s[i].handle = handle[i];
        params_p->s[i].duration = duration[i];
        params_p->s[i].max_ext_adv_evts = max_ext_adv_evts[i];
    }

    return send_command(BT_HCI_OP_LE_SET_EXT_ADV_ENABLE, sizeof(params), &params);
}

hci_result_t hci_le_set_scan_parameters(uint8_t scan_type, uint16_t interval, uint16_t window, uint8_t addr_type, uint8_t filter_policy) {
    struct bt_hci_cp_le_set_scan_param params = {
        .scan_type = scan_type,
        .interval = interval,
        .window = window,
        .addr_type = addr_type,
        .filter_policy = filter_policy,
    };

    return send_command(BT_HCI_OP_LE_SET_SCAN_PARAM, sizeof(params), &params);
}

hci_result_t hci_le_set_extended_scan_parameters(uint8_t own_addr_type, uint8_t scan_type, uint16_t interval, uint16_t window) {
    // On the 1M PHY only: the command's head, then that PHY's parameters (laid out one after
    // the other, since the head ends in a flexible array).
    const struct bt_hci_cp_le_set_ext_scan_param cp = {
        .own_addr_type = own_addr_type,
        .filter_policy = 0x00,
        .phys = BT_HCI_LE_EXT_SCAN_PHY_1M,
    };
    const struct bt_hci_ext_scan_phy phy = {
        .type = scan_type,
        .interval = interval,
        .window = window,
    };
    uint8_t params[sizeof(cp) + sizeof(phy)];
    memcpy(params, &cp, sizeof(cp));
    memcpy(params + sizeof(cp), &phy, sizeof(phy));

    return send_command(BT_HCI_OP_LE_SET_EXT_SCAN_PARAM, sizeof(params), params);
}

hci_result_t hci_le_set_extended_scan_enable(uint8_t enable, uint8_t filter_dup) {
    // No duration, no period: until disabled.
    struct bt_hci_cp_le_set_ext_scan_enable params = {
        .enable = enable,
        .filter_dup = filter_dup,
        .duration = 0,
        .period = 0,
    };

    return send_command(BT_HCI_OP_LE_SET_EXT_SCAN_ENABLE, sizeof(params), &params);
}

hci_result_t hci_le_set_scan_enable(uint8_t enable, uint8_t filter_dup) {
    struct bt_hci_cp_le_set_scan_enable params = {
        .enable = enable,
        .filter_dup = filter_dup,
    };

    return send_command(BT_HCI_OP_LE_SET_SCAN_ENABLE, sizeof(params), &params);
}

hci_result_t hci_le_create_conn(uint16_t scan_interval, uint16_t scan_window, uint8_t filter_policy, bt_addr_le_t *peer_addr, uint8_t own_addr_type, uint16_t conn_interval_min, uint16_t conn_interval_max, uint16_t conn_latency, uint16_t supervision_timeout, uint16_t min_ce_len, uint16_t max_ce_len) {
    struct bt_hci_cp_le_create_conn params = {
        .scan_interval = scan_interval,
        .scan_window = scan_window,
        .filter_policy = filter_policy,
        // .peer_addr is set below
        .own_addr_type = own_addr_type,
        .conn_interval_min = conn_interval_min,
        .conn_interval_max = conn_interval_max,
        .conn_latency = conn_latency,
        .supervision_timeout = supervision_timeout,
        .min_ce_len = min_ce_len,
        .max_ce_len = max_ce_len,
    };
    params.peer_addr.type = peer_addr->type;
    memcpy(params.peer_addr.a.val, peer_addr->a.val, sizeof(params.peer_addr.a.val));

    return send_command(BT_HCI_OP_LE_CREATE_CONN, sizeof(params), &params);
}

hci_result_t hci_le_extended_create_conn(uint8_t filter_policy, uint8_t own_addr_type, bt_addr_le_t *peer_addr, uint16_t scan_interval, uint16_t scan_window, uint16_t conn_interval_min, uint16_t conn_interval_max, uint16_t conn_latency, uint16_t supervision_timeout, uint16_t min_ce_len, uint16_t max_ce_len) {
    // On the 1M PHY only: the command's head, then that PHY's parameters.
    struct bt_hci_cp_le_ext_create_conn cp = {
        .filter_policy = filter_policy,
        .own_addr_type = own_addr_type,
        .phys = BT_HCI_LE_EXT_SCAN_PHY_1M,
    };
    cp.peer_addr.type = peer_addr->type;
    memcpy(cp.peer_addr.a.val, peer_addr->a.val, sizeof(cp.peer_addr.a.val));
    const struct bt_hci_ext_conn_phy phy = {
        .scan_interval = scan_interval,
        .scan_window = scan_window,
        .conn_interval_min = conn_interval_min,
        .conn_interval_max = conn_interval_max,
        .conn_latency = conn_latency,
        .supervision_timeout = supervision_timeout,
        .min_ce_len = min_ce_len,
        .max_ce_len = max_ce_len,
    };
    uint8_t params[sizeof(cp) + sizeof(phy)];
    memcpy(params, &cp, sizeof(cp));
    memcpy(params + sizeof(cp), &phy, sizeof(phy));

    return send_command(BT_HCI_OP_LE_EXT_CREATE_CONN, sizeof(params), params);
}

hci_result_t hci_le_cancel_conn(void) {
    // LE Create Connection Cancel (0x200e), for both create commands.
    return send_command(BT_HCI_OP_LE_CREATE_CONN_CANCEL, 0, NULL);
}

hci_result_t hci_le_conn_update(uint16_t handle, uint16_t conn_interval_min, uint16_t conn_interval_max, uint16_t conn_latency, uint16_t supervision_timeout) {
    struct hci_cp_le_conn_update params = {
        .handle = handle,
        .conn_interval_min = conn_interval_min,
        .conn_interval_max = conn_interval_max,
        .conn_latency = conn_latency,
        .supervision_timeout = supervision_timeout,
        .min_ce_len = 4,
        .max_ce_len = 6,
    };

    return send_command(BT_HCI_OP_LE_CONN_UPDATE, sizeof(params), &params);
}

hci_result_t hci_disconnect(uint16_t handle) {
    struct bt_hci_cp_disconnect params = {
        .handle = handle,
        .reason = BT_HCI_ERR_REMOTE_USER_TERM_CONN,
    };

    hci_result_t result = send_command(BT_HCI_OP_DISCONNECT, sizeof(params), &params);
    // The controller no longer knows the link: its Disconnection Complete was lost.
    if (result == BT_HCI_ERR_UNKNOWN_CONN_ID) {
        remove_link(handle, result);
    }
    return result;
}

void hci_check_error(hci_result_t result) {
    switch (result) {
        case HCI_OK:
            return;

        case HCI_RESPONSE_TIMEOUT:
            mp_raise_bleio_BluetoothError(MP_ERROR_TEXT("Timeout waiting for HCI response"));
            return;

        case HCI_WRITE_TIMEOUT:
            mp_raise_bleio_BluetoothError(MP_ERROR_TEXT("Timeout waiting to write HCI request"));
            return;

        case HCI_READ_ERROR:
            mp_raise_bleio_BluetoothError(MP_ERROR_TEXT("Error reading from HCI adapter"));
            return;

        case HCI_WRITE_ERROR:
            mp_raise_bleio_BluetoothError(MP_ERROR_TEXT("Error writing to HCI adapter"));
            return;

        case HCI_PACKET_SIZE_ERROR:
            mp_raise_RuntimeError(MP_ERROR_TEXT("HCI packet size mismatch"));
            return;

        case HCI_ATT_ERROR:
            mp_raise_RuntimeError(MP_ERROR_TEXT("Error in ATT protocol code"));
            return;

        default:
            // Should be an HCI status error, > 0.
            if (result > 0) {
                mp_raise_bleio_BluetoothError(MP_ERROR_TEXT("HCI status error: %02x"), result);
            } else {
                mp_raise_bleio_BluetoothError(MP_ERROR_TEXT("Unknown hci_result_t: %d"), result);
            }
            return;
    }
}
