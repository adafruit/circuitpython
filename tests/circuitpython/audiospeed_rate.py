# The rate of a SpeedChanger must be 0.001 to 1000. A rate of 0 would repeat one frame forever.
import array
from audiocore import RawSample
from audiospeed import SpeedChanger

ramp = RawSample(array.array("h", [0, 1000, 2000, 3000, 4000, 5000, 6000, 7000]), sample_rate=8000)

for rate in (0, 0.0005, 0.001, 1000, 1001):
    try:
        print("rate", rate, SpeedChanger(ramp, rate=rate).rate > 0)
    except ValueError as error:
        print("rate", rate, "ValueError:", error)

changer = SpeedChanger(ramp)
try:
    changer.rate = 0
except ValueError as error:
    print("set rate 0", "ValueError:", error)
print("rate kept", changer.rate)
changer.rate = 0.001
print("set rate 0.001", changer.rate > 0)
