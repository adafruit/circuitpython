# Test audiocore.WaveFile: the formats it accepts, the samples it returns,
# looping, deinit, and the files it rejects.
try:
    import array, audiocore, io

    audiocore.get_buffer
except (ImportError, AttributeError):
    print("SKIP")
    raise SystemExit

GET_BUFFER_DONE = 0
GET_BUFFER_MORE_DATA = 1


def le(value, size):
    return value.to_bytes(size, "little")


def fmt_chunk(channels, bits, rate=16000, audio_format=1, extra=b""):
    block_align = channels * bits // 8
    return (
        le(audio_format, 2)
        + le(channels, 2)
        + le(rate, 4)
        + le(rate * block_align, 4)
        + le(block_align, 2)
        + le(bits, 2)
        + extra
    )


def extensible_fmt(channels, bits, valid_bits=None, subformat=1):
    if valid_bits is None:
        valid_bits = bits
    guid = le(subformat, 2) + b"\x00\x00\x00\x00\x10\x00\x80\x00\x00\xaa\x00\x38\x9b\x71"
    return fmt_chunk(
        channels, bits, audio_format=0xFFFE, extra=le(22, 2) + le(valid_bits, 2) + le(0, 4) + guid
    )


def chunk(tag, data):
    pad = b"\x00" if len(data) % 2 else b""
    return tag + le(len(data), 4) + data + pad


def wav(fmt, data, extra_chunks=b""):
    body = b"WAVE" + chunk(b"fmt ", fmt) + extra_chunks + b"data" + le(len(data), 4) + data
    return io.BytesIO(b"RIFF" + le(len(body), 4) + body)


def read_all(sample):
    # Start playback as an audio output does, then read buffers until DONE.
    # Returns the last result, the bytes read and the length of each buffer.
    audiocore.reset_buffer(sample)
    data = bytearray()
    lengths = []
    while True:
        result, buf = audiocore.get_buffer(sample)
        data.extend(bytes(buf))
        lengths.append(len(bytes(buf)))
        if result != GET_BUFFER_MORE_DATA:
            return result, bytes(data), lengths


# Properties and buffer structure of the formats WaveFile can play.
print("formats")
for name, fmt in (
    ("mono 8", fmt_chunk(1, 8)),
    ("stereo 8", fmt_chunk(2, 8)),
    ("mono 16", fmt_chunk(1, 16, rate=44100)),
    ("stereo 16", fmt_chunk(2, 16, rate=22050)),
    ("18-byte fmt", fmt_chunk(1, 16) + le(0, 2)),
    ("extensible", extensible_fmt(2, 16)),
):
    sample = audiocore.WaveFile(wav(fmt, bytes(8)))
    print(
        name,
        sample.sample_rate,
        sample.channel_count,
        sample.bits_per_sample,
        audiocore.get_structure(sample),
    )

# The samples come back unchanged, split into buffers of half the buffer that
# was passed in. The last buffer is padded to a multiple of 4 bytes with
# silence: 0x80 for unsigned 8 bit samples, 0 for signed 16 bit samples.
print("data")
data8 = bytes(range(250))
result, out, lengths = read_all(audiocore.WaveFile(wav(fmt_chunk(1, 8), data8), bytearray(64)))
print(result, lengths, out[:250] == data8, out[250:])

data16 = bytes((i * 7) & 0xFF for i in range(70))
result, out, lengths = read_all(audiocore.WaveFile(wav(fmt_chunk(2, 16), data16), bytearray(48)))
print(result, lengths, out[:70] == data16, out[70:])

# Without a buffer, WaveFile uses two 256 byte buffers.
data = bytes(i & 0xFF for i in range(600))
result, out, lengths = read_all(audiocore.WaveFile(wav(fmt_chunk(1, 16), data)))
print(result, lengths, out == data)

# u-law samples are decoded to signed 16 bit, so each buffer holds half as many
# bytes of the file. These are all 256 codes.
print("u-law")
sample = audiocore.WaveFile(wav(fmt_chunk(1, 8, rate=8000, audio_format=7), bytes(range(256))))
print(sample.sample_rate, sample.channel_count, sample.bits_per_sample)
print(audiocore.get_structure(sample))
result, out, lengths = read_all(sample)
print(result, lengths)
print(list(array.array("h", out)))

# The last buffer is padded with silence, also with the smallest buffer.
for name, fmt, size in (
    ("mono", fmt_chunk(1, 8, audio_format=7) + le(0, 2), 64),
    ("small buffer", fmt_chunk(1, 8, audio_format=7), 8),
    ("stereo", fmt_chunk(2, 8, audio_format=7), 16),
    ("extensible", extensible_fmt(1, 8, subformat=7), 16),
):
    sample = audiocore.WaveFile(wav(fmt, b"\x00\x80\x0f\x8f\x7f\xff\x10"), bytearray(size))
    result, out, lengths = read_all(sample)
    print(name, result, lengths, list(array.array("h", out)))

# Chunks between "fmt " and "data" are skipped, including the pad byte after a
# chunk of odd length.
extra = chunk(b"LIST", b"INFOabc") + chunk(b"fact", le(5, 4))
sample = audiocore.WaveFile(wav(fmt_chunk(1, 8), b"\x01\x02\x03\x04", extra))
print(read_all(sample))

# reset_buffer() starts again from the beginning of the data, as when looping.
print("reset")
sample = audiocore.WaveFile(wav(fmt_chunk(1, 8), bytes(range(40))), bytearray(32))
audiocore.reset_buffer(sample)
print(audiocore.get_buffer(sample)[0], audiocore.get_buffer(sample)[0])
result, out, lengths = read_all(sample)
print(result, lengths, out == bytes(range(40)))

# The buffer must be 8 to 1024 bytes long and a multiple of 8.
print("buffer")
for size in (4, 8, 12, 1024, 1032):
    try:
        audiocore.WaveFile(wav(fmt_chunk(1, 8), bytes(8)), bytearray(size))
        print(size, "ok")
    except ValueError:
        print(size, "ValueError")

# A deinitialized WaveFile cannot be used, and the context manager deinits it.
print("deinit")
sample = audiocore.WaveFile(wav(fmt_chunk(1, 8), bytes(8)))
sample.deinit()
try:
    sample.sample_rate
except ValueError:
    print("deinit ValueError")
with audiocore.WaveFile(wav(fmt_chunk(1, 8), bytes(8))) as sample:
    print(sample.sample_rate)
try:
    sample.channel_count
except ValueError:
    print("with ValueError")

# Files and formats WaveFile cannot play.
print("invalid")
riff = wav(fmt_chunk(1, 8), bytes(8)).getvalue()
for name, f in (
    ("not RIFF", io.BytesIO(b"RIFX" + riff[4:])),
    ("not WAVE", io.BytesIO(riff[:8] + b"AVI " + riff[12:])),
    ("8-byte fmt", wav(fmt_chunk(1, 8)[:8], bytes(8))),
    ("14-byte fmt", wav(fmt_chunk(1, 8)[:14], bytes(8))),
    ("42-byte fmt", wav(extensible_fmt(1, 16) + le(0, 2), bytes(8))),
    ("not PCM", wav(fmt_chunk(1, 8, audio_format=3), bytes(8))),
    ("16-bit u-law", wav(fmt_chunk(1, 16, audio_format=7), bytes(8))),
    ("extensible 16-bit u-law", wav(extensible_fmt(1, 16, subformat=7), bytes(8))),
    ("A-law", wav(fmt_chunk(1, 8, audio_format=6), bytes(8))),
    ("0 channels", wav(fmt_chunk(0, 8), bytes(8))),
    ("3 channels", wav(fmt_chunk(3, 8), bytes(8))),
    ("0 Hz", wav(fmt_chunk(1, 8, rate=0), bytes(8))),
    ("0 bits", wav(fmt_chunk(1, 0), bytes(8))),
    ("4 bits", wav(fmt_chunk(1, 4), bytes(8))),
    ("12 bits", wav(fmt_chunk(1, 12), bytes(8))),
    ("24 bits", wav(fmt_chunk(1, 24), bytes(8))),
    ("18-byte fmt with extra", wav(fmt_chunk(1, 16) + le(2, 2), bytes(8))),
    ("extensible float", wav(extensible_fmt(1, 16, subformat=3), bytes(8))),
    ("extensible valid bits", wav(extensible_fmt(1, 16, valid_bits=12), bytes(8))),
):
    try:
        audiocore.WaveFile(f)
        print(name, "ok")
    except ValueError:
        print(name, "ValueError")

# A file that ends before its data chunk raises OSError.
for name, f in (
    ("truncated header", io.BytesIO(riff[:10])),
    ("no data chunk", io.BytesIO(riff[: 12 + 8 + 16])),
):
    try:
        audiocore.WaveFile(f)
        print(name, "ok")
    except OSError:
        print(name, "OSError")
