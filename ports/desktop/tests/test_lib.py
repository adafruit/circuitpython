"""--lib DIR: libraries from a folder of the computer, read-only, after the drive's lib/.
python3 test_lib.py /path/to/circuitpython
"""

import base64, os, shutil, subprocess, sys, time, urllib.error, urllib.request
from harness import BIN, T, Run, check, cpapi, drive, refused

# An unpacked bundle: its libraries one level down, in lib/.
BUNDLE = os.path.join(T, "bundle_" + str(os.getpid()))
LIB = os.path.join(BUNDLE, "lib")
OUTSIDE = os.path.join(T, "outside_lib_" + str(os.getpid()))
shutil.rmtree(BUNDLE, ignore_errors=True)
os.makedirs(os.path.join(LIB, "extpkg"))
os.makedirs(OUTSIDE, exist_ok=True)
open(os.path.join(LIB, "ext_mod.py"), "w").write('VALUE = "external"\n')
open(os.path.join(LIB, "shadow.py"), "w").write('VALUE = "external"\n')
open(os.path.join(LIB, "extpkg", "__init__.py"), "w").write('NAME = "package"\n')
open(os.path.join(OUTSIDE, "secret.txt"), "w").write("host secret")
try:
    os.symlink(OUTSIDE, os.path.join(LIB, "link"), target_is_directory=True)
    linked = True
except OSError:
    linked = (
        sys.platform == "win32"
        and subprocess.run(
            ["cmd", "/c", "mklink", "/J", os.path.join(LIB, "link"), OUTSIDE], capture_output=True
        ).returncode
        == 0
    )

CODE = """import os, sys
def tried(what, f):
    try:
        print(what, "allowed", f())
    except Exception as e:
        print(what, "refused", type(e).__name__, getattr(e, "errno", ""))
import ext_mod, shadow, extpkg
print("imported", ext_mod.VALUE, extpkg.NAME, "shadow", shadow.VALUE)
print("last path", sys.path[-1])
tried("read", lambda: open("/.lablib/ext_mod.py").read()[:5])
tried("write new", lambda: open("/.lablib/new.txt", "w"))
tried("overwrite", lambda: open("/.lablib/ext_mod.py", "w"))
tried("append", lambda: open("/.lablib/ext_mod.py", "a"))
tried("remove", lambda: os.remove("/.lablib/ext_mod.py"))
tried("rename", lambda: os.rename("/.lablib/ext_mod.py", "/.lablib/moved.py"))
tried("mkdir", lambda: os.mkdir("/.lablib/newdir"))
tried("up", lambda: open("/.lablib/../{o}/secret.txt").read())
tried("link", lambda: open("/.lablib/link/secret.txt").read())
tried("hidden from /", lambda: ".lablib" in os.listdir("/"))
print("lib done")
""".replace("{o}", os.path.basename(OUTSIDE))
FILES = {"lib/shadow.py": 'VALUE = "drive"\n'}

with cpapi.Board.launch(BIN, drive(CODE, FILES), args=["--lib", BUNDLE]) as b:
    out = b.wait("lib done", timeout=15)
    check("--lib: a module and a package import", "imported external package" in out, out[-600:])
    check("--lib: the drive's lib/ comes first", "shadow drive" in out, out[-600:])
    check("--lib: last on sys.path", "last path /.lablib" in out, out[-600:])
    check("--lib: a bundle's lib/ is found", "read allowed VALUE" in out, out[-600:])
    for what in ("write new", "overwrite", "append", "remove", "rename", "mkdir"):
        check("--lib: Python cannot %s" % what, what + " refused OSError 30" in out, out[-600:])
    check("--lib: '..' stays inside", "up refused" in out, out[-600:])
    if linked:
        check("--lib: a link out is refused", "link refused" in out, out[-600:])
    check("--lib: not listed in /", "hidden from / allowed False" in out, out[-600:])
    b.reload()
    out = b.wait("lib done", timeout=15)
    check("--lib: still there after a reload", "imported external package" in out, out[-600:])
check(
    "--lib: the library is untouched",
    sorted(os.listdir(LIB))
    == sorted(["ext_mod.py", "shadow.py", "extpkg"] + (["link"] if linked else []))
    and open(os.path.join(LIB, "ext_mod.py")).read() == 'VALUE = "external"\n',
    sorted(os.listdir(LIB)),
)

# The folder itself, not a bundle: taken as it is.
image = os.path.join(T, "lib_option.img")
if os.path.exists(image):
    os.remove(image)
with cpapi.Board.launch(BIN, image, args=["--lib", LIB]) as b:
    got = b.exec("import ext_mod\nprint(ext_mod.VALUE)", interrupt=True)
check("--lib with an image drive", "external" in got, got)
os.remove(image)

status, said = refused(["--lib", os.path.join(T, "no_such_lib")])
check("--lib: a missing folder stops the start", status == 2 and "--lib" in said, (status, said))

# The web workflow: the libraries are listed but not written.
D = drive('import time\nprint("web up")\nwhile True:\n    time.sleep(1)\n')
open(os.path.join(D, "settings.toml"), "w").write(
    'CIRCUITPY_WEB_API_PASSWORD = "pw"\nCIRCUITPY_WEB_API_PORT = 8091\n'
)
r = Run(["--drive", D, "--lib", LIB])
auth = {"Authorization": "Basic " + base64.b64encode(b":pw").decode()}


def req(method, path, data=None, headers=None):
    q = urllib.request.Request(
        "http://127.0.0.1:8091" + path,
        data=data,
        method=method,
        headers={**auth, **(headers or {})},
    )
    try:
        with urllib.request.urlopen(q, timeout=5) as resp:
            return resp.status, resp.read()
    except urllib.error.HTTPError as e:
        return e.code, b""


try:
    check("web workflow starts", r.wait_for("web up"), r.text())
    for _ in range(30):
        try:
            st, body = req("GET", "/fs/.lablib/ext_mod.py")
            break
        except OSError:
            time.sleep(0.2)
    check("web workflow reads a library", st == 200 and b"external" in body, (st, body))
    st, _ = req("PUT", "/fs/.lablib/web.txt", data=b"x", headers={"X-Timestamp": "1700000000000"})
    check(
        "web workflow cannot write a library",
        st >= 400 and not os.path.exists(os.path.join(LIB, "web.txt")),
        st,
    )
    st, _ = req("DELETE", "/fs/.lablib/ext_mod.py")
    check(
        "web workflow cannot delete a library",
        st >= 400 and os.path.exists(os.path.join(LIB, "ext_mod.py")),
        st,
    )
finally:
    r.stop()

shutil.rmtree(BUNDLE, ignore_errors=True)
shutil.rmtree(OUTSIDE, ignore_errors=True)
