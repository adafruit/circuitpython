"""What the blocks an import left are: classes, functions, names, constants. The parts add up to the
whole. For measure.py: the lists are the measuring build's gc.mem_alloc(3)."""

import json
import os


class Snapshot:
    def __init__(self, lines):
        self.blocks, self.types, self.qstr, self.table = {}, {}, {}, set()
        for line in lines:
            tag, _, rest = line.partition(" ")
            if tag == "@@B":
                w = [int(x, 16) for x in rest.split()]
                self.blocks[w[0]] = w[1:]
            elif tag == "@@T":
                name, addr = rest.split()
                self.types[int(addr, 16)] = name
            elif tag == "@@N":
                n, _, text = rest.partition(" ")
                self.qstr[int(n)] = text
            elif tag == "@@P":
                self.table.add(int(rest, 16))

    def kind(self, addr):
        w = self.blocks.get(addr)
        return self.types.get(w[0]) if w else None

    def name(self, obj):
        """The text of a qstr object or a str, or None."""
        if obj & 0xFF80000F == 0x6:
            return self.qstr.get(obj >> 4)
        if self.kind(obj) == "str":
            return self.text(obj)
        return None

    def text(self, addr):
        _, _, n, data = self.blocks[addr][:4]
        w = self.blocks.get(data)
        if w is None:
            return None
        return b"".join(x.to_bytes(4, "little") for x in w)[:n].decode("utf-8", "replace")

    def entries(self, addr):
        """(key, value) pairs of the dict at addr."""
        w = self.blocks[addr]
        table = self.blocks.get(w[3])
        if table is None:
            return []
        return [
            (table[k], table[k + 1])
            for k in range(0, min(2 * w[2], len(table) - 1), 2)
            if table[k] not in (0, 4)
        ]


def snapshots(text):
    out, cur = [], None
    for line in text.splitlines():
        if line == "@@LIST":
            cur = []
        elif line == "@@LISTEND":
            out.append(Snapshot(cur))
            cur = None
        elif cur is not None:
            cur.append(line)
    return out


def parts(before, after, modules):
    """[(path, kind, bytes)] of the blocks in after that before has not; path is a tuple of names."""
    new = {a: len(w) * 4 for a, w in after.blocks.items() if a not in before.blocks}
    owner = {}

    def take(addr, path, kind):
        if addr in new and addr not in owner:
            owner[addr] = (path, kind)
            return True
        return False

    for a in after.table:
        take(a, ("names",), "names")

    # The structure: modules, their dicts, classes and theirs. Leaves are what they name.
    leaves = []
    for a in after.blocks:
        if after.kind(a) != "module" or after.blocks[a][1] not in after.blocks:
            continue
        d = after.blocks[a][1]
        own = next(
            (after.name(v) for k, v in after.entries(d) if after.name(k) == "__name__"), None
        )
        if own not in modules:
            continue
        root = (own,)
        take(a, root, "module")
        take(d, root, "module")
        take(after.blocks[d][3], root, "module")
        # One block has the module's names and constants; the second table starts inside it.
        for t in after.blocks[a][2:4]:
            if take(t, root + ("names and constants it uses",), "module"):
                for o in after.blocks[t]:
                    if o in new and after.kind(o):
                        text = after.text(o) if after.kind(o) in ("str", "bytes") else None
                        leaves.append(
                            (o, root + ("texts and constants", text or "a constant"), "constant")
                        )
        for k, v in after.entries(d):
            label = after.name(k) or "?"
            if v not in new or v in owner:
                continue
            if after.kind(v) == "type":
                path = root + (label,)
                owner[v] = (path, "class")
                for w in after.blocks[v]:
                    if w in new and after.kind(w) == "dict" and w not in owner:
                        owner[w] = (path, "class")
                        take(after.blocks[w][3], path, "class")
                        for k2, v2 in after.entries(w):
                            if v2 in new:
                                leaves.append(
                                    (
                                        v2,
                                        path + (after.name(k2) or "?",),
                                        after.kind(v2) or "value",
                                    )
                                )
            else:
                leaves.append((v, root + (label,), after.kind(v) or "value"))

    # A leaf has what it reaches; what several reach is shared.
    reach = {}
    for i, (addr, path, kind) in enumerate(leaves):
        todo, seen = [addr], set()
        while todo:
            a = todo.pop()
            if a in seen or a in owner or a not in new:
                continue
            seen.add(a)
            reach.setdefault(a, []).append(i)
            todo.extend(after.blocks[a])
    for a, who in reach.items():
        paths = {leaves[i][1] for i in who}
        if len(paths) == 1:
            owner[a] = (leaves[who[0]][1], leaves[who[0]][2])
        else:
            common = []
            for x in zip(*paths):
                if len(set(x)) > 1:
                    break
                common.append(x[0])
            owner[a] = (tuple(common) + ("shared",), "shared")
    total = {}
    for a, size in new.items():
        key = owner.get(a, (("other",), "other"))
        total[key] = total.get(key, 0) + size
    # Blocks from before that grew, shrank or went.
    for a in set(before.blocks) | set(after.blocks):
        if a in before.blocks:
            change = (len(after.blocks.get(a, ())) - len(before.blocks[a])) * 4
            if change:
                key = (
                    (("names",), "names")
                    if a in after.table | before.table
                    else (("other",), "other")
                )
                total[key] = total.get(key, 0) + change
    return sorted(((p, k, n) for (p, k), n in total.items()), key=lambda x: -x[2])


def html(module, where, own, rows):
    """A page with a map and a table of the parts, on its own."""
    with open(
        os.path.join(os.path.dirname(os.path.abspath(__file__)), "measure_page.html"),
        encoding="utf-8",
    ) as fh:
        page = fh.read()
    data = json.dumps({"module": module, "where": where, "own": own, "parts": rows})
    return page.replace("/*DATA*/null", data.replace("<", "\\u003c"), 1)
