# Distortion adds harmonics to a tone. The ones above half of the sample rate come back as other
# frequencies, which is aliasing. antialias=True reduces it.
#
# A tone of 37 cycles in 1024 samples is played through the distortion. Its harmonics are at
# multiples of 37 in the spectrum of those 1024 samples, and aliased harmonics are not, because
# 37 and 1024 share no factor. Everything in the output that is not at a multiple of 37 is
# aliasing, and it is printed relative to the whole output in decibels.
import array
from math import sin, pi, log
from ulab import numpy as np
from audiocore import get_buffer, RawSample
from audiofilters import Distortion, DistortionMode

SIZE = 1024
CYCLES = 37


def make_tone(cycles, level):
    data = [int(round(level * 32767 * sin(2 * pi * cycles * i / SIZE))) for i in range(SIZE)]
    return RawSample(array.array("h", data), sample_rate=44100)


def play(tone, **kwargs):
    # Returns one whole pass of the tone, after a first pass for the effect to settle
    effect = Distortion(buffer_size=SIZE, sample_rate=44100, **kwargs)
    effect.play(tone, loop=True)
    samples = []
    for _ in range(4):
        samples.extend(np.frombuffer(get_buffer(effect)[1], dtype=np.int16))
    return samples[SIZE:]


def spectrum(samples):
    result = np.fft.fft(np.array(samples, dtype=np.float) / 32768)
    if isinstance(result, tuple):
        real, imag = result
    else:
        real, imag = result.real, result.imag
    return (real * real + imag * imag)[: SIZE // 2]


def decibels(ratio):
    return 10 * log(ratio) / log(10)


def aliasing(**kwargs):
    power = spectrum(play(make_tone(CYCLES, 0.1), **kwargs))
    total = np.sum(power[1:])
    harmonics = sum([power[i] for i in range(CYCLES, SIZE // 2, CYCLES)])
    return round(decibels((total - harmonics) / total))


def level(cycles, **kwargs):
    return spectrum(play(make_tone(cycles, 0.01), **kwargs))[cycles]


print("antialias default", Distortion(sample_rate=44100).antialias)
effect = Distortion(sample_rate=44100, antialias=True)
print("antialias=True", effect.antialias)
effect.antialias = False
print("set to False", effect.antialias)

print("aliasing in dB without and with antialias")
for name, settings in (
    ("clip, drive 0.5, soft clip", dict(mode=DistortionMode.CLIP, drive=0.5, soft_clip=True)),
    ("clip, drive 0.9, soft clip", dict(mode=DistortionMode.CLIP, drive=0.9, soft_clip=True)),
    ("clip, drive 0.9, hard clip", dict(mode=DistortionMode.CLIP, drive=0.9, soft_clip=False)),
    ("clip, drive 1.0, soft clip", dict(mode=DistortionMode.CLIP, drive=1.0, soft_clip=True)),
    ("overdrive, soft clip", dict(mode=DistortionMode.OVERDRIVE, soft_clip=True)),
    (
        "waveshape, drive 0.9, soft clip",
        dict(mode=DistortionMode.WAVESHAPE, drive=0.9, soft_clip=True),
    ),
):
    for pre_gain in (0, 24):
        print(
            name,
            "pre_gain",
            pre_gain,
            ":",
            aliasing(pre_gain=pre_gain, **settings),
            aliasing(pre_gain=pre_gain, antialias=True, **settings),
        )

# The price is a loss of high frequencies. With no drive the distortion passes a quiet tone
# unchanged, which shows the loss alone: 0.1 dB at 1/32 of the sample rate, 1.4 dB at 1/8, and
# 6 dB at 1/4.
print("level in dB with antialias, relative to without")
for cycles in (32, 128, 256):
    without = level(cycles, mode=DistortionMode.CLIP, drive=0.0)
    with_antialias = level(cycles, mode=DistortionMode.CLIP, drive=0.0, antialias=True)
    print(cycles, "cycles :", round(decibels(with_antialias / without), 1))

# The unchanged part of the mix is delayed by the same sample as the effect, so that the two
# still add up: with half of each and no drive, the level is between the two above.
without = level(128, mode=DistortionMode.CLIP, drive=0.0, mix=0.5)
with_antialias = level(128, mode=DistortionMode.CLIP, drive=0.0, mix=0.5, antialias=True)
print("mix 0.5, 128 cycles :", round(decibels(with_antialias / without), 1))

# Each channel of stereo audio is averaged on its own
left = [int(round(3276 * sin(2 * pi * CYCLES * i / SIZE))) for i in range(SIZE)]
right = [int(round(1638 * sin(2 * pi * 101 * i / SIZE))) for i in range(SIZE)]
both = array.array("h", [0] * (2 * SIZE))
for i in range(SIZE):
    both[2 * i] = left[i]
    both[2 * i + 1] = right[i]
settings = dict(mode=DistortionMode.CLIP, drive=0.9, pre_gain=24, soft_clip=True, antialias=True)
effect = Distortion(buffer_size=2 * SIZE, sample_rate=44100, channel_count=2, **settings)
effect.play(RawSample(both, sample_rate=44100, channel_count=2), loop=True)
samples = []
for _ in range(4):
    samples.extend(np.frombuffer(get_buffer(effect)[1], dtype=np.int16))
samples = samples[2 * SIZE :]
print(
    "stereo",
    samples[0::2] == play(RawSample(array.array("h", left), sample_rate=44100), **settings),
    samples[1::2] == play(RawSample(array.array("h", right), sample_rate=44100), **settings),
)

# LOFI is not changed
settings = dict(mode=DistortionMode.LOFI, drive=0.5, soft_clip=True)
tone = make_tone(CYCLES, 0.1)
print("lofi unchanged", play(tone, **settings) == play(tone, antialias=True, **settings))

# Silence stays silent
silence = RawSample(array.array("h", [0] * SIZE), sample_rate=44100)
print("silence", max(play(silence, drive=0.9, pre_gain=24, soft_clip=True, antialias=True)))
