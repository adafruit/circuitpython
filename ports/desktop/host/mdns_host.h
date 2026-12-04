// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// mDNS on the computer's network: a responder of the lab's own on UDP 5353, beside the computer's
// mDNS service, that answers only for the names and services the program gave it (IPv4).

#define MDNS_HOST_MAX_SERVICES 25   // MDNS_MAX_SERVICES in ports/raspberrypi's lwipopts.h
#define MDNS_HOST_MAX_TXT 32        // MDNS_MAX_TXT_RECORDS in ports/raspberrypi

// A service find() saw, as RemoteService gives it.
typedef struct {
    uint32_t ipv4_address;      // network byte order, 0 = no A record came
    uint16_t port;
    char protocol[5];
    char service_type[17];
    char instance_name[64];
    char hostname[64];          // without .local
    uint8_t asked;              // the SRV and A records it lacked were asked for
} mdns_host_found_t;

// A board file's [board] mdns: on or off; false (the cause printed) for others.
bool mdns_host_board_setting(const char *value);
// Whether the program's names and services go out: --mdns, else the board file's, else on.
bool mdns_host_on(void);

// The names answered for: hostname.local, alias.local too unless NULL, and the services' instance
// name. With mDNS on, the first call starts the responder.
void mdns_host_set_names(const char *hostname, const char *alias, const char *instance);
// A service added, or its port and TXT records changed (the same type and protocol), and
// announced; false when every slot is taken. With mDNS off, nothing is sent and stderr says so once.
bool mdns_host_add_service(const char *type, const char *protocol, uint16_t port,
    const char *const *txt, size_t txt_count);
// A goodbye for every service; then nothing is answered until the next names.
void mdns_host_clear(void);
// The same, and the responder closed: before a reset starts the next process.
void mdns_host_stop(void);

// find(): a socket of its own, which the answers come to; -1 when there is none.
int mdns_host_query_open(void);
void mdns_host_query_close(int fd);
// Asks for the instances of type.protocol.local.
void mdns_host_query(int fd, const char *type, const char *protocol);
// Reads the answers that come within wait_ms into found[count..capacity): the new count. A
// service whose SRV or A record has not come is asked for once.
size_t mdns_host_query_read(int fd, const char *type, const char *protocol,
    mdns_host_found_t *found, size_t count, size_t capacity, int wait_ms);
