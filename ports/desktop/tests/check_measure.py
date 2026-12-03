"""tools/measure.py and the measuring build: python3 check_measure.py DIRECTORY_OF_THE_PROGRAMS"""

import os, sys, tempfile

T = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [T, os.path.join(T, "..", "tools")]
import measure

PROGRAMS = sys.argv[1]
PROFILES = os.path.join(T, "..", "boards", "profiles")


failed = []


def check(name, ok, detail=""):
    if not ok:
        failed.append(name)
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else "  " + str(detail)[-500:]))


probe = """import os
out = {"code": len(open("/code.py").read()) > 0, "top": sorted(os.listdir("/")), "lib": sorted(os.listdir("/measure_lib/pkg")), "big": None}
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
    for board in ("pybadge", "circuitplayground_express", "adafruit_fruit_jam"):
        lab = measure.Lab(os.path.join(PROFILES, board + ".json"), [PROGRAMS])
        r = lab.run(probe, {"pkg/a_rather_long_file_name.bin": big, "pkg/x.mpy": big})
        check(
            board + ": files on the image",
            r and r["lib"] == ["a_rather_long_file_name.bin", "x.mpy"] and "code.py" in r["top"],
            r,
        )
        check(
            board + ": a file of several clusters",
            r and r["big"] == (5000, sum(content) & 0xFFFF),
            r,
        )
        # A name the board has costs nothing; one it lacks takes RAM.
        names = lab.run(
            "import gc\ngc.collect()\na = gc.mem_alloc()\nx = [getattr(gc, 'mem_free', 0)]\nprint('@@R', repr({'n': a}))\nprint('@@END')\n",
            {},
        )
        check(board + ": runs", names and names["n"] > 0, names)
sys.exit(1 if failed else 0)
