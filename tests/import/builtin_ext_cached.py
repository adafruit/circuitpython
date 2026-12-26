# An extensible built-in is kept in sys.modules, so the next import doesn't search the filesystem.
import sys

try:
    import json
except ImportError:
    print("SKIP")
    raise SystemExit

print("json" in sys.modules)

# The built-in stays the same module, also after it was removed from sys.modules.
first = json
del sys.modules["json"]
import json

print(json is first, "json" in sys.modules)

# With an empty sys.path the built-in is found, but it doesn't replace a loaded module.
sys.modules["json"] = "loaded"
path = sys.path[:]
sys.path.clear()
import json

print(json is first, sys.modules["json"])
sys.path.extend(path)
