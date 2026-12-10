"""--board pico: a Pico's pins through the Pico bridge: python3 test_pico.py /path/to/circuitpython

Two tiers. On Linux and macOS a pretend bridge on a pseudo-terminal (fake_pico_bridge.py) checks
the board, digitalio, the buses and the error paths with no hardware. With a real bridge plugged
in (tools/pico-bridge) the hardware tier runs; it is skipped when there is none. Wiring for it,
through the environment:
  PICO_LOOP=GP2,GP3      a wire between two pins (digital loopback both ways)
  PICO_BME280=0x77       a BME280 on GP4 (SDA) / GP5 (SCL)
  PICO_SCK_COUNT=GP18,GP3   SPI0 SCK wired to a countio pin (an odd GP)
  PICO_SPI_LOOP=GP10,GP11,GP12   SCK, MOSI, MISO of one SPI with MOSI wired to MISO
"""

import os, subprocess, sys, time

from harness import BIN, HEADLESS, T, Run, check, drive

ON_PTY = sys.platform != "win32"


def run_with(env, src, expect, timeout=10, args=()):
    """(whether expect came, the console) of one code.py run with --board pico."""
    d = drive(src)
    r = Run(["--board", "pico", "--drive", d] + list(args), env=dict(HEADLESS, **env))
    ok = r.wait_for(expect, timeout)
    r.stop()
    return ok, r.text()


def fake_tier():
    from fake_pico_bridge import FakeBridge

    def fake_run(fake, src, expect, timeout=10):
        return run_with({"CIRCUITPY_PICO_BRIDGE": fake.path}, src, expect, timeout)

    f = FakeBridge("pico")
    # The comparison is made on the board: a long printed line can be split by the status bar.
    want = sorted(["GP%d" % i for i in range(29)] + ["A0", "A1", "A2", "LED"])
    ok, text = fake_run(
        f,
        'import board\nprint("id", board.board_id)\n'
        "got = sorted(n for n in dir(board) if n[0] in 'GAL')\n"
        "want = %r\n"
        'print("names", "same" if got == want else (sorted(set(want) - set(got)), sorted(set(got) - set(want))))\n'
        % want,
        "names ",
    )
    check("board_id pico", "id pico" in text, text)
    check("pin names GP0-GP28, A0-A2, LED", "names same" in text, text)

    ok, text = fake_run(
        f,
        "import board, digitalio\n"
        "d = digitalio.DigitalInOut(board.GP2)\nd.switch_to_output(True)\nprint('out', d.value)\n"
        "d.value = False\nprint('out', d.value)\n"
        "i = digitalio.DigitalInOut(board.GP3)\ni.switch_to_input(digitalio.Pull.UP)\nprint('in', i.value)\n",
        "in ",
    )
    check(
        "an output reads back what it was set to", "out True" in text and "out False" in text, text
    )
    check("an input with a pull-up reads high", "in True" in text, text)
    f.close()

    f = FakeBridge("pico_w")
    ok, text = fake_run(
        f,
        "import board, digitalio\n"
        "try:\n    digitalio.DigitalInOut(board.GP23)\n    print('taken')\n"
        "except ValueError as e:\n    print('VE', e)\n",
        "VE",
    )
    check("on a W board GP23 (the radio's) is refused", "Invalid pin" in text, text)
    f.close()

    f = FakeBridge("pico", close_after=4)
    ok, text = fake_run(
        f,
        "import board, digitalio, time\n"
        "d = digitalio.DigitalInOut(board.GP2)\nd.switch_to_output()\n"
        "try:\n    for i in range(20):\n        d.value = i & 1\n        time.sleep(0.05)\n    print('no error')\n"
        "except OSError as e:\n    print('OSError', e)\n",
        "OSError",
        timeout=15,
    )
    check("an unplugged bridge: OSError 'Pico bridge lost'", "Pico bridge lost" in text, text)

    f = FakeBridge("pico", silent=True)
    ok, text = fake_run(f, 'print("started")\n', "other firmware", timeout=10)
    check(
        "a Pico that does not answer HELLO: 'runs other firmware'",
        ok and "started" not in text,
        text,
    )
    f.close()

    import bridge as pb

    f = FakeBridge("pico", version=pb.VERSION + 1)
    ok, text = fake_run(f, 'print("started")\n', "started")
    check("a newer bridge version is accepted", ok, text)
    f.close()

    f = FakeBridge("pico", version=pb.VERSION_OLDEST - 1)
    ok, text = fake_run(f, 'print("started")\n', "speaks version", timeout=10)
    check(
        "a bridge older than the oldest version is refused",
        ok and "started" not in text and "pico-bridge-" in text,
        text,
    )
    f.close()

    f = FakeBridge("pico", caps=pb.CAP_ALL & ~pb.CAP_ONEWIRE)
    ok, text = fake_run(
        f,
        "import board, digitalio, onewireio\n"
        "try:\n    onewireio.OneWire(board.GP2)\n    print('made')\n"
        "except NotImplementedError as e:\n    print('refused', 'pico-bridge-' in str(e))\n"
        "d = digitalio.DigitalInOut(board.GP3)\nd.switch_to_output(True)\nprint('after', d.value)\n",
        "after ",
    )
    check(
        "a bridge without 1-Wire: an error naming the firmware update",
        "refused True" in text,
        text,
    )
    check("and the bridge is not lost", "after True" in text and "lost" not in text, text)
    check(
        "no 1-Wire command went to it",
        not any(
            c in (pb.ONEWIRE_RESET, pb.ONEWIRE_READ_BIT, pb.ONEWIRE_WRITE_BIT)
            for c, _ in f.requests
        ),
        f.requests,
    )
    f.close()


def fake_buses():
    from fake_pico_bridge import FakeBridge

    def fake_run(fake, src, expect, timeout=10):
        return run_with({"CIRCUITPY_PICO_BRIDGE": fake.path}, src, expect, timeout)

    f = FakeBridge("pico", present=(0x77,))
    ok, text = fake_run(
        f,
        "import board, busio\n"
        "i2c = busio.I2C(board.GP5, board.GP4)\nwhile not i2c.try_lock():\n    pass\n"
        "print('scan', [hex(a) for a in i2c.scan()])\n"
        "try:\n    i2c.writeto(0x10, b'x')\n    print('wrote')\nexcept OSError as e:\n    print('errno', e.errno)\n"
        "b = bytearray(1)\ni2c.writeto_then_readfrom(0x77, bytes([0xD0]), b)\nprint('id', hex(b[0]))\n",
        "id ",
    )
    check("I2C scan finds the fake's device", "scan ['0x77']" in text, text)
    check("I2C write to an absent address: OSError errno 19", "errno 19" in text, text)
    check("I2C register read", "id 0x60" in text, text)

    ok, text = fake_run(
        f,
        "import board, busio\n"
        "try:\n    busio.I2C(board.GP0, board.GP2)\n    print('made')\n"
        "except ValueError as e:\n    print('VE', e)\n",
        "VE",
    )
    check("I2C on GP0/GP2 (not a pair): Invalid pins", "Invalid pins" in text, text)

    f.spi_data.clear()
    ok, text = fake_run(
        f,
        "import board, busio\n"
        "spi = busio.SPI(board.GP18, MOSI=board.GP19)\nwhile not spi.try_lock():\n    pass\n"
        "spi.configure(baudrate=8000000)\n"
        "spi.write(bytes(i & 255 for i in range(10000)))\nprint('sent')\n",
        "sent",
    )
    check(
        "SPI write of 10000 bytes arrives whole and in order",
        bytes(f.spi_data[-10000:]) == bytes(i & 255 for i in range(10000)),
        len(f.spi_data),
    )
    f.close()

    f = FakeBridge("pico", fail_spi_write=2)
    ok, text = fake_run(
        f,
        "import board, busio\n"
        "spi = busio.SPI(board.GP18, MOSI=board.GP19, MISO=board.GP16)\nwhile not spi.try_lock():\n    pass\n"
        "try:\n    spi.write(bytes(10000))\n    b = bytearray(2)\n    spi.readinto(b)\n    print('no error')\n"
        "except OSError as e:\n    print('OSError', e)\n",
        "OSError",
    )
    check("a failed SPI write shows at the next waited call", "Pico bridge lost" in text, text)
    f.close()

    f = FakeBridge("pico")
    ok, text = fake_run(
        f,
        "import board, busio\n"
        "a = busio.I2C(board.GP5, board.GP4)\n"
        "try:\n    b = busio.I2C(board.GP7, board.GP6)\n    print('second made')\n"
        "except ValueError as e:\n    print('VE', e)\n"
        "s = busio.SPI(board.GP18, MOSI=board.GP19)\n"
        "try:\n    t = busio.SPI(board.GP10, MOSI=board.GP11)\n    print('second made')\n"
        "except ValueError as e:\n    print('VE', e)\n"
        "a.deinit()\nb = busio.I2C(board.GP7, board.GP6)\nprint('after deinit ok')\n",
        "after deinit",
    )
    check(
        "a second I2C or SPI while one is open: ValueError",
        text.count("VE ") == 2 and "second made" not in text,
        text,
    )
    check("after deinit() a new I2C can be made", "after deinit ok" in text, text)
    f.close()

    f = FakeBridge("pico")
    ok, text = fake_run(
        f,
        "import board, busio\n"
        "spi = busio.SPI(board.GP18, MOSI=board.GP19)\nwhile not spi.try_lock():\n    pass\n"
        "for _ in range(5):\n    spi.configure(baudrate=8000000, polarity=0, phase=0)\n    spi.write(b'abc')\n"
        "spi.configure(baudrate=4000000)\nspi.write(b'd')\nprint('done')\n",
        "done",
    )
    configs = [c for c, _ in f.requests if c == bridge_pb().SPI_CONFIG]
    check(
        "SPI configure() with the same settings is not sent again", len(configs) == 3, len(configs)
    )
    f.close()

    f = FakeBridge("pico", stale=True)
    ok, text = fake_run(f, 'print("started")\n', "started")
    check("a stale reply before HELLO's does not stop the start", ok, text)
    f.close()


def fake_stage2():
    from fake_pico_bridge import FakeBridge

    def fake_run(fake, src, expect, timeout=10):
        return run_with({"CIRCUITPY_PICO_BRIDGE": fake.path}, src, expect, timeout)

    pb = bridge_pb()
    f = FakeBridge("pico")
    ok, text = fake_run(
        f,
        "import analogio, board\n"
        "print('adc', analogio.AnalogIn(board.GP26).value)\n"
        "try:\n    analogio.AnalogIn(board.GP2)\nexcept ValueError as e:\n    print('VE', e)\n",
        "VE",
    )
    check("AnalogIn on GP26: 12 bits as 16", "adc 16003" in text, text)
    check("AnalogIn on GP2: Invalid pin", "VE Invalid pin" in text, text)

    ok, text = fake_run(
        f,
        "import board, digitalio, pwmio\n"
        "p = pwmio.PWMOut(board.GP15, frequency=1000, duty_cycle=0x8000, variable_frequency=True)\n"
        "p.duty_cycle = 0x4000\np.frequency = 2000\nprint('pwm', p.frequency, p.duty_cycle)\n"
        "p.deinit()\nd = digitalio.DigitalInOut(board.GP15)\nd.switch_to_output(True)\nprint('gpio', d.value)\n",
        "gpio",
    )
    check("PWMOut: frequency and duty_cycle change", "pwm 2000 16384" in text, text)
    stops = [i for i, (c, p) in enumerate(f.requests) if c == pb.PWM_STOP]
    configs = [i for i, (c, p) in enumerate(f.requests) if c == pb.GPIO_CONFIG and p[0] == 15]
    check(
        "PWMOut.deinit(): off on the bridge before the pin is GPIO again",
        "gpio True" in text and stops and configs and stops[-1] < configs[-1],
        text,
    )

    ok, text = fake_run(
        f,
        "import board, digitalio, neopixel_write\n"
        "d = digitalio.DigitalInOut(board.GP16)\nd.switch_to_output()\n"
        "neopixel_write.neopixel_write(d, bytes([1, 2, 3]))\n"
        "try:\n    neopixel_write.neopixel_write(d, bytes(5000))\nexcept ValueError as e:\n    print('VE', e)\n",
        "VE",
    )
    check(
        "neopixel_write: the bytes reach the bridge",
        (16, b"\x01\x02\x03") in f.neopixels,
        f.neopixels,
    )
    check("neopixel_write over 4095 bytes: ValueError", "4095" in text, text)

    f.uart_echo = True
    ok, text = fake_run(
        f,
        "import board, busio, digitalio\n"
        "u = busio.UART(board.GP0, board.GP1, baudrate=115200, timeout=0.5)\n"
        "u.write(b'hello')\nprint('waiting', u.in_waiting)\nprint('read', u.read(5))\n"
        "try:\n    busio.UART(board.GP2, board.GP3)\nexcept ValueError as e:\n    print('VE', e)\n"
        "u.deinit()\nd = digitalio.DigitalInOut(board.GP0)\nprint('freed')\n",
        "freed",
    )
    check(
        "UART on GP0/GP1: written bytes come back",
        "read b'hello'" in text and "waiting 5" in text,
        text,
    )
    check("UART on GP2/GP3: Invalid pins", "VE Invalid pins" in text, text)

    ok, text = fake_run(
        f,
        "import board, busio\n"
        "a = busio.UART(board.GP0, board.GP1, timeout=0.5)\nb = busio.UART(board.GP4, board.GP5, timeout=0.5)\n"
        "a.write(b'aa')\nb.write(b'bbb')\nprint('two', a.read(2), b.read(3))\n"
        "try:\n    busio.UART(board.GP12, board.GP13)\nexcept ValueError as e:\n    print('VE', e)\n"
        "b.deinit()\nc = busio.UART(board.GP8, board.GP9)\nprint('twodone')\n",
        "twodone",
    )
    check("two UARTs at once, each gets its own bytes", "two b'aa' b'bbb'" in text, text)
    check("a third UART: UART peripheral in use", "VE UART peripheral in use" in text, text)
    check(
        "a UART let go is there for another pin pair",
        "twodone" in text and "Error" not in text,
        text,
    )
    f.uart_echo = False

    # RP2350: TX also on GPn with n % 4 == 2, RX on 3 (the UART_AUX function).
    f2 = FakeBridge("pico2")
    f2.uart_echo = True
    ok, text = fake_run(
        f2,
        "import board, busio\nu = busio.UART(board.GP2, board.GP3, timeout=0.5)\n"
        "u.write(b'aux')\nprint('aux', u.read(3))\n",
        "aux",
    )
    f2.close()
    check("Pico 2: UART on GP2/GP3 (UART_AUX)", "aux b'aux'" in text, text)

    f.enc_steps[2] = 8
    ok, text = fake_run(
        f,
        "import board, rotaryio\n"
        "e = rotaryio.IncrementalEncoder(board.GP2, board.GP3)\nprint('pos', e.position)\n"
        "e.position = 10\nprint('pos', e.position)\n",
        "pos 1",
    )
    check(
        "IncrementalEncoder: the bridge's quarter steps / 4",
        "pos 2" in text and "pos 10" in text,
        text,
    )

    f.pulses_in = [100, 200, 300]
    ok, text = fake_run(
        f,
        "import array, board, pulseio\n"
        "p = pulseio.PulseIn(board.GP5, maxlen=10)\nprint('in', len(p), p[1], p.popleft())\n"
        "o = pulseio.PulseOut(board.GP6, frequency=38000, duty_cycle=0x8000)\n"
        "o.send(array.array('H', [9000, 4500, 560]))\nprint('sent')\n",
        "sent",
    )
    check("PulseIn: what the bridge timed", "in 3 200 100" in text, text)
    check(
        "PulseOut: the durations and duty reach the bridge",
        (6, 0x8000, [9000, 4500, 560]) in f.pulses_out,
        f.pulses_out,
    )

    f.pulses_in = list(range(1, 301))
    ok, text = fake_run(
        f,
        "import board, pulseio\n"
        "p = pulseio.PulseIn(board.GP5, maxlen=500)\nprint('many', len(p), p[299])\n",
        "many",
    )
    check("PulseIn: 300 waiting pulses all arrive", "many 300 300" in text, text)

    # A fast signal: new pulses come in before every read, the program must still go on.
    f.pulses_in = []
    f.pulses_stream = 20
    ok, text = fake_run(
        f,
        "import board, pulseio\n"
        "p = pulseio.PulseIn(board.GP5, maxlen=100)\nprint('stream', len(p) > 0)\n",
        "stream",
    )
    f.pulses_stream = 0
    check("PulseIn: a pulse stream does not hang the program", "stream True" in text, text)

    f.ow_present = True
    f.ow_bits = [1, 0, 1]
    ok, text = fake_run(
        f,
        "import board, onewireio\n"
        "ow = onewireio.OneWire(board.GP4)\n"
        "print('ow', ow.reset(), [ow.read_bit() for _ in range(4)])\n"
        "ow.write_bit(True)\now.write_bit(False)\now.deinit()\n"
        "ow = onewireio.OneWire(board.GP4)\nprint('owdone')\n",
        "owdone",
    )
    check(
        "OneWire: reset and bits are timed on the bridge",
        "ow False [True, False, True, True]" in text,
        text,
    )
    check("OneWire: written bits reach the bridge", f.ow_written == [(4, 1), (4, 0)], f.ow_written)
    check("OneWire: standard timing unless the board file asks", f.ow_flags == {0}, f.ow_flags)

    # Bits that read 0 for a long while are a DS18B20 converting, not a missing pull-up: no hint.
    f.ow_zero = True
    ok, text = fake_run(
        f,
        "import board, onewireio\now = onewireio.OneWire(board.GP4)\n"
        "print('converting', not ow.reset(), sum(ow.read_bit() for _ in range(200)))\nprint('zdone')\n",
        "zdone",
    )
    check(
        "OneWire: zeros alone give no hint",
        "converting True 0" in text and "pull-up" not in text,
        text,
    )
    f.ow_zero = False

    # Nobody answers and the line stays low: the library reads no bits, the reset says it.
    f.ow_line_low = True
    f.ow_present = False
    ok, text = fake_run(
        f,
        "import board, onewireio\now = onewireio.OneWire(board.GP4)\nprint('low', ow.reset())\n",
        "low",
    )
    check(
        "OneWire: a line low after a reset: the hint",
        "stays low" in text and "low True" in text,
        text,
    )
    check("OneWire: the hint once", text.count("4.7 kOhm") == 1, text)
    f.ow_line_low = False

    # [board] onewire = "internal-pullup": the Pico's own pull-up and a late sample, said at the start.
    bf = os.path.join(T, "onewire_board.toml")
    open(bf, "w").write('[board]\nonewire = "internal-pullup"\n')
    f.ow_flags = set()
    ok, text = run_with(
        {"CIRCUITPY_PICO_BRIDGE": f.path},
        "import board, onewireio\now = onewireio.OneWire(board.GP4)\nprint('weak', ow.reset())\n",
        "weak",
        args=("--board-file", bf),
    )
    check(
        "OneWire: internal-pullup reaches the bridge",
        f.ow_flags == {pb.ONEWIRE_INTERNAL_PULLUP},
        f.ow_flags,
    )
    check("OneWire: internal-pullup is said to be out of spec", "out of spec" in text, text)

    f.count_preset[5] = 1234
    ok, text = fake_run(
        f,
        "import board, countio, digitalio\n"
        "c = countio.Counter(board.GP5, edge=countio.Edge.FALL, pull=digitalio.Pull.UP)\n"
        "print('count', c.count)\nc.count = 10\nprint('set', c.count)\n"
        "for pin, kw in ((board.GP4, {}), (board.GP7, {'edge': countio.Edge.RISE_AND_FALL})):\n"
        "    try:\n        countio.Counter(pin, **kw)\n    except Exception as e:\n"
        "        print('refused', type(e).__name__, e)\n"
        "c.deinit()\nc = countio.Counter(board.GP5)\nprint('again', c.count)\nprint('cdone')\n",
        "cdone",
    )
    check("Counter: what the Pico counted", "count 1234" in text, text)
    check(
        "Counter: FALL with a pull-up reaches the Pico",
        f.count_starts[:1] == [(5, 1, 1)],
        f.count_starts,
    )
    check("Counter: count = n counts on from n", "set 10" in text, text)
    check(
        "Counter: an even pin is refused as on a Pico",
        "refused RuntimeError Pin must be on PWM Channel B" in text,
        text,
    )
    check(
        "Counter: RISE_AND_FALL is refused as on a Pico",
        "refused NotImplementedError RISE_AND_FALL not available on this chip" in text,
        text,
    )
    check(
        "Counter: deinit lets the pin go; a new one counts from 0",
        "again 0" in text,
        text,
    )

    # Contact bounce at a detent: one quarter step back must not move the position.
    # The program waits for GP10, reads, waits for GP11, reads; the test turns the knob in between.
    f.enc_steps[2] = 0
    d = drive(
        "import board, digitalio, rotaryio\n"
        "e = rotaryio.IncrementalEncoder(board.GP2, board.GP3)\n"
        "a = digitalio.DigitalInOut(board.GP10)\nb = digitalio.DigitalInOut(board.GP11)\n"
        "while not a.value:\n    pass\nfirst = e.position\n"
        "while not b.value:\n    pass\nprint('first', first)\nprint('bounced', e.position)\n"
    )

    def wait_request(test, after=0):
        for _ in range(100):
            if any(test(c, q) for c, q in list(f.requests)[after:]):
                return
            time.sleep(0.1)

    r = Run(["--board", "pico", "--drive", d], env=dict(HEADLESS, CIRCUITPY_PICO_BRIDGE=f.path))
    wait_request(lambda c, q: c == pb.GPIO_CONFIG and q[0] == 11)
    f.enc_steps[2] = 4  # one detent on
    seen = len(f.requests)
    f.pulls[10] = pb.PULL_UP
    wait_request(lambda c, q: c == pb.ENCODER_READ, seen)
    f.enc_steps[2] = 3  # a quarter step back
    f.pulls[11] = pb.PULL_UP
    r.wait_for("bounced", 10)
    r.stop()
    text = r.text()
    check(
        "IncrementalEncoder: a quarter step back at a detent keeps the position",
        "first 1" in text and "bounced 1" in text,
        text,
    )

    # A program that ends with everything still on: the next one gets the pins back.
    ok, text = fake_run(
        f,
        "import board, busio, pwmio\n"
        "u = busio.UART(board.GP0, board.GP1)\np = pwmio.PWMOut(board.GP15)\nprint('left on')\n",
        "left on",
    )
    ok, text = fake_run(
        f,
        "import board, busio, pwmio\n"
        "u = busio.UART(board.GP0, board.GP1)\np = pwmio.PWMOut(board.GP15)\nprint('again')\n",
        "again",
    )
    check("a new program gets the UART and PWM pins again", ok and "Error" not in text, text)
    f.close()


def bridge_pb():
    import fake_pico_bridge

    return fake_pico_bridge.pb


def hardware_tier():
    d = drive('print("pico up")\n')
    r = Run(["--board", "pico", "--drive", d])
    up = r.wait_for("pico up", 8)
    r.stop()
    text = r.text()
    if not up and "no Pico bridge found" in text:
        print("SKIP hardware tier: no Pico bridge found")
        return
    check("program starts with --board pico", up, text)
    # switch_to_output() sends the level before the direction: the bridge must keep it.
    ok, text = run_with(
        {},
        "import board, digitalio\n"
        "d = digitalio.DigitalInOut(board.GP2)\nd.switch_to_output(True)\nprint('first', d.value)\n"
        "d.switch_to_input()\nd.switch_to_output(False)\nprint('second', d.value)\n",
        "second",
    )
    check(
        "switch_to_output(True) drives high, (False) low",
        "first True" in text and "second False" in text,
        text,
    )
    # A program killed in the middle of a 4 KB write leaves half a frame in the bridge.
    try:
        import serial
    except ImportError:
        serial = None
    found = subprocess.run(
        [BIN, "--list-usb", "CAFE:4005:0"], capture_output=True, text=True, timeout=20
    ).stdout.split()
    if serial is not None and found:
        with serial.Serial(found[0]) as s:
            s.write((4096 + 2).to_bytes(2, "little") + bytes([1, 0x31]) + bytes(100))
        ok, text = run_with({}, 'print("restarted")\n', "restarted")
        check("a start after half a frame was left in the bridge", ok, text)
    loop = os.environ.get("PICO_LOOP")
    if loop:
        a, b = loop.split(",")
        ok, text = run_with(
            {},
            "import board, digitalio\n"
            "o = digitalio.DigitalInOut(board.%s)\no.switch_to_output()\n"
            "i = digitalio.DigitalInOut(board.%s)\ni.switch_to_input(digitalio.Pull.DOWN)\n"
            "r = []\nfor v in (True, False, True):\n    o.value = v\n    r.append(i.value)\nprint('loop', r)\n"
            % (a, b),
            "loop",
        )
        check("loopback %s -> %s" % (a, b), "loop [True, False, True]" in text, text)
    count = os.environ.get("PICO_SCK_COUNT")
    if count:
        # Writes the program does not wait for still happen, in order, before a later read.
        sck, cnt = count.split(",")
        ok, text = run_with(
            {},
            "import board, busio, countio, digitalio\n"
            "c = countio.Counter(board.%s, edge=countio.Edge.RISE)\n"
            "o = digitalio.DigitalInOut(board.%s)\no.switch_to_output(False)\n"
            "for _ in range(500):\n    o.value = True\n    o.value = False\n"
            "n1 = c.count\no.deinit()\n"
            "spi = busio.SPI(board.%s, MOSI=board.GP19)\nspi.try_lock()\nspi.configure(baudrate=1000000)\n"
            "c.reset()\nspi.write(bytes(5000))\nn2 = c.count\nprint('count', n1, n2)\n"
            % (cnt, sck, sck),
            "count",
            timeout=20,
        )
        check(
            "500 pin pulses and 5000 SPI bytes counted on %s" % cnt,
            "count 500 40000" in text,
            text,
        )
    sloop = os.environ.get("PICO_SPI_LOOP")
    if sloop:
        sck, mosi, miso = sloop.split(",")
        ok, text = run_with(
            {},
            "import board, busio\n"
            "spi = busio.SPI(board.%s, MOSI=board.%s, MISO=board.%s)\nspi.try_lock()\n"
            "spi.configure(baudrate=8000000)\n"
            "out = bytes((i * 7 + 3) & 255 for i in range(10000))\ninp = bytearray(len(out))\n"
            "spi.write_readinto(out, inp)\nspi.write(bytes(range(256)) * 20)\n"
            "b = bytearray(16)\nspi.readinto(b, write_value=0x5A)\n"
            "print('sloop', inp == out, b == bytes([0x5A] * 16))\n" % (sck, mosi, miso),
            "sloop",
            timeout=20,
        )
        check(
            "SPI loopback %s -> %s, also after a write" % (mosi, miso),
            "sloop True True" in text,
            text,
        )
    bme = os.environ.get("PICO_BME280")
    if bme:
        ok, text = run_with(
            {},
            "import board, busio\n"
            "i2c = busio.I2C(board.GP5, board.GP4)\nwhile not i2c.try_lock():\n    pass\n"
            "b = bytearray(1)\ni2c.writeto_then_readfrom(%s, bytes([0xD0]), b)\nprint('id', hex(b[0]))\n"
            % bme,
            "id ",
        )
        check("BME280 chip id over I2C", "id 0x60" in text, text)


if ON_PTY and "--hardware-only" not in sys.argv:
    fake_tier()
    fake_buses()
    fake_stage2()
hardware_tier()
