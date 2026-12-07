# A Debug Adapter Protocol client that drives circuitpython --debug like an editor would:
# breakpoints (one on the first line of code.py), stack, scopes, locals, evaluate, step into a
# library file, step out, step over, continue, and the end of the program. Then one saved code.py
# per session: conditions, hit counts, logpoints, breakpoint lines, objects, exception filters,
# pause, disconnect and terminate. First what the adapter refuses: anything but DAP's framing
# (a web page's POST), requests before initialize, a launch without the token.
import hashlib, json, os, re, shutil, socket, time
from harness import HEADLESS, Run, T, check

D = os.path.join(T, "DAPDRIVE")
PORT = 5699
shutil.rmtree(D, ignore_errors=True)
os.makedirs(os.path.join(D, "lib"))
open(os.path.join(D, "code.py"), "w").write("""import helper
counter = 0

def compute(x):
    y = x * 2
    z = helper.double(y)
    return z + 1

for i in range(3):
    counter += compute(i)
print("result", counter)
""")
open(os.path.join(D, "lib", "helper.py"), "w").write("""def double(v):
    w = v + v
    return w
""")

TOKEN = "test-token-0123456789"
p = Run(["--drive", D, "--debug", str(PORT)], env=dict(HEADLESS, CIRCUITPY_DEBUG_TOKEN=TOKEN))
text = p.text

UNCAUGHT = """def caught():
    raise ValueError("handled")
try:
    caught()
except ValueError:
    pass
def boom():
    return 1 / 0
boom()
"""

FEATURES = """import helper
data = {"k": [1, 2], "n": 3}
items = [10, 20, 30]
class P:
    def __init__(self):
        self.a = 1
        self.b = [4, 5]
p = P()

# a comment
total = 0
for i in range(6):
    total += helper.double(i)
print("total", total)
"""

EXCEPTIONS = """def caught():
    raise ValueError("handled")
def middle():
    try:
        caught()
    finally:
        pass
try:
    middle()
except ValueError:
    pass
def boom(d):
    secret = d * 7
    return secret / 0
def outer():
    try:
        boom(6)
    finally:
        print("cleanup")
outer()
"""

MISMATCH = """def parse(s):
    return int(s)
def read():
    try:
        return parse("x")
    except OSError:
        return 0
read()
"""

RAISED = """import sys
try:
    raise KeyboardInterrupt
except KeyboardInterrupt:
    pass
def caught():
    raise ValueError("handled")
def middle():
    caught()
try:
    middle()
except ValueError:
    pass
try:
    sys.exit()
except SystemExit:
    pass
"""

LOOP = """import time
done = False
n = 0
while not done:
    n += 1
    time.sleep(0.05)
print("loop ended %s")
"""

waits = [2]  # how many times the program has said it waits for the editor


class Client:
    def __init__(self):
        self.seq = 1
        self.buf = b""
        self.events = []
        self.sock = None

    def connect(self, timeout):
        end = time.time() + timeout
        while time.time() < end:
            try:
                self.sock = socket.create_connection(("127.0.0.1", PORT), timeout=2)
                self.sock.settimeout(20)
                return True
            except OSError:
                time.sleep(0.3)
        return False

    def send(self, command, arguments=None):
        msg = {
            "seq": self.seq,
            "type": "request",
            "command": command,
            "arguments": arguments or {},
        }
        self.seq += 1
        body = json.dumps(msg).encode()
        self.sock.sendall(b"Content-Length: %d\r\n\r\n" % len(body) + body)
        return msg["seq"]

    def read(self):
        while True:
            head = self.buf.find(b"\r\n\r\n")
            if head >= 0:
                length = int(
                    [
                        l
                        for l in self.buf[:head].decode().split("\r\n")
                        if l.lower().startswith("content-length")
                    ][0].split(":")[1]
                )
                if len(self.buf) >= head + 4 + length:
                    body = self.buf[head + 4 : head + 4 + length]
                    self.buf = self.buf[head + 4 + length :]
                    return json.loads(body)
            chunk = self.sock.recv(4096)
            if not chunk:
                raise EOFError("adapter closed the connection")
            self.buf += chunk

    def request(self, command, arguments=None):
        seq = self.send(command, arguments)
        while True:
            msg = self.read()
            if msg["type"] == "event":
                self.events.append(msg)
            elif msg["type"] == "response" and msg["request_seq"] == seq:
                return msg

    def wait_event(self, name, timeout=20):
        for e in list(self.events):
            if e["event"] == name:
                self.events.remove(e)
                return e
        end = time.time() + timeout
        while time.time() < end:
            msg = self.read()
            if msg["type"] == "event":
                if msg["event"] == name:
                    return msg
                self.events.append(msg)
        return None


def session(name, code, breakpoints=None, filters=()):
    """A new code.py, saved: the program reloads, and an editor connects and configures it."""
    open(os.path.join(D, "code.py"), "w").write(code)
    waits[0] += 1
    check(
        "%s: the program waits for the editor" % name,
        p.wait_for("waiting for the editor", 30, waits[0]),
        text()[-300:],
    )
    c = Client()
    c.connect(10)
    c.request("initialize", {"clientID": "test", "adapterID": "circuitpython"})
    c.request("launch", {"token": TOKEN})
    c.wait_event("initialized")
    c.set_breakpoints = {}
    for rel, bps in (breakpoints or {}).items():
        r = c.request(
            "setBreakpoints",
            {"source": {"path": os.path.join(D, *rel.split("/"))}, "breakpoints": bps},
        )
        c.set_breakpoints[rel] = r["body"]["breakpoints"]
    c.request("setExceptionBreakpoints", {"filters": list(filters)})
    c.request("configurationDone")
    return c


def top(c):
    return c.request("stackTrace", {"threadId": 1})["body"]["stackFrames"]


def scope(c, name):
    scopes = c.request("scopes", {"frameId": 1})["body"]["scopes"]
    return [s for s in scopes if s["name"] == name][0]["variablesReference"]


def names(c, ref):
    r = c.request("variables", {"variablesReference": ref})
    return {v["name"]: v for v in r["body"]["variables"]}


def stops(c):
    return [m for m in c.events if m.get("event") == "stopped"]


def framed(message):
    body = json.dumps(message).encode()
    return b"Content-Length: %d\r\n\r\n" % len(body) + body


def request(seq, command, arguments=None):
    return framed(
        {"seq": seq, "type": "request", "command": command, "arguments": arguments or {}}
    )


def refused(name, *chunks):
    """Sends chunks on a connection of their own: the replies, and whether the adapter hung up
    within 5 s."""
    s = socket.create_connection(("127.0.0.1", PORT), timeout=5)
    got = b""
    closed = False
    try:
        for chunk in chunks:
            s.sendall(chunk)
        while True:
            data = s.recv(4096)
            if not data:
                closed = True
                break
            got += data
    except ConnectionError:
        closed = True
    except OSError:
        pass
    s.close()
    return closed, got


BREAKPOINT = {
    "source": {"path": os.path.join(D, "code.py")},
    "breakpoints": [{"line": 1, "condition": "print('INJECTED') or False"}],
}
c = Client()
try:
    check("program waits for the editor", p.wait_for("waiting for the editor", 60), text()[-300:])
    started = text().count("did not start")
    # What a web page's fetch(..., {method: "POST", mode: "no-cors"}) sends.
    body = request(1, "setBreakpoints", BREAKPOINT).split(b"\r\n\r\n", 1)[1]
    post = (
        b"POST / HTTP/1.1\r\nHost: 127.0.0.1:%d\r\nOrigin: https://evil.example\r\n"
        b"Content-Type: text/plain;charset=UTF-8\r\nContent-Length: %d\r\n\r\n" % (PORT, len(body))
    ) + body
    for what, chunks in (
        ("an HTTP request", (post,)),
        ("a header line besides Content-Length", (b"Origin: x\r\n" + request(1, "initialize"),)),
        ("setBreakpoints before initialize", (request(1, "setBreakpoints", BREAKPOINT),)),
        ("a negative length", (b"Content-Length: -5\r\n\r\n{}",)),
        ("a body that is no JSON", (b"Content-Length: 5\r\n\r\nhello",)),
        ("a JSON list", (framed([1, 2]),)),
        ("a command that is no string", (framed({"seq": 1, "type": "request", "command": 5}),)),
        ("a header that never ends", (b"Content-Length: " + b"1" * 100000,)),
        ("a body too long", (b"Content-Length: 99999999\r\n\r\n",)),
    ):
        closed, got = refused(what, *chunks)
        check(
            "refused: %s (no answer, hung up)" % what, closed and got == b"", (closed, got[:200])
        )
    closed, got = refused(
        "launch",
        request(1, "initialize"),
        request(2, "launch", {"token": "wrong"}),
        request(3, "setBreakpoints", BREAKPOINT),
    )
    answers = [json.loads(m) for m in re.split(rb"Content-Length: \d+\r\n\r\n", got) if m]
    check(
        "refused: a wrong token, answered as an error, then hung up",
        closed
        and [(a.get("command"), a.get("success")) for a in answers if a["type"] == "response"]
        == [("initialize", True), ("launch", False)]
        and not any(a.get("event") == "initialized" for a in answers),
        (closed, answers),
    )
    closed, got = refused(
        "before launch", request(1, "initialize"), request(2, "setBreakpoints", BREAKPOINT)
    )
    check(
        "refused: setBreakpoints before launch (initialize answered, then hung up)",
        closed and b'"initialize"' in got and b"setBreakpoints" not in got,
        (closed, got[-200:]),
    )
    closed, got = refused("missing token", request(1, "initialize"), request(2, "attach"))
    check("refused: an attach without a token", closed and b'"success": false' in got, got[-200:])
    # As the VS Code extension does: a proof of the token for this connection's nonce.
    for name, other in (
        ("a proof for this connection's nonce", False),
        ("a proof for another nonce", True),
    ):
        pc = Client()
        pc.connect(10)
        r = pc.request("initialize", {"clientID": "test", "adapterID": "circuitpython"})
        nonce = r["body"].get("circuitpythonNonce", "")
        used = ("0" * 32 if other else nonce) + TOKEN
        r = pc.request("launch", {"tokenProof": hashlib.sha256(used.encode()).hexdigest()})
        check(
            "launch with %s %s" % (name, "refused" if other else "admitted"),
            len(nonce) == 32 and r["success"] != other,
            (nonce, r),
        )
        pc.sock.close()
    # A reload as the program starts may stop one adapter start (the watcher sees the new drive).
    check(
        "refused: the adapter still runs", text().count("did not start") == started, text()[-300:]
    )
    check("refused: nothing injected ran", "INJECTED" not in text(), text()[-300:])
    check("connects", c.connect(20))
    r = c.request("initialize", {"clientID": "test", "adapterID": "circuitpython"})
    check("initialize", r["success"] and r["body"].get("supportsConfigurationDoneRequest"))
    check("no initialized event before the launch", not c.events, c.events)
    r = c.request("launch", {"token": TOKEN})
    check("launch with the token", r["success"], r)
    check("initialized event", c.wait_event("initialized") is not None)
    r = c.request(
        "setBreakpoints",
        {
            "source": {"path": os.path.join(D, "code.py")},
            "breakpoints": [{"line": 1}, {"line": 6}],
        },
    )
    check("breakpoints accepted", [b["line"] for b in r["body"]["breakpoints"]] == [1, 6])
    c.request("setExceptionBreakpoints", {"filters": []})
    c.request("configurationDone")
    e = c.wait_event("stopped")
    check(
        "stops on the first line of code.py",
        e is not None and e["body"]["reason"] == "breakpoint",
        e,
    )
    st = c.request("stackTrace", {"threadId": 1})["body"]["stackFrames"]
    check(
        "module frame at line 1",
        st
        and st[0]["name"] == "<module>"
        and st[0]["line"] == 1
        and st[0]["source"]["path"].replace("\\", "/").endswith("/code.py"),
        st,
    )
    c.request("continue", {"threadId": 1})
    e = c.wait_event("stopped")
    check(
        "stops at the breakpoint in compute",
        e is not None and e["body"]["reason"] == "breakpoint",
        e,
    )
    st = c.request("stackTrace", {"threadId": 1})["body"]["stackFrames"]
    check(
        "stack: compute line 6 over <module> line 10",
        len(st) == 2
        and st[0]["name"] == "compute"
        and st[0]["line"] == 6
        and st[1]["name"] == "<module>"
        and st[1]["line"] == 10,
        st,
    )
    scopes = c.request("scopes", {"frameId": 1})["body"]["scopes"]
    locals_ref = [s for s in scopes if s["name"] == "Locals"][0]["variablesReference"]
    globals_ref = [s for s in scopes if s["name"] == "Globals"][0]["variablesReference"]
    v = {
        x["name"]: x["value"]
        for x in c.request("variables", {"variablesReference": locals_ref})["body"]["variables"]
    }
    check("locals x=0 y=0", v.get("x") == "0" and v.get("y") == "0", v)
    g = {
        x["name"]: x["value"]
        for x in c.request("variables", {"variablesReference": globals_ref})["body"]["variables"]
    }
    check("globals counter=0 and i=0", g.get("counter") == "0" and g.get("i") == "0", g)
    r = c.request("evaluate", {"expression": "y + 40", "frameId": 1, "context": "watch"})
    check("evaluate in the frame", r["success"] and r["body"]["result"] == "40", r)
    c.request("stepIn", {"threadId": 1})
    e = c.wait_event("stopped")
    st = c.request("stackTrace", {"threadId": 1})["body"]["stackFrames"]
    check(
        "step in lands in lib/helper.py double()",
        e["body"]["reason"] == "step"
        and st[0]["name"] == "double"
        and st[0]["source"]["path"].replace("\\", "/").endswith("/lib/helper.py"),
        st,
    )
    c.request("stepOut", {"threadId": 1})
    e = c.wait_event("stopped")
    st = c.request("stackTrace", {"threadId": 1})["body"]["stackFrames"]
    check(
        "step out returns to compute line 7", st[0]["name"] == "compute" and st[0]["line"] == 7, st
    )
    c.request("next", {"threadId": 1})
    e = c.wait_event("stopped")
    st = c.request("stackTrace", {"threadId": 1})["body"]["stackFrames"]
    check(
        "step over the return reaches <module>",
        st[0]["name"] == "<module>" and st[0]["line"] in (9, 10),
        st,
    )
    c.request("continue", {"threadId": 1})
    e = c.wait_event("stopped")
    scopes = c.request("scopes", {"frameId": 1})["body"]["scopes"]
    v = {
        x["name"]: x["value"]
        for x in c.request("variables", {"variablesReference": scopes[0]["variablesReference"]})[
            "body"
        ]["variables"]
    }
    check("second hit: x=1 y=2", v.get("x") == "1" and v.get("y") == "2", v)
    c.request(
        "setBreakpoints", {"source": {"path": os.path.join(D, "code.py")}, "breakpoints": []}
    )
    c.request("continue", {"threadId": 1})
    e = c.wait_event("terminated", 30)
    check("program ends with terminated event", e is not None)
    # Stop in the editor: the program reloads and waits for the editor again.
    check(
        "after the end the program is not waiting (code.py finished)",
        not p.wait_for("waiting for the editor", 1, 2),
    )
    check("program output result 15", p.wait_for("result 15", 10), text()[-200:])
    check(
        "a clean end reports no uncaught exception",
        not any(m.get("event") == "circuitpython.uncaught" for m in c.events),
    )
    # A saved file reloads the program, which waits again: a probe that hangs up, then the editor.
    # The new code.py handles one exception and not the next.
    open(os.path.join(D, "code.py"), "w").write(UNCAUGHT)
    check(
        "a saved file: the program waits for the editor again",
        p.wait_for("waiting for the editor", 30, 2),
    )
    # The extension's reconnect: its probe, the launch's probe and the editor, back to back while
    # the adapter still reads the first. One attempt each: a full backlog refuses on Windows.
    probe = Client()
    check("a saved file: a probe connects", probe.connect(10))
    time.sleep(0.5)
    queued = []
    for name in ("second probe", "editor"):
        try:
            queued.append(socket.create_connection(("127.0.0.1", PORT), timeout=2))
        except OSError as e:
            check("a saved file: the %s is queued while the first probe is open" % name, False, e)
    check("a saved file: two more connections queue behind an open probe", len(queued) == 2)
    probe.sock.close()
    if len(queued) == 2:
        queued[0].close()
        c3 = Client()
        c3.sock = queued[1]
        c3.sock.settimeout(20)
        r = c3.request("initialize", {"clientID": "test", "adapterID": "circuitpython"})
        check("a saved file: the editor connects after the probes", r["success"], r)
        c3.request("launch", {"token": TOKEN})
        c3.request("setExceptionBreakpoints", {"filters": []})
        c3.request("configurationDone")
        e = c3.wait_event("circuitpython.uncaught", 20)
        b = e["body"] if e else {}
        check(
            "an uncaught exception: where it was raised and what it says",
            b.get("path", "").replace("\\", "/").endswith("/code.py")
            and b.get("line") == 8
            and b.get("text") == "ZeroDivisionError: division by zero",
            e,
        )
        c3.wait_event("terminated", 20)
        c3.sock.close()

    # Conditions, hit counts, logpoints, a moved breakpoint, one in lib/, objects, step over a call.
    c = session(
        "features",
        FEATURES,
        {
            "code.py": [
                {"line": 9},
                {"line": 13, "condition": "i >= 2", "hitCondition": "2"},
                {"line": 14, "logMessage": "total is {total}, twice {total * 2}"},
                {"line": 40},
            ],
            "lib/helper.py": [{"line": 2, "condition": "v == 4"}],
        },
    )
    bps = c.set_breakpoints["code.py"]
    check(
        "a breakpoint on a blank line moves to the next line with code",
        bps[0]["verified"] and bps[0]["line"] == 11,
        bps,
    )
    check(
        "breakpoints on code lines stay where they are",
        [(b["verified"], b["line"]) for b in bps[1:3]] == [(True, 13), (True, 14)],
        bps,
    )
    check(
        "a breakpoint after the last line is unverified, with a message",
        not bps[3]["verified"] and bps[3].get("message"),
        bps,
    )
    check("a breakpoint in lib/ is verified", c.set_breakpoints["lib/helper.py"][0]["verified"])
    e = c.wait_event("stopped")
    check("stops at the moved breakpoint, line 11", top(c)[0]["line"] == 11, e)
    g = names(c, scope(c, "Globals"))
    d = names(c, g["data"]["variablesReference"])
    check("a dict expands to its keys", sorted(d) == ["k", "n"] and d["n"]["value"] == "3", d)
    k = names(c, d["k"]["variablesReference"])
    check(
        "a list in a dict expands to its items",
        [k["0"]["value"], k["1"]["value"]] == ["1", "2"],
        k,
    )
    it = names(c, g["items"]["variablesReference"])
    check("a list expands", [it[str(n)]["value"] for n in range(3)] == ["10", "20", "30"], it)
    o = names(c, g["p"]["variablesReference"])
    check(
        "an object expands to its attributes",
        o.get("a", {}).get("value") == "1" and o.get("b", {}).get("variablesReference", 0) > 0,
        o,
    )
    c.request("next", {"threadId": 1})
    c.wait_event("stopped")
    c.request("next", {"threadId": 1})
    c.wait_event("stopped")
    st = top(c)
    check("step over reaches line 13", st[0]["line"] == 13, st)
    c.request("next", {"threadId": 1})
    e = c.wait_event("stopped")
    st = top(c)
    check(
        "step over a call does not enter it",
        e["body"]["reason"] == "step" and st[0]["name"] == "<module>" and st[0]["line"] == 12,
        st,
    )
    c.request("continue", {"threadId": 1})
    e = c.wait_event("stopped")
    r = c.request("evaluate", {"expression": "i", "frameId": 1, "context": "watch"})
    check(
        "a condition and a hit count: the second hit with i >= 2 is i == 3",
        e["body"]["reason"] == "breakpoint"
        and top(c)[0]["line"] == 13
        and r["body"]["result"] == "3",
        (e, r),
    )
    c.request("continue", {"threadId": 1})
    e = c.wait_event("stopped")
    st = top(c)
    loc = names(c, scope(c, "Locals"))
    check(
        "a conditional breakpoint in lib/helper.py stops when v == 4",
        st[0]["name"] == "double"
        and st[0]["source"]["path"].replace("\\", "/").endswith("/lib/helper.py")
        and loc.get("v", {}).get("value") == "4",
        (st, loc),
    )
    c.request("continue", {"threadId": 1})
    e = c.wait_event("terminated", 30)
    check("no more stops after the last condition", e is not None and not stops(c), c.events)
    out = "".join(m["body"].get("output", "") for m in c.events if m.get("event") == "output")
    check("a logpoint writes its message, braces evaluated", "total is 30, twice 60\n" in out, out)
    c.sock.close()

    # Hit count "% 4" and a condition that raises: debugpy stops there and says why.
    c = session(
        "hits",
        "n = 0\nfor i in range(10):\n    n += i\nprint('n', n)\n",
        {"code.py": [{"line": 3, "hitCondition": "% 4"}, {"line": 4, "condition": "nosuch > 1"}]},
    )
    seen = []
    for _ in range(3):
        e = c.wait_event("stopped")
        if e is None:
            break
        r = c.request("evaluate", {"expression": "i", "frameId": 1, "context": "watch"})
        seen.append((top(c)[0]["line"], r["body"]["result"]))
        c.request("continue", {"threadId": 1})
    check("hit count % 4 stops at hits 4 and 8", seen[:2] == [(3, "3"), (3, "7")], seen)
    check("a condition that raises stops at its line", seen[2:] == [(4, "9")], seen)
    c.wait_event("terminated", 30)
    out = "".join(m["body"].get("output", "") for m in c.events if m.get("event") == "output")
    check(
        "a condition that raises is reported once",
        out.count("nosuch > 1") == 1 and "NameError" in out,
        out,
    )
    c.sock.close()

    # Uncaught exceptions: stop where it is raised, once, with the variables, before the end.
    c = session("uncaught", EXCEPTIONS, filters=["uncaught"])
    e = c.wait_event("stopped")
    st = top(c)
    check(
        "uncaught: stops where it was raised, not where a caught one was",
        e["body"]["reason"] == "exception"
        and [f["name"] for f in st] == ["boom", "outer", "<module>"]
        and st[0]["line"] == 14,
        (e, st),
    )
    loc = names(c, scope(c, "Locals"))
    check("uncaught: the frame's variables", loc.get("secret", {}).get("value") == "42", loc)
    r = c.request("exceptionInfo", {"threadId": 1})
    check(
        "exceptionInfo: type and message",
        r["success"]
        and r["body"].get("exceptionId") == "ZeroDivisionError"
        and r["body"].get("description") == "division by zero"
        and r["body"].get("breakMode") == "unhandled",
        r,
    )
    c.request("continue", {"threadId": 1})
    e = c.wait_event("circuitpython.uncaught", 20)
    check("uncaught: the Problems event still comes", e is not None and e["body"]["line"] == 14, e)
    check("uncaught: one stop, not one per frame", not stops(c), c.events)
    c.wait_event("terminated", 20)
    c.sock.close()

    # An except clause for another type: the stop comes where the exception leaves it.
    c = session("uncaught past a non-matching except", MISMATCH, filters=["uncaught"])
    e = c.wait_event("stopped")
    st = top(c)
    check(
        "uncaught past except OSError: stops in read()",
        e["body"]["reason"] == "exception" and st[0]["name"] == "read",
        (e, st),
    )
    c.request("continue", {"threadId": 1})
    c.wait_event("terminated", 20)
    check("uncaught past except OSError: one stop", not stops(c), c.events)
    c.sock.close()

    # All raised exceptions: once each; not KeyboardInterrupt, not SystemExit (caught: an
    # uncaught one would leave the program in the REPL).
    c = session("raised", RAISED, filters=["raised"])
    e = c.wait_event("stopped")
    st = top(c)
    check(
        "raised: stops where the handled ValueError is raised",
        e["body"]["reason"] == "exception" and st[0]["name"] == "caught" and st[0]["line"] == 7,
        (e, st),
    )
    r = c.request("exceptionInfo", {"threadId": 1})
    check("raised: exceptionInfo says ValueError", r["body"].get("exceptionId") == "ValueError", r)
    c.request("continue", {"threadId": 1})
    e = c.wait_event("terminated", 20)
    check(
        "raised: no stop again while it unwinds, none for KeyboardInterrupt or sys.exit()",
        e is not None and not stops(c),
        c.events,
    )
    c.sock.close()

    # Pause in a loop that sleeps, then disconnect: the program runs on without the debugger.
    c = session("pause", LOOP % "pause")
    time.sleep(0.5)
    c.request("pause", {"threadId": 1})
    e = c.wait_event("stopped", 10)
    st = top(c) if e else []
    check(
        "pause stops the running loop",
        e is not None and e["body"]["reason"] == "pause" and st[0]["line"] in (4, 5, 6),
        (e, st),
    )
    r = c.request("evaluate", {"expression": "globals().__setitem__('done', True)", "frameId": 1})
    check("evaluate can end the loop", r["success"], r)
    r = c.request("disconnect", {})
    check("disconnect answers", r["success"], r)
    check(
        "after disconnect the program runs on", p.wait_for("loop ended pause", 10), text()[-300:]
    )
    c.sock.close()

    # Stop: the program reloads and waits for the editor again.
    c = session("terminate", LOOP % "terminate")
    time.sleep(0.5)
    r = c.request("terminate", {})
    check("terminate answers", r["success"], r)
    waits[0] += 1
    check(
        "terminate: the program reloads and waits again",
        p.wait_for("waiting for the editor", 30, waits[0]),
        text()[-300:],
    )
    check("terminate: the loop did not end", "loop ended terminate" not in text())
except Exception as ex:
    check("protocol run (%r)" % ex, False)
finally:
    p.stop()

# Started by hand: the program makes a token and prints it once.
open(os.path.join(D, "code.py"), "w").write('print("by hand")\n')
p = Run(["--drive", D, "--debug", str(PORT)])
text = p.text
try:
    check("by hand: waits for the editor", p.wait_for("waiting for the editor", 60), text()[-300:])
    m = re.search(r"debug port %d token ([0-9a-f]{32})" % PORT, text())
    check("by hand: the token is printed", m is not None, text()[-300:])
    c = Client()
    c.connect(10)
    c.request("initialize", {"clientID": "test", "adapterID": "circuitpython"})
    r = c.request("attach", {"token": m.group(1) if m else ""})
    check("by hand: attach with the printed token", r["success"], r)
    c.request("configurationDone")
    check("by hand: the program runs", p.wait_for("by hand", 20), text()[-300:])
    c.sock.close()
except Exception as ex:
    check("by hand (%r)" % ex, False)
finally:
    p.stop()
print("--- tail ---")
print(text().replace("\x1b", "^[")[-500:])
