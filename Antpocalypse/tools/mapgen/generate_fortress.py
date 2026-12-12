"""Builds the Fortress map. Shares every tool with the first map's generator; only the plan differs."""
import math
from types import SimpleNamespace

import layout_fortress as layout
from chain import CLIFFS, ROADS, Chain
from codec import CELLS, W
from generate import Failed, Generator, cell, dist, grow, rect_cells
from tiles import IDS

N_ALL = (1, -1, W, -W, W + 1, W - 1, -W + 1, -W - 1)
NO_CORE = SimpleNamespace(inside=lambda c: False, terrain={}, overlay=[])


def north_side(passable, start, gate_left, gate_right):
    """Every cell a unit can reach from `start`, diagonals included, without crossing the gate's row of cells."""
    gate = set(range(gate_left, gate_right + 1))
    seen, todo = {start}, [start]
    while todo:
        c = todo.pop()
        for d in N_ALL:
            q = c + d
            if q in passable and q not in seen and q not in gate:
                seen.add(q)
                todo.append(q)
    return seen


class FortressGenerator(Generator):
    def __init__(self, tiles, model, core, seed=layout.DEFAULT_SEED, log=print):
        super().__init__(tiles, model, NO_CORE, seed, log)
        self.north = rect_cells(*layout.NORTH)

    def lay_line(self):
        """Two south-facing cliffs, each grown from its gate post out to the map edge."""
        left, right = layout.GATE
        y = layout.LINE_Y

        def fits(p, length):
            return abs(p[2] - y) <= layout.LINE_SWAY and (length > 2 or abs(p[2] - y) <= 1)

        for side, start, target in (("w", (IDS["s07"], left - 2, y), (-3, y)),
                                    ("e", (IDS["s01"], right + 1, y), (130, y))):
            path = None
            for k in range(12):
                path = Chain(self.world, [start], CLIFFS, target, self.at_edge(side), self.rng, fresh=True,
                             fits=fits, limit=4000, max_len=60, noise=5.0).run()
                if path:
                    break
            if not path:
                raise Failed(f"no cliff line to the {side} edge")
            self.world.put([start] + path)
            self.log(f"  cliff line {side}: {len(path) + 1} pieces")
        self.gate = cell(left, y), cell(right, y)

    def lay_open_roads(self):
        names = sorted(ROADS)
        for k, (a, b) in enumerate(layout.ROADS):
            blocked = grow(self.nonclear(), 1) | self.lake_zones | rect_cells(*layout.RUINS_RECT)
            edge = "w" if b[0] < 0 else "e" if b[0] > 127 else "s" if b[1] > 127 else None
            goal = self.at_edge(edge) if edge else self.near(b, 5)
            for _ in range(60):
                start = (self.rng.choice(names), a[0], a[1])
                path = Chain(self.world, [start], ROADS, b, goal, self.rng, fresh=True, blocked=blocked,
                             limit=700, max_len=60).run()
                if path:
                    self.world.put([start] + path)
                    self.log(f"  road {k}: {len(path) + 1} pieces")
                    break
            else:
                self.note(f"road {k}: no legal course")

    def place_gate(self):
        left, right = self.gate
        self.waypoints[66], self.waypoints[67] = left, right
        self.waypoints[68] = cell(*layout.RUINS)
        x, y = left % W, left // W
        self.reserved |= rect_cells(x - 6, y - 10, 16, 32) | rect_cells(*layout.RUINS_RECT)
        for sx, sy in layout.STARTS:            # the plot the mod builds the starting base on
            self.reserved |= rect_cells(sx - 12, sy - 9, 27, 23)

    def place_spawns(self):
        top = layout.SPAWN_MIN_Y
        ring = [(124, y) for y in range(top, 125)] + [(x, 124) for x in range(123, 3, -1)] \
            + [(3, y) for y in range(124, top - 1, -1)]
        ok = [cell(*p) for p in ring if grow({cell(*p)}, 1) <= self.main]
        if len(ok) < 16:
            raise Failed("not enough spawn room")
        picks = [ok[0]]
        while len(picks) < 16:
            picks.append(max(ok, key=lambda c: min(dist(c, p) for p in picks)))
        for k, c in enumerate(sorted(picks, key=ok.index)):
            self.waypoints[26 + k] = c
            self.reserved |= grow({c}, 2)

    def place_breaches(self):
        """All of them just outside the gate: tunnels never come up behind the cliffs."""
        for k, (dx, dy) in enumerate(((0, 7), (-7, 8), (7, 8), (-4, 13), (4, 13), (-13, 11), (13, 11), (0, 18))):
            ideal = cell(64 + dx, layout.LINE_Y + dy)
            c = min((c for c in grow({ideal}, 5) if c in self.main and c // W > layout.LINE_Y + 4
                     and c not in self.waypoints.values() and grow({c}, 1) <= self.main),
                    key=lambda c: (dist(c, ideal), c))
            self.waypoints[58 + k] = c
            self.reserved |= grow({c}, 1)

    def build(self):
        self.log("cliff line")
        self.lay_line()
        self.log("lakes")
        for k in range(len(layout.LAKES)):
            self.lay_lake(k)
        self.log("roads")
        self.lay_open_roads()
        self.log("contents")
        self.place_gate()
        self.place_starts()
        self.place_spawns()
        self.place_breaches()
        bases, self.outposts = self.outposts, self.north        # sites, wild ore and loose cliffs keep to the south
        self.place_sites()
        self.lay_mines()
        for c in self.mines:
            self.reserved |= grow({c}, 1)
        self.lay_cliffs()
        self.outposts = bases
        self.scatter()
        self.plant()
        return self
