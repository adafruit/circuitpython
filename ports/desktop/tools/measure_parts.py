"""What the blocks an import left are: classes, functions, names, constants. The parts add up to the
whole. For measure.py: the lists are the measuring build's gc.mem_alloc(3)."""

import json
import os


class Snapshot:
    def __init__(self, lines):
        self.blocks, self.types, self.qstr, self.table = {}, {}, {}, set()
        self.pools, self.hashes = set(), ()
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
                a, _, what = rest.partition(" ")
                self.table.add(int(a, 16))
                if what.startswith("pool"):
                    self.pools.add(int(a, 16))
                    if what.endswith("hashes"):
                        self.hashes = (1,)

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


def new_names(before, after):
    """[(name, bytes)] of the names made meanwhile: the slot in the table, and the text unless it
    stayed in a mapped .mpy."""
    per_slot = 4 + 1 + (1 if len(after.hashes) else 0)
    texts = set()
    for a in after.table:
        w = after.blocks.get(a)
        if w and a not in after.pools:
            texts.update(b"".join(x.to_bytes(4, "little") for x in w).split(b"\0"))
    out = []
    for n, text in after.qstr.items():
        if n not in before.qstr:
            raw = text.encode("utf-8")
            out.append((text, per_slot + (len(raw) + 1 if raw in texts else 0)))
    return sorted(out, key=lambda x: -x[1])


def split_names(before, after, rows):
    """The rows with the names one by one; what is left is room in the table."""
    total = sum(n for path, _, n in rows if path == ("names",))
    names = new_names(before, after)
    if total <= 0 or not names:
        return rows
    out = [r for r in rows if r[0] != ("names",)]
    need = sum(n for _, n in names)
    if need > total:
        # Some fitted in room that was there; each gets its share of what was added.
        shares, done, acc = [], 0, 0
        for t, n in names:
            acc += n
            shares.append((t, acc * total // need - done))
            done = acc * total // need
        names = shares
    out += [(("names", t), "name", n) for t, n in names]
    if need < total:
        out.append((("names", "free room in the name table"), "room", total - need))
    return out


def importers(after, modules):
    """{module: modules whose names hold it or something of it}."""
    where, dicts = {}, {}
    for a in after.blocks:
        if after.kind(a) == "module" and after.blocks[a][1] in after.blocks:
            d = after.blocks[a][1]
            own = next(
                (after.name(v) for k, v in after.entries(d) if after.name(k) == "__name__"), None
            )
            if own in modules:
                where[a] = own
                dicts[own] = d
    for a in after.blocks:
        # A function's or class's module: a function points to its context, the module object.
        if after.kind(a) in ("fun_bc", "gen") and after.blocks[a][1] in where:
            where[a] = where[after.blocks[a][1]]
    for m, d in dicts.items():
        for k, v in after.entries(d):
            if after.kind(v) == "type":
                for w in after.blocks[v]:
                    if after.kind(w) == "dict":
                        for _, f in after.entries(w):
                            if f in where:
                                where.setdefault(v, where[f])
    out = {m: [] for m in modules}
    for m, d in dicts.items():
        for k, v in after.entries(d):
            o = where.get(v)
            if o and o != m and m not in out[o]:
                out[o].append(m)
    return out


def page_data(module, where, own, rows, imported_by):
    """The data of the page: modules hold classes and those functions, by path."""
    files, file_id, syms, edges, node, kids = [], {}, [], [], {}, {}

    def add(path, size, kind, up):
        f = "/".join(path[:-1]) or path[0]
        if f not in file_id:
            file_id[f] = len(files)
            files.append(f)
        syms.append(
            [path[-1], max(0, size), kind, 0, file_id[f], 0, 0, up, 1 if up < 0 else 0, path[-1]]
        )
        i = len(syms) - 1
        if up >= 0:
            edges.append([up, i, 0])
            kids.setdefault(up, []).append(i)
        return i

    def group(path):
        if path not in node:
            node[path] = add(path, 0, "object", group(path[:-1]) if len(path) > 1 else -1)
        return node[path]

    groups = {path[:k] for path, _, _ in rows for k in range(1, len(path))}
    for path, kind, n in rows:
        if path in groups:
            add(path + ("[itself]",), n, kind, group(path))
        else:
            add(path, n, kind, group(path[:-1]) if len(path) > 1 else -1)
    roots = {path[0] for path, _, _ in rows}
    tops = {m: node[(m,)] for m in imported_by if (m,) in node}
    for m, by in imported_by.items():
        if m not in tops:
            continue
        for b in by:
            if b in tops:
                edges.append([tops[b], tops[m], 0])
        # Only one importer: it goes with that one.
        one = [b for b in by if b in tops]
        if len(one) == 1 and len(roots) > 1:
            top = tops[one[0]]
            up, seen = top, set()
            while up >= 0 and up not in seen:
                seen.add(up)
                up = syms[up][7]
            if tops[m] not in seen:
                syms[tops[m]][7], syms[tops[m]][8] = top, 0
                kids.setdefault(top, []).append(tops[m])

    def retained(i):
        syms[i][6] = syms[i][1] + sum(retained(k) for k in kids.get(i, ()))
        return syms[i][6]

    for i, x in enumerate(syms):
        if x[7] < 0:
            retained(i)
    inner = {
        m: sum(syms[k][6] for k in kids.get(i, ()) if k in tops.values()) for m, i in tops.items()
    }
    lib = [
        [i, m, syms[i][6], syms[i][6] - inner[m], 0, ", ".join(imported_by[m]) or "your code"]
        for m, i in tops.items()
    ]
    total = sum(x[1] for x in syms)
    ref = where + (
        ""
        if own is None
        else f"  ·  own cost of {module}, without the steps of the name table: {own:,} B"
    )
    return {
        "meta": {"board": "import " + module, "lang": "", "ref": ref},
        "sections": [{"name": "heap", "flash": 0, "region": "ram"}],
        "files": files,
        "syms": syms,
        "gaps": {},
        "edges": edges,
        "regions": ["ram"],
        "totals": {"ram": total},
        "leads": {"flash": [], "ram": [], "slow_in_loops": [], "big_frames": []},
        "modules": [],
        "lib_modules": sorted(lib, key=lambda r: -r[2]),
        "lines": {},
        "code": {},
        "inl": {},
        "smell": {},
        "flags": None,
        "iram": None,
        "repo": None,
        "subs": [],
    }


def html(module, where, own, rows, imported_by):
    """circsnug's page with the map, the details of every part and the modules."""
    with open(
        os.path.join(os.path.dirname(os.path.abspath(__file__)), "measure_page.html"),
        encoding="utf-8",
    ) as fh:
        page = fh.read()
    data = json.dumps(page_data(module, where, own, rows, imported_by), separators=(",", ":"))
    return page.replace("__DATA__", data.replace("<", "\\u003c"), 1)
