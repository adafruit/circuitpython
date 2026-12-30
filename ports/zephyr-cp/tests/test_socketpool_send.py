# SPDX-FileCopyrightText: 2026 Mikey Sklar for Adafruit Industries
# SPDX-License-Identifier: MIT

"""Test that socket.send() honors the socket timeout when the peer stops reading."""

import socket
import threading
import time

import pytest

pytestmark = pytest.mark.native_sim_rt

PORT = 8093

CODE = f"""\
import hostnetwork, socketpool, time

pool = socketpool.SocketPool(hostnetwork.HostNetwork())
s = pool.socket(pool.AF_INET, pool.SOCK_STREAM)
s.settimeout(1)
s.connect(("127.0.0.1", {PORT}))
chunk = bytes(1024)
start = time.monotonic()
try:
    while True:
        s.send(chunk)
except OSError as e:
    print("send error", e.errno, "after %.1f s" % (time.monotonic() - start))
s.close()
"""


@pytest.fixture
def stalled_reader():
    """Accept one connection and never read from it."""
    srv = socket.socket()
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    # A small receive buffer makes the device's send buffer fill quickly.
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 4096)
    srv.bind(("127.0.0.1", PORT))
    srv.listen(1)

    def hold():
        conn, _ = srv.accept()
        time.sleep(30)
        conn.close()

    threading.Thread(target=hold, daemon=True).start()
    yield
    srv.close()


@pytest.mark.circuitpy_drive({"code.py": CODE})
@pytest.mark.duration(30)
def test_send_times_out_when_reader_stalls(stalled_reader, circuitpython):
    """With the buffer full, send() waits for the timeout instead of raising EAGAIN at once."""
    circuitpython.wait_until_done()

    output = circuitpython.serial.all_output
    assert "send error" in output
    assert "send error 11 " not in output  # EAGAIN
    elapsed = float(output.split("after ")[1].split(" s")[0])
    assert elapsed >= 0.9
