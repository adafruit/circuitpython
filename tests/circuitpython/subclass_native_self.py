# Methods of a native type must get the native object when called on a Python subclass.
import array
import audiocore


class Set(set):
    pass


s = Set([1])
s.add(2)
print(sorted(s), s.copy() == {1, 2})


class ByteArray(bytearray):
    pass


b = ByteArray(b"ab")
b.append(99)
print(bytes(b))


class Sample(audiocore.RawSample):
    def deinit(self):
        print("deinit")
        super().deinit()


# The default __enter__ and __exit__ still use the Python object.
with Sample(array.array("h", [0] * 8), sample_rate=8000) as sample:
    sample.sample_rate = 9000
    print(type(sample).__name__, sample.sample_rate)
try:
    sample.sample_rate
except ValueError:
    print("ValueError")
