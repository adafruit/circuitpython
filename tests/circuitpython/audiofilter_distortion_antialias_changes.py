# Changing a setting of Distortion while it plays must not click when antialias=True.
#
# The anti-aliasing keeps state from the previous sample. If that state is out of date after a
# change, the first sample can land far from the signal. Each sample near the change must stay
# within the range of the antialias=False output around the same point, with either the old or
# the new settings: the anti-aliased output is a sample later, so it can show a value that the
# reference skipped. This is checked at several phases of a sine, because a change near a peak can
# hide a click.
import array
from math import sin, pi
from audiocore import get_buffer, RawSample
from audiofilters import Distortion, DistortionMode

N = 2000  # 10 cycles in the loop: 220.5 Hz at 44.1 kHz
FRAMES = 512  # frames per buffer
PHASES = 8
TOLERANCE = 500


def make_tone(offset, channel_count):
    data = []
    for i in range(N):
        data.append(int(round(0.5 * 32767 * sin(2 * pi * 10 * (i + offset) / N))))
        if channel_count == 2:
            data.append(int(round(0.4 * 32767 * sin(2 * pi * 10 * (i + offset + 500) / N))))
    return RawSample(array.array("h", data), sample_rate=44100, channel_count=channel_count)


def render(tone, settings, change, channel_count):
    effect = Distortion(
        buffer_size=FRAMES * channel_count * 2,
        sample_rate=44100,
        channel_count=channel_count,
        **settings,
    )
    effect.play(tone, loop=True)
    out = []
    for b in range(6):
        if b == 4:
            for name, value in change.items():
                setattr(effect, name, value)
        out.extend(array.array("h", get_buffer(effect)[1]))
    return out


def clicks(antialiased, before, after, at, channel_count):
    # True if a sample near frame `at` is outside the range of both references around it
    for c in range(channel_count):
        a = antialiased[c::channel_count]
        b = before[c::channel_count]
        f = after[c::channel_count]
        for n in range(max(0, at - 3), at + 5):
            near = b[max(0, n - 3) : n + 4] + f[max(0, n - 3) : n + 4]
            if not min(near) - TOLERANCE <= a[n] <= max(near) + TOLERANCE:
                return True
    return False


def check(name, settings, change, channel_count=1, at_start=False):
    before_settings = dict(settings, antialias=False)
    after_settings = dict(before_settings, **{k: v for k, v in change.items() if k != "antialias"})
    # When the change turns antialias on, it starts off
    antialiased_settings = dict(settings, antialias=not change.get("antialias", False))
    result = "ok"
    for k in range(PHASES):
        tone = make_tone(25 * k, channel_count)
        antialiased = render(tone, antialiased_settings, change, channel_count)
        before = render(tone, before_settings, {}, channel_count)
        after = render(tone, after_settings, {}, channel_count)
        if clicks(antialiased, before, after, 0 if at_start else 4 * FRAMES, channel_count):
            result = "click"
    print(name, result)


CLIP = dict(mode=DistortionMode.CLIP, drive=0.5, soft_clip=True, mix=1.0)
check("play", CLIP, {}, at_start=True)
check("play hard clip", dict(CLIP, soft_clip=False), {}, at_start=True)
check("mix 0 to 0.05", dict(CLIP, mix=0.0), {"mix": 0.05})
check("mix 0 to 1", dict(CLIP, mix=0.0), {"mix": 1.0})
check("soft_clip off", CLIP, {"soft_clip": False})
check("soft_clip on", dict(CLIP, soft_clip=False), {"soft_clip": True})
check("drive", CLIP, {"drive": 0.9})
check("CLIP to OVERDRIVE", CLIP, {"mode": DistortionMode.OVERDRIVE})
check(
    "OVERDRIVE to CLIP",
    dict(CLIP, mode=DistortionMode.OVERDRIVE),
    {"mode": DistortionMode.CLIP},
)
check("CLIP to WAVESHAPE", CLIP, {"mode": DistortionMode.WAVESHAPE})
check(
    "LOFI to CLIP",
    dict(CLIP, mode=DistortionMode.LOFI, mix=0.5),
    {"mode": DistortionMode.CLIP},
)
check("CLIP to LOFI", dict(CLIP, mix=0.5), {"mode": DistortionMode.LOFI})
check("antialias on", dict(CLIP, mix=0.5), {"antialias": True})
check("stereo antialias on", dict(CLIP, mix=0.5), {"antialias": True}, channel_count=2)
check(
    "stereo LOFI to CLIP",
    dict(CLIP, mode=DistortionMode.LOFI, mix=0.5),
    {"mode": DistortionMode.CLIP},
    channel_count=2,
)
