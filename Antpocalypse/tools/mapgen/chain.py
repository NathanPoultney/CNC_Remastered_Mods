"""Grows roads, rivers, cliffs and shorelines by chaining whole templates with legal seams."""
import heapq
import math

from codec import CELLS, NO_TEMPLATE, W
from seams import CLEAR, WATER, norm
from tiles import IDS

BOUNDS = (1, 1, 126, 126)


def in_bounds(x, y):
    return 1 <= x <= 126 and 1 <= y <= 126


class World:
    def __init__(self, tiles, model, types=None, icons=None):
        self.tiles, self.model = tiles, model
        self.types = types if types is not None else [NO_TEMPLATE] * CELLS
        self.icons = icons if icons is not None else [0] * CELLS

    def tile(self, c):
        return norm(self.types[c], self.icons[c])

    def footprint(self, t, x, y):
        """Cells of template t at (x, y), on-grid only, as {cell: icon}."""
        tm = self.tiles.templates[t]
        out = {}
        for i in tm.icons:
            tx, ty = tm.xy(i)
            cx, cy = x + tx, y + ty
            if 0 <= cx < W and 0 <= cy < W:
                out[cy * W + cx] = i
        return out

    def instance(self, c):
        return (self.types[c], *self.model.origin(self.types[c], self.icons[c], c))

    def put(self, placements):
        cells = []
        for t, x, y in placements:
            for c, i in self.footprint(t, x, y).items():
                self.types[c], self.icons[c] = t, i
                cells.append(c)
        return cells

    def erase(self, cells):
        for c in cells:
            self.types[c], self.icons[c] = NO_TEMPLATE, 0

    def errors(self):
        return self.model.errors(self.types, self.icons, BOUNDS)

    def open_cells(self):
        """Non-clear in-bounds cells that take part in an illegal seam."""
        return {c for e in self.errors() for c in e[1:] if self.types[c] != NO_TEMPLATE}


def neighbours(c):
    x, y = c % W, c // W
    if x > 0:
        yield "h", c - 1, True
    if x < W - 1:
        yield "h", c + 1, False
    if y > 0:
        yield "v", c - W, True
    if y < W - 1:
        yield "v", c + W, False


class Chain:
    """One best-first search from `start` until `goal(placement)` holds and every seam is legal.

    start    list of (template, x, y): links already in the world, or new ones if `fresh`
    allowed  template ids that may be used
    blocked  cells that may not be covered
    joker    tolerate clear neighbours that would be legal as open water (lake shores)
    close    the chain must come back and seal its own first link
    must     start cells that the first link has to make legal (default: all of them)
    measure  replacement for the straight-line distance to `target`
    join     existing cells whose seams must all be legal at the end (docking)
    """

    def __init__(self, world, start, allowed, target, goal, rng, blocked=frozenset(), joker=False,
                 fresh=False, fits=None, min_support=3, limit=5000, max_len=60, greed=1.6,
                 noise=3.0, close=False, prefer=None, cost=None, join=(),
                 must=None, measure=None):
        self.w, self.model = world, world.model
        self.start, self.allowed = start, allowed
        self.target, self.goal, self.rng = target, goal, rng
        self.blocked, self.joker, self.fresh = blocked, joker, fresh
        self.fits, self.min_support = fits, min_support
        self.limit, self.max_len, self.greed, self.noise = limit, max_len, greed, noise
        self.close, self.prefer, self.cost = close, prefer or {}, cost
        self.join, self.must, self.measure = join, must, measure
        self._rel = {}

    def relations(self, t):
        if t not in self._rel:
            out = [(b, dx, dy, len(names))
                   for (b, dx, dy), names in self.model.relations.get(t, {}).items()
                   if b in self.allowed
                   and (len(names) >= self.min_support or "SCA01EA" in names)]
            out.sort(key=lambda r: (-r[3], r[:3]))
            self._rel[t] = out
        return self._rel[t]

    def tile_at(self, c, local):
        return local[c] if c in local else self.w.tile(c)

    def pair_state(self, c, local):
        """Worst state of cell c's seams: 0 legal, 1 open towards clear ground, 2 clash."""
        a = self.tile_at(c, local)
        if not in_bounds(c % W, c // W):
            return 0
        worst = 0
        for d, n, before in neighbours(c):
            if not in_bounds(n % W, n // W):
                continue
            b = self.tile_at(n, local)
            p, q = (b, a) if before else (a, b)
            if self.model.legal(d, p, q):
                continue
            if b != CLEAR:
                return 2
            if self.joker and (self.model.legal(d, WATER, a) if before
                               else self.model.legal(d, a, WATER)):
                continue
            worst = 1
        return worst

    def legal_cells(self, cells, local):
        return all(self.pair_state(c, local) == 0 for c in cells)

    def distance(self, p):
        if self.measure:
            return self.measure(p)
        tm = self.w.tiles.templates[p[0]]
        return math.hypot(p[1] + tm.w / 2 - self.target[0], p[2] + tm.h / 2 - self.target[1])

    def run(self):
        w = self.w
        start_cells = {}
        for p in self.start:
            for c, i in w.footprint(*p).items():
                if self.fresh or (w.types[c], w.icons[c]) == (p[0], i):
                    start_cells[c] = norm(p[0], i)
        must = [c for c in start_cells if in_bounds(c % W, c // W)]
        if self.must is not None:
            must = list(self.must)
        base = dict(start_cells) if self.fresh else {}
        if self.fresh and any(w.types[c] != NO_TEMPLATE or c in self.blocked for c in start_cells):
            return None
        counter, pops, seen = 0, 0, {}
        heap = [(0.0, 0, (None, None, base, 0, 0.0))]  # placement, parent, tiles, length, cost
        while heap and pops < self.limit:
            node = heapq.heappop(heap)[2]
            pops += 1
            prev, _, local, length, spent = node
            if length >= self.max_len:
                continue
            sources = self.start if prev is None else [prev]
            prev_cells = must if prev is None else [
                c for c in w.footprint(*prev) if in_bounds(c % W, c // W)]
            exempt = self.close and prev is None
            for s in sources:
                for b, dx, dy, support in self.relations(s[0]):
                    p = (b, s[1] + dx, s[2] + dy)
                    if seen.get(p, 0) >= 2:
                        continue
                    cells = w.footprint(*p)
                    if not cells or any(c in local or w.types[c] != NO_TEMPLATE
                                        or c in self.blocked for c in cells):
                        continue
                    if self.fits and not self.fits(p, length):
                        continue
                    nl = dict(local)
                    for c, i in cells.items():
                        nl[c] = norm(b, i)
                    states = [self.pair_state(c, nl) for c in cells]
                    if 2 in states:
                        continue
                    # the previous link must now be fully legal (a closed loop exempts link 0)
                    if exempt:
                        if any(self.pair_state(c, nl) == 2 for c in prev_cells):
                            continue
                    elif not self.legal_cells(prev_cells, nl):
                        continue
                    seen[p] = seen.get(p, 0) + 1
                    g = spent + 1.0 + (self.cost(p) if self.cost else 0.0)
                    nn = (p, node, nl, length + 1, g)
                    if 1 not in states:
                        if (self.goal(p) and (not self.close or self.legal_cells(must, nl))
                                and self.legal_cells(self.join, nl)):
                            return self._unwind(nn)
                        continue  # sealed off in the wrong place
                    counter += 1
                    f = (g + self.greed * self.distance(p) + self.rng.random() * self.noise
                         + 4.0 * (b == s[0]) - self.prefer.get(b, 0))
                    heapq.heappush(heap, (f, counter, nn))
        return None

    @staticmethod
    def _unwind(node):
        out = []
        while node and node[0] is not None:
            out.append(node[0])
            node = node[1]
        return out[::-1]


def family(*names):
    out = set()
    for n in names:
        if "-" in n:
            lo, hi = n.split("-")
            pre = lo.rstrip("0123456789")
            width = len(lo) - len(pre)
            for k in range(int(lo[len(pre):]), int(hi) + 1):
                key = f"{pre}{k:0{width}d}"
                if key in IDS:
                    out.add(IDS[key])
        else:
            out.add(IDS[n])
    return frozenset(out)


ROADS = family("d01-43", "d44", "d45")
RIVERS = family("rv01-11", "rv14", "rv15")
FORDS = family("ford1", "ford2")
CLIFFS = family("s01-38")
SHORES = family("sh01-08", "sh10-29", "sh31-54")
