"""tools/measure.py and the measuring build: python3 check_measure.py DIRECTORY_OF_THE_PROGRAMS"""

import os, sys, tempfile

T = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [T, os.path.join(T, "..", "tools")]
import measure

PROGRAMS = sys.argv[1]
PROFILES = os.path.join(T, "..", "boards", "profiles")
# Modules as mpy-cross writes them, and the bytes of RAM importing each takes of its own. After a
# change of the core's data structures or the .mpy format, compare with a board before updating.
MODULES = {
    "zq_empty": (
        "4306001f0200167a715f656d7074792e7079000f280002015163",
        {
            "circuitplayground_express": 112,
            "pybadge": 114,
            "adafruit_fruit_jam": 166,
            "adafruit_feather_esp32s3_tft": 166,
        },
    ),
    "zq_meth": (
        "4306001f0b00147a715f6d6574682e7079000f065a714400067a716d00067a7170002f2d351070726f70657274790082"
        "13067a71610074100201543200100234021602516301815c080602284411051606100216073200160311083201340116"
        "04516302601a0803090a40b1228768f263400908040960408563",
        {
            "circuitplayground_express": 370,
            "pybadge": 376,
            "adafruit_fruit_jam": 381,
            "adafruit_feather_esp32s3_tft": 381,
        },
    ),
    "zq_names": (
        "4306001f0500167a715f6e616d65732e7079000f1e7a716e616d655f6f6e655f61616161001e7a716e616d655f74776f"
        "5f62626262001e7a716e616d655f74687265655f636300810000060123238116028216038316045163",
        {
            "circuitplayground_express": 207,
            "pybadge": 212,
            "adafruit_fruit_jam": 216,
            "adafruit_feather_esp32s3_tft": 216,
        },
    ),
    "zq_const": (
        "4306001f0402167a715f636f6e73742e7079000f065a514200065a515400062830313233343536373839303132333435"
        "363738393031323334353637383930313233343536373839000a050701310701320701330803312e3505317a71206c6f"
        "6e6720737472696e672077697468207370616365732c206e6f742061206e616d65203031323334353637383900700004"
        "012423001602230116035163",
        {
            "circuitplayground_express": 322,
            "pybadge": 326,
            "adafruit_fruit_jam": 258,
            "adafruit_feather_esp32s3_tft": 258,
        },
    ),
}
failed = []


def check(name, ok, detail=""):
    if not ok:
        failed.append(name)
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else "  " + str(detail)[-500:]))


probe = """import os
out = {"top": sorted(os.listdir("/measure_lib")), "lib": sorted(os.listdir("/measure_lib/pkg")), "big": None}
data = open("/measure_lib/pkg/a_rather_long_file_name.bin", "rb").read()
out["big"] = (len(data), sum(data) & 0xffff)
print("@@R", repr(out))
print("@@END")
"""
with tempfile.TemporaryDirectory() as d:
    big = os.path.join(d, "big")
    content = bytes(k * 7 & 0xFF for k in range(5000))
    with open(big, "wb") as fh:
        fh.write(content)
    for name, (code, _) in MODULES.items():
        with open(os.path.join(d, name + ".mpy"), "wb") as fh:
            fh.write(bytes.fromhex(code))
    libraries = measure.Libraries([d])
    for board in MODULES["zq_empty"][1]:
        lab = measure.Lab(os.path.join(PROFILES, board + ".json"), [PROGRAMS])
        r = lab.run(probe, {"pkg/a_rather_long_file_name.bin": big, "pkg/x.mpy": big})
        check(
            board + ": files on the image",
            r and r["lib"] == ["a_rather_long_file_name.bin", "x.mpy"] and "probe.py" in r["top"],
            r,
        )
        check(
            board + ": a file of several clusters",
            r and r["big"] == (5000, sum(content) & 0xFFFF),
            r,
        )
        for name, (_, cost) in MODULES.items():
            # The same with other numbers of names in the program.
            own = []
            for k in (0, 3, 40):
                fill = "".join("zqfill%02d = 0\n" % i for i in range(k))
                p = fill + measure.PROBE % {"lib": measure.LIB, "deps": "", "module": name}
                r = lab.run(p, libraries.files(name))
                own.append(r and r["own"])
            check(f"{board}: {name}", set(own) == {cost[board]}, (own, cost[board]))
            r = measure.measure(lab, libraries, name, parts=True)[1]
            check(
                f"{board}: the parts of {name}",
                r and r.get("parts") and sum(n for _, _, n in r["parts"]) == r["kept"],
                r,
            )
sys.exit(1 if failed else 0)
