# A Resampler changes the sample rate of a sample to the rate of what plays it, and a
# SpeedChanger changes its speed. Both draw a line between the frames of the sample and take the
# new frames from that line.
import array
from math import sin, pi, log
from ulab import numpy as np
from audiocore import get_buffer, RawSample
from audiofilters import Filter

try:
    from audiospeed import Resampler, SpeedChanger
except ImportError:
    print("SKIP")
    raise SystemExit


def play(sample, count, sample_rate, **kwargs):
    # A Filter without a filter passes the audio through unchanged. Playing a Resampler with it
    # sets the rate of the Resampler.
    effect = Filter(sample_rate=sample_rate, buffer_size=256, **kwargs)
    effect.play(sample)
    bits = kwargs.get("bits_per_sample", 16)
    signed = kwargs.get("samples_signed", True)
    if bits == 16:
        dtype = np.int16 if signed else np.uint16
    else:
        dtype = np.int8 if signed else np.uint8
    samples = []
    while len(samples) < count:
        samples.extend(np.frombuffer(get_buffer(effect)[1], dtype=dtype))
    return samples[:count]


# Twice the sample rate: the new frames in between are halfway. The output is one frame of the
# sample late, which shows as its first frame being held.
ramp = RawSample(array.array("h", [0, 1000, 2000, -3000, 4000, 4000, 0, 0]), sample_rate=4000)
resampler = Resampler(ramp)
print("double rate", play(resampler, 18, 8000), resampler.rate)
print("speed 0.5  ", play(SpeedChanger(ramp, rate=0.5), 18, 4000))

# The same rate changes nothing but the delay, and half the rate takes every second frame
print("same rate  ", play(Resampler(ramp), 10, 4000))
print("half rate  ", play(Resampler(ramp), 6, 2000))

# Other formats
stereo = RawSample(
    array.array("h", [0, 0, 1000, -100, 2000, -200, 0, 0]), sample_rate=4000, channel_count=2
)
print("stereo     ", play(Resampler(stereo), 16, 8000, channel_count=2))
unsigned = RawSample(
    array.array("H", [0x8000, 0x8000 + 1000, 0x8000 - 1000, 0x8000]), sample_rate=4000
)
print(
    "unsigned   ", [v - 0x8000 for v in play(Resampler(unsigned), 10, 8000, samples_signed=False)]
)
bytes8 = RawSample(array.array("B", [128, 228, 28, 128]), sample_rate=4000)
print(
    "8 bit      ",
    play(Resampler(bytes8), 10, 8000, bits_per_sample=8, samples_signed=False),
)

# How far the result is from the tone that went in: a tone of 37 cycles in 1024 frames at the
# new rate is at index 37 of the spectrum of those frames, and everything else in the spectrum
# was added by the change of rate. Printed in decibels relative to the tone.
SIZE = 1024
CYCLES = 37


def added(sample, rate):
    # The second of four passes of the tone, away from its start and end
    samples = play(sample, 2 * SIZE, rate)[SIZE:]
    result = np.fft.fft(np.array(samples, dtype=np.float) / 32768)
    if isinstance(result, tuple):
        real, imag = result
    else:
        real, imag = result.real, result.imag
    power = (real * real + imag * imag)[: SIZE // 2]
    return round(10 * log((np.sum(power[1:]) - power[CYCLES]) / power[CYCLES]) / log(10))


def tone(frames):
    # Four passes of a tone that has CYCLES cycles in `frames` frames
    data = [int(round(16000 * sin(2 * pi * CYCLES * i / frames))) for i in range(4 * frames)]
    return array.array("h", data)


print("added by the change of rate in dB, SpeedChanger and Resampler")
for name, frames, rate in (("2 times the rate", 512, 22050), ("4/3 of the rate", 768, 33075)):
    sample = RawSample(tone(frames), sample_rate=rate)
    print(
        name,
        ":",
        added(SpeedChanger(sample, rate=frames / SIZE), rate),
        added(Resampler(sample), 44100),
    )

# The place between two frames is kept from one buffer of the sample to the next. A sample that
# comes in many small buffers gives the same result as one that comes in a single buffer.
data = tone(768)
whole = RawSample(data, sample_rate=33075)
pieces = Filter(sample_rate=33075, buffer_size=34)
pieces.play(RawSample(data, sample_rate=33075))
print("small buffers", play(Resampler(pieces), 3000, 44100) == play(Resampler(whole), 3000, 44100))

# The same for a SpeedChanger at a speed that is not a whole number
pieces = Filter(sample_rate=33075, buffer_size=34)
pieces.play(RawSample(data, sample_rate=33075))
print(
    "small buffers, speed 1.5",
    play(SpeedChanger(pieces, rate=1.5), 2000, 33075)
    == play(SpeedChanger(whole, rate=1.5), 2000, 33075),
)
