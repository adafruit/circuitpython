# Audio effects and the mixer must reject a buffer_size that cannot hold a
# whole number of frames.
try:
    import audiodelays, audiofilters, audiofreeverb, audiomixer
except ImportError:
    print("SKIP")
    raise SystemExit

FORMAT = {"sample_rate": 8000, "bits_per_sample": 16, "samples_signed": True, "channel_count": 2}

effects = (
    ("Chorus", audiodelays.Chorus),
    ("Echo", audiodelays.Echo),
    ("Flanger", audiodelays.Flanger),
    ("GranularPitchShift", audiodelays.GranularPitchShift),
    ("MultiTapDelay", audiodelays.MultiTapDelay),
    ("PitchShift", audiodelays.PitchShift),
    ("Distortion", audiofilters.Distortion),
    ("Filter", audiofilters.Filter),
    ("Phaser", audiofilters.Phaser),
    ("Freeverb", audiofreeverb.Freeverb),
)

# A 16-bit stereo frame is 4 bytes.
for name, cls in effects:
    results = []
    for size in (-4, 0, 2, 6, 8):
        try:
            cls(buffer_size=size, **FORMAT).deinit()
            results.append("ok")
        except ValueError as e:
            results.append(str(e))
    print(name, results)

# The mixer splits buffer_size into two buffers of a multiple of 4 bytes each.
for size in (-4, 0, 4, 7, 8):
    try:
        audiomixer.Mixer(voice_count=1, buffer_size=size, **FORMAT).deinit()
        print("Mixer", size, "ok")
    except (ValueError, MemoryError) as e:
        print("Mixer", size, type(e).__name__, e)
