# Checks that a looping Flanger stops when its source is deinitialized.
import array
import audiocore
import audiodelays

source = audiocore.RawSample(array.array("h", [100] * 64), sample_rate=8000)
flanger = audiodelays.Flanger(sample_rate=8000)
flanger.play(source, loop=True)
audiocore.get_buffer(flanger)
print("playing", flanger.playing)
source.deinit()
audiocore.get_buffer(flanger)
print("playing", flanger.playing)
