# Checks the interpolation between the two taps of the Flanger delay line with a loud square wave,
# whose edges differ by more than half of the full range between two frames.
import array
import audiocore
import audiodelays

SAMPLE_RATE = 48000
# 64 frames per cycle, +-20000
square = array.array("h", [20000 if i < 32 else -20000 for i in range(64)])

# A fixed delay of 1.9 frames: the second tap gets 0.9 of the weight
flanger = audiodelays.Flanger(
    max_delay_ms=10,
    min_delay_ms=1.9 * 1000 / SAMPLE_RATE,
    rate=0.0,
    depth=0.0,
    feedback=0.0,
    mix=1.0,
    sample_rate=SAMPLE_RATE,
)
flanger.play(audiocore.RawSample(square, sample_rate=SAMPLE_RATE), loop=True)
out = array.array("h")
for _ in range(8):
    out.extend(memoryview(audiocore.get_buffer(flanger)[1]).cast("h"))

# The output is the square wave plus a delayed copy, so each edge only rises or only falls. A
# sample beyond both of its neighbours is a wrong value.
spikes = 0
for n in range(64, len(out) - 1):
    if out[n] > max(out[n - 1], out[n + 1]) or out[n] < min(out[n - 1], out[n + 1]):
        spikes += 1
print("frames", len(out) - 65, "spikes", spikes)
