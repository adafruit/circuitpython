# MixerVoice.swap_channels exchanges the left and right channels of a stereo sample.
import array
from audiocore import get_buffer, RawSample
from audiomixer import Mixer

RATE = 8000


def mixed(samples, swaps, channel_count=2, bits=16, signed=True, panning=0):
    mixer = Mixer(
        voice_count=len(samples),
        channel_count=channel_count,
        bits_per_sample=bits,
        samples_signed=signed,
        sample_rate=RATE,
        buffer_size=512,
    )
    for voice, sample, swap in zip(mixer.voice, samples, swaps):
        voice.panning = panning
        voice.swap_channels = swap
        voice.play(sample, loop=True)
    got = list(get_buffer(mixer)[1])[:8]
    mixer.deinit()
    return got


def stereo(typecode, values):
    return RawSample(array.array(typecode, values * 32), channel_count=2, sample_rate=RATE)


mixer = Mixer(voice_count=1, channel_count=2, sample_rate=RATE)
voice = mixer.voice[0]
print("default", voice.swap_channels)
voice.swap_channels = True
print("set", voice.swap_channels)
voice.swap_channels = False
print("cleared", voice.swap_channels)
mixer.deinit()

# Every sample format, with one voice (copied) and with two voices (added).
for name, typecode, bits, signed, a, b in (
    ("signed 16", "h", 16, True, [1000, -2000, 3000, -4000], [10, 20, 30, 40]),
    ("unsigned 16", "H", 16, False, [33768, 30768, 35768, 28768], [32778, 32788, 32798, 32808]),
    ("signed 8", "b", 8, True, [10, -20, 30, -40], [1, 2, 3, 4]),
    ("unsigned 8", "B", 8, False, [138, 108, 158, 88], [129, 130, 131, 132]),
):
    a = stereo(typecode, a)
    b = stereo(typecode, b)
    for swaps in ((False,), (True,)):
        print(name, swaps, mixed([a], swaps, bits=bits, signed=signed))
    for swaps in ((False, False), (True, False), (False, True), (True, True)):
        print(name, swaps, mixed([a, b], swaps, bits=bits, signed=signed))

# Panning selects the output channel, so it applies after the swap.
sample = stereo("h", [1000, -2000, 3000, -4000])
print("pan left", mixed([sample], [True], panning=-1))
print("pan right", mixed([sample], [True], panning=1))

# A mono sample has no channels to swap.
mono = RawSample(array.array("h", [1000, -2000, 3000, -4000] * 32), sample_rate=RATE)
print("mono in stereo", mixed([mono], [True]))
print("mono in mono", mixed([mono], [True], channel_count=1))
