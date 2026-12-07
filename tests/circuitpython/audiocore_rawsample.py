# Argument validation in the RawSample constructor.
import array
from audiocore import RawSample

samples = array.array("h", [0, 1000, 2000, 3000, 4000, 5000, 6000, 7000])

# The channel_count of a RawSample must be 1 or 2, like every other audio
# object. 0 divided by zero and 256 was stored as 0 in the uint8_t field.
for channel_count in (-1, 0, 1, 2, 3, 256):
    for single_buffer in (True, False):
        try:
            sample = RawSample(samples, channel_count=channel_count, single_buffer=single_buffer)
            print(channel_count, single_buffer, sample.channel_count)
        except ValueError as error:
            print(channel_count, single_buffer, "ValueError:", error)

# With single_buffer=False the buffer is played as two halves, so its length
# must be an even multiple of channel_count * type_size.
for typecode, length, channel_count in (
    ("b", 3, 1),
    ("b", 4, 1),
    ("b", 6, 2),
    ("b", 8, 2),
    ("h", 3, 1),
    ("h", 4, 1),
    ("h", 6, 2),
    ("h", 8, 2),
):
    buffer = array.array(typecode, [0] * length)
    for single_buffer in (True, False):
        try:
            RawSample(buffer, channel_count=channel_count, single_buffer=single_buffer)
            print(typecode, length, channel_count, single_buffer, "ok")
        except ValueError as error:
            print(typecode, length, channel_count, single_buffer, "ValueError:", error)
