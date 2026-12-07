"""mdns on a host: python3 test_mdns.py /path/to/circuitpython

The program's mdns.Server answers on the computer's network for the hostname and the services it
advertises, beside the computer's own mDNS service on UDP 5353. Here a raw-socket client asks it,
a second program finds it, a listener hears what goes out, and --mdns off sends nothing.
"""

import os, random, socket, struct, sys, threading, time
from harness import BIN, Run, board_file, check, drive, launch, refused, seen
import cpapi

GROUP = "224.0.0.251"
TAG = "%06x" % random.randrange(1 << 24)  # names of their own on a shared network
HOST = "labmdns-" + TAG
INSTANCE = "Lab mDNS " + TAG
PORT = 8123
A, PTR, TXT, SRV = 1, 12, 16, 33


def host_ip():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        s.connect(("192.0.2.1", 9))  # no packet goes out; the route picks the address
        return s.getsockname()[0]
    finally:
        s.close()


IP = host_ip()


def read_name(data, off):
    """(labels, the offset after the name), its compression followed."""
    labels, end, jumps = [], None, 0
    while True:
        n = data[off]
        if n & 0xC0 == 0xC0:
            end = off + 2 if end is None else end
            off = (n & 0x3F) << 8 | data[off + 1]
            jumps += 1
            if jumps > 32:
                raise ValueError("a loop")
            continue
        off += 1
        if n == 0:
            return labels, off if end is None else end
        labels.append(data[off : off + n].decode(errors="replace"))
        off += n


class Record:
    def __init__(self, data, name, rtype, ttl, rd, rdlen):
        self.data, self.name, self.type, self.ttl, self.rd, self.rdlen = (
            data,
            name,
            rtype,
            ttl,
            rd,
            rdlen,
        )

    def target(self):
        return read_name(self.data, self.rd)[0]

    def srv(self):
        return struct.unpack(">H", self.data[self.rd + 4 : self.rd + 6])[0], read_name(
            self.data, self.rd + 6
        )[0]

    def address(self):
        return socket.inet_ntoa(self.data[self.rd : self.rd + 4])

    def strings(self):
        out, i = [], self.rd
        while i < self.rd + self.rdlen:
            n = self.data[i]
            out.append(self.data[i + 1 : i + 1 + n].decode(errors="replace"))
            i += 1 + n
        return out


def records(data):
    """The records of a response."""
    qd, an, ns, ar = struct.unpack(">HHHH", data[4:12])
    off = 12
    for _ in range(qd):
        off = read_name(data, off)[1] + 4
    out = []
    for _ in range(an + ns + ar):
        name, off = read_name(data, off)
        rtype, _, ttl, rdlen = struct.unpack(">HHIH", data[off : off + 10])
        out.append(Record(data, name, rtype, ttl, off + 10, rdlen))
        off += 10 + rdlen
    return out


def multicast(s):
    s.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_IF, socket.inet_aton(IP))
    s.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_TTL, 255)
    s.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_LOOP, 1)


def query(labels, qtype, timeout=1.5):
    """A one-shot query (from a port of its own) to the group: the records of every answer."""
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.bind(("", 0))
    multicast(s)
    name = b"".join(bytes([len(l)]) + l.encode() for l in labels) + b"\0"
    s.sendto(
        struct.pack(">6H", 0x4242, 0, 1, 0, 0, 0) + name + struct.pack(">HH", qtype, 1),
        (GROUP, 5353),
    )
    s.settimeout(0.2)
    found, end = [], time.time() + timeout
    while time.time() < end:
        try:
            data, _ = s.recvfrom(9000)
        except socket.timeout:
            continue
        if data[2] & 0x80:
            found += records(data)
    s.close()
    return found


def lower(labels):
    return [l.lower() for l in labels]


class Listener:
    """Every response sent to the group while it runs, heard on 5353 beside the computer's own
    mDNS service and the programs'."""

    def __init__(self):
        self.s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        if hasattr(socket, "SO_REUSEPORT") and sys.platform != "linux":
            self.s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEPORT, 1)
        self.s.bind(("", 5353))
        self.s.setsockopt(
            socket.IPPROTO_IP,
            socket.IP_ADD_MEMBERSHIP,
            socket.inet_aton(GROUP) + socket.inet_aton(IP),
        )
        self.s.settimeout(0.2)
        self.packets, self.running = [], True
        self.t = threading.Thread(target=self._run, daemon=True)
        self.t.start()

    def _run(self):
        while self.running:
            try:
                data, _ = self.s.recvfrom(9000)
            except (socket.timeout, OSError):
                continue
            if data[2] & 0x80:
                self.packets.append(data)

    def heard(self, text):
        return [p for p in self.packets if text.encode() in p]

    def stop(self):
        self.running = False
        self.t.join()
        self.s.close()


def until(f, timeout=6):
    end = time.time() + timeout
    while time.time() < end:
        v = f()
        if v:
            return v
        time.sleep(0.2)
    return f()


ADVERTISE = """import mdns, time, wifi
s = mdns.Server(wifi.radio)
s.hostname = %r
s.instance_name = %r
s.advertise_service(service_type="_http", protocol="_tcp", port=%d, txt_records=["path=/", "v=1"])
print("advertised", s.hostname)
while True:
    time.sleep(1)
"""

FIND = (
    """import mdns, wifi
s = mdns.Server(wifi.radio)
s.hostname = "finder-%s"
for r in s.find(service_type="_http", protocol="_tcp", timeout=3):
    print("found|%%s|%%s|%%s|%%s|%%s|%%s" %% (r.instance_name, r.hostname, r.port, r.ipv4_address, r.service_type, r.protocol))
print("find done")
"""
    % TAG
)

# A computer that refuses to send to the group (macOS 15 without the Local Network permission, as
# on GitHub's macOS runners) can't run this test.
try:
    probe = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    multicast(probe)
    probe.sendto(struct.pack(">6H", 0, 0, 0, 0, 0, 0), (GROUP, 5353))
    probe.close()
except OSError as e:
    print("SKIP the computer refuses to send to the mDNS group:", e)
    sys.exit(0)

# A program advertises _http._tcp; a raw client asks for it; a second program finds it.
listener = Listener()
with launch(ADVERTISE % (HOST, INSTANCE, PORT)) as b:
    check("the program advertises", seen(b, "advertised " + HOST, 10), b.console(since=0)["data"])
    check(
        "the announcement goes to the group",
        until(lambda: listener.heard(INSTANCE)),
        len(listener.packets),
    )
    want = ["_http", "_tcp", "local"]
    ptr = until(
        lambda: [r for r in query(want, PTR) if r.type == PTR and r.target()[0] == INSTANCE]
    )
    check("a PTR query for _http._tcp.local names the instance", ptr, INSTANCE)
    rs = ptr[0].data and records(ptr[0].data) if ptr else []
    srv = [r.srv() for r in rs if r.type == SRV and r.name[0] == INSTANCE]
    check(
        "its SRV comes along: the port and HOST.local",
        srv and srv[0] == (PORT, [HOST, "local"]),
        srv,
    )
    a = [r.address() for r in rs if r.type == A and lower(r.name) == [HOST, "local"]]
    check("its A comes along: the computer's address", a == [IP], (a, IP))
    txt = [r.strings() for r in rs if r.type == TXT and r.name[0] == INSTANCE]
    check("its TXT records", txt == [["path=/", "v=1"]], txt)
    a = [
        r.address()
        for r in query([HOST, "local"], A)
        if r.type == A and lower(r.name) == [HOST, "local"]
    ]
    check("HOST.local answers the computer's address", IP in a, a)
    t = [
        r.target() for r in query(["_services", "_dns-sd", "_udp", "local"], PTR) if r.type == PTR
    ]
    check("the service types list it", ["_http", "_tcp", "local"] in t, t)
    none = query(["nothere-" + TAG, "local"], A, 1)
    check("another name is not answered", not none, none)

    second = cpapi.Board.launch(BIN, drive(FIND, name="CIRCUITPY_B"))
    with second:
        seen(second, "find done", 15)
        out = second.console(since=0)["data"]
    want = "found|%s|%s|%d|%s|_http|_tcp" % (INSTANCE, HOST, PORT, IP)
    check("find() in a second program sees it: instance, host, port, address", want in out, out)
    check(
        "trace: the advertisement",
        "MDNS advertise _http._tcp %d" % PORT in b.trace(since=0)["data"],
        b.trace(since=0)["data"],
    )

    # Ctrl-D: the old run's Server says goodbye, the next run's is not refused.
    b.reload()
    seen(b, "advertised " + HOST, 10)
    out = b.console(since=0)["data"]
    check(
        "after a reload a new Server starts",
        out.count("advertised " + HOST) == 2 and "already" not in out,
        out,
    )
    bye = [
        r
        for p in listener.packets
        for r in records(p)
        if r.type == PTR and r.ttl == 0 and r.target()[0] == INSTANCE
    ]
    check("the reload's goodbye: the PTR with TTL 0", bye, len(listener.packets))
listener.stop()

# --mdns off: accepted, nothing sent, said once on stderr; find() still works.
OFF = "off-" + TAG
listener = Listener()
code = """import mdns, time, wifi
s = mdns.Server(wifi.radio)
s.hostname = %r
s.instance_name = %r
s.advertise_service(service_type="_http", protocol="_tcp", port=8124)
s.advertise_service(service_type="_ftp", protocol="_tcp", port=21)
print("found", len(s.find(service_type="_http", protocol="_tcp", timeout=0.5)) >= 0)
print("advertised off")
while True:
    time.sleep(1)
""" % (OFF, OFF)
with launch(ADVERTISE % (HOST, INSTANCE, PORT)) as on:
    seen(on, "advertised", 10)
    run = Run(["--drive", drive(code, name="CIRCUITPY_OFF"), "--mdns", "off"])
    try:
        ok = run.wait_for("advertised off", 10)
        asked = query(["_http", "_tcp", "local"], PTR, 2) + query([OFF, "local"], A, 1)
        time.sleep(0.5)
        text = run.text()
    finally:
        run.stop()
    check("--mdns off: the program runs and find() works", ok and "found True" in text, text)
    check("--mdns off: said once on stderr", text.count("mDNS is off") == 1, text)
    check(
        "--mdns off: no answer for its name or service",
        not [r for r in asked if OFF in "".join(r.name + r.target() if r.type == PTR else r.name)],
        [r.name for r in asked],
    )
    check(
        "--mdns off: nothing of it went to the group",
        not listener.heard(OFF),
        len(listener.packets),
    )
    check(
        "the program beside it was heard (the listener works)",
        listener.heard(INSTANCE),
        len(listener.packets),
    )
listener.stop()

status, said = refused(["--mdns", "maybe"])
check("--mdns maybe is refused", status == 2 and "expected on or off" in said, (status, said))
run = Run(
    [
        "--drive",
        drive(code, name="CIRCUITPY_OFF"),
        "--board-file",
        board_file('[board]\nmdns = "off"\n', "mdns.toml"),
    ]
)
try:
    ok = run.wait_for("advertised off", 10)
finally:
    run.stop()
check('[board] mdns = "off" as --mdns off', ok and "mDNS is off" in run.text(), run.text())

# The API as the boards have it.
out = ""
with launch(
    """import hostnetwork, mdns, wifi
try:
    mdns.Server(object())
except ValueError as e:
    print("ValueError", e)
s = mdns.Server(wifi.radio)
mac = wifi.radio.mac_address
print("default", s.hostname == "cpy-%02x%02x%02x" % (mac[3], mac[4], mac[5]), s.instance_name == s.hostname)
try:
    mdns.Server(wifi.radio)
except RuntimeError as e:
    print("RuntimeError", e)
try:
    s.advertise_service(service_type="_x", protocol="_tcp", port=1, txt_records=["a"] * 33)
except ValueError as e:
    print("txt", e)
try:
    s.advertise_service(service_type="_x", protocol="_tcp", port=1, txt_records=[1])
except ValueError as e:
    print("txt type", e)
for i in range(25):
    s.advertise_service(service_type="_s%d" % i, protocol="_tcp", port=1000 + i)
try:
    s.advertise_service(service_type="_s25", protocol="_tcp", port=1)
except RuntimeError as e:
    print("slots", e)
s.advertise_service(service_type="_s0", protocol="_tcp", port=2000)
print("update ok")
f = s.find(service_type="_none", protocol="_tcp", timeout=0.3)
print("find", type(f).__name__, len(f))
s.deinit()
s.deinit()
try:
    s.hostname
except ValueError as e:
    print("deinited", e)
h = mdns.Server(hostnetwork.HostNetwork())
print("hostnetwork", h.hostname.startswith("cpy-"))
h.deinit()
print("api done")
"""
) as b:
    seen(b, "api done", 15)
    out = b.console(since=0)["data"]
check(
    "a network interface not the radio: ValueError",
    "ValueError mDNS only works with built-in WiFi" in out,
    out,
)
check(
    "default hostname cpy-XXXXXX from the MAC, the instance name the hostname",
    "default True True" in out,
    out,
)
check("a second Server: RuntimeError", "RuntimeError mDNS already initialized" in out, out)
check("33 TXT records: ValueError", "txt " in out and "txt_records" in out, out)
check(
    "a TXT record not a string: ValueError",
    "txt type Failed to add service TXT record" in out,
    out,
)
check("the 26th service: Out of MDNS service slots", "slots Out of MDNS service slots" in out, out)
check("the same type and protocol again: its port changes", "update ok" in out, out)
check("find() returns a tuple, empty when nothing answers", "find tuple 0" in out, out)
check("after deinit(): deinitialized", "deinited Object has been deinitialized" in out, out)
check("hostnetwork.HostNetwork() as the interface", "hostnetwork True" in out, out)

WEB_CODE = """import mdns, time, wifi
s = mdns.Server(wifi.radio)
s.advertise_service(service_type="_http", protocol="_tcp", port=%d)
print("web", s.instance_name)
while True:
    time.sleep(1)
"""


def web_files(port, name):
    return {
        "settings.toml": 'CIRCUITPY_WEB_API_PASSWORD = "pw"\nCIRCUITPY_WEB_API_PORT = %d\nCIRCUITPY_WEB_INSTANCE_NAME = "%s"\n'
        % (port, name)
    }


# A web workflow on 127.0.0.1 (the default) is not advertised: nothing else could reach it.
web = 18000 + random.randrange(2000)
with launch(WEB_CODE % PORT, files=web_files(web, "Lab local " + TAG)) as b:
    seen(b, "web Lab local " + TAG, 10)
    rs = query(["_circuitpython", "_tcp", "local"], PTR, 2)
    ptr = [r for r in rs if r.type == PTR and r.target()[0] == "Lab local " + TAG]
    check("a web workflow on 127.0.0.1: no _circuitpython._tcp", ptr == [], ptr)
    http = [
        r
        for r in query(["_http", "_tcp", "local"], PTR, 2)
        if r.type == PTR and r.target()[0] == "Lab local " + TAG
    ]
    check("the program's own services still advertised", len(http) == 1, http)

# With --web-host the web workflow advertises _circuitpython._tcp and answers circuitpython.local,
# as a board; the program's Server(wifi.radio) is the workflow's.
web = 18000 + random.randrange(2000)
with launch(
    WEB_CODE % PORT, files=web_files(web, "Lab web " + TAG), args=["--web-host", "0.0.0.0"]
) as b:
    check(
        "with the web workflow, Server(wifi.radio) is the workflow's",
        seen(b, "web Lab web " + TAG, 10),
        b.console(since=0)["data"],
    )
    rs = query(["_circuitpython", "_tcp", "local"], PTR, 2)
    ptr = [r for r in rs if r.type == PTR and r.target()[0] == "Lab web " + TAG]
    srv = [
        r.srv()[0]
        for r in (records(ptr[0].data) if ptr else [])
        if r.type == SRV and r.name[0] == "Lab web " + TAG
    ]
    check("the workflow's _circuitpython._tcp on its port", srv == [web], (srv, web))
    a = [r.address() for r in query(["circuitpython", "local"], A) if r.type == A]
    check("circuitpython.local answers", IP in a, a)

print("DONE")
