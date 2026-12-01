"""Learns which template tiles may touch, and how whole templates chain, from shipped maps."""
from collections import defaultdict

from codec import NO_TEMPLATE, W
from tiles import IDS

CLEAR = (-1, 0)
WATER = (IDS["w1"], 0)
_WATER_IDS = {IDS["w1"], IDS["w2"]}


def norm(t, i):
    """Tile identity for seam purposes: all clear tiles are one, all open water is one."""
    if t == NO_TEMPLATE:
        return CLEAR
    if t in _WATER_IDS:
        return WATER
    return (t, i)


class SeamModel:
    """min_maps: a tile pair is legal when at least this many distinct shipped maps contain it.

    The core map (SCA01EA) is trusted on its own: its pairs are legal whatever their support.
    """

    def __init__(self, tiles, maps, min_maps=2, trusted=("SCA01EA",)):
        self.tiles = tiles
        self.min_maps = min_maps
        self.support = defaultdict(set)     # (dir, left/top tile, right/bottom tile) -> map names
        self.relations = defaultdict(lambda: defaultdict(set))  # tA -> (tB, dx, dy) -> map names
        self.trusted = set()
        self._cache = {}
        for m in maps:
            self._learn(m)
            if m.name in trusted:
                self.trusted |= set(self._pairs(m))

    @staticmethod
    def _pairs(m):
        for y in range(m.y, m.y + m.h):
            for x in range(m.x, m.x + m.w):
                c = y * W + x
                a = norm(m.types[c], m.icons[c])
                if x + 1 < m.x + m.w:
                    b = norm(m.types[c + 1], m.icons[c + 1])
                    if a != CLEAR or b != CLEAR:
                        yield ("h", a, b)
                if y + 1 < m.y + m.h:
                    b = norm(m.types[c + W], m.icons[c + W])
                    if a != CLEAR or b != CLEAR:
                        yield ("v", a, b)

    def origin(self, t, i, c):
        tx, ty = self.tiles.templates[t].xy(i)
        return (c % W - tx, c // W - ty)

    def _learn(self, m):
        for p in self._pairs(m):
            self.support[p].add(m.name)
        for y in range(m.y, m.y + m.h):
            for x in range(m.x, m.x + m.w):
                c = y * W + x
                if m.types[c] == NO_TEMPLATE:
                    continue
                oa = self.origin(m.types[c], m.icons[c], c)
                for ok, d in ((x + 1 < m.x + m.w, 1), (y + 1 < m.y + m.h, W)):
                    if not ok or m.types[c + d] == NO_TEMPLATE:
                        continue
                    ta, tb = m.types[c], m.types[c + d]
                    ob = self.origin(tb, m.icons[c + d], c + d)
                    if (ta, oa) == (tb, ob):
                        continue
                    dx, dy = ob[0] - oa[0], ob[1] - oa[1]
                    self.relations[ta][(tb, dx, dy)].add(m.name)
                    self.relations[tb][(ta, -dx, -dy)].add(m.name)

    def same_instance(self, d, a, b):
        if a[0] != b[0] or a[0] < 0:
            return False
        t = self.tiles.templates[a[0]]
        ax, ay = t.xy(a[1])
        bx, by = t.xy(b[1])
        return (bx - ax, by - ay) == ((1, 0) if d == "h" else (0, 1))

    def legal(self, d, a, b):
        key = (d, a, b)
        hit = self._cache.get(key)
        if hit is None:
            hit = self._cache[key] = self._legal(d, a, b)
        return hit

    def _legal(self, d, a, b):
        if a == b and a in (CLEAR, WATER):
            return True
        if self.same_instance(d, a, b):
            return True
        key = (d, a, b)
        return key in self.trusted or len(self.support.get(key, ())) >= self.min_maps

    def cell_errors(self, types, icons, c, bounds=(0, 0, W, W)):
        """Illegal seams between cell c and its four neighbours -> [(dir, cell, other)]."""
        x, y = c % W, c // W
        bx, by, bw, bh = bounds
        a = norm(types[c], icons[c])
        out = []
        for d, first, second, ok in (("h", c - 1, c, x > bx), ("h", c, c + 1, x + 1 < bx + bw),
                                     ("v", c - W, c, y > by), ("v", c, c + W, y + 1 < by + bh)):
            if not ok:
                continue
            p = norm(types[first], icons[first]) if first != c else a
            q = norm(types[second], icons[second]) if second != c else a
            if not self.legal(d, p, q):
                out.append((d, first, second))
        return out

    def errors(self, types, icons, bounds):
        bx, by, bw, bh = bounds
        out = set()
        for y in range(by, by + bh):
            for x in range(bx, bx + bw):
                c = y * W + x
                if types[c] != NO_TEMPLATE:
                    out.update(self.cell_errors(types, icons, c, bounds))
        return sorted(out, key=lambda e: (e[1], e[2]))
