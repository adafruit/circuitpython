# SPDX-FileCopyrightText: 2025 Scott Shawcroft for Adafruit Industries
# SPDX-License-Identifier: MIT

"""Test ssl against a real server."""

import pytest

CODE = """\
import hostnetwork, socketpool, ssl

pool = socketpool.SocketPool(hostnetwork.HostNetwork())
print("start")
context = ssl.create_default_context()
# The CI runner's connection to the server sometimes resets or times out.
for attempt in range(3):
    sock = context.wrap_socket(
        pool.socket(pool.AF_INET, pool.SOCK_STREAM),
        server_hostname="www.adafruit.com",
    )
    sock.settimeout(30)
    try:
        sock.connect(("www.adafruit.com", 443))
        break
    except OSError as e:
        print("connect failed:", e)
        sock.close()
else:
    raise RuntimeError("could not connect")
print("connected")
sock.send(b"GET /api/quotes.php HTTP/1.0\\r\\nHost: www.adafruit.com\\r\\n\\r\\n")
# The body can arrive after the headers, so read until the server closes.
response = b""
buf = bytearray(1024)
while True:
    n = sock.recv_into(buf)
    if n == 0:
        break
    response += buf[:n]
print(response)
sock.close()
print("done")
"""


@pytest.mark.circuitpy_drive({"code.py": CODE})
@pytest.mark.duration(90)
def test_https_fetch(board, circuitpython):
    """Fetch a page over TLS from the device."""
    circuitpython.serial.wait_for("start")
    circuitpython.wait_until_done()

    output = circuitpython.serial.all_output
    assert "Traceback" not in output
    assert "connected" in output
    assert "HTTP/1.1 200 OK" in output
    assert '"text"' in output  # a quote from /api/quotes.php
    assert "done" in output
