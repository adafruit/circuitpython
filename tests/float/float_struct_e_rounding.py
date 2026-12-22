# Test struct pack with 'e' typecode: rounding to nearest, ties to even, the
# carry into the exponent, subnormals, and values too large for a half-float.

try:
    import struct
except ImportError:
    print("SKIP")
    raise SystemExit

# Each value is exact in single precision, so every port packs the same value.
test_values = (
    2047.5,  # a tie: rounds to 2048, carrying into the exponent
    2047.75,  # rounds up to 2048, carrying into the exponent
    1 - 2**-12,  # a tie: rounds to 1.0, carrying into the exponent
    2049.0,  # a tie: rounds down to the even 2048
    2051.0,  # a tie: rounds up to the even 2052
    1 + 2**-11,  # a tie: rounds down to the even 1.0
    1 + 3 * 2**-11,  # a tie: rounds up to the even 1 + 2**-9
    65504.0,  # the largest half-float
    65519.0,  # rounds down to 65504
    2**-14,  # the smallest normal half-float
    2**-14 - 2**-25,  # a tie: rounds up to the smallest normal
    2**-24,  # the smallest subnormal
    3 * 2**-25,  # a tie: rounds up to the even 2 * 2**-24
    2**-25,  # a tie: rounds down to the even 0
    2**-26,  # rounds down to 0
    2**-130,  # a single-precision subnormal: rounds down to 0
)

for x in test_values:
    print(struct.pack("<e", x), struct.pack("<e", -x))

print(struct.pack("<e", float("nan")))

# Too large for a half-float (65520 rounds up past 65504): CPython raises
# OverflowError, and MicroPython stores infinity (see float_struct_e.py).
for x in (65520.0, 70000.0, 1e9, 3e38):
    for v in (x, -x):
        try:
            b = struct.pack("<e", v)
        except OverflowError:
            b = struct.pack("<e", float("inf") if v > 0 else float("-inf"))
        print(b)
