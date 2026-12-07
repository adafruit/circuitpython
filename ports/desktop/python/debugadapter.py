# This file is part of the CircuitPython project: https://circuitpython.org
#
# SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
#
# SPDX-License-Identifier: MIT

# A debug adapter inside CircuitPython on a host.
#
# An editor speaking the Debug Adapter Protocol (VS Code) connects over TCP, and the program
# runs under sys.settrace: breakpoints, stepping, the call stack, variables and expressions.
# ``circuitpython --debug PORT`` imports this file before code.py and calls start(); it waits for
# the editor, takes its configuration and installs the trace function. A connection must start
# with initialize, then launch or attach with the program's token in its arguments: "token", or
# "tokenProof", the hex SHA-256 of the nonce in the initialize response and the token, which an
# impostor on the port learns nothing from. Anything else, and anything but DAP's framing,
# closes the connection.

import binascii
import errno
import hashlib
import json
import os
import sys
import time

import atexit
import hostnetwork
import socketpool
import supervisor

_OWN_FILES = ("debugadapter.py", "<debug>")
# Ways a program stops that are no error to show.
_NOT_ERRORS = ("KeyboardInterrupt", "SystemExit", "GeneratorExit", "ReloadException")
# Raised for C code that catches them (a for loop), never seen by a Python except clause.
_ITERATION = ("StopIteration", "StopAsyncIteration")
_HIT_OPS = (">=", "<=", "==", ">", "<", "%")
_POLL_NS = 50000000  # how often the running program looks for editor requests
_REPR_MAX = 200
_PRIMITIVE = (int, float, str, bool, bytes, type(None))
_THREAD = {"id": 1, "name": "main"}
_HEADER = b"content-length:"
_HEAD_MAX = 40  # "Content-Length: N" and its blank line
_BODY_MAX = 65536


def _basename(path):
    return path.replace("\\", "/").rsplit("/", 1)[-1]


def _hit_test(text):
    # VS Code's hit count as (operator, n): "5" is "== 5", also ">= 5" and "% 5".
    text = text.strip()
    for op in _HIT_OPS:
        if text.startswith(op):
            return op, int(text[len(op) :])
    return "==", int(text)


def _hit_ok(op, n, hits):
    if op == "%":
        return n > 0 and hits % n == 0
    if op == ">=":
        return hits >= n
    if op == "<=":
        return hits <= n
    if op == ">":
        return hits > n
    if op == "<":
        return hits < n
    return hits == n


def _code_lines(code, lines):
    for _start, _end, line in code.co_lines():
        lines.add(line)
    for const in code.co_consts:
        if type(const) is type(code):
            _code_lines(const, lines)
    return lines


def _same(given, token):
    # Compared without stopping at the first difference.
    if not isinstance(given, str) or len(given) != len(token):
        return False
    diff = 0
    for a, b in zip(given, token):
        diff |= ord(a) ^ ord(b)
    return diff == 0


def _proof(nonce, token):
    h = hashlib.new("sha256")
    h.update((nonce + token).encode())
    return binascii.hexlify(h.digest()).decode()


def _short(value):
    try:
        text = repr(value)
    except Exception as e:
        text = "<repr failed: %s>" % e
    if len(text) > _REPR_MAX:
        text = text[:_REPR_MAX] + "..."
    return text


class Adapter:
    def __init__(self, port, drive, token):
        self.port = port
        self.token = token
        self.stage = 0  # this connection: 0 wants initialize, 1 launch or attach, 2 admitted
        self.nonce = ""
        self.drive = drive.replace("\\", "/").rstrip("/")
        self.pool = socketpool.SocketPool(hostnetwork.HostNetwork())
        self.sock = None
        self.rx = bytearray()
        self.chunk = bytearray(4096)
        self.seq = 1
        self.connected = False
        self.configured = False
        self.breakpoints = {}  # "/lib/x.py" -> {line: breakpoint}
        self.filters = ()  # "raised", "uncaught"
        self.mode = "run"  # run, step, next, out
        self.step_depth = 0
        self.pause_requested = False
        self.terminate_requested = False
        self.resumed = False
        self.frame = None
        self.frames = []
        self.handles = []
        self.last_poll = 0
        self.raised = None  # (exception, "/x.py", line) where the latest one was raised
        self.raised_stopped = False  # the debugger has stopped for that one already
        self.exception = None  # (exception, breakMode) while stopped for one
        self.uncaught = False  # it reached code.py's own frame and nothing handled it there

    # -- paths -------------------------------------------------------------

    def rel_path(self, filename):
        # A path on the drive, as the VM names it, as "/lib/x.py".
        return "/" + filename.replace("\\", "/").lstrip("/")

    def editor_to_rel(self, path):
        path = path.replace("\\", "/")
        if path.lower().startswith(self.drive.lower() + "/"):
            return path[len(self.drive) :]
        return "/" + _basename(path)

    def rel_to_editor(self, rel):
        path = self.drive + rel
        if len(self.drive) > 1 and self.drive[1] == ":":
            path = path.replace("/", "\\")  # a Windows path, as the editor spells it
        return path

    # -- the wire ------------------------------------------------------------

    def wait_for_client(self):
        listener = self.pool.socket(self.pool.AF_INET, self.pool.SOCK_STREAM)
        listener.bind(("127.0.0.1", self.port))
        # The editor's probes and its connection can arrive together while one is being read.
        listener.listen(4)
        listener.settimeout(None)
        print("debug adapter: waiting for the editor on port %d" % self.port)
        while not self.configured:
            sock, _ = listener.accept()
            self.sock = sock
            self.connected = True
            self.rx = bytearray()
            self.stage = 0
            self.nonce = binascii.hexlify(os.urandom(16)).decode()
            # The editor's first request, or a probe that only checks the port is open.
            message = self.read_message(True, 5.0)
            if message is None:
                self.close()
                continue
            self.handle(message)
            while self.connected and not self.configured:
                message = self.read_message(True, 0.2)
                if message is not None:
                    self.handle(message)
        listener.close()
        print("debug adapter: editor connected")

    def close(self):
        self.connected = False
        if self.sock is not None:
            try:
                self.sock.close()
            except OSError:
                pass
            self.sock = None

    def _fill(self, block, timeout):
        if not self.connected:
            return False
        self.sock.settimeout(timeout if block else 0)
        try:
            n = self.sock.recv_into(self.chunk)
        except OSError as e:
            # Nothing came in time; anything else (a reset, as Windows gives) ends the connection.
            if e.errno not in (errno.EAGAIN, errno.ETIMEDOUT):
                self.close()
            return False
        if n == 0:
            self.close()
            return False
        self.rx.extend(memoryview(self.chunk)[:n])
        return True

    def _take_message(self):
        # The next message, None until it is all here; ValueError for anything but a single
        # Content-Length header and a JSON object.
        head = self.rx.find(b"\r\n\r\n")
        if head < 0:
            start = bytes(self.rx[: len(_HEADER)]).lower()
            if not _HEADER.startswith(start) or len(self.rx) > _HEAD_MAX:
                raise ValueError("not a DAP header")
            return None
        line = bytes(self.rx[:head])
        digits = line[len(_HEADER) :].strip()
        if (
            head > _HEAD_MAX
            or line[: len(_HEADER)].lower() != _HEADER
            or not digits
            or any(c < 48 or c > 57 for c in digits)
        ):
            raise ValueError("not a DAP header")
        length = int(digits)
        if length > _BODY_MAX:
            raise ValueError("message too long")
        start = head + 4
        if len(self.rx) < start + length:
            return None
        body = bytes(self.rx[start : start + length])
        self.rx = self.rx[start + length :]
        message = json.loads(body)
        if not isinstance(message, dict):
            raise ValueError("not a JSON object")
        return message

    def read_message(self, block, timeout=0.2):
        # The next message, or None when none arrived within the wait or the connection broke
        # the protocol (then it is closed).
        while True:
            try:
                message = self._take_message()
            except Exception as e:
                print("debug adapter: closed a connection: %s" % e)
                self.close()
                return None
            if message is not None:
                return message
            if not self._fill(block, timeout):
                return None

    def send(self, message):
        if not self.connected:
            return
        message["seq"] = self.seq
        self.seq += 1
        body = json.dumps(message).encode()
        data = ("Content-Length: %d\r\n\r\n" % len(body)).encode() + body
        self.sock.settimeout(None)
        while data:
            try:
                n = self.sock.send(data)
            except OSError:
                self.close()
                return
            data = data[n:]

    def event(self, name, body=None):
        self.send({"type": "event", "event": name, "body": body or {}})

    def respond(self, request, body=None, error=None):
        message = {
            "type": "response",
            "request_seq": request["seq"],
            "command": request["command"],
            "success": error is None,
        }
        if error is not None:
            message["message"] = error
        else:
            message["body"] = body or {}
        self.send(message)

    # -- requests ------------------------------------------------------------

    def admit(self, request, command, args):
        # Whether a request may be handled before the connection is admitted.
        if self.stage == 0:
            if command != "initialize":
                return False
            self.stage = 1
        elif self.stage == 1:
            if command not in ("launch", "attach"):
                return False
            if not (
                _same(args.get("token"), self.token)
                or _same(args.get("tokenProof"), _proof(self.nonce, self.token))
            ):
                self.respond(
                    request,
                    error="the debug token is missing or wrong (another circuitpython --debug on port %d?)"
                    % self.port,
                )
                return False
            self.stage = 2
        return True

    def handle(self, request):
        command = request.get("command")
        ok = (
            request.get("type") == "request"
            and isinstance(command, str)
            and isinstance(request.get("seq"), int)
        )
        args = request.get("arguments") if ok else None
        if not isinstance(args, dict):
            args = {}
        if self.stage < 2 and not (ok and self.admit(request, command, args)):
            print("debug adapter: closed a connection that did not present the token")
            self.close()
            return
        if not ok:
            return
        handler = getattr(self, "on_" + command, None)
        if handler is None:
            self.respond(request)
            return
        try:
            handler(request, args)
        except Exception as e:
            self.respond(request, error="%s: %s" % (type(e).__name__, e))

    def on_initialize(self, request, args):
        self.respond(
            request,
            {
                "circuitpythonNonce": self.nonce,
                "supportsConfigurationDoneRequest": True,
                "supportsEvaluateForHovers": True,
                "supportsTerminateRequest": True,
                "supportsConditionalBreakpoints": True,
                "supportsHitConditionalBreakpoints": True,
                "supportsLogPoints": True,
                "supportsExceptionInfoRequest": True,
                "exceptionBreakpointFilters": [
                    {
                        "filter": "raised",
                        "label": "Raised Exceptions",
                        "default": False,
                    },
                    {
                        "filter": "uncaught",
                        "label": "Uncaught Exceptions",
                        "default": True,
                    },
                ],
            },
        )

    def on_launch(self, request, args):
        # Admitted (see admit): the editor may configure now.
        self.respond(request)
        self.event("initialized")

    def on_attach(self, request, args):
        self.on_launch(request, args)

    def code_lines(self, rel):
        # The lines of rel that have code, or None when it cannot be compiled here.
        try:
            with open(rel) as f:
                source = f.read()
            return _code_lines(compile(source, rel, "exec"), set())
        except Exception:
            return None

    def on_setBreakpoints(self, request, args):
        rel = self.editor_to_rel(args["source"]["path"])
        wanted = args.get("breakpoints") or []
        lines = self.code_lines(rel) if wanted else None
        table = {}
        answers = []
        for b in wanted:
            line = b["line"]
            if lines is not None and line not in lines:
                later = [n for n in lines if n > line]
                if not later:
                    answers.append(
                        {
                            "verified": False,
                            "line": line,
                            "message": "No code on or after this line",
                        }
                    )
                    continue
                line = min(later)
            try:
                hit = _hit_test(b["hitCondition"]) if b.get("hitCondition") else None
            except ValueError:
                answers.append(
                    {"verified": False, "line": line, "message": "Hit count: N, >= N or % N"}
                )
                continue
            table[line] = {
                "condition": b.get("condition") or None,
                "hit": hit,
                "hits": 0,
                "log": b.get("logMessage") or None,
                "told": False,
            }
            answers.append({"verified": True, "line": line})
        if table:
            self.breakpoints[rel] = table
        else:
            self.breakpoints.pop(rel, None)
        self.respond(request, {"breakpoints": answers})

    def on_setExceptionBreakpoints(self, request, args):
        self.filters = tuple(args.get("filters") or ())
        self.respond(request)

    def on_exceptionInfo(self, request, args):
        if self.exception is None:
            self.respond(request, error="not stopped on an exception")
            return
        exc, mode = self.exception
        name = type(exc).__name__
        self.respond(
            request,
            {
                "exceptionId": name,
                "description": str(exc),
                "breakMode": mode,
                "details": {"typeName": name, "message": str(exc)},
            },
        )

    def on_configurationDone(self, request, args):
        self.configured = True
        self.respond(request)

    def on_threads(self, request, args):
        self.respond(request, {"threads": [_THREAD]})

    def on_pause(self, request, args):
        self.pause_requested = True
        self.respond(request)

    def on_disconnect(self, request, args):
        self.respond(request)
        sys.settrace(None)
        self.close()
        self.resumed = True

    def on_terminate(self, request, args):
        # Stop in the editor reloads the program, which then waits for the editor again, so the
        # next start connects to it.
        self.respond(request)
        self.terminate_requested = True
        self.resumed = True
        if self.frame is None:
            supervisor.reload()

    def on_continue(self, request, args):
        self.respond(request, {"allThreadsContinued": True})
        self.resumed = True

    def on_next(self, request, args):
        self.respond(request)
        self.mode = "next"
        self.step_depth = self.depth(self.frame)
        self.resumed = True

    def on_stepIn(self, request, args):
        self.respond(request)
        self.mode = "step"
        self.resumed = True

    def on_stepOut(self, request, args):
        self.respond(request)
        self.mode = "out"
        self.step_depth = self.depth(self.frame)
        self.resumed = True

    def on_stackTrace(self, request, args):
        if self.frame is None:
            self.respond(request, error="not stopped")
            return
        self.frames = []
        frame = self.frame
        while frame is not None:
            if _basename(frame.f_code.co_filename) not in _OWN_FILES:
                self.frames.append(frame)
            frame = frame.f_back
        frames = []
        for i, frame in enumerate(self.frames):
            rel = self.rel_path(frame.f_code.co_filename)
            frames.append(
                {
                    "id": i + 1,
                    "name": frame.f_code.co_name,
                    "source": {"name": _basename(rel), "path": self.rel_to_editor(rel)},
                    "line": frame.f_lineno,
                    "column": 1,
                }
            )
        self.respond(request, {"stackFrames": frames, "totalFrames": len(frames)})

    def frame_for(self, frame_id):
        if 1 <= frame_id <= len(self.frames):
            return self.frames[frame_id - 1]
        return self.frame

    def namespaces(self, frame):
        # The locals and globals of frame; a module's locals are its globals.
        if frame.f_code.co_name == "<module>":
            return frame.f_globals, frame.f_globals
        return frame.f_locals, frame.f_globals

    def on_scopes(self, request, args):
        frame = self.frame_for(args.get("frameId", 1))
        locals_, globals_ = self.namespaces(frame)
        self.respond(
            request,
            {
                "scopes": [
                    {
                        "name": "Locals",
                        "variablesReference": self.handle_for(locals_),
                        "expensive": False,
                    },
                    {
                        "name": "Globals",
                        "variablesReference": self.handle_for(globals_),
                        "expensive": True,
                    },
                ]
            },
        )

    def handle_for(self, value):
        self.handles.append(value)
        return len(self.handles)

    def variable(self, name, value):
        expandable = not isinstance(value, _PRIMITIVE) and not callable(value)
        return {
            "name": str(name),
            "value": _short(value),
            "type": type(value).__name__,
            "variablesReference": self.handle_for(value) if expandable else 0,
        }

    def on_variables(self, request, args):
        ref = args.get("variablesReference", 0)
        if not 1 <= ref <= len(self.handles):
            self.respond(request, error="unknown variable")
            return
        container = self.handles[ref - 1]
        variables = []
        if isinstance(container, dict):
            for key in sorted(container, key=str):
                if isinstance(key, str) and key.startswith("__"):
                    continue
                variables.append(self.variable(key, container[key]))
        elif isinstance(container, (list, tuple, set, frozenset)):
            for i, item in enumerate(container):
                variables.append(self.variable(i, item))
        else:
            for name in dir(container):
                if name.startswith("_"):
                    continue
                try:
                    attr = getattr(container, name)
                except Exception:
                    continue
                if not callable(attr):
                    variables.append(self.variable(name, attr))
        self.respond(request, {"variables": variables})

    def on_evaluate(self, request, args):
        if self.frame is None:
            self.respond(request, error="not stopped")
            return
        frame = self.frame_for(args.get("frameId", 1))
        locals_, globals_ = self.namespaces(frame)
        expression = args.get("expression", "")
        try:
            value = eval(expression, globals_, locals_)
        except Exception as e:
            self.respond(request, error="%s: %s" % (type(e).__name__, e))
            return
        self.respond(
            request,
            {
                "result": _short(value),
                "type": type(value).__name__,
                "variablesReference": self.handle_for(value)
                if not isinstance(value, _PRIMITIVE)
                else 0,
            },
        )

    # -- tracing -------------------------------------------------------------

    def depth(self, frame):
        n = 0
        while frame is not None:
            n += 1
            frame = frame.f_back
        return n

    def poll(self):
        # Requests that arrive while the program runs: breakpoints, pause, disconnect.
        while self.connected:
            message = self.read_message(False)
            if message is None:
                return
            self.handle(message)

    def output(self, text, rel=None, line=None):
        body = {"category": "console", "output": text}
        if rel is not None:
            body["source"] = {"name": _basename(rel), "path": self.rel_to_editor(rel)}
            body["line"] = line
        self.event("output", body)

    def interpolate(self, text, frame):
        # A logpoint's message with each {expression} evaluated in the frame.
        locals_, globals_ = self.namespaces(frame)
        out = []
        i = 0
        while i < len(text):
            if text.startswith("{{", i) or text.startswith("}}", i):
                out.append(text[i])
                i += 2
                continue
            if text[i] == "{":
                end = text.find("}", i)
                if end > i:
                    try:
                        out.append(str(eval(text[i + 1 : end], globals_, locals_)))
                    except Exception as e:
                        out.append("<%s: %s>" % (type(e).__name__, e))
                    i = end + 1
                    continue
            out.append(text[i])
            i += 1
        return "".join(out)

    def breakpoint_hit(self, frame):
        # Whether a breakpoint stops here: its condition, then its hit count, then a logpoint
        # writes its message instead of stopping.
        rel = self.rel_path(frame.f_code.co_filename)
        table = self.breakpoints.get(rel)
        bp = table.get(frame.f_lineno) if table else None
        if bp is None:
            return False
        if bp["condition"] is not None:
            locals_, globals_ = self.namespaces(frame)
            try:
                ok = eval(bp["condition"], globals_, locals_)
            except Exception as e:
                # As debugpy: stop, and say why once.
                ok = True
                if not bp["told"]:
                    bp["told"] = True
                    self.output(
                        "Error while evaluating the breakpoint condition %s: %s: %s\n"
                        % (bp["condition"], type(e).__name__, e),
                        rel,
                        frame.f_lineno,
                    )
            if not ok:
                return False
        if bp["hit"] is not None:
            bp["hits"] += 1
            if not _hit_ok(bp["hit"][0], bp["hit"][1], bp["hits"]):
                return False
        if bp["log"] is not None:
            self.output(self.interpolate(bp["log"], frame) + "\n", rel, frame.f_lineno)
            return False
        return True

    def stop_reason(self, frame):
        # The breakpoint first: its hit count and logpoint run even when a step stops here.
        hit = self.breakpoint_hit(frame)
        if self.pause_requested:
            return "pause"
        if self.mode == "step":
            return "step"
        if self.mode != "run":
            depth = self.depth(frame)
            if self.mode == "next" and depth <= self.step_depth:
                return "step"
            if self.mode == "out" and depth < self.step_depth:
                return "step"
        return "breakpoint" if hit else None

    def stop(self, frame, reason, exc):
        self.mode = "run"
        self.pause_requested = False
        self.frame = frame
        self.frames = []
        self.handles = []
        body = {"reason": reason, "threadId": 1, "allThreadsStopped": True}
        if exc is not None:
            body["description"] = _short(exc)
            body["text"] = type(exc).__name__
        self.event("stopped", body)
        self.resumed = False
        while self.connected and not self.resumed:
            message = self.read_message(True, 0.2)
            if message is not None:
                self.handle(message)
        self.frame = None
        self.frames = []
        self.handles = []
        self.exception = None
        if self.terminate_requested:
            supervisor.reload()

    def trace(self, frame, event, arg):
        if _basename(frame.f_code.co_filename) in _OWN_FILES:
            return None
        if event == "line":
            now = time.monotonic_ns()
            if now - self.last_poll > _POLL_NS:
                self.last_poll = now
                self.poll()
            if frame.f_back is None:
                self.uncaught = False
            reason = self.stop_reason(frame)
            if reason is not None:
                self.stop(frame, reason, None)
        elif event == "exception":
            # MicroPython's event carries no argument; the exception is the one being handled.
            exc = sys.exc_info()[1] if arg is None else arg[1] if isinstance(arg, tuple) else arg
            self.on_exception(frame, exc)
        return self.trace

    def caught(self, frame):
        # Whether an except clause of frame or a caller covers where they run. MicroPython
        # reports an exception in each frame it passes, Exception subclasses only.
        while frame is not None:
            if frame.f_catches:
                return True
            frame = frame.f_back
        return False

    def on_exception(self, frame, exc):
        name = type(exc).__name__
        if name in _NOT_ERRORS:
            return
        new = self.raised is None or self.raised[0] is not exc
        if new:
            self.raised = (exc, self.rel_path(frame.f_code.co_filename), frame.f_lineno)
            self.raised_stopped = False
        if frame.f_back is None:
            self.uncaught = True
        if self.raised_stopped or not self.connected:
            return
        if "raised" in self.filters and new:
            mode = "always"
        elif "uncaught" in self.filters and name not in _ITERATION and not self.caught(frame):
            # An except clause for another type re-raises: then it is checked again here.
            mode = "unhandled"
        else:
            return
        self.raised_stopped = True
        self.exception = (exc, mode)
        self.stop(frame, "exception", exc)

    def finish(self):
        # An exception that ended code.py, for the editor's Problems panel.
        if self.connected and self.uncaught and self.raised is not None:
            exc, rel, line = self.raised
            self.event(
                "circuitpython.uncaught",
                {
                    "path": self.rel_to_editor(rel),
                    "line": line,
                    "text": "%s: %s" % (type(exc).__name__, exc)
                    if str(exc)
                    else type(exc).__name__,
                },
            )
        if self.connected:
            self.event("exited", {"exitCode": 0})
            self.event("terminated")
            self.close()


def start(port, drive, token):
    adapter = Adapter(port, drive, token)
    adapter.wait_for_client()
    atexit.register(adapter.finish)
    sys.settrace(adapter.trace)
    return adapter
