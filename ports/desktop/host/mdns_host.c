// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

#include "mdns_host.h"

#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "desktop_port.h"
#include "host_net.h"
#include "host_socket.h"

#define MDNS_PORT 5353
#define MDNS_GROUP "224.0.0.251"
#define TYPE_A 1
#define TYPE_PTR 12
#define TYPE_TXT 16
#define TYPE_SRV 33
#define TYPE_ANY 255
#define CLASS_IN 1
#define CACHE_FLUSH 0x8000
// RFC 6762 10: two minutes for a host's own records, 75 for the others; a one-shot query (from
// a port other than 5353) gets 10 seconds at most.
#define TTL_HOST 120
#define TTL_OTHER 4500
#define TTL_ONE_SHOT 10
#define LABELS 6
#define TXT_BYTES 1024
#define ASKED_SRV 1
#define ASKED_A 2

typedef struct {
    char type[17];
    char protocol[5];
    uint16_t port;
    uint8_t txt[TXT_BYTES];     // the TXT record's data: each string after its length byte
    size_t txt_len;
} service_t;

// Which records go into a packet.
typedef struct {
    bool host, alias;
    bool ptr[MDNS_HOST_MAX_SERVICES], srv[MDNS_HOST_MAX_SERVICES], txt[MDNS_HOST_MAX_SERVICES];
    bool types[MDNS_HOST_MAX_SERVICES];     // _services._dns-sd._udp.local, the service types
} selection_t;

typedef struct {
    uint8_t data[1460];
    size_t len;
    bool full;
} packet_t;

// A name read from a packet, a label each; n counts them all, the first LABELS are kept.
typedef struct {
    int n;
    char label[LABELS][64];
} name_t;

// The names and services, read by the responder's thread.
static pthread_mutex_t _lock = PTHREAD_MUTEX_INITIALIZER;
static char _hostname[64];
static char _alias[16];
static char _instance[64];
static service_t _services[MDNS_HOST_MAX_SERVICES];
static size_t _service_count;

static int _fd = -1;                    // the responder's socket, on 5353
static bool _started;
static volatile bool _stopping;
static pthread_t _thread;
static volatile uint16_t _query_port;   // find()'s socket: its queries are the program's own
static bool _board_off;                 // [board] mdns = "off"

bool mdns_host_board_setting(const char *value) {
    if (strcmp(value, "on") == 0 || strcmp(value, "off") == 0) {
        _board_off = strcmp(value, "off") == 0;
        return true;
    }
    fprintf(stderr, "circuitpython: [board] mdns %s: expected on or off\n", value);
    return false;
}

bool mdns_host_on(void) {
    const char *mode = desktop_options.mdns;
    return mode != NULL ? strcmp(mode, "off") != 0 : !_board_off;
}

static void _put(packet_t *p, const void *bytes, size_t n) {
    if (p->full || p->len + n > sizeof(p->data)) {
        p->full = true;
        return;
    }
    memcpy(p->data + p->len, bytes, n);
    p->len += n;
}

static void _put16(packet_t *p, uint16_t v) {
    uint8_t b[2] = { v >> 8, v & 0xff };
    _put(p, b, 2);
}

static void _put32(packet_t *p, uint32_t v) {
    _put16(p, v >> 16);
    _put16(p, v & 0xffff);
}

// A name: label as one label, dots and all (NULL for none), then the labels of the dotted rest.
static void _put_name(packet_t *p, const char *label, const char *rest) {
    if (label != NULL) {
        uint8_t n = (uint8_t)strnlen(label, 63);
        _put(p, &n, 1);
        _put(p, label, n);
    }
    while (*rest != '\0') {
        const char *dot = strchr(rest, '.');
        size_t whole = dot != NULL ? (size_t)(dot - rest) : strlen(rest);
        uint8_t n = whole > 63 ? 63 : (uint8_t)whole;
        _put(p, &n, 1);
        _put(p, rest, n);
        rest += whole + (dot != NULL);
    }
    _put(p, "", 1);
}

static void _header(packet_t *p, uint16_t id, uint16_t flags, uint16_t questions) {
    _put16(p, id);
    _put16(p, flags);
    _put16(p, questions);
    _put32(p, 0);
    _put16(p, 0);
}

static void _counts(packet_t *p, int answers, int additional) {
    p->data[6] = answers >> 8;
    p->data[7] = answers & 0xff;
    p->data[10] = additional >> 8;
    p->data[11] = additional & 0xff;
}

// A record's name, type, class and TTL; returns where its data length goes.
static size_t _record(packet_t *p, const char *label, const char *rest, uint16_t type, bool flush, uint32_t ttl) {
    _put_name(p, label, rest);
    _put16(p, type);
    _put16(p, CLASS_IN | (flush ? CACHE_FLUSH : 0));
    _put32(p, ttl);
    size_t at = p->len;
    _put16(p, 0);
    return at;
}

static void _record_end(packet_t *p, size_t at) {
    if (!p->full) {
        size_t n = p->len - at - 2;
        p->data[at] = n >> 8;
        p->data[at + 1] = n & 0xff;
    }
}

static void _put_a(packet_t *p, const char *name, uint32_t address, bool flush, uint32_t ttl) {
    size_t at = _record(p, name, "local", TYPE_A, flush, ttl);
    _put(p, &address, 4);
    _record_end(p, at);
}

// The selected records; how many. A one-shot query's answer has short TTLs and no cache flush.
static int _write(packet_t *p, const selection_t *s, bool one_shot, bool goodbye) {
    uint32_t host_ttl = goodbye ? 0 : one_shot ? TTL_ONE_SHOT : TTL_HOST;
    uint32_t other_ttl = goodbye ? 0 : one_shot ? TTL_ONE_SHOT : TTL_OTHER;
    bool flush = !one_shot;
    int count = 0;
    uint32_t address;
    if (host_net_route_address(&address)) {
        if (s->host) {
            _put_a(p, _hostname, address, flush, host_ttl);
            count++;
        }
        if (s->alias && _alias[0] != '\0') {
            _put_a(p, _alias, address, flush, host_ttl);
            count++;
        }
    }
    for (size_t i = 0; i < _service_count; i++) {
        const service_t *v = &_services[i];
        char rest[32];
        snprintf(rest, sizeof(rest), "%.16s.%.4s.local", v->type, v->protocol);
        size_t at;
        if (s->types[i]) {
            at = _record(p, NULL, "_services._dns-sd._udp.local", TYPE_PTR, false, other_ttl);
            _put_name(p, NULL, rest);
            _record_end(p, at);
            count++;
        }
        if (s->ptr[i]) {
            at = _record(p, NULL, rest, TYPE_PTR, false, other_ttl);
            _put_name(p, _instance, rest);
            _record_end(p, at);
            count++;
        }
        if (s->srv[i]) {
            at = _record(p, _instance, rest, TYPE_SRV, flush, host_ttl);
            _put32(p, 0);       // priority, weight
            _put16(p, v->port);
            _put_name(p, _hostname, "local");
            _record_end(p, at);
            count++;
        }
        if (s->txt[i]) {
            at = _record(p, _instance, rest, TYPE_TXT, flush, other_ttl);
            // No strings is one empty string (RFC 6763 6.1).
            _put(p, v->txt_len > 0 ? v->txt : (const uint8_t *)"", v->txt_len > 0 ? v->txt_len : 1);
            _record_end(p, at);
            count++;
        }
    }
    return count;
}

static void _send(int fd, const packet_t *p, const struct sockaddr_in *to) {
    static bool told;
    struct sockaddr_in group = { .sin_family = AF_INET, .sin_port = htons(MDNS_PORT) };
    inet_pton(AF_INET, MDNS_GROUP, &group.sin_addr);
    if (fd >= 0 && !p->full &&
        sendto(fd, HOST_SOCK_CBUF(p->data), (int)p->len, 0, (const struct sockaddr *)(to != NULL ? to : &group), sizeof(group)) < 0 &&
        !told) {
        told = true;
        // macOS 15 refuses the local network to a program not allowed it (EHOSTUNREACH).
        fprintf(stderr, "circuitpython: mDNS: the computer refused to send (%s); on macOS allow the app that "
            "started the program in System Settings > Privacy & Security > Local Network\n", strerror(host_sock_errno()));
    }
}

// Unasked records, sent to the group; with TTL 0 a goodbye.
static void _announce(const selection_t *s, bool goodbye) {
    packet_t p = { .len = 0 };
    _header(&p, 0, 0x8400, 0);
    int n = _write(&p, s, false, goodbye);
    if (n > 0) {
        _counts(&p, n, 0);
        _send(_fd, &p, NULL);
    }
}

// The name at *off, its compression followed; false when it is malformed.
static bool _read_name(const uint8_t *in, size_t len, size_t *off, name_t *name) {
    size_t at = *off;
    bool jumped = false;
    int jumps = 0;
    name->n = 0;
    for (;;) {
        if (at >= len) {
            return false;
        }
        uint8_t n = in[at];
        if ((n & 0xC0) == 0xC0) {
            if (at + 1 >= len || ++jumps > 32) {
                return false;
            }
            if (!jumped) {
                *off = at + 2;
            }
            jumped = true;
            at = (size_t)(n & 0x3F) << 8 | in[at + 1];
            continue;
        }
        if ((n & 0xC0) != 0) {
            return false;
        }
        at++;
        if (n == 0) {
            break;
        }
        if (at + n > len) {
            return false;
        }
        if (name->n < LABELS) {
            memcpy(name->label[name->n], in + at, n);
            name->label[name->n][n] = '\0';
        }
        name->n++;
        at += n;
    }
    if (!jumped) {
        *off = at;
    }
    return true;
}

static bool _is(const name_t *name, int i, const char *text) {
    return i < name->n && i < LABELS && text[0] != '\0' && strcasecmp(name->label[i], text) == 0;
}

static uint16_t _get16(const uint8_t *b) {
    return (uint16_t)(b[0] << 8 | b[1]);
}

// What a question asks for of ours, added to s.
static void _select(const name_t *q, uint16_t type, selection_t *s) {
    bool any = type == TYPE_ANY;
    if (q->n == 2 && _is(q, 1, "local") && (type == TYPE_A || any)) {
        s->host |= _is(q, 0, _hostname);
        s->alias |= _is(q, 0, _alias);
    }
    bool enumeration = q->n == 4 && _is(q, 0, "_services") && _is(q, 1, "_dns-sd") && _is(q, 2, "_udp") && _is(q, 3, "local");
    for (size_t i = 0; i < _service_count; i++) {
        const service_t *v = &_services[i];
        if ((type == TYPE_PTR || any) && enumeration) {
            s->types[i] = true;
        }
        if ((type == TYPE_PTR || any) && q->n == 3 && _is(q, 0, v->type) && _is(q, 1, v->protocol) && _is(q, 2, "local")) {
            s->ptr[i] = true;
        }
        if (q->n == 4 && _is(q, 0, _instance) && _is(q, 1, v->type) && _is(q, 2, v->protocol) && _is(q, 3, "local")) {
            s->srv[i] |= type == TYPE_SRV || any;
            s->txt[i] |= type == TYPE_TXT || any;
        }
    }
}

static bool _any(const selection_t *s) {
    selection_t none = { 0 };
    return memcmp(s, &none, sizeof(none)) != 0;
}

// The records an answer brings along (RFC 6763 12): a PTR its SRV, TXT and A, an SRV its A.
static void _additional(const selection_t *answers, selection_t *extra) {
    memset(extra, 0, sizeof(*extra));
    for (size_t i = 0; i < _service_count; i++) {
        extra->srv[i] = answers->ptr[i] && !answers->srv[i];
        extra->txt[i] = answers->ptr[i] && !answers->txt[i];
        extra->host |= answers->ptr[i] || answers->srv[i];
    }
    extra->host &= !answers->host;
}

static void _answer(const uint8_t *in, size_t len, const struct sockaddr_in *from) {
    // Only standard queries, while there are names.
    if (len < 12 || (in[2] & 0xF8) != 0 || _hostname[0] == '\0') {
        return;
    }
    uint16_t port = ntohs(from->sin_port);
    bool one_shot = port != MDNS_PORT;
    if (one_shot && port == _query_port) {
        return;     // the program's own find(): a board does not hear itself
    }
    selection_t answers = { 0 };
    unsigned questions = _get16(in + 4);
    size_t off = 12;
    for (unsigned i = 0; i < questions; i++) {
        name_t q;
        if (!_read_name(in, len, &off, &q) || off + 4 > len) {
            return;
        }
        uint16_t klass = _get16(in + off + 2) & 0x7FFF;     // without the unicast-response bit
        if (klass == CLASS_IN || klass == TYPE_ANY) {
            _select(&q, _get16(in + off), &answers);
        }
        off += 4;
    }
    if (!_any(&answers)) {
        return;
    }
    selection_t extra;
    _additional(&answers, &extra);
    // To a port of 5353 to the group (other sockets share that port, a unicast reaches one of
    // them); a one-shot query to its sender, its ID and questions repeated (RFC 6762 6.7).
    packet_t p = { .len = 0 };
    _header(&p, one_shot ? _get16(in) : 0, 0x8400, one_shot ? questions : 0);
    if (one_shot) {
        _put(&p, in + 12, off - 12);
    }
    int n = _write(&p, &answers, one_shot, false);
    int m = _write(&p, &extra, one_shot, false);
    if (n > 0) {
        _counts(&p, n, m);
        _send(_fd, &p, one_shot ? from : NULL);
    }
}

static void *_responder(void *arg) {
    (void)arg;
    static uint8_t in[9000];
    while (!_stopping) {
        struct pollfd p = { .fd = _fd, .events = POLLIN };
        if (host_poll(&p, 1, 200) <= 0) {
            continue;
        }
        struct sockaddr_in from;
        socklen_t from_len = sizeof(from);
        int n = (int)recvfrom(_fd, HOST_SOCK_BUF(in), sizeof(in), 0, (struct sockaddr *)&from, &from_len);
        if (n > 0 && from.sin_family == AF_INET) {
            pthread_mutex_lock(&_lock);
            _answer(in, (size_t)n, &from);
            pthread_mutex_unlock(&_lock);
        }
    }
    return NULL;
}

// Sends to the group from the interface wifi.radio's address is on, and hears this computer's
// other programs (another lab) too.
static void _multicast_options(int s, uint32_t address) {
    #ifdef __APPLE__
    unsigned char ttl = 255, loop = 1;
    #else
    int ttl = 255, loop = 1;
    #endif
    struct in_addr from = { .s_addr = address };
    setsockopt(s, IPPROTO_IP, IP_MULTICAST_IF, HOST_SOCK_CBUF(&from), sizeof(from));
    setsockopt(s, IPPROTO_IP, IP_MULTICAST_TTL, HOST_SOCK_CBUF(&ttl), sizeof(ttl));
    setsockopt(s, IPPROTO_IP, IP_MULTICAST_LOOP, HOST_SOCK_CBUF(&loop), sizeof(loop));
}

// UDP 5353, shared with the computer's own mDNS service, and a thread that answers.
static void _start(void) {
    if (_started || !mdns_host_on()) {
        return;
    }
    _started = true;
    uint32_t address;
    if (!host_net_route_address(&address)) {
        fprintf(stderr, "circuitpython: mDNS: the computer has no network; the program's names are not answered\n");
        return;
    }
    int s = (int)socket(AF_INET, SOCK_DGRAM, 0);
    int one = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, HOST_SOCK_CBUF(&one), sizeof(one));
    #if defined(SO_REUSEPORT) && !defined(__linux__)
    // macOS shares the port with mDNSResponder only so; Linux balances unicast between such sockets.
    setsockopt(s, SOL_SOCKET, SO_REUSEPORT, HOST_SOCK_CBUF(&one), sizeof(one));
    #endif
    struct sockaddr_in me = { .sin_family = AF_INET, .sin_port = htons(MDNS_PORT) };
    me.sin_addr.s_addr = htonl(INADDR_ANY);
    struct ip_mreq group;
    inet_pton(AF_INET, MDNS_GROUP, &group.imr_multiaddr);
    group.imr_interface.s_addr = address;
    const char *why = NULL;
    if (s < 0 || bind(s, (struct sockaddr *)&me, sizeof(me)) != 0) {
        why = "UDP port 5353 is taken";
    } else if (setsockopt(s, IPPROTO_IP, IP_ADD_MEMBERSHIP, HOST_SOCK_CBUF(&group), sizeof(group)) != 0) {
        why = "cannot join 224.0.0.251";
    }
    if (why != NULL) {
        fprintf(stderr, "circuitpython: mDNS: %s (%s); the program's names are not answered\n", why, strerror(host_sock_errno()));
        if (s >= 0) {
            host_sock_close(s);
        }
        return;
    }
    _multicast_options(s, address);
    _fd = s;
    _stopping = false;
    if (pthread_create(&_thread, NULL, _responder, NULL) != 0) {
        host_sock_close(s);
        _fd = -1;
    }
}

void mdns_host_set_names(const char *hostname, const char *alias, const char *instance) {
    _start();
    pthread_mutex_lock(&_lock);
    bool renamed = strcmp(_hostname, hostname) != 0;
    snprintf(_hostname, sizeof(_hostname), "%s", hostname);
    snprintf(_alias, sizeof(_alias), "%s", alias != NULL ? alias : "");
    snprintf(_instance, sizeof(_instance), "%s", instance);
    if (renamed) {
        selection_t s = { .host = true };
        _announce(&s, false);
    }
    pthread_mutex_unlock(&_lock);
}

bool mdns_host_add_service(const char *type, const char *protocol, uint16_t port,
    const char *const *txt, size_t txt_count) {
    if (!mdns_host_on()) {
        static bool said;
        if (!said) {
            said = true;
            fprintf(stderr, "circuitpython: mDNS is off (--mdns off): %s.%s and the services after it are not announced\n", type, protocol);
        }
        return true;
    }
    pthread_mutex_lock(&_lock);
    size_t i = 0;
    while (i < _service_count && !(strcasecmp(_services[i].type, type) == 0 && strcasecmp(_services[i].protocol, protocol) == 0)) {
        i++;
    }
    if (i == MDNS_HOST_MAX_SERVICES) {
        pthread_mutex_unlock(&_lock);
        return false;
    }
    service_t *v = &_services[i];
    if (i == _service_count) {
        memset(v, 0, sizeof(*v));
        snprintf(v->type, sizeof(v->type), "%s", type);
        snprintf(v->protocol, sizeof(v->protocol), "%s", protocol);
        _service_count++;
    }
    v->port = port;
    // The strings that fit, as the raspberrypi port sends them.
    v->txt_len = 0;
    for (size_t k = 0; k < txt_count; k++) {
        size_t n = strlen(txt[k]);
        if (n > 255 || v->txt_len + 1 + n > TXT_BYTES) {
            break;
        }
        v->txt[v->txt_len++] = (uint8_t)n;
        memcpy(v->txt + v->txt_len, txt[k], n);
        v->txt_len += n;
    }
    selection_t s = { .host = true };
    s.ptr[i] = s.srv[i] = s.txt[i] = true;
    _announce(&s, false);
    pthread_mutex_unlock(&_lock);
    return true;
}

void mdns_host_clear(void) {
    pthread_mutex_lock(&_lock);
    selection_t s = { 0 };
    for (size_t i = 0; i < _service_count; i++) {
        s.ptr[i] = true;
    }
    _announce(&s, true);
    _service_count = 0;
    _hostname[0] = _alias[0] = _instance[0] = '\0';
    pthread_mutex_unlock(&_lock);
}

void mdns_host_stop(void) {
    mdns_host_clear();
    if (_fd >= 0) {
        _stopping = true;
        pthread_join(_thread, NULL);
        host_sock_close(_fd);
        _fd = -1;
    }
}

int mdns_host_query_open(void) {
    int s = (int)socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0) {
        return -1;
    }
    struct sockaddr_in me = { .sin_family = AF_INET };
    me.sin_addr.s_addr = htonl(INADDR_ANY);
    socklen_t len = sizeof(me);
    if (bind(s, (struct sockaddr *)&me, sizeof(me)) != 0 || getsockname(s, (struct sockaddr *)&me, &len) != 0) {
        host_sock_close(s);
        return -1;
    }
    uint32_t address = htonl(INADDR_ANY);
    host_net_route_address(&address);
    _multicast_options(s, address);
    _query_port = ntohs(me.sin_port);
    return s;
}

void mdns_host_query_close(int fd) {
    _query_port = 0;
    host_sock_close(fd);
}

// A one-shot query from find()'s own port: the responders answer it to that port.
static void _ask(int fd, const char *label, const char *rest, uint16_t type) {
    packet_t p = { .len = 0 };
    _header(&p, 0, 0, 1);
    _put_name(&p, label, rest);
    _put16(&p, type);
    _put16(&p, CLASS_IN);
    _send(fd, &p, NULL);
}

void mdns_host_query(int fd, const char *type, const char *protocol) {
    char rest[64];
    snprintf(rest, sizeof(rest), "%s.%s.local", type, protocol);
    _ask(fd, NULL, rest, TYPE_PTR);
}

static mdns_host_found_t *_found(mdns_host_found_t *found, size_t count, const char *instance) {
    for (size_t i = 0; i < count; i++) {
        if (strcasecmp(found[i].instance_name, instance) == 0) {
            return &found[i];
        }
    }
    return NULL;
}

// One pass over an answer's records: 0 the PTRs (the services), 1 their SRVs, 2 the hosts' As.
static size_t _parse(const uint8_t *in, size_t len, int pass, const char *type, const char *protocol,
    mdns_host_found_t *found, size_t count, size_t capacity) {
    if (len < 12 || (in[2] & 0x80) == 0) {
        return count;
    }
    unsigned questions = _get16(in + 4);
    unsigned records = _get16(in + 6) + _get16(in + 8) + _get16(in + 10);
    size_t off = 12;
    name_t name, data;
    for (unsigned i = 0; i < questions; i++) {
        if (!_read_name(in, len, &off, &name) || off + 4 > len) {
            return count;
        }
        off += 4;
    }
    for (unsigned r = 0; r < records; r++) {
        if (!_read_name(in, len, &off, &name) || off + 10 > len) {
            return count;
        }
        uint16_t rtype = _get16(in + off);
        bool goodbye = _get16(in + off + 4) == 0 && _get16(in + off + 6) == 0;
        size_t rdata = off + 10;
        size_t rdlen = _get16(in + off + 8);
        off = rdata + rdlen;
        if (off > len || goodbye) {
            continue;
        }
        size_t at = rdata;
        if (pass == 0 && rtype == TYPE_PTR && name.n == 3 && _is(&name, 0, type) && _is(&name, 1, protocol) && _is(&name, 2, "local")) {
            if (_read_name(in, len, &at, &data) && data.n >= 1 && _found(found, count, data.label[0]) == NULL && count < capacity) {
                mdns_host_found_t *f = &found[count++];
                memset(f, 0, sizeof(*f));
                snprintf(f->instance_name, sizeof(f->instance_name), "%s", data.label[0]);
                snprintf(f->service_type, sizeof(f->service_type), "%s", type);
                snprintf(f->protocol, sizeof(f->protocol), "%s", protocol);
            }
        } else if (pass == 1 && rtype == TYPE_SRV && rdlen > 6 && name.n == 4 && _is(&name, 1, type) && _is(&name, 2, protocol)) {
            mdns_host_found_t *f = _found(found, count, name.label[0]);
            at += 6;
            if (f != NULL && _read_name(in, len, &at, &data) && data.n >= 1) {
                f->port = _get16(in + rdata + 4);
                snprintf(f->hostname, sizeof(f->hostname), "%s", data.label[0]);
            }
        } else if (pass == 2 && rtype == TYPE_A && rdlen == 4 && name.n == 2 && _is(&name, 1, "local")) {
            for (size_t i = 0; i < count; i++) {
                if (strcasecmp(found[i].hostname, name.label[0]) == 0) {
                    memcpy(&found[i].ipv4_address, in + rdata, 4);
                }
            }
        }
    }
    return count;
}

size_t mdns_host_query_read(int fd, const char *type, const char *protocol,
    mdns_host_found_t *found, size_t count, size_t capacity, int wait_ms) {
    static uint8_t in[9000];
    for (;;) {
        struct pollfd p = { .fd = fd, .events = POLLIN };
        if (host_poll(&p, 1, wait_ms) <= 0) {
            break;
        }
        wait_ms = 0;
        int n = (int)recvfrom(fd, HOST_SOCK_BUF(in), sizeof(in), 0, NULL, NULL);
        for (int pass = 0; n > 0 && pass < 3; pass++) {
            count = _parse(in, (size_t)n, pass, type, protocol, found, count, capacity);
        }
    }
    // A responder that left out the SRV or the A record is asked for it.
    for (size_t i = 0; i < count; i++) {
        mdns_host_found_t *f = &found[i];
        char rest[64];
        snprintf(rest, sizeof(rest), "%s.%s.local", f->service_type, f->protocol);
        if (f->port == 0 && !(f->asked & ASKED_SRV)) {
            f->asked |= ASKED_SRV;
            _ask(fd, f->instance_name, rest, TYPE_SRV);
        }
        if (f->hostname[0] != '\0' && f->ipv4_address == 0 && !(f->asked & ASKED_A)) {
            f->asked |= ASKED_A;
            _ask(fd, f->hostname, "local", TYPE_A);
        }
    }
    return count;
}
