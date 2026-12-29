from synthio import Biquad, FilterMode, LFO, Math, MathOperation

SAMPLE_RATE = 48000

modes = (
    ("LOW_PASS", FilterMode.LOW_PASS),
    ("HIGH_PASS", FilterMode.HIGH_PASS),
    ("BAND_PASS", FilterMode.BAND_PASS),
    ("NOTCH", FilterMode.NOTCH),
    ("PEAKING_EQ", FilterMode.PEAKING_EQ),
    ("LOW_SHELF", FilterMode.LOW_SHELF),
    ("HIGH_SHELF", FilterMode.HIGH_SHELF),
)


def show(name, coefficients):
    print(name, len(coefficients), ["%.5f" % c for c in coefficients])


for name, mode in modes:
    show(name, Biquad(mode, 1000, Q=0.7071, A=2.0).calculate_coefficients(SAMPLE_RATE))

# The response at 0 Hz of a low pass filter is 1
a1, a2, b0, b1, b2 = Biquad(FilterMode.LOW_PASS, 500).calculate_coefficients(SAMPLE_RATE)
print("dc gain", "%.4f" % ((b0 + b1 + b2) / (1 + a1 + a2)))

# The same filter at a higher sample rate has a relatively lower corner frequency
show("44100", Biquad(FilterMode.LOW_PASS, 1000).calculate_coefficients(44100))

# A filter that varies with a block gives the coefficients of its present value
show(
    "LFO",
    Biquad(FilterMode.LOW_PASS, LFO(offset=1000, scale=0)).calculate_coefficients(SAMPLE_RATE),
)

# A new Math block has a value before any audio has played
show(
    "Math",
    Biquad(FilterMode.LOW_PASS, Math(MathOperation.SUM, 600, 400, 0)).calculate_coefficients(
        SAMPLE_RATE
    ),
)

try:
    Biquad(FilterMode.LOW_PASS, 1000).calculate_coefficients(0)
except ValueError:
    print("ValueError")
