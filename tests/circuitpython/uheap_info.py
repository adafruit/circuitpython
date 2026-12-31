try:
    import uheap
except ImportError:
    print("SKIP")
    raise SystemExit


class Empty:
    pass


print(uheap.info(0))
print(uheap.info(Empty()) > 0)

# Bytecode functions must print starting after the bytecode prelude.
uheap.info(lambda: 1)
print("lambda ok")

# Deleted entries remain in the hash table as empty slots.
d = {}
for i in range(8):
    d[i] = i
del d[0], d[1], d[2]
print(uheap.info(d) > 0)
print("dict ok")
