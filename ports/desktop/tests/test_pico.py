"""--board pico: a Pico's pins through the Pico bridge: python3 test_pico.py /path/to/circuitpython

Two tiers. On Linux and macOS a pretend bridge on a pseudo-terminal (fake_pico_bridge.py) checks
the board, digitalio, the buses and the error paths with no hardware. With a real bridge plugged
in (tools/pico-bridge) the hardware tier runs; it is skipped when there is none. Wiring for it,
through the environment:
  PICO_LOOP=GP2,GP3      a wire between two pins (digital loopback both ways)
  PICO_BME280=0x77       a BME280 on GP4 (SDA) / GP5 (SCL)
"""

import os, sys

from harness import HEADLESS, Run, check, drive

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
hardware_tier()
