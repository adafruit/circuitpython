try:
    import uheap
except ImportError:
    print("SKIP")
    raise SystemExit


class Empty:
    pass


print(uheap.info(0))
print(uheap.info(Empty()) > 0)
