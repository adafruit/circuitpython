"""Bluetooth LE pairing, bonds and encryption: python3 test_ble_smp.py /path/to/circuitpython

_bleio's SMP over the HCI host stack ("Just Works", LE Legacy and LE Secure Connections), the
bond store and its file, and
the virtual controller's encryption, with the phone of tools/cpapi.py pairing as a phone does.
"""

import os, struct, time
from harness import BIN, HEADLESS, T, check, cpapi, launch, run, seen

# A command sent from a background task gets its answer: the advertising's own timeout stops it
# (the stop asks the controller from the background tick).
TIMEOUT = """
import _bleio, time
a = _bleio.adapter
a.enabled = True
a.start_advertising(bytes([2, 1, 6]), connectable=True, timeout=1)
print("advertising", a.advertising)
t = time.monotonic()
while a.advertising and time.monotonic() - t < 5:
    time.sleep(0.05)
print("stopped", a.advertising, round(time.monotonic() - t))
"""
out, _ = run(TIMEOUT, "", "stopped", timeout=10)
check(
    "advertising stops at its timeout, from the background",
    "advertising True" in out and "stopped False 1" in out and "Error" not in out,
    out[-400:],
)

# The crypto of LE Legacy pairing on the Bluetooth Core's sample data (Vol 3 Part H 2.2.3 c1,
# 2.2.4 s1, Appendix D.7 ah), in the phone (cpapi, pure Python) and in the host (ble_hci, through
# the lab); AES-128 itself on FIPS-197's example first.
C1 = "1e1e3fef878988ead2a74dc5bef13b86"
S1 = "9a1fe1f0e8b0f49b5b4216ae796da062"
AH = "0dfbaa"
le = cpapi._le
aes = cpapi.aes128(bytes(range(16)), bytes.fromhex("00112233445566778899aabbccddeeff")).hex()
check("cpapi AES-128: FIPS-197's example", aes == "69c4e0d86a7b0430d8cdb78070b4c55a", aes)
c1 = cpapi.smp_c1(
    bytes(16),
    le("5783D52156AD6F0E6388274EC6702EE0"),
    le("07071000000101"),
    le("05000800000302"),
    1,
    le("A1A2A3A4A5A6"),
    0,
    le("B1B2B3B4B5B6"),
)[::-1].hex()
s1 = cpapi.smp_s1(
    bytes(16), le("000F0E0D0C0B0A091122334455667788"), le("010203040506070899AABBCCDDEEFF00")
)[::-1].hex()
ah = cpapi.smp_ah(le("EC0234A357C8AD05341010A60A397D9B"), le("708194"))[::-1].hex()
check("cpapi c1, s1, ah: Core's sample data", (c1, s1, ah) == (C1, S1, AH), (c1, s1, ah))

# LE Secure Connections: AES-CMAC on RFC 4493's examples; f4, f5, f6 and g2 on the Core's (Vol 3
# Part H Appendix D.2-D.5); P-256 on the Core's debug key and ECDH data sets 1 and 2 (Vol 2 Part G
# 7.1.2).
RFC_KEY = bytes.fromhex("2b7e151628aed2a6abf7158809cf4f3c")
RFC_MSG = bytes.fromhex(
    "6bc1bee22e409f96e93d7e117393172aae2d8a571e03ac9c9eb76fac45af8e51"
    "30c81c46a35ce411e5fbc1191a0a52eff69f2445df4f9b17ad2b417be66c3710"
)
RFC_MACS = {
    0: "bb1d6929e95937287fa37d129b756746",
    16: "070a16b46b4d4144f79bdd9dd04a287c",
    40: "dfa66747de9ae63030ca32611497c827",
    64: "51f0bebf7e3b9d92fc49741779363cfe",
}
cmacs = {n: cpapi.aes_cmac(RFC_KEY, RFC_MSG[:n]).hex() for n in RFC_MACS}
check("cpapi AES-CMAC: RFC 4493's examples", cmacs == RFC_MACS, cmacs)
U = le("20B003D2F297BE2C5E2C83A7E9F9A5B9EFF49111ACF4FDDBCC0301480E359DE6")
V = le("55188B3D32F6BB9A900AFCFBEED4E72A59CB9AC2F19D7CFB6B4FDD49F47FC5FD")
N1 = le("D5CB8454D177733EFFFFB2EC712BAEAB")
N2 = le("A6E8E7CC25A75F6E216583F7FF3DC4CF")
W = le("EC0234A357C8AD05341010A60A397D9B99796B13B4F866F1868D34F373BFA698")
A1, A2 = le("0056123737BFCE"), le("00A713702DCFC1")
MACKEY = "2965F176A1084A02FD3F6A20CE636E20"
F4 = "F2C916F107A9BD1CF1EDA1BEA974872D"
F5 = (MACKEY, "6986791169D7CD23980522B594750A38")
F6 = "E3C473989CD0E8C5D26C0B09DA958F61"
F6_R, F6_IOCAP = le("12A3343BB453BB5408DA42D20C2D0FC8"), le("010102")
f4 = cpapi.smp_f4(U, V, N1, 0)[::-1].hex().upper()
f5 = tuple(k[::-1].hex().upper() for k in cpapi.smp_f5(W, N1, N2, A1, A2))
f6 = cpapi.smp_f6(le(MACKEY), N1, N2, F6_R, F6_IOCAP, A1, A2)[::-1].hex().upper()
g2 = cpapi.smp_g2(U, V, N1, N2)
check(
    "cpapi f4, f5, f6, g2: Core's sample data",
    (f4, f5, f6, g2) == (F4, F5, F6, 0x2F9ED5BA % 1000000),
    (f4, f5, f6, g2),
)


def p256_key(x, y):
    """A public key as SMP sends it: X then Y, each least significant byte first."""
    return le(x) + le(y)


DEBUG_PRIVATE = 0x3F49F6D4A3C55F3874C9B3E3D2103F504AFF607BEB40B7995899B8A6CD3C1ABD
DEBUG_PUBLIC = p256_key(
    "20B003D2F297BE2C5E2C83A7E9F9A5B9EFF49111ACF4FDDBCC0301480E359DE6",
    "DC809C49652AEB6D63329ABF5A52155C766345C28FED3024741C8ED01589D28B",
)
ECDH_SETS = [
    (
        0x55188B3D32F6BB9A900AFCFBEED4E72A59CB9AC2F19D7CFB6B4FDD49F47FC5FD,
        p256_key(
            "1EA1F0F01FAF1D9609592284F19E4C0047B58AFD8615A69F559077B22FAAA190",
            "4C55F33E429DAD377356703A9AB85160472D1130E28E36765F89AFF915B1214A",
        ),
        DEBUG_PRIVATE,
        DEBUG_PUBLIC,
        "EC0234A357C8AD05341010A60A397D9B99796B13B4F866F1868D34F373BFA698",
    ),
    (
        0x529AA0670D72CD6497502ED473502B037E8803B5C60829A5A3CAA219505530BA,
        p256_key(
            "F465E43FF23D3F1B9DC7DFC04DA8758184DBC966204796ECCF0D6CF5E16500CC",
            "0201D048BCBBD899EEEFC424164E33C201C2B010CA6B4D43A8A155CAD8ECB279",
        ),
        0x06A516693C9AA31A6084545D0C5DB641B48572B97203DDFFB7AC73F7D0457663,
        p256_key(
            "2C31A47B5779809EF44CB5EAAF5C3E43D5F8FAAD4A8794CB987E9B03745C78DD",
            "919512183898DFBECD52E2408E43871FD021109117BD3ED4EAF8437743715D4F",
        ),
        "AB85843A2F6D883F62E5684B38E307335FE6E1945ECD19604105C6F23221EB69",
    ),
]
p256 = [cpapi.p256_public(DEBUG_PRIVATE) == DEBUG_PUBLIC]
for priv_b, pub_b, priv_a, pub_a, dhkey in ECDH_SETS:
    p256 += [
        cpapi.p256_public(priv_a) == pub_a,
        cpapi.p256_public(priv_b) == pub_b,
        cpapi.p256_dhkey(priv_a, pub_b)[::-1].hex().upper() == dhkey,
        cpapi.p256_dhkey(priv_b, pub_a)[::-1].hex().upper() == dhkey,
    ]
try:
    cpapi.p256_dhkey(DEBUG_PRIVATE, DEBUG_PUBLIC[:32] + bytes(32))
    off_curve = "accepted"
except ValueError:
    off_curve = "refused"
check("cpapi P-256: the debug key, ECDH data sets 1 and 2", all(p256), p256)
check("cpapi P-256: a point off the curve refused", off_curve == "refused", off_curve)
with launch('print("up")\n') as b:
    seen(b, "up")
    try:
        host = b.request("GET", "/api/ble/crypto")
    except cpapi.ApiError as e:
        host = e
check(
    "ble_hci's c1, s1, ah through the lab: Core's sample data",
    isinstance(host, dict) and (host["c1"], host["s1"], host["ah"]) == (C1, S1, AH),
    host,
)
check(
    "ble_hci's AES-CMAC, f4, f5, f6 and the lab's P-256 ECDH: the same sample data",
    isinstance(host, dict)
    and host.get("cmac") == RFC_MACS[40]
    and host.get("f4", "").upper() == F4
    and (host.get("mackey", "").upper(), host.get("ltk", "").upper()) == F5
    and host.get("f6", "").upper() == F6
    and host.get("dhkey", "").upper() == ECDH_SETS[0][4]
    and host.get("public", "") == ECDH_SETS[0][3].hex(),
    host,
)

# A frame on an L2CAP channel the program does not have: an L2CAP Command Reject (invalid CID) on
# the signaling channel; a signaling request it does not serve: Command Reject (not understood).
ADVERTISE = """
import _bleio, time
a = _bleio.adapter
a.start_advertising(bytes([2, 1, 6]), connectable=True)
print("ready")
while True:
    time.sleep(0.05)
"""


def other_frames(b, since, timeout=2.0):
    """The program's frames on channels neither ATT nor SMP, from the events since since, waiting
    up to timeout for the first: the frames ({"cid", "data"}) and the events' next number."""
    end, frames = time.time() + timeout, []
    while not frames and time.time() < end:
        r = b.request("GET", "/api/ble/events?since=%d&wait=300" % since)
        since = r["next"]
        frames += [
            {"cid": e["cid"], "data": e["data"]}
            for e in r["events"]
            if e["kind"] == "l2cap" and e["cid"] not in (4, 6)
        ]
    return frames, since


with launch(ADVERTISE) as b:
    seen(b, "ready")
    b.request("POST", "/api/ble/connect")
    try:
        since = b.request("GET", "/api/ble/events")["next"]
        b.request("POST", "/api/ble/l2cap", {"cid": 0x0041, "data": "0102"})
        unknown, since = other_frames(b, since)
        # LE Credit Based Connection Request, identifier 7.
        b.request("POST", "/api/ble/l2cap", {"cid": 5, "data": "14070a00800001000000000000"})
        signal, since = other_frames(b, since)
    except cpapi.ApiError as e:
        unknown = signal = e
check(
    "an unknown channel: Command Reject, invalid CID",
    isinstance(unknown, list) and unknown == [{"cid": 5, "data": "01000600020041000000"}],
    unknown,
)
check(
    "a signaling request not served: Command Reject, not understood",
    isinstance(signal, list) and signal == [{"cid": 5, "data": "010702000000"}],
    signal,
)

# The program for the pairing tests: characteristics of each security mode; it says when its
# link's encryption changes, and advertises again after a disconnect. A phone's write of a word
# to the OPEN command characteristic makes it do something: pair, pair without a bond, erase.
SECURE = """
import _bleio, time
a = _bleio.adapter
A, C = _bleio.Attribute, _bleio.Characteristic
s = _bleio.Service(_bleio.UUID(0x1240))
RW = C.READ | C.WRITE
enc = C.add_to_service(s, _bleio.UUID(0x1241), properties=RW | C.NOTIFY,
    read_perm=A.ENCRYPT_NO_MITM, write_perm=A.ENCRYPT_NO_MITM, max_length=8, initial_value=b"secret")
mitm = C.add_to_service(s, _bleio.UUID(0x1242), properties=RW,
    read_perm=A.ENCRYPT_WITH_MITM, write_perm=A.ENCRYPT_WITH_MITM, max_length=8, initial_value=b"mitm")
hidden = C.add_to_service(s, _bleio.UUID(0x1245), properties=RW,
    read_perm=A.NO_ACCESS, write_perm=A.NO_ACCESS, max_length=8, initial_value=b"hidden")
cmd = C.add_to_service(s, _bleio.UUID(0x1246), properties=RW | C.NOTIFY,
    read_perm=A.OPEN, write_perm=A.OPEN, max_length=8, initial_value=b"-")
ADV = bytes([2, 1, 6])
a.start_advertising(ADV, connectable=True)
print("ready", a.address)
paired = None
while True:
    cs = a.connections
    p = bool(cs) and cs[0].paired
    if p != paired:
        paired = p
        print("paired", p)
    if not a.connected and not a.advertising:
        a.start_advertising(ADV, connectable=True)
    word = bytes(cmd.value)
    if word != b"-" and cs:
        cmd.value = b"-"
        c = cs[0]
        try:
            if word == b"pair":
                c.pair()
            elif word == b"pairnb":
                c.pair(bond=False)
            elif word == b"erase":
                a.erase_bonding()
            elif word == b"notify":
                enc.value = b"enc"
                cmd.value = b"-"
                cmd.value = b"tick"
            elif word == b"confirm":
                c.confirm_pairing(True)
            print("done", word.decode(), c.paired, c.authenticated, c.numeric_comparison)
        except Exception as e:
            print("raised", word.decode(), type(e).__name__, e)
    time.sleep(0.02)
"""

TRACE = [
    "BLE PAIR <- REQUEST io=none bond key=16",
    "BLE PAIR -> RESPONSE io=none bond key=16",
    "BLE PAIR <- CONFIRM",
    "BLE PAIR -> CONFIRM",
    "BLE PAIR <- RANDOM",
    "BLE PAIR -> RANDOM",
    "BLE ENCRYPTED key=16",
    "BLE PAIR -> ENCRYPTION_INFORMATION",
    "BLE PAIR -> IDENTITY_INFORMATION",
    "BLE PAIR -> IDENTITY_ADDRESS {own}",  # the program's address: 02:dc and its drive's hash
    "BLE PAIR <- IDENTITY_INFORMATION",
    "BLE BOND saved identity",
]


def in_order(text, lines):
    """Whether each of lines comes in text, in that order; the first missing one otherwise."""
    at = 0
    for line in lines:
        at = text.find(line, at)
        if at < 0:
            return line
        at += len(line)
    return True


def pair_error(f):
    """The reason of the PairingFailed or the status of the EncryptError f raises, or its result."""
    try:
        return ("returned", f())
    except cpapi.PairingFailed as e:
        return ("failed", e.reason)
    except cpapi.EncryptError as e:
        return ("encrypt", e.status)


# A phone with an identity pairs and bonds (LE Legacy, Just Works); what the program and the
# lab see of it.
with launch(SECURE) as b:
    seen(b, "ready")
    phone = cpapi.Identity()
    p = b.ble.connect(identity=phone)
    bond = p.pair()
    paired = seen(b, "paired True")
    state = b.ble.state()
    bonds = b.ble.bonds()
    trace = b.trace(since=0)["data"]
    read = p.read(0x1241)
    out = b.console(since=0)["data"]
check("the program sees connection.paired", paired, out[-300:])
check(
    "the phone's bond: the program's LTK, EDIV, Rand, IRK and identity",
    bond.ltk is not None
    and len(bond.ltk) == 16
    and bond.ltk != bytes(16)
    and bond.ediv != 0
    and bond.irk is not None
    and bond.identity == state["address"]
    and bond.identity_type == 0
    and bond.key_size == 16
    and bond.phone is phone,
    vars(bond),
)
check(
    "/api/ble: encrypted, key 16, one bond",
    state["encrypted"]
    and state["key_size"] == 16
    and state["bonds"] == 1
    and state["links"][0]["encrypted"],
    state,
)
check(
    "/api/ble/bonds: the phone's identity, with its IRK",
    len(bonds) == 1
    and bonds[0]["peer"] == cpapi.address_text(phone.address)
    and bonds[0]["irk"]
    and bonds[0]["role"] == "peripheral"
    and bonds[0]["own"] == state["address"]
    and bonds[0]["key_size"] == 16,
    bonds,
)
check(
    "the trace: the pairing's lines in order",
    in_order(trace, [line.format(own=state["address"]) for line in TRACE]) is True,
    (in_order(trace, [line.format(own=state["address"]) for line in TRACE]), trace[-1500:]),
)
check("the trace shows no key", bond.ltk.hex() not in trace.replace(" ", ""), trace[-800:])
check("an ENCRYPT_NO_MITM read after pairing", read == b"secret", read)

# Pairing that fails: a wrong confirm value, a key too short; a key of 7; a wrong LTK.
with launch(SECURE) as b:
    seen(b, "ready")
    p = b.ble.connect(auto_pair=False)
    tampered = pair_error(lambda: p.pair(tamper="confirm"))
    after_tamper = b.ble.bonds()
    short = pair_error(lambda: p.pair(max_key_size=6))
    seven = p.pair(max_key_size=7)
    state = b.ble.state()
    trace = b.trace(since=0)["data"]
    p.disconnect()
    seen(b, "paired False")
    p = b.ble.connect(auto_pair=False)
    wrong = pair_error(lambda: p.encrypt(seven, ltk=bytes(16)))
    gone = seen(b, "paired False", 2) or not b.ble.state()["connected"]
check(
    "a wrong Mconfirm: Pairing Failed 0x04, no bond",
    tampered == ("failed", 4) and after_tamper == [],
    (tampered, after_tamper),
)
check("the trace says why", "BLE PAIR FAILED 0x04 confirm value failed" in trace, trace[-600:])
check("a phone's maximum key size of 6: Pairing Failed 0x06", short == ("failed", 6), short)
check(
    "a maximum of 7: paired with a 7-byte key",
    seven.key_size == 7 and seven.ltk[7:] == bytes(9) and state["key_size"] == 7,
    (vars(seven), state),
)
check(
    "a wrong LTK from the phone: MIC failure, the link ends",
    wrong == ("encrypt", 0x3D) and gone,
    wrong,
)

# Without a bond: encrypted, no keys given, nothing stored.
with launch(SECURE) as b:
    seen(b, "ready")
    p = b.ble.connect(auto_pair=False, identity=cpapi.Identity())
    nb = p.pair(bond=False)
    encrypted = p.encrypted
    bonds = b.ble.bonds()
    exists = os.path.exists(os.path.join(T, "CIRCUITPY.bonds"))
check(
    "pair(bond=False) on the phone: encrypted, no keys",
    encrypted and nb.ltk is None and nb.irk is None,
    vars(nb),
)
check("nothing stored", bonds == [] and not exists, (bonds, exists))

# The bond file: CIRCUITPY.bonds beside the drive, kept across a restart of the lab; a bonded phone
# comes back from a new resolvable private address and encrypts with its key, found by EDIV and
# Rand; a known peer is asked to encrypt (Security Request), and gets 0x0F, not 0x05.
BONDS = os.path.join(T, "CIRCUITPY.bonds")


def relaunch(code=None, args=(), env=None):
    """The program again on the drive of the last launch, its bonds file kept."""
    if code is not None:
        open(os.path.join(T, "CIRCUITPY", "code.py"), "w").write(code)
    return cpapi.Board.launch(BIN, os.path.join(T, "CIRCUITPY"), args=args, env=env)


def att_error(f):
    """The ATT error code f raises, or what it returned."""
    try:
        return ("returned", f())
    except cpapi.AttError as e:
        return e.code


with launch(SECURE) as b:
    seen(b, "ready")
    phone = cpapi.Identity()
    p = b.ble.connect(identity=phone)
    discovered = [c.uuid for s in p.services() for c in s.characteristics]
    first_read = att_error(lambda: p.read(0x1241))  # auto_pair: 0x05, paired, read again
    bond = p.bond
    mitm = att_error(lambda: p.read(0x1242))
    hidden = (att_error(lambda: p.read(0x1245)), att_error(lambda: p.write(0x1245, b"x")))
    # Notifications of the encrypted characteristic on: kept in the bond.
    p.subscribe(0x1241)
    time.sleep(1)
    p.disconnect()
    seen(b, "paired False")
saved = os.path.exists(BONDS)
check("discovery on a link not yet encrypted", cpapi.uuid(0x1241) in discovered, discovered)
check(
    "auto_pair: one read pairs and reads",
    first_read == ("returned", b"secret") and bond is not None,
    first_read,
)
check("ENCRYPT_WITH_MITM after Just Works: still 0x05", mitm == 0x05, mitm)
check("NO_ACCESS: 0x02, 0x03", hidden == (0x02, 0x03), hidden)
check("CIRCUITPY.bonds beside the drive", saved)

with relaunch() as b:
    seen(b, "ready")
    # The phone, not encrypting: it is known (its address resolves with its IRK).
    p = b.ble.connect(identity=phone, auto_pair=False)
    requests = p.security_requests(timeout=2)
    known = att_error(lambda: p.read(0x1241))
    # Now it encrypts with its bond, as asked.
    p.encrypt(bond)
    paired = seen(b, "paired True")
    read = p.read(0x1241)
    # The CCCD it turned on before the restart is back: a notification without subscribing.
    enc = p.characteristic(0x1241)
    p.write(0x1246, b"notify")
    seen(b, "done notify")
    p._take(1)
    notified = p._notified.get(enc.handle)
    p.disconnect()
    seen(b, "paired False")
    unknown = b.ble.connect(auto_pair=False)
    unknown_requests = unknown.security_requests(timeout=1)
    unknown_read = att_error(lambda: unknown.read(0x1241))
    trace = b.trace(since=0)["data"]
# AuthReq 0x09: bonding, and LE Secure Connections, which the lab can do.
check("a known peer gets a Security Request on connecting", requests == [9], requests)
check("a known peer that has not encrypted: 0x0F", known == 0x0F, known)
check(
    "the bond survived the restart: encrypted with it",
    paired and read == b"secret",
    (paired, read),
)
check(
    "the trace: the LTK found by its EDIV",
    "BLE LTK ediv=0x%04x found" % bond.ediv in trace,
    trace[-800:],
)
check("no pairing on the reconnect", trace.count("BLE PAIR <- REQUEST") == 0, trace[-800:])
check(
    "the bonded peer's CCCD came back: notified without subscribing",
    notified == [b"enc"],
    (notified, p._notified),
)
check(
    "an unknown peer: no Security Request, 0x05",
    unknown_requests == [] and unknown_read == 0x05,
    (unknown_requests, unknown_read),
)

# No notification of an encrypted characteristic before the link is encrypted, CCCD or not.
with relaunch() as b:
    seen(b, "ready")
    p = b.ble.connect(identity=phone, auto_pair=False)
    enc = p.characteristic(0x1241)
    p.write(0x1246, b"notify")
    seen(b, "done notify")
    p._take(1)
    before = p._notified.pop(enc.handle, None)
    p.encrypt(bond)
    p.write(0x1246, b"notify")
    seen(b, "done notify")
    p._take(1)
    after = p._notified.pop(enc.handle, None)
check(
    "no notification before encryption, one after",
    before is None and after == [b"enc"],
    (before, after),
)

# The program changed its services: on the bonded reconnect Service Changed is indicated for
# every handle, and the old CCCDs are not put back.
with relaunch() as b:
    seen(b, "ready")
    p = b.ble.connect(bond=bond)
    sc = p.characteristic(0x2A05)
    p._request(b"\x12" + struct.pack("<HH", sc.cccd, 2), 0x13)
    time.sleep(1)
    p.disconnect()
    seen(b, "paired False")
MORE = SECURE.replace(
    "s = _bleio.Service(_bleio.UUID(0x1240))",
    'x = _bleio.Service(_bleio.UUID(0x1230))\nC.add_to_service(x, _bleio.UUID(0x1231), properties=C.READ, initial_value=b"x")\ns = _bleio.Service(_bleio.UUID(0x1240))',
)
with relaunch(MORE) as b:
    seen(b, "ready")
    p = b.ble.connect(bond=bond)
    p._take(1)
    indicated = dict(p._notified)
    enc = p.characteristic(0x1241)
    p.write(0x1246, b"notify")
    seen(b, "done notify")
    p._take(1)
    stale = p._notified.get(enc.handle)
check(
    "services changed: Service Changed 0x0001-0xFFFF indicated",
    indicated.get(sc.handle) == [bytes.fromhex("0100ffff")],
    indicated,
)
check("... and the old CCCDs not put back", stale is None, stale)

# erase_bonding(): the bonds of this identity go; the phone's next encryption gets Key Missing;
# it pairs again and a new bond is made. A phone that forgot pairs again: the bond replaced.
with relaunch() as b:
    seen(b, "ready")
    p = b.ble.connect(identity=phone, auto_pair=False)
    p.write(0x1246, b"erase")
    seen(b, "done erase")
    after_erase = b.ble.bonds()
    missing = pair_error(lambda: p.encrypt(bond))
    again = p.pair()
    after_again = b.ble.bonds()
    p.disconnect()
    seen(b, "paired False")
    p = b.ble.connect(identity=phone, auto_pair=False)
    forgot = p.pair()
    after_forgot = b.ble.bonds(keys=True)
    trace = b.trace(since=0)["data"]
check("erase_bonding(): no bond of this identity", after_erase == [], after_erase)
check("the trace says so", "BLE BOND erased 1" in trace, trace[-600:])
check("the phone's encryption then: Key Missing", missing == ("encrypt", 6), missing)
check(
    "... and the trace: LTK not found",
    "BLE ENCRYPT FAILED 0x06 key missing" in trace,
    trace[-600:],
)
check("it pairs again: a new bond", len(after_again) == 1 and again.ltk != bond.ltk, after_again)
check(
    "a phone that forgot pairs again: still one bond, the new key",
    len(after_forgot) == 1
    and after_forgot[0]["ltk"] == forgot.ltk.hex()
    and forgot.ltk != again.ltk,
    after_forgot,
)


def connect_from(b, address, timeout=5):
    """The phone connects from address once the program advertises again."""
    end = time.time() + timeout
    while True:
        try:
            return b.request(
                "POST",
                "/api/ble/connect",
                {"address": cpapi.address_text(address), "type": "random"},
            )
        except cpapi.ApiError:
            if time.time() > end:
                raise
            time.sleep(0.05)


# A phone bonded twice (once with its identity, once from an address without it) that pairs again
# on the second bond's link, giving its identity: one bond left, not two.
with launch(SECURE) as b:
    seen(b, "ready")
    phone = cpapi.Identity()
    p = b.ble.connect(identity=phone, auto_pair=False)
    p.pair()
    p.disconnect()
    seen(b, "paired False")
    rpa = phone.rpa()
    connect_from(b, rpa)
    p = cpapi.Peer(b, address=rpa, auto_pair=False)
    plain = p.pair()
    p.disconnect()
    seen(b, "paired False")
    connect_from(b, rpa)
    p = cpapi.Peer(b, address=rpa, identity=phone, bond=plain, auto_pair=False)
    p.pair()
    peers = [x["peer"] for x in b.ble.bonds()]
check(
    "a peer's two bonds become one when it pairs again with its identity",
    peers == [cpapi.address_text(phone.address)],
    peers,
)

# A ninth bond takes the place of the least recently used.
with launch(SECURE) as b:
    seen(b, "ready")
    phones = [cpapi.Identity() for _ in range(9)]
    for ph in phones:
        p = b.ble.connect(identity=ph, auto_pair=False)
        p.pair()
        p.disconnect()
        seen(b, "paired False")
    peers = [x["peer"] for x in b.ble.bonds()]
check(
    "nine phones: eight bonds, the first one's gone",
    len(peers) == 8
    and cpapi.address_text(phones[0].address) not in peers
    and all(cpapi.address_text(ph.address) in peers for ph in phones[1:]),
    peers,
)

# --ble-bonds moves the file (relative to the start directory, as --nvm).
other = os.path.join(T, "other.bonds")
for path in (other, BONDS):
    if os.path.exists(path):
        os.remove(path)
with relaunch(args=["--ble-bonds", "other.bonds"]) as b:
    seen(b, "ready")
    b.ble.connect(identity=cpapi.Identity(), pair=True)
check("--ble-bonds: the bonds in that file", os.path.exists(other) and not os.path.exists(BONDS))
if os.path.exists(other):
    os.remove(other)

# A controller with neither a public nor a static address of its own: the host's static address,
# made once, is kept with the bonds: the same on the next start.
NAME = 'import _bleio\n_bleio.adapter.enabled = True\nprint("address", bytes(_bleio.adapter.address.address_bytes).hex(), "!")\n'
fault = dict(HEADLESS, CIRCUITPY_BLE_VIRTUAL_FAULT="no-static-address")
with launch(NAME, env=fault) as b:
    seen(b, "address")
    first = b.console(since=0)["data"]
with relaunch(env=fault) as b:
    seen(b, "address")
    second = b.console(since=0)["data"]
addresses = [x.split("address ", 1)[1].split()[0] for x in (first, second) if "address " in x]
check(
    "no static address of its own: the same one on two starts",
    len(addresses) == 2 and addresses[0] == addresses[1],
    (first[-200:], second[-200:]),
)

# Connection.pair() as the peripheral: a Security Request; the phone pairs, or encrypts with its
# bond; SecurityError when the phone fails it, or ignores it for SMP's 30 s (fast time here).
with launch(SECURE) as b:
    seen(b, "ready")
    phone = cpapi.Identity()
    p = b.ble.connect(identity=phone, auto_pair=False)
    p.write(0x1246, b"pair")
    requests = p.security_requests(timeout=2)
    bond = p.pair()
    done = seen(b, "done pair True False None")
    p.disconnect()
    seen(b, "paired False")
    p = b.ble.connect(identity=phone, auto_pair=False)
    p.security_requests(timeout=1)
    p.write(0x1246, b"pair")
    again = p.security_requests(timeout=2)
    p.encrypt(bond)
    reencrypted = seen(b, "done pair True")
    p.write(0x1246, b"confirm")
    confirm = seen(b, "raised confirm BluetoothError No pairing in progress")
    p.disconnect()
    seen(b, "paired False")
    p = b.ble.connect(auto_pair=False)
    p.write(0x1246, b"pair")
    p.security_requests(timeout=2)
    pair_error(lambda: p.pair(tamper="confirm"))
    tampered = seen(b, "raised pair SecurityError Pairing failed: confirm value failed (0x04)")
    p.disconnect()
    seen(b, "paired False")
    p = b.ble.connect(auto_pair=False, identity=cpapi.Identity())
    p.write(0x1246, b"pairnb")
    nb_requests = p.security_requests(timeout=2)
    nb = p.pair()
    nb_done = seen(b, "done pairnb True")
    bonds = b.ble.bonds()
    out = b.console(since=0)["data"]
check("pair(): a Security Request asking for a bond, with SC", requests == [9], requests)
check("pair(): the phone pairs, pair() returns paired, not authenticated", done, out[-400:])
check(
    "pair() on a bonded phone: it only encrypts", again == [9] and reencrypted, (again, out[-300:])
)
check("confirm_pairing(): BluetoothError, nothing pending", confirm, out[-300:])
check("pair() and a wrong confirm value: SecurityError", tampered, out[-300:])
check(
    "pair(bond=False): a request with no bond, encrypted, nothing stored",
    nb_requests == [8] and nb_done and nb.ltk is None and len(bonds) == 1,
    (nb_requests, vars(nb), bonds),
)

with launch(SECURE, fast_time=True) as b:
    seen(b, "ready")
    p = b.ble.connect(auto_pair=False)
    p.write(0x1246, b"pair")
    timed_out = seen(b, "raised pair SecurityError Pairing timed out", 20)
    out = b.console(since=0)["data"]
check(
    "pair() and a phone that ignores it: SecurityError after the SMP timeout",
    timed_out,
    out[-300:],
)

# LE Secure Connections, Just Works (Vol 3 Part H 2.3.5.6.2): Windows' Pairing Request (04 00 2d
# 10 0e 0f) is answered with SC and no EncKey; the LTK, which both sides compute, is never sent.
# The bond is found again by the peer's address (EDIV and Rand 0) after a restart, from a new
# resolvable private address.
SC_TRACE = [
    "BLE PAIR <- REQUEST io=keyboard-display bond mitm sc key=16",
    "BLE PAIR -> RESPONSE io=none bond sc key=16",
    "BLE PAIR <- PUBLIC_KEY",
    "BLE PAIR -> PUBLIC_KEY",
    "BLE PAIR -> CONFIRM",
    "BLE PAIR <- RANDOM",
    "BLE PAIR -> RANDOM",
    "BLE PAIR <- DHKEY_CHECK",
    "BLE PAIR -> DHKEY_CHECK",
    "BLE ENCRYPTED key=16",
    "BLE PAIR -> IDENTITY_INFORMATION",
    "BLE PAIR <- IDENTITY_INFORMATION",
    "BLE BOND saved identity",
]
with launch(SECURE) as b:
    seen(b, "ready")
    phone = cpapi.Identity()
    p = b.ble.connect(identity=phone, auto_pair=False, sc=True)
    sc_bond = p.pair()
    prsp = p.last_response.hex()
    paired = seen(b, "paired True")
    state = b.ble.state()
    bonds = b.ble.bonds(keys=True)
    trace = b.trace(since=0)["data"]
    read = p.read(0x1241)
    p.subscribe(0x1241)
    time.sleep(1)
    p.disconnect()
    seen(b, "paired False")
    # A phone with a legacy bond, in the same store.
    old_phone = cpapi.Identity()
    p = b.ble.connect(identity=old_phone, auto_pair=False)
    legacy_bond = p.pair()
    p.disconnect()
    seen(b, "paired False")
check(
    "SC: Windows' Pairing Request answered with SC, Just Works, no EncKey",
    prsp == "02030009100202",
    prsp,
)
check(
    "SC: the phone's bond: the LTK, EDIV and Rand 0, the program's IRK and identity",
    paired
    and sc_bond.sc
    and sc_bond.ltk is not None
    and sc_bond.ltk != bytes(16)
    and (sc_bond.ediv, sc_bond.rand) == (0, bytes(8))
    and sc_bond.irk is not None
    and sc_bond.identity == state["address"]
    and sc_bond.phone is phone,
    vars(sc_bond),
)
check(
    "SC: the program's bond: secure_connections, the same LTK",
    len(bonds) == 1
    and bonds[0]["secure_connections"]
    and bonds[0]["ltk"] == sc_bond.ltk.hex()
    and bonds[0]["ediv"] == 0
    and bonds[0]["peer"] == cpapi.address_text(phone.address),
    bonds,
)
check(
    "SC: the trace, in order, no Encryption Information",
    in_order(trace, SC_TRACE) is True and "ENCRYPTION_INFORMATION" not in trace,
    (in_order(trace, SC_TRACE), trace[-1500:]),
)
check("SC: the trace shows no key", sc_bond.ltk.hex() not in trace.replace(" ", ""), trace[-800:])
check("SC: an ENCRYPT_NO_MITM read", read == b"secret", read)

with relaunch() as b:
    seen(b, "ready")
    p = b.ble.connect(identity=phone, auto_pair=False)
    requests = p.security_requests(timeout=2)
    p.encrypt(sc_bond)
    paired = seen(b, "paired True")
    read = p.read(0x1241)
    enc = p.characteristic(0x1241)
    p.write(0x1246, b"notify")
    seen(b, "done notify")
    p._take(1)
    notified = p._notified.get(enc.handle)
    p.disconnect()
    seen(b, "paired False")
    # EDIV and Rand 0 find SC bonds only: a legacy bond's key so is missing, as a stranger's.
    p = b.ble.connect(identity=old_phone, auto_pair=False)
    legacy_zero = pair_error(lambda: p._encrypt(legacy_bond.ltk, 0, bytes(8)))
    p.disconnect()
    seen(b, "paired False")
    p = b.ble.connect(identity=cpapi.Identity(), auto_pair=False)
    stranger = pair_error(lambda: p._encrypt(os.urandom(16), 0, bytes(8)))
    trace = b.trace(since=0)["data"]
check("SC bond after a restart: a Security Request", requests == [9], requests)
check(
    "... encrypted with it from a new address, found by the peer's identity",
    paired and read == b"secret" and "BLE LTK ediv=0x0000 found" in trace,
    (paired, read, trace[-800:]),
)
check("... its CCCD back: notified without subscribing", notified == [b"enc"], notified)
check("a legacy bond's LTK with EDIV 0: Key Missing", legacy_zero == ("encrypt", 6), legacy_zero)
check("a stranger's key with EDIV 0: Key Missing", stranger == ("encrypt", 6), stranger)

# SC that fails: a wrong DHKey check, a public key off the curve (0x0B DHKey Check Failed both);
# SC without a bond: encrypted, nothing kept.
with launch(SECURE) as b:
    seen(b, "ready")
    p = b.ble.connect(auto_pair=False, sc=True)
    bad_check = pair_error(lambda: p.pair(tamper="dhkey"))
    after_check = b.ble.bonds()
    bad_key = pair_error(lambda: p.pair(tamper="key"))
    nb = p.pair(bond=False)
    encrypted = p.encrypted
    bonds = b.ble.bonds()
    trace = b.trace(since=0)["data"]
check(
    "SC: a wrong DHKey check: Pairing Failed 0x0B, no bond",
    bad_check == ("failed", 0x0B) and after_check == [],
    (bad_check, after_check),
)
check("... the trace says why", "BLE PAIR FAILED 0x0b DHKey check failed" in trace, trace[-600:])
check("SC: a public key off the curve: 0x0B", bad_key == ("failed", 0x0B), bad_key)
check(
    "SC without a bond: encrypted, no keys, nothing stored",
    nb.sc and encrypted and nb.ltk is None and bonds == [],
    (vars(nb), encrypted, bonds),
)

# The 65-byte public keys in 27-byte ACL packets.
with launch(SECURE, env=dict(HEADLESS, CIRCUITPY_BLE_VIRTUAL_FAULT="small-buffers")) as b:
    seen(b, "ready")
    p = b.ble.connect(identity=cpapi.Identity(), auto_pair=False, sc=True)
    small = pair_error(p.pair)
    read = att_error(lambda: p.read(0x1241))
check(
    "SC in 27-byte ACL packets",
    small[0] == "returned" and small[1].sc and read == ("returned", b"secret"),
    (small, read),
)

# A port without P-256 (the lab's no-sc fault): Windows' request answered LE Legacy, which pairs;
# pair()'s Security Request asks for no SC.
with launch(SECURE, env=dict(HEADLESS, CIRCUITPY_BLE_VIRTUAL_FAULT="no-sc")) as b:
    seen(b, "ready")
    p = b.ble.connect(identity=cpapi.Identity(), auto_pair=False, sc=True)
    p.write(0x1246, b"pair")
    requests = p.security_requests(timeout=2)
    legacy = p.pair()
    prsp = p.last_response.hex()
    done = seen(b, "done pair True")
    read = p.read(0x1241)
check(
    "no P-256: Windows' request answered LE Legacy, and pairs",
    prsp == "02030001100203" and not legacy.sc and legacy.ediv != 0 and done and read == b"secret",
    (prsp, vars(legacy), done, read),
)
check("no P-256: pair()'s Security Request without SC", requests == [1], requests)

# --ble off: the phone's endpoints answer 409, the bond store is there.
with launch('print("up")\n', args=["--ble", "off"]) as b:
    seen(b, "up")
    answers = []
    for method, path, body in (
        ("GET", "/api/ble/smp", None),
        ("POST", "/api/ble/smp", "0b01"),
        ("POST", "/api/ble/encrypt", {"ltk": "00" * 16, "ediv": 1, "rand": "00" * 8}),
    ):
        try:
            b.request(method, path, body)
            answers.append(200)
        except cpapi.ApiError as e:
            answers.append(e.status)
    bonds = b.ble.bonds()
check("--ble off: the phone's SMP endpoints answer 409", answers == [409, 409, 409], answers)
check("--ble off: /api/ble/bonds answers", bonds == [], bonds)

# A BLE keyboard (adafruit_ble's HIDService, ENCRYPT_NO_MITM): the phone pairs as it reads the
# report map, gets key reports, and after a reconnect the next ones without subscribing again.
LIB = os.environ.get("CIRCUITPY_LIB")
HID = """
import time
from adafruit_ble import BLERadio
from adafruit_ble.advertising.standard import ProvideServicesAdvertisement
from adafruit_ble.services.standard.hid import HIDService
hid = HIDService()
ble = BLERadio()
adv = ProvideServicesAdvertisement(hid)
ble.start_advertising(adv)
print("advertising")
keyboard = hid.devices[0]
n, was = 0, False
while True:
    if ble.connected != was:
        was = ble.connected
        print("connected" if was else "disconnected")
        if not was:
            ble.start_advertising(adv)
    if was:
        n += 1
        keyboard.send_report(bytes([0, 0, 4 + n % 26, 0, 0, 0, 0, 0]))
    time.sleep(0.1)
"""
libs = {}
if LIB and os.path.isdir(os.path.join(LIB, "adafruit_ble")):
    for root, _, names in os.walk(os.path.join(LIB, "adafruit_ble")):
        for name in names:
            path = os.path.join(root, name)
            libs["lib/" + os.path.relpath(path, LIB).replace(os.sep, "/")] = open(
                path, "rb"
            ).read()
if not libs:
    print("SKIP HID keyboard: set CIRCUITPY_LIB to a lib with adafruit_ble")
else:
    with launch(HID, files=libs) as b:
        seen(b, "advertising", 15)
        phone = cpapi.Identity()
        p = b.ble.connect(identity=phone)
        report_map = p.read(0x2A4B)
        # The keyboard's input report: the first report with notifications.
        reports = [
            c for s in p.services() for c in s.characteristics if c.uuid == cpapi.uuid(0x2A4D)
        ]
        report = next(c for c in reports if c.cccd is not None)
        p._request(b"\x12" + struct.pack("<HH", report.cccd, 1), 0x13)
        p._take(1)
        keys = p._notified.pop(report.handle, [])
        p.disconnect()
        seen(b, "disconnected")
        p = b.ble.connect(bond=p.bond)
        p._take(1)
        later = p._notified.get(report.handle, [])
    check("HID: the report map read after pairing", len(report_map) > 20, report_map)
    check("HID: key reports", len(keys) > 0 and all(len(k) == 8 for k in keys), keys)
    check("HID: after a reconnect, reports without subscribing again", len(later) > 0, later)

print("DONE")
