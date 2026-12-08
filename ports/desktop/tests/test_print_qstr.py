"""Names printed with %q past the second argument: python3 test_print_qstr.py /path/to/circuitpython

An enum value prints as module.Type.NAME. On 64-bit Windows the third and later arguments of a
call go on the stack, and an int there has an undefined upper half; %q must still read it.
"""

from harness import Run, check, drive

CODE = """import busio, supervisor
print("reason", supervisor.RunReason.STARTUP)
print("parity", busio.UART.Parity.EVEN)
print("run", supervisor.runtime.run_reason)
print("all printed")
"""

r = Run(["--drive", drive(CODE, name="PRINTQSTR")])
r.wait_for("all printed", 15)
r.p.kill()
out = r.text()
check("an enum value prints its name", "reason supervisor.RunReason.STARTUP" in out, out[-300:])
check("busio.UART.Parity prints its name", "parity busio.UART.Parity.EVEN" in out, out[-300:])
check("supervisor.runtime.run_reason prints", "run supervisor.RunReason." in out, out[-300:])
print("DONE")
