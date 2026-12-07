// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

#include "shared-bindings/mdns/Server.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "py/gc.h"
#include "py/runtime.h"
#include "shared/runtime/interrupt_char.h"
#include "shared-bindings/mdns/RemoteService.h"
#include "shared-bindings/wifi/Radio.h"
#include "shared-bindings/wifi/__init__.h"
#include "supervisor/shared/tick.h"
#include "supervisor/shared/web_workflow/web_workflow.h"
#if CIRCUITPY_HOSTNETWORK
#include "bindings/hostnetwork/__init__.h"
#endif

#include "bus_trace.h"
#include "host_net.h"
#include "mdns_host.h"

// The one Server that has the responder; another is refused, as on the espressif port.
static mdns_server_obj_t *_active;

// The program's wifi.radio.hostname, else cpy- and the MAC's last three bytes, as on a board: the
// computer's own name belongs to the computer's mDNS service.
static void _default_hostname(char *name, size_t len) {
    const char *radio = common_hal_wifi_radio_obj.hostname;
    char computer[sizeof(common_hal_wifi_radio_obj.hostname)];
    host_hostname(computer, sizeof(computer));
    if (radio[0] != '\0' && strcmp(radio, computer) != 0) {
        snprintf(name, len, "%.63s", radio);
        return;
    }
    uint8_t mac[6];
    wifi_radio_get_mac_address(&common_hal_wifi_radio_obj, mac);
    snprintf(name, len, "cpy-%02x%02x%02x", mac[3], mac[4], mac[5]);
}

static void _publish(mdns_server_obj_t *self) {
    if (_active == self) {
        mdns_host_set_names(self->hostname, self->workflow ? "circuitpython" : NULL,
            common_hal_mdns_server_get_instance_name(self));
    }
}

void mdns_server_construct(mdns_server_obj_t *self, bool workflow) {
    if (_active != NULL) {
        if (self != _active) {
            self->inited = false;
        }
        return;
    }
    _active = self;
    self->inited = true;
    self->workflow = workflow;
    self->instance_name[0] = '\0';
    _default_hostname(self->hostname, sizeof(self->hostname));
    _publish(self);
}

void common_hal_mdns_server_construct(mdns_server_obj_t *self, mp_obj_t network_interface) {
    bool ours = network_interface == MP_OBJ_FROM_PTR(&common_hal_wifi_radio_obj);
    #if CIRCUITPY_HOSTNETWORK
    ours = ours || mp_obj_is_type(network_interface, &hostnetwork_hostnetwork_type);
    #endif
    if (!ours) {
        mp_raise_ValueError(MP_ERROR_TEXT("mDNS only works with built-in WiFi"));
    }
    mdns_server_construct(self, false);
    if (common_hal_mdns_server_deinited(self)) {
        mp_raise_RuntimeError(MP_ERROR_TEXT("mDNS already initialized"));
    }
}

void common_hal_mdns_server_deinit(mdns_server_obj_t *self) {
    if (common_hal_mdns_server_deinited(self)) {
        return;
    }
    self->inited = false;
    _active = NULL;
    mdns_host_clear();
}

void mdns_server_reset(void) {
    if (_active != NULL && !_active->workflow) {
        common_hal_mdns_server_deinit(_active);
    }
}

bool common_hal_mdns_server_deinited(mdns_server_obj_t *self) {
    return !self->inited;
}

const char *common_hal_mdns_server_get_hostname(mdns_server_obj_t *self) {
    return self->hostname;
}

void common_hal_mdns_server_set_hostname(mdns_server_obj_t *self, const char *hostname) {
    snprintf(self->hostname, sizeof(self->hostname), "%s", hostname);
    _publish(self);
}

const char *common_hal_mdns_server_get_instance_name(mdns_server_obj_t *self) {
    return self->instance_name[0] != '\0' ? self->instance_name : self->hostname;
}

void common_hal_mdns_server_set_instance_name(mdns_server_obj_t *self, const char *instance_name) {
    snprintf(self->instance_name, sizeof(self->instance_name), "%s", instance_name);
    _publish(self);
}

// Asks once a second and collects the answers for timeout seconds: how many came, SIZE_MAX
// without a socket. With grow, *found grows on the VM heap (up to 255, as the espressif port).
static size_t _search(const char *type, const char *protocol, mp_float_t timeout,
    mdns_host_found_t **found, size_t *capacity, bool grow) {
    int fd = mdns_host_query_open();
    if (fd < 0) {
        return SIZE_MAX;
    }
    size_t count = 0;
    uint64_t start = supervisor_ticks_ms64();
    uint64_t timeout_ms = timeout > 0 ? (uint64_t)(timeout * 1000) : 0;
    uint64_t next_ask = 0;
    while (!mp_hal_is_interrupted()) {
        uint64_t now = supervisor_ticks_ms64() - start;
        if (now >= timeout_ms) {
            break;
        }
        if (now >= next_ask) {
            mdns_host_query(fd, type, protocol);
            next_ask = now + 1000;
        }
        if (grow && *capacity - count < 16 && *capacity < 255) {
            size_t more = *capacity * 2 < 255 ? *capacity * 2 : 255;
            mdns_host_found_t *bigger = m_renew_maybe(mdns_host_found_t, *found, *capacity, more, true);
            if (bigger != NULL) {
                *found = bigger;
                *capacity = more;
            }
        }
        count = mdns_host_query_read(fd, type, protocol, *found, count, *capacity, 10);
        RUN_BACKGROUND_TASKS;
    }
    mdns_host_query_close(fd);
    return count;
}

// The web workflow's /cp/devices.json: no heap.
size_t mdns_server_find(mdns_server_obj_t *self, const char *service_type, const char *protocol,
    mp_float_t timeout, mdns_remoteservice_obj_t *out, size_t out_len) {
    (void)self;
    size_t capacity = out_len;
    mdns_host_found_t *found = malloc(capacity * sizeof(mdns_host_found_t));
    if (found == NULL) {
        return 0;
    }
    size_t count = _search(service_type, protocol, timeout, &found, &capacity, false);
    if (count == SIZE_MAX) {
        count = 0;
    }
    for (size_t i = 0; i < count; i++) {
        out[i].base.type = &mdns_remoteservice_type;
        out[i].found = found[i];
    }
    free(found);
    return count;
}

mp_obj_t common_hal_mdns_server_find(mdns_server_obj_t *self, const char *service_type, const char *protocol, mp_float_t timeout) {
    (void)self;
    size_t capacity = 16;
    mdns_host_found_t *found = m_new(mdns_host_found_t, capacity);
    size_t count = _search(service_type, protocol, timeout, &found, &capacity, true);
    if (count == SIZE_MAX) {
        m_del(mdns_host_found_t, found, capacity);
        mp_raise_RuntimeError(MP_ERROR_TEXT("Unable to start mDNS query"));
    }
    bus_trace_text("MDNS find %s.%s: %u", service_type, protocol, (unsigned)count);
    mp_obj_tuple_t *tuple = MP_OBJ_TO_PTR(mp_obj_new_tuple(count, NULL));
    for (size_t i = 0; i < count; i++) {
        mdns_remoteservice_obj_t *service = mp_obj_malloc(mdns_remoteservice_obj_t, &mdns_remoteservice_type);
        service->found = found[i];
        tuple->items[i] = MP_OBJ_FROM_PTR(service);
    }
    m_del(mdns_host_found_t, found, capacity);
    return MP_OBJ_FROM_PTR(tuple);
}

// TXT records as the raspberrypi port takes them, up to 32; a second call for the same type and
// protocol changes the port, as the binding documents.
void common_hal_mdns_server_advertise_service(mdns_server_obj_t *self, const char *service_type, const char *protocol, mp_int_t port, const char *txt_records[], size_t num_txt_records) {
    (void)self;
    mp_arg_validate_length_max(num_txt_records, MDNS_HOST_MAX_TXT, MP_QSTR_txt_records);
    // A web workflow only this computer can reach is not offered to the network.
    if (self->workflow && strcmp(service_type, "_circuitpython") == 0
        && strncmp(supervisor_web_workflow_host(), "127.", 4) == 0) {
        bus_trace_text("MDNS advertise %s.%s %d (web workflow on 127.0.0.1: not advertised)", service_type, protocol, (int)port);
        return;
    }
    bus_trace_text("MDNS advertise %s.%s %d%s", service_type, protocol, (int)port, mdns_host_on() ? "" : " (mdns off)");
    if (!mdns_host_add_service(service_type, protocol, (uint16_t)port, txt_records, num_txt_records)) {
        mp_raise_RuntimeError(MP_ERROR_TEXT("Out of MDNS service slots"));
    }
}
