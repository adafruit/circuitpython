#!/usr/bin/env python3
# This file is part of the CircuitPython project: https://circuitpython.org
#
# SPDX-FileCopyrightText: Copyright (c) 2026 Dan Halbert for Adafruit Industries
#
# SPDX-License-Identifier: MIT
"""Post-link check: fail the build if unwanted libgcc routines are linked.

--double: single-precision builds must not link libgcc double routines.

On chips with a single-precision FPU, CircuitPython uses 32-bit floats, and
any use of double goes through libgcc's software routines. Linking even one
of them is expensive. For example, __aeabi_f2d (float to double) shares an
object file with the double add and subtract routines, so a single
(double)f cast adds about 1 kB of flash.

Some libgcc routines use double internally. For example, the float to
64-bit integer conversions are written with double arithmetic, so a
(uint64_t)f cast also links the double routines.

--div64: SAMD21 builds must not link libgcc's 64-bit division.

This tool fails if any of the checked routines is linked into the ELF. It
then disassembles the ELF and follows calls back through libgcc to report
which CircuitPython functions are responsible, and what to use instead.

Usage:
    check_unwanted_libcalls.py [--double] [--div64] firmware.elf
"""

import argparse
import bisect
import re
import subprocess
import sys

NM = "arm-none-eabi-nm"
OBJDUMP = "arm-none-eabi-objdump"

# The ARM run-time ABI names of libgcc's double-precision routines.
DOUBLE_ROUTINE_RE = re.compile(
    r"__aeabi_(?:d(?:add|sub|rsub|mul|div|neg|cmp\w+|2iz|2uiz|2lz|2ulz|2f)"
    r"|cd\w+|f2d|i2d|ui2d|l2d|ul2d)"
)

# What to do instead, keyed by the libgcc routine that CircuitPython code calls.
ADVICE = {
    "__aeabi_f2d": "converts a float to double, e.g. (double)f passed to a %g format.\n"
    "      Use float_to_double(f) instead of the cast.",
    "__aeabi_d2f": "converts a double to float, e.g. (mp_float_t)d.\n"
    "      Use double_to_float(d) instead of the cast.",
    "__aeabi_f2ulz": "converts a float to uint64_t. libgcc does this with double arithmetic.\n"
    "      Use float_to_uint64(f) instead of the cast.",
    "__aeabi_f2lz": "converts a float to int64_t. libgcc does this with double arithmetic.\n"
    "      Convert to a 32-bit integer if the range allows, or use float_to_uint64()\n"
    "      on a non-negative value.",
}
OTHER_ADVICE = (
    "does double-precision arithmetic or conversion.\n"
    "      Use mp_float_t, and write constants with MICROPY_FLOAT_CONST()\n"
    "      so they are not doubles."
)

DOUBLE_CHECK = {
    "routines": DOUBLE_ROUTINE_RE,
    "what": "libgcc double-precision routines",
    "why": "This is a single-precision build, so they add flash for software\ndouble math.",
    "advice": ADVICE,
    "other_advice": OTHER_ADVICE,
}

DIV64_CHECK = {
    "routines": re.compile(r"__aeabi_u?ldivmod"),
    "what": "libgcc 64-bit division",
    "why": "On SAMD21 nothing else needs it, so it adds about 300 bytes of flash.",
    "advice": {},
    "other_advice": "divides or takes the remainder of a 64-bit integer.\n"
    "      Split the calculation so that it divides 32-bit values.",
}

# GCC adds suffixes such as .part.0, .constprop.0 and .lto_priv.0 to the
# functions it splits or specializes. Strip them to get the C function name.
SUFFIX_RE = re.compile(r"\.(?:part|constprop|isra|lto_priv|cold)\.\d+")


def is_libgcc(name):
    return name.startswith("__")


def main():
    parser = argparse.ArgumentParser(
        description="Check that a build links no unwanted libgcc routines."
    )
    parser.add_argument("elf", help="linked firmware ELF")
    parser.add_argument("--double", action="store_true", help="check for double routines")
    parser.add_argument("--div64", action="store_true", help="check for 64-bit division")
    args = parser.parse_args()
    checks = [c for c, on in ((DOUBLE_CHECK, args.double), (DIV64_CHECK, args.div64)) if on]
    if not checks:
        parser.error("give --double and/or --div64")

    # Several names can share an address, e.g. __aeabi_dmul and __muldf3.
    # Prefer the __aeabi_ name when reporting.
    nm = subprocess.run(
        [NM, "--defined-only", args.elf], capture_output=True, text=True, check=True
    ).stdout
    aeabi_names = {}  # address -> __aeabi_ name
    found = [(check, {}) for check in checks]  # (check, {address -> routine name})
    for line in nm.splitlines():
        parts = line.split()
        if len(parts) == 3 and parts[2].startswith("__aeabi_"):
            addr = int(parts[0], 16) & ~1
            aeabi_names[addr] = parts[2]
            for check, addrs in found:
                if check["routines"].fullmatch(parts[2]):
                    addrs[addr] = parts[2]
    found = [(check, addrs) for check, addrs in found if addrs]
    if not found:
        return 0

    dis = subprocess.run(
        [OBJDUMP, "-d", args.elf], capture_output=True, text=True, check=True
    ).stdout
    func_re = re.compile(r"^([0-9a-f]+) <([^>]+)>:$")
    # Any direct branch, including conditional ones, e.g.
    # "   2b488:  f7d9 fbfe   bl  4c88 <__aeabi_f2d>".
    branch_re = re.compile(r"^\s*[0-9a-f]+:\s+[0-9a-f ]+\tb[a-z.]*\s+([0-9a-f]+) <")
    # Linker veneers (long-branch trampolines) jump through a literal word.
    word_re = re.compile(r"^\s*[0-9a-f]+:\s+([0-9a-f]{8})\s+\.word\s")

    starts = []  # function start addresses, in disassembly order
    names = {}  # start address -> name
    calls = []  # (caller start address, target address)
    veneers = {}  # veneer start address -> target address
    cur = None
    for line in dis.splitlines():
        m = func_re.match(line)
        if m:
            cur = int(m.group(1), 16)
            starts.append(cur)
            names[cur] = aeabi_names.get(cur, m.group(2))
            for _, addrs in found:
                names[cur] = addrs.get(cur, names[cur])
            continue
        if cur is not None and names[cur].endswith("_veneer"):
            m = word_re.match(line)
            if m:
                veneers[cur] = int(m.group(1), 16) & ~1
            continue
        m = branch_re.match(line)
        if m and cur is not None:
            calls.append((cur, int(m.group(1), 16)))
    starts.sort()

    def containing(addr):
        i = bisect.bisect_right(starts, addr) - 1
        if i < 0:
            return None
        # Report a call through a veneer as a call to the veneer's target.
        if starts[i] in veneers:
            return containing(veneers[starts[i]])
        return starts[i]

    # libgcc jumps into the middle of other routines, so map targets to the
    # function that contains them.
    callees = {}  # function -> set of functions it calls
    for caller, target in calls:
        callee = containing(target)
        if callee is not None and callee != caller:
            callees.setdefault(caller, set()).add(callee)

    for check, addrs in found:
        # Find the libgcc routines that are checked routines or reach one.
        tainted = set(addrs)
        changed = True
        while changed:
            changed = False
            for fn, cs in callees.items():
                if fn not in tainted and is_libgcc(names[fn]) and cs & tainted:
                    tainted.add(fn)
                    changed = True

        # Report CircuitPython functions that call a tainted libgcc routine.
        callers = {}  # libgcc routine name -> set of calling C function names
        for fn, cs in callees.items():
            if is_libgcc(names[fn]):
                continue
            for c in cs & tainted:
                callers.setdefault(names[c], set()).add(SUFFIX_RE.sub("", names[fn]))

        print(f"\nERROR: {args.elf} links {check['what']}:")
        print(f"  {', '.join(sorted(set(addrs.values())))}")
        print(check["why"], "Fix the calling code:\n")
        for routine in sorted(callers):
            print(f"  {routine} {check['advice'].get(routine, check['other_advice'])}")
            print(f"      Called from: {', '.join(sorted(callers[routine]))}\n")
        if not callers:
            print("  No direct calls found. They may be reached through a function pointer.\n")
    print("See tools/check_unwanted_libcalls.py.")
    return 1


if __name__ == "__main__":
    sys.exit(main())
