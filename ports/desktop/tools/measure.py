"""How much RAM importing a library takes on a board.

    python3 measure.py adafruit_scd30 --lib bundle/lib --board pybadge
    python3 measure.py adafruit_scd30 --lib bundle/lib --device L:

--board measures in the Lab's 32-bit measuring program with a board's profile (csnug profile),
no board needed. --device runs the same code on a connected board. Standard library only;
--device also needs pyserial.
"""

import argparse
import ast
import json
import os
import re
import shutil
import signal
import struct
import subprocess
import sys
import tempfile
import threading
import time

import measure_parts

HERE = os.path.dirname(os.path.abspath(__file__))
LIB = "measure_lib"
CODE = LIB + "/probe.py"

# The measuring build tells what the variables and modules hold (mem_alloc(2)) and the table of names
# (0: what it holds, 1: what its names need); own leaves the table's growth in steps out. A board has
# neither: there the import runs deeper on the stack than the readings, whose calls overwrite what it
# left there, for the collector takes stale values for pointers.
PROBE = """import gc, sys
sys.path.insert(0, "/%(lib)s")
%(deps)s
def w(n):
    if n:
        w(n - 1)
def settle():
    best = gc.mem_alloc()
    still = 0
    n = 0
    while still < 3 and n < 12:
        w(n %% 7)
        gc.collect()
        v = gc.mem_alloc()
        if v < best:
            best = v
            still = 0
        else:
            still += 1
        n += 1
    return best
def deep(n):
    if n:
        deep(n - 1)
    else:
        import %(module)s
names = True
try:
    gc.mem_alloc(0)
except TypeError:
    names = False
before = set(sys.modules)
err = None
a0 = a1 = t0 = t1 = e0 = e1 = 0
a0 = settle()
if names:
    a0 = gc.mem_alloc(3)
    t0 = gc.mem_alloc(0)
    e0 = gc.mem_alloc(1)
try:
    deep(2)
except BaseException as e:
    err = "%%s: %%s" %% (type(e).__name__, e)
a1 = settle()
if names:
    a1 = gc.mem_alloc(3)
    t1 = gc.mem_alloc(0)
    e1 = gc.mem_alloc(1)
print("@@R", repr({"kept": a1 - a0, "own": a1 - a0 - (t1 - t0) + (e1 - e0) if names else None, "err": err, "free": gc.mem_free(), "new": [m for m in sys.modules if m not in before]}))
print("@@END")
"""


# ---- a FAT16 disk image ----


def fat_image(files, sectors=16384):
    """The bytes of a FAT16 image holding files ({path: bytes}), each in one run of clusters."""
    reserved, fat_count, root_entries, sector = 1, 2, 512, 512
    root_sectors = root_entries * 32 // sector
    fat_sectors = (sectors * 2) // sector + 1
    data_start = reserved + fat_count * fat_sectors + root_sectors
    fat = [0xFFF8, 0xFFFF]
    data = bytearray()

    def store(content):
        """The first cluster of content, 0 for nothing."""
        if not content:
            return 0
        first = len(fat)
        n = (len(content) + sector - 1) // sector
        fat.extend(list(range(first + 1, first + n)) + [0xFFFF])
        data.extend(content.ljust(n * sector, b"\0"))
        return first

    def entry(short, attr, cluster, size):
        return short + struct.pack(
            "<BBBHHHHHHHI", attr, 0, 0, 0, 0x21, 0x21, 0, 0, 0x21, cluster, size
        )

    serial = [0]

    def named(name, attr, cluster, size):
        """The long-name entries and the short one."""
        serial[0] += 1
        short = b"F%07d   " % serial[0]
        check = 0
        for c in short:
            check = ((check >> 1) | ((check & 1) << 7)) + c & 0xFF
        u = name.encode("utf-16-le")
        count = len(u) // 26 + (len(u) % 26 > 0)
        if len(u) < count * 26:
            u += b"\0\0"
        u = u.ljust(count * 26, b"\xff")
        out = b""
        for k in range(count, 0, -1):
            part = u[(k - 1) * 26 : k * 26]
            out += (
                bytes([k | (0x40 if k == count else 0)])
                + part[:10]
                + b"\x0f\0"
                + bytes([check])
                + part[10:22]
                + b"\0\0"
                + part[22:]
            )
        return out + entry(short, attr, cluster, size)

    tree = {}
    for path, content in files.items():
        node = tree
        parts = path.split("/")
        for p in parts[:-1]:
            node = node.setdefault(p, {})
        node[parts[-1]] = content

    def directory(node, parent, top):
        # A directory's cluster is needed for its ".." children, so it takes its place first.
        rows = []
        if not top:
            size = 64 + sum(32 * (2 + len(n) // 13) for n in node)
            cluster = store(b"\1" * max(size, 1))
            rows.append(entry(b".          ", 0x10, cluster, 0))
            rows.append(entry(b"..         ", 0x10, parent, 0))
        else:
            cluster = 0
        for name, child in node.items():
            if isinstance(child, dict):
                rows.append(named(name, 0x10, directory(child, cluster, False), 0))
            else:
                rows.append(named(name, 0x20, store(child), len(child)))
        table = b"".join(rows)
        if top:
            return table
        at = (cluster - 2) * sector
        end = at
        c = cluster
        while c != 0xFFFF:
            end += sector
            c = fat[c]
        data[at:end] = table.ljust(end - at, b"\0")
        return cluster

    root = entry(b"CIRCUITPY  ", 0x08, 0, 0) + directory(tree, 0, True)
    if len(root) > root_entries * 32 or data_start + len(data) // sector > sectors:
        raise ValueError("the files do not fit in the image")
    boot = bytearray(sector)
    boot[0:3] = b"\xeb\x3c\x90"
    boot[3:11] = b"MSDOS5.0"
    struct.pack_into(
        "<HBHBHHBHHHII",
        boot,
        11,
        sector,
        1,
        reserved,
        fat_count,
        root_entries,
        sectors,
        0xF8,
        fat_sectors,
        32,
        64,
        0,
        0,
    )
    struct.pack_into(
        "<BBBI11s8s", boot, 36, 0x80, 0, 0x29, 0x4C414221, b"CIRCUITPY  ", b"FAT16   "
    )
    boot[510:512] = b"\x55\xaa"
    table = struct.pack("<%dH" % len(fat), *fat).ljust(fat_sectors * sector, b"\0")
    image = (
        bytes(boot) + table * fat_count + root.ljust(root_sectors * sector, b"\0") + bytes(data)
    )
    return image.ljust(sectors * sector, b"\0")


# ---- libraries ----


class Libraries:
    """Finds .mpy modules and packages in library directories."""

    def __init__(self, dirs):
        self.dirs = dirs

    def files(self, module):
        """{path in lib: host path} of a top-level module, or None."""
        top = module.split(".")[0]
        for d in self.dirs:
            p = os.path.join(d, top + ".mpy")
            if os.path.isfile(p):
                return {top + ".mpy": p}
            p = os.path.join(d, top)
            if os.path.isdir(p):
                out = {}
                for root, _, names in os.walk(p):
                    for n in names:
                        if n.endswith(".mpy"):
                            host = os.path.join(root, n)
                            out[os.path.relpath(host, d).replace(os.sep, "/")] = host
                return out or None
            if os.path.isfile(os.path.join(d, top + ".py")):
                raise SystemExit(
                    f"{top}.py: compile it with mpy-cross first, a board takes more RAM for a .py file"
                )
        return None


# ---- where the probe runs ----


def parse(text):
    """The probe's result in console output, or None."""
    for line in text.splitlines():
        m = re.search(r"@@R (\{.*\})", line)
        if m:
            return ast.literal_eval(m.group(1))
    return None


class Lab:
    """The measuring program with a board's profile."""

    def __init__(self, profile, programs):
        with open(profile, encoding="utf-8") as fh:
            self.profile = json.load(fh)
        if self.profile.get("format") != 1:
            raise SystemExit(f"{profile}: not a profile this program knows")
        kind = "circuitpython-measure" + ("" if self.profile["qstr_hashes"] else "-samd21")
        exe = kind + (".exe" if sys.platform == "win32" else "")
        self.program = next(
            (p for p in (os.path.join(d, exe) for d in programs) if os.path.isfile(p)), None
        )
        if self.program is None:
            raise SystemExit(f"{exe} not found in: " + ", ".join(programs))
        self.name = f"{self.profile['board'] or os.path.basename(profile)} ({self.profile['version']}), in the Lab"

    def run(self, probe, files, parts=False):
        self.failure = None
        content = {CODE: probe.encode()}
        if self.profile["mpy_code"] == "ram":
            content["settings.toml"] = b"CIRCUITPY_STORAGE_MAP_FILE = false\n"
        for rel, host in files.items():
            with open(host, "rb") as fh:
                content[f"{LIB}/{rel}"] = fh.read()
        with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
            image, names = os.path.join(d, "drive.img"), os.path.join(d, "names")
            with open(image, "wb") as fh:
                fh.write(fat_image(content))
            with open(names, "wb") as fh:
                fh.write(
                    b"".join(
                        n + b"\0" for n in sorted(x.encode("utf-8") for x in self.profile["names"])
                    )
                )
            env = dict(
                os.environ,
                SDL_VIDEODRIVER="dummy",
                SDL_AUDIODRIVER="dummy",
                CIRCUITPY_MEASURE_NAMES=names,
            )
            listing = os.path.join(d, "list")
            if parts:
                env["CIRCUITPY_MEASURE_LIST"] = listing
            p = subprocess.Popen(
                [self.program, "--drive", image, "--code", CODE],
                stdin=subprocess.PIPE,
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                env=env,
            )
            out = []

            def reader():
                while True:
                    c = p.stdout.read1(65536)
                    if not c:
                        return
                    out.append(c)

            t = threading.Thread(target=reader, daemon=True)
            t.start()
            end = time.time() + 20
            while time.time() < end and b"@@END" not in b"".join(out) and p.poll() is None:
                time.sleep(0.02)
            code = p.poll()
            p.kill()
            p.wait()
            t.join(2)
            text = b"".join(out).decode("utf-8", "replace")
            result = parse(text)
            if result is None:
                how = "ran out of time (20 s)" if code is None else f"exited with code {code}"
                tail = "\n".join(text.strip().splitlines()[-10:])
                self.failure = f"{self.program} {how}" + (
                    f", its output ends:\n{tail}" if tail else ", with no output"
                )
            if parts and result and os.path.exists(listing):
                with open(listing, encoding="utf-8", errors="replace") as fh:
                    before, after = measure_parts.snapshots(fh.read())
                mods = set(result["new"])
                rows = measure_parts.parts(before, after, mods)
                result["parts"] = measure_parts.split_names(before, after, rows)
                result["imported_by"] = measure_parts.importers(after, mods)
            return result


class Device:
    """A board's CIRCUITPY drive and serial port. The probe and the libraries go in a directory of
    their own and run once; code.py is not touched, and a reset runs it as before."""

    def __init__(self, drive, port):
        self.drive = drive if not re.fullmatch(r"[A-Za-z]:", drive) else drive + "\\"
        self.lib = os.path.join(self.drive, LIB)
        self.probe = os.path.join(self.drive, *CODE.split("/"))
        try:
            with open(
                os.path.join(self.drive, "boot_out.txt"), encoding="utf-8", errors="replace"
            ) as fh:
                first = fh.readline().strip()
        except OSError:
            raise SystemExit(f"{drive}: no boot_out.txt, not a CircuitPython board's drive")
        self.port = port or self._find_port()
        if not self.port:
            raise SystemExit("which serial port? (--port)")
        self.name = first.replace("Adafruit CircuitPython ", "") + ", on the board"
        self.written = []
        if os.path.exists(self.probe):
            print("removing what a run that did not finish left", file=sys.stderr)
            shutil.rmtree(self.lib)
        elif os.path.exists(self.lib):
            raise SystemExit(f"{self.lib} is there already; it is not this program's")

    def _find_port(self):
        """The port whose USB serial number the board's boot_out.txt has as UID."""
        import serial.tools.list_ports

        with open(
            os.path.join(self.drive, "boot_out.txt"), encoding="utf-8", errors="replace"
        ) as fh:
            m = re.search(r"UID:(\w+)", fh.read())
        ports = [
            p
            for p in serial.tools.list_ports.comports()
            if m and p.serial_number and p.serial_number.upper() == m.group(1).upper()
        ]
        # The console's interface comes before the data one.
        ports.sort(key=lambda p: (p.location or "").rsplit(".", 1)[-1])
        ports.sort(key=lambda p: bool(p.location))
        return ports[0].device if ports else None

    def __enter__(self):
        self._sigterm = signal.signal(signal.SIGTERM, lambda *a: sys.exit(1))
        return self

    def __exit__(self, *exc):
        self._clear()
        signal.signal(signal.SIGTERM, self._sigterm)

    def _clear(self):
        """Removes the files this run wrote, and the directories they leave empty."""
        dirs = set()
        for p in self.written:
            if os.path.exists(p):
                os.remove(p)
            while p != self.lib:
                p = os.path.dirname(p)
                dirs.add(p)
        for d in sorted(dirs, key=len, reverse=True):
            if os.path.isdir(d) and not os.listdir(d):
                os.rmdir(d)
        self.written = []

    def run(self, probe, files):
        import serial

        for _ in range(4):  # now and then a run comes back empty
            with serial.Serial(self.port, 115200, timeout=0.2) as s:
                s.write(b"\x03")
                time.sleep(0.4)
                s.write(b"\x03\r")  # the REPL, where autoreload waits
                time.sleep(0.6)
                self._clear()
                os.makedirs(self.lib, exist_ok=True)
                # The probe first: it marks the directory as this program's.
                self._write(self.probe, probe.encode())
                for rel, host in files.items():
                    p = os.path.join(self.lib, *rel.split("/"))
                    os.makedirs(os.path.dirname(p), exist_ok=True)
                    with open(host, "rb") as fh:
                        self._write(p, fh.read())
                time.sleep(0.5)
                # Kept in RAM and for one run: a reset or the next run goes back to code.py.
                s.write(
                    b"import supervisor\r"
                    b"supervisor.set_next_code_file('/%s', sticky_on_reload=True)\r"
                    % CODE.encode()
                )
                time.sleep(0.5)
                s.reset_input_buffer()
                s.write(b"\x04")
                out, end = b"", time.time() + 30
                while time.time() < end and b"@@END" not in out:
                    out += s.read(4096)
            result = parse(out.decode("utf-8", "replace"))
            if result:
                return result
        return None

    def _write(self, path, content):
        self.written.append(path)
        with open(path, "wb") as fh:
            fh.write(content)
            fh.flush()
            os.fsync(fh.fileno())


# ---- measuring ----


def measure(where, libraries, module, parts=False):
    """(result of a plain import, result with the dependencies imported first, library files)."""
    files = libraries.files(module)
    if files is None:
        raise SystemExit(f"{module}.mpy not found in: " + ", ".join(libraries.dirs))
    files = dict(files)

    def run(deps, *more):
        r = where.run(
            PROBE % {"lib": LIB, "deps": "\n".join("import " + d for d in deps), "module": module},
            files,
            *more,
        )
        if r is None:
            why = getattr(where, "failure", None)
            raise SystemExit(
                f"{module}: the program printed no result" + (f"; {why}" if why else "")
            )
        return r

    while True:
        first = run([], *([True] if parts else []))
        m = re.search(r"no module named '([\w.]+)'", first["err"] or "")
        more = libraries.files(m.group(1)) if m else None
        if not more or set(more) <= set(files):
            break
        files.update(more)
    if first["err"]:
        return first, None, files
    top = module.split(".")[0]
    deps = [m for m in first["new"] if m.split(".")[0] != top]
    return first, run(deps, *([True] if parts else [])) if deps or parts else first, files


def main(argv=None):
    ap = argparse.ArgumentParser(prog="measure.py", description=__doc__.split("\n")[0])
    ap.add_argument("module", nargs="+")
    ap.add_argument(
        "--lib",
        action="append",
        default=[],
        metavar="DIR",
        help="a directory of .mpy libraries (a bundle's lib); may be repeated",
    )
    to = ap.add_mutually_exclusive_group(required=True)
    to.add_argument("--board", help="a profile's name or file: measure in the Lab")
    to.add_argument("--device", metavar="DRIVE", help="a connected board's CIRCUITPY drive")
    ap.add_argument(
        "--port", help="the board's serial port (default: found by its USB serial number)"
    )
    ap.add_argument(
        "--programs",
        action="append",
        default=[],
        metavar="DIR",
        help="where the measuring programs are (default: beside this file)",
    )
    ap.add_argument(
        "--parts", action="store_true", help="what each class and function takes (--board only)"
    )
    ap.add_argument("--html", metavar="FILE", help="the same as a page with a map, for one module")
    ap.add_argument("--json", action="store_true")
    a = ap.parse_args(argv)
    parts = a.parts or a.html is not None
    if parts and a.device:
        ap.error("--parts and --html need --board")
    if a.html and len(a.module) != 1:
        ap.error("--html is for one module")
    libraries = Libraries(a.lib or ["lib", "."])
    if a.board:
        profile = a.board
        if not os.path.isfile(profile):
            dirs = [os.path.join(HERE, "profiles"), os.path.join(HERE, "..", "boards", "profiles")]
            profile = next(
                (
                    p
                    for p in (os.path.join(d, a.board + ".json") for d in dirs)
                    if os.path.isfile(p)
                ),
                None,
            )
            if profile is None:
                known = sorted(
                    {
                        f.removesuffix(".json")
                        for d in dirs
                        if os.path.isdir(d)
                        for f in os.listdir(d)
                        if f.endswith(".json")
                    }
                )
                raise SystemExit(f"no profile named {a.board}; boards: {', '.join(known)}")
        where = Lab(profile, a.programs or [HERE])
        rows = [(m, *measure(where, libraries, m, parts)) for m in a.module]
    else:
        with Device(a.device, a.port) as where:
            rows = [(m, *measure(where, libraries, m)) for m in a.module]
    if a.board:
        frozen = {x.split("/")[0].removesuffix(".py") for x in where.profile["frozen"]}
        for m, f, _, _ in rows:
            tops = {m.split(".")[0]} | {x.split(".")[0] for x in f["new"]}
            missing = re.search(r"no module named '(\w+)", f["err"] or "")
            if missing:
                tops.add(missing.group(1))
            for x in sorted(tops & frozen):
                print(
                    f"warning: {x} is in this board's firmware, where it takes less RAM than from a file",
                    file=sys.stderr,
                )
    if a.json:
        print(
            json.dumps(
                {
                    "where": where.name,
                    "modules": [
                        {
                            "module": m,
                            "with_imports": f["kept"],
                            "here": o["kept"] if o else None,
                            "own": o["own"] if o else None,
                            "imports": f["new"],
                            "free": f["free"] if a.device else None,
                            "error": f["err"],
                            "parts": o.get("parts") if o else None,
                        }
                        for m, f, o, _ in rows
                    ],
                }
            )
        )
    else:
        print(where.name)
        print(f"{'module':28s} {'own':>7s} {'in this program':>16s} {'with its imports':>17s}")
        for m, f, o, _ in rows:
            if f["err"]:
                print(f"{m:28s} {f['err']}")
                continue
            deps = [x for x in f["new"] if x.split(".")[0] != m.split(".")[0]]
            own = "-" if o["own"] is None else o["own"]
            print(f"{m:28s} {own:>7} {o['kept']:16d} {f['kept']:17d}  {' '.join(deps)}")
        if a.device:
            print("free after the last import:", rows[-1][1]["free"])
        else:
            print(
                "Bytes of RAM. The table of names grows in steps of hundreds of bytes, so the last two columns"
            )
            print(
                "depend on the program; own leaves the steps out: compare versions of a library by it."
            )
    for m, f, o, _ in rows:
        if o and o.get("parts") and a.html:
            with open(a.html, "w", encoding="utf-8") as fh:
                fh.write(measure_parts.html(m, where.name, o["own"], f["parts"], f["imported_by"]))
            print("wrote", a.html, file=sys.stderr)
        if o and o.get("parts") and a.parts and not a.json:
            print(f"\n{m}:")
            for path, kind, n in o["parts"]:
                print(f"{n:7d}  {kind:12s} {' / '.join(x[:50] for x in path)}")
    return 1 if any(f["err"] for _, f, _, _ in rows) else 0


if __name__ == "__main__":
    sys.exit(main())
