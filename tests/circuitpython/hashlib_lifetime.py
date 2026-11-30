import gc

try:
    import hashlib

    new = hashlib.new
except (ImportError, AttributeError):
    print("SKIP")
    raise SystemExit


def check_short_lived_hashes():
    for _ in range(64):
        short_lived = new("sha256", b"x")
        assert short_lived.digest() == expected


expected = new("sha256", b"x").digest()
live = new("sha256", b"x")

for _ in range(64):
    check_short_lived_hashes()
    gc.collect()

assert live.digest() == expected
live.update(b"y")
assert live.digest() == new("sha256", b"xy").digest()
print("ok")
