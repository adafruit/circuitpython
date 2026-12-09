# A double-buffered RawSample plays its two halves in turn and ends after the second half, so
# that loop=False stops after the whole buffer has played once.
try:
    import audiocore, audiomixer
except ImportError:
    print("SKIP")
    raise SystemExit

GET_BUFFER_DONE = 0
GET_BUFFER_MORE_DATA = 1

data = bytearray(range(16))
sample = audiocore.RawSample(data, sample_rate=8000, single_buffer=False)

for _ in range(2):
    for _ in range(2):
        result, buf = audiocore.get_buffer(sample)
        print(result, list(buf))
    audiocore.reset_buffer(sample)

# reset_buffer() always goes back to the first half
audiocore.get_buffer(sample)
audiocore.reset_buffer(sample)
print(audiocore.get_buffer(sample)[0] == GET_BUFFER_MORE_DATA)

# A mixer voice that plays the sample once mixes both halves and then stops
for loop in (False, True):
    sample = audiocore.RawSample(data, sample_rate=8000, single_buffer=False)
    mixer = audiomixer.Mixer(
        voice_count=1,
        sample_rate=8000,
        channel_count=1,
        bits_per_sample=8,
        samples_signed=False,
        buffer_size=8,
    )
    mixer.voice[0].play(sample, loop=loop)
    mixed = []
    for _ in range(8):
        mixed.extend(audiocore.get_buffer(mixer)[1])
        if not mixer.voice[0].playing:
            break
    print(loop, mixer.voice[0].playing, mixed)
