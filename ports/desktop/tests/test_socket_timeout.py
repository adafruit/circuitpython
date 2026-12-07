"""A receive whose timeout runs out as the data comes: python3 test_socket_timeout.py /path/to/circuitpython

socket.recv_into with a timeout must not lose bytes that arrive just as the timeout expires: they
are returned, or left for the next receive. The computer sends single bytes at about the
program's timeout, many times; the program counts every byte it gets.
"""

import random, socket, threading, time
from harness import Run, check, drive

SENDS = 150

srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
srv.bind(("127.0.0.1", 0))
srv.listen(1)
port = srv.getsockname()[1]


def serve():
    c, _ = srv.accept()
    rnd = random.Random(7)
    for _ in range(SENDS):
        time.sleep(rnd.uniform(0.015, 0.045))
        c.sendall(b"x")
    time.sleep(0.1)
    c.sendall(b"E")
    time.sleep(1)
    c.close()


threading.Thread(target=serve, daemon=True).start()

CODE = (
    """import wifi, socketpool
pool = socketpool.SocketPool(wifi.radio)
s = pool.socket(pool.AF_INET, pool.SOCK_STREAM)
s.connect(("127.0.0.1", %d))
s.settimeout(0.03)
buf = bytearray(16)
got = 0
timeouts = 0
done = False
while not done:
    try:
        n = s.recv_into(buf)
    except OSError:
        timeouts += 1
        continue
    for b in buf[:n]:
        if b == ord("E"):
            done = True
        else:
            got += 1
print("received", got, "timeouts", timeouts > 0)
"""
    % port
)

r = Run(["--drive", drive(CODE)])
ok = r.wait_for("received", 30)
r.stop()
text = r.text()
check(
    "bytes that come as a receive times out are not lost",
    "received %d timeouts True" % SENDS in text,
    text[-400:],
)

# The same for datagrams: recvfrom_into returns one that comes as its timeout runs out.
udp = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
udp.bind(("127.0.0.1", 0))
uport = udp.getsockname()[1]

UDP = (
    """import wifi, socketpool
pool = socketpool.SocketPool(wifi.radio)
s = pool.socket(pool.AF_INET, pool.SOCK_DGRAM)
s.bind(("127.0.0.1", 0))
s.sendto(b"hello", ("127.0.0.1", %d))
s.settimeout(0.03)
buf = bytearray(16)
got = 0
timeouts = 0
while True:
    try:
        n, addr = s.recvfrom_into(buf)
    except OSError:
        timeouts += 1
        continue
    if buf[:n] == b"E":
        break
    got += 1
print("datagrams", got, "timeouts", timeouts > 0)
"""
    % uport
)

r = Run(["--drive", drive(UDP)])
udp.settimeout(10)
_, peer = udp.recvfrom(16)
rnd = random.Random(11)
for _ in range(SENDS):
    time.sleep(rnd.uniform(0.015, 0.045))
    udp.sendto(b"x", peer)
time.sleep(0.1)
udp.sendto(b"E", peer)
r.wait_for("datagrams", 20)
r.stop()
text = r.text()
check(
    "datagrams that come as a receive times out are not lost",
    "datagrams %d timeouts True" % SENDS in text,
    text[-400:],
)
