"""A reload while a socket waits in accept(): python3 test_socket_reload.py /path/to/circuitpython

A saved file interrupts accept() with the reload; the program must reload and run the new
code.py, as the debug adapter does when a file is saved while it waits for the editor.
"""

import os, time
from harness import Run, check, drive

WAIT = """import wifi, socketpool
pool = socketpool.SocketPool(wifi.radio)
s = pool.socket(pool.AF_INET, pool.SOCK_STREAM)
s.bind(("127.0.0.1", 0))
s.listen(1)
print("accepting")
s.accept()
"""

d = drive(WAIT, name="SOCKRELOAD")
r = Run(["--drive", d])
waiting = r.wait_for("accepting", 15)
time.sleep(0.5)
open(os.path.join(d, "code.py"), "w").write('import gc\ngc.collect()\nprint("second run")\n')
again = r.wait_for("second run", 15)
time.sleep(0.5)
alive = r.p.poll() is None
r.p.kill()
check("accept() waits", waiting, r.text()[-300:])
check("a saved file reloads it and the new code.py runs", again and alive, r.text()[-400:])
print("DONE")
