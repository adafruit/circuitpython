# The channel_count of a RawSample must be 1 or 2, like every other audio
# object. 0 divided by zero and 256 was stored as 0 in the uint8_t field.
import array
from audiocore import RawSample

samples = array.array("h", [0, 1000, 2000, 3000, 4000, 5000, 6000, 7000])

for channel_count in (-1, 0, 1, 2, 3, 256):
    for single_buffer in (True, False):
        try:
            sample = RawSample(samples, channel_count=channel_count, single_buffer=single_buffer)
            print(channel_count, single_buffer, sample.channel_count)
        except ValueError as error:
            print(channel_count, single_buffer, "ValueError:", error)
