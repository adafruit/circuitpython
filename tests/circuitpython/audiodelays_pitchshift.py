# Checks that PitchShift interpolates between frames when the pitch is shifted, which keeps the
# noise that it adds to a tone low, and that it passes a tone unchanged at 0 semitones.
import array
import math
import audiocore
import audiodelays

SAMPLE_RATE = 44100
# 1 kHz and 3 kHz tones at half of full scale, a whole number of cycles in the loop
tones = {}
for cycles in (10, 30):
    tones[cycles] = array.array(
        "h", [int(round(16383 * math.sin(2 * math.pi * cycles * i / 441))) for i in range(441)]
    )


def render(cycles, semitones, overlap=512, channel_count=1, frames=SAMPLE_RATE // 2):
    tone = tones[cycles]
    if channel_count == 2:
        # the right channel is the tone inverted
        tone = array.array("h", [v for s in tone for v in (s, -s)])
    sample = audiocore.RawSample(tone, sample_rate=SAMPLE_RATE, channel_count=channel_count)
    effect = audiodelays.PitchShift(
        semitones=semitones,
        window=2048 * channel_count,
        overlap=overlap * channel_count,
        buffer_size=2048,
        mix=1.0,
        sample_rate=SAMPLE_RATE,
        channel_count=channel_count,
    )
    effect.play(sample, loop=True)
    out = array.array("h")
    while len(out) < frames * channel_count:
        out.extend(memoryview(audiocore.get_buffer(effect)[1]).cast("h"))
    effect.deinit()
    return out


def noise_db(out, cycles, semitones, channel=0, channel_count=1, start=8820, segment=441):
    """Everything that is not a tone at the shifted frequency, relative to the tone, in dB. A
    sine wave of any amplitude and phase satisfies y[n - 1] + y[n + 1] = 2 cos(w) y[n], so what is
    left over is noise. The median over segments leaves out the fades between windows."""
    rate = int(2 ** (semitones / 12) * 256) / 256  # the rate as PitchShift rounds it
    k = 2 * math.cos(2 * math.pi * cycles / 441 * rate)
    c = channel_count
    ratios = []
    for a in range(start, len(out) // c - segment - 1, segment):
        residual = signal = 0
        for n in range(a * c + channel, (a + segment) * c + channel, c):
            residual += (out[n - c] + out[n + c] - k * out[n]) ** 2
            signal += out[n] ** 2
        ratios.append(residual / signal)
    ratios.sort()
    return 10 * math.log10(ratios[len(ratios) // 2])


# 0 semitones reads whole frames, so the tone comes out as it went in, one window late
out = render(10, 0.0, frames=8820)
print("unchanged at 0 semitones", bytes(out[3000:3441]) in bytes(tones[10] + tones[10]))

for cycles, limit in ((10, -50), (30, -35)):
    for semitones in (-0.1, -1.0, 2.0):
        db = noise_db(render(cycles, semitones), cycles, semitones)
        print(cycles * 100, "Hz", semitones, "semitones noise below", limit, "dB", db < limit)

# Without overlap and in stereo
db = noise_db(render(10, -1.0, overlap=0), 10, -1.0)
print("no overlap noise below -50 dB", db < -50)
out = render(10, -1.0, channel_count=2)
for channel in (0, 1):
    db = noise_db(out, 10, -1.0, channel=channel, channel_count=2)
    print("stereo channel", channel, "noise below -50 dB", db < -50)
