// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

#include "shared-bindings/mdns/RemoteService.h"

#include "shared-bindings/ipaddress/IPv4Address.h"

const char *common_hal_mdns_remoteservice_get_service_type(mdns_remoteservice_obj_t *self) {
    return self->found.service_type;
}

const char *common_hal_mdns_remoteservice_get_protocol(mdns_remoteservice_obj_t *self) {
    return self->found.protocol;
}

const char *common_hal_mdns_remoteservice_get_instance_name(mdns_remoteservice_obj_t *self) {
    return self->found.instance_name;
}

const char *common_hal_mdns_remoteservice_get_hostname(mdns_remoteservice_obj_t *self) {
    return self->found.hostname;
}

mp_int_t common_hal_mdns_remoteservice_get_port(mdns_remoteservice_obj_t *self) {
    return self->found.port;
}

uint32_t mdns_remoteservice_get_ipv4_address(mdns_remoteservice_obj_t *self) {
    return self->found.ipv4_address;
}

mp_obj_t common_hal_mdns_remoteservice_get_ipv4_address(mdns_remoteservice_obj_t *self) {
    uint32_t address = mdns_remoteservice_get_ipv4_address(self);
    return address != 0 ? common_hal_ipaddress_new_ipv4address(address) : mp_const_none;
}
