"""Builds the Antpocalypse map: SCA01EA core plus generated surroundings."""
import math
import random
from collections import deque

import layout
from chain import CLIFFS, RIVERS, ROADS, SHORES, Chain, World, in_bounds
from codec import CELLS, NO_OVERLAY, NO_TEMPLATE, W
from tiles import BRIDGES, BUILDABLE, CLEAR, DRIVABLE, IDS, ROAD
from tiles import WATER as LAND_WATER

N4 = (1, -1, W, -W)
N8 = N4 + (W + 1, W - 1, -W + 1, -W - 1)
TREES = ("T01", "T02", "T03", "T05", "T06", "T07", "T08", "T10", "T11", "T12", "T13", "T14",
         "T15", "T16", "T17")
CLUMPS = ("TC01", "TC02", "TC03", "TC04", "TC05")
# TerrainTypes.cs occupy masks as cell offsets; plain trees stand on their lower-left cell
OCCUPY = {"T08": (0,), "MINE": (0,), "T10": (W, W + 1), "T11": (W, W + 1), "T14": (W, W + 1),
          "T15": (W, W + 1), "TC01": (W, W + 1), "TC02": (1, W, W + 1),
          "TC03": (0, 1, W, W + 1), "TC04": (W, W + 1, W + 2, 2 * W),
          "TC05": (2, W, W + 1, W + 2, 2 * W + 1, 2 * W + 2)}
OVERLAY_WALLS = {0, 1, 2, 3, 4, 23}
OVERLAY_ORE = {5, 6, 7, 8, 9, 10, 11, 12}
OVERLAY_CRATES = {20, 21, 22, 24}


def occupied(name, c):
    return [c + o for o in OCCUPY.get(name, (W,))]


def cell(x, y):
    return y * W + x


def rect_cells(x, y, w, h):
    return {cell(a, b) for b in range(max(0, y), min(W, y + h))
            for a in range(max(0, x), min(W, x + w))}


def grow(cells, r):
    out = set()
    for c in cells:
        x, y = c % W, c // W
        out |= rect_cells(x - r, y - r, 2 * r + 1, 2 * r + 1)
    return out


def dist(a, b):
    return math.hypot(a % W - b % W, a // W - b // W)


def rect_dist(c, r):
    x, y = c % W, c // W
    return math.hypot(max(r[0] - x, 0, x - (r[0] + r[2] - 1)),
                      max(r[1] - y, 0, y - (r[1] + r[3] - 1)))


class Failed(Exception):
    pass


class Generator:
    def __init__(self, tiles, model, core, seed=layout.DEFAULT_SEED, log=print):
        self.tiles, self.model, self.core = tiles, model, core
        self.seed, self.log = seed, log
        self.rng = random.Random(seed)
        self.notes = []             # everything that fell back to open ground
        self.overlay = [NO_OVERLAY] * CELLS
        self.terrain = {}
        self.waypoints = {}
        self.mines, self.hives = [], []
        self.lakes = {}
        self.reserved = set()       # cells kept free of trees, ore and cliffs
        self.world = World(tiles, model)
        for c in range(CELLS):
            if core.inside(c):
                self.world.types[c], self.world.icons[c] = core.types[c], core.icons[c]
        self.outposts = set().union(*(rect_cells(*r) for r in layout.OUTPOSTS))
        self.lake_zones = set().union(*(
            rect_cells(x - rx - 4, y - ry - 4, 2 * rx + 9, 2 * ry + 9)
            for x, y, rx, ry, _ in layout.LAKES))
        self.core_cells = rect_cells(*layout.CORE)
        self.crossings = {}
        self.completed = set()
        x, y, cw, ch = layout.CORE
        self.inside_core = rect_cells(x + 2, y + 2, cw - 4, ch - 4)

    # --- shared helpers ----------------------------------------------------------------------

    def note(self, msg):
        self.notes.append(msg)
        self.log("  fallback: " + msg)

    def nonclear(self):
        return {c for c in range(CELLS) if self.world.types[c] != NO_TEMPLATE}

    def land(self, c):
        return self.tiles.land(self.world.types[c], self.world.icons[c])

    def snapshot(self):
        return list(self.world.types), list(self.world.icons)

    def restore(self, snap):
        self.world.types[:], self.world.icons[:] = snap

    def at_edge(self, side):
        def goal(p):
            tm = self.tiles.templates[p[0]]
            return {"w": p[1] <= 1, "n": p[2] <= 1, "e": p[1] + tm.w - 1 >= 126,
                    "s": p[2] + tm.h - 1 >= 126}[side]
        return goal

    def near(self, target, r):
        def goal(p):
            tm = self.tiles.templates[p[0]]
            return math.hypot(p[1] + tm.w / 2 - target[0], p[2] + tm.h / 2 - target[1]) <= r
        return goal

    def instances_at(self, cells):
        return sorted({self.world.instance(c) for c in cells
                       if self.world.types[c] != NO_TEMPLATE})

    def open_group(self, seed_cells):
        """Open cells linked to seed_cells through other open cells."""
        oc = self.world.open_cells()
        todo = [c for c in oc if c in seed_cells]
        out = set(todo)
        while todo:
            c = todo.pop()
            for d in N8:
                if c + d in oc and c + d not in out:
                    out.add(c + d)
                    todo.append(c + d)
        return out

    def chain(self, start, allowed, target, goal, tries=3, **kw):
        noise = kw.pop("noise", 3.0)
        for k in range(tries):
            path = Chain(self.world, start, allowed, target, goal, self.rng,
                         noise=noise + 2 * k, **kw).run()
            if path is not None:
                return path
        return None

    # --- core border -------------------------------------------------------------------------

    def complete_core_edge(self):
        """Restore the parts of core templates that the original map bounds cut off."""
        w = self.world
        done = set()
        for c in sorted(w.open_cells()):
            inst = w.instance(c)
            if inst in done:
                continue
            done.add(inst)
            missing = {k: i for k, i in w.footprint(*inst).items() if k not in self.core_cells}
            if not missing or any(w.types[k] != NO_TEMPLATE for k in missing):
                continue
            for k, i in missing.items():
                w.types[k], w.icons[k] = inst[0], i
            if any(w.types[a] != NO_TEMPLATE and w.types[b] != NO_TEMPLATE
                   and (a in missing or b in missing) for _, a, b in w.errors()):
                w.erase(missing)
            else:
                self.completed |= set(missing)

    def is_family(self, c, prefixes):
        t = self.world.types[c]
        return t != NO_TEMPLATE and self.tiles.templates[t].name.startswith(prefixes)

    def cap(self, group, insts):
        w = self.world
        for inst in insts:
            own = sorted(c for c in group if w.instance(c) == inst)
            rest = sorted(group - set(own))
            x = sum(c % W for c in own) / len(own)
            y = sum(c // W for c in own) / len(own)
            out = (x + (x - 64.5) * 0.2, y + (y - 64.5) * 0.2)
            for join in ((rest, ()) if rest else ((),)):
                path = self.chain([inst], CLIFFS, out, lambda p: True, tries=2, limit=700,
                                  max_len=7, blocked=self.core_cells | self.outposts,
                                  must=own, join=join, min_support=2, greed=0.4)
                if path:
                    w.put(path)
                    return True
        return False

    def close_cliffs(self):
        """Cap or join every cliff the core border cut; otherwise remove it link by link."""
        w = self.world
        for _ in range(120):
            oc = sorted(c for c in w.open_cells() if self.is_family(c, "s"))
            if not oc:
                return
            group = {c for c in self.open_group({oc[0]}) if self.is_family(c, "s")}
            insts = self.instances_at(group)
            if self.cap(group, insts):
                continue
            # a completed neighbour may be in the way: cut it back and retry
            snap = self.snapshot()
            cut = self.completed & grow(group, 4)
            if cut:
                w.erase(cut)
                inside = {c for c in group if c in self.core_cells}
                if inside and self.cap(inside, self.instances_at(inside)):
                    self.completed -= cut
                    continue
                self.restore(snap)
            names = ",".join(self.tiles.templates[p[0]].name for p in insts)
            x, y = oc[0] % W, oc[0] // W
            self.note(f"removed core cliff {names} at ({x},{y}): no legal ending")
            for p in insts:
                w.erase([c for c, i in w.footprint(*p).items()
                         if (w.types[c], w.icons[c]) == (p[0], i)])
        raise Failed("core border could not be closed")

    # --- rivers and roads --------------------------------------------------------------------

    def port_cells(self, laid, kind, port):
        _, x, y = laid[0]
        return [cell(x + a, y + b) for a, b in layout.PORTS[kind][port][1:]]

    def lay_river(self, name, stub, kind, pos, edge_target, edge):
        w = self.world
        snap = self.snapshot()
        blocked = (self.core_cells | grow(self.outposts, 1) | self.lake_zones)
        into = {"w": "e", "e": "w", "n": "s", "s": "n"}[edge]
        stub_group = {c for c in self.open_group(grow({cell(*s) for s in stub}, 3))
                      if self.is_family(c, ("rv", "rc", "ford")) and c not in self.inside_core}
        if not stub_group:
            return False
        offsets = sorted(((a, b) for a in range(-5, 6) for b in range(-3, 4)),
                         key=lambda d: (abs(d[0]) + abs(d[1]), d))
        for dx, dy in offsets:
            self.restore(snap)
            x, y = pos[0] + dx, pos[1] + dy
            laid = [(IDS[kind], x, y)]
            if kind.startswith("bridge"):
                laid.append((IDS[kind + "x"], x, y - 1))
            fp = {c for p in laid for c in w.footprint(*p)}
            if fp & blocked or any(w.types[c] != NO_TEMPLATE for c in fp):
                continue
            w.put(laid)
            river_stub = sorted(stub_group)
            inner = self.port_cells(laid, kind, into)
            first = self.chain(self.instances_at(river_stub), RIVERS, (x + 1.5, y + 1.5),
                               lambda p: True, tries=2, blocked=blocked, join=inner,
                               must=river_stub, limit=900, noise=2.0)
            if not first:
                continue
            w.put(first)
            outer = self.port_cells(laid, kind, edge)
            second = self.chain(laid, RIVERS, edge_target, self.at_edge(edge), blocked=blocked,
                                must=outer, limit=1500)
            if not second:
                continue
            w.put(second)
            ports = [p for p, spec in layout.PORTS[kind].items() if spec[0] == "road"]
            if not all(self.road_possible(laid, self.port_cells(laid, kind, p)) for p in ports):
                continue
            self.crossings[name] = (laid, kind)
            self.log(f"  river {name}: {len(first)}+{len(second)} links, {kind} at ({x},{y})")
            return True
        self.restore(snap)
        return False

    def road_possible(self, laid, must):
        blocked = self.core_cells | self.lake_zones
        return Chain(self.world, laid, ROADS, (0, 0), lambda p: True, self.rng, blocked=blocked,
                     must=must, limit=300, max_len=8, greed=0.0).run() is not None

    def lay_road(self, label, start, must, target, dest):
        blocked = set(self.core_cells) | grow(
            self.nonclear() - {c for p in start for c in self.world.footprint(*p)}, 1)
        blocked |= self.lake_zones
        blocked -= grow({c for p in start for c in self.world.footprint(*p)}, 5) - self.nonclear()
        blocked |= self.core_cells
        if isinstance(dest, str):
            goal = self.at_edge(dest)
        elif dest is None:
            goal = self.near(target, 5)
        else:
            goal = self.near(target, 6)
            blocked |= rect_cells(*self.inner(dest))
        path = self.chain(start, ROADS, target, goal, blocked=blocked, must=must, limit=2500,
                          tries=4)
        if path is None:
            path = self.chain(start, ROADS, target, lambda p: True, blocked=blocked, must=must,
                              limit=600, max_len=8)
            if path:
                self.note(f"road {label}: shortened to {len(path)} links")
        if path is None:
            self.note(f"road {label}: no legal course")
            return False
        self.world.put(path)
        self.log(f"  road {label}: {len(path)} links")
        return True

    def inner(self, k):
        """The part of an outpost kept clear for building."""
        x, y = layout.STARTS[k]
        return (x - 6, y - 6, 13, 13)

    def lay_roads(self):
        for label, cells, target, dest in layout.CORE_ROADS:
            group = {c for c in self.open_group(grow({cell(*s) for s in cells}, 4))
                     if self.is_family(c, "d")}
            if group:
                self.lay_road(label, self.instances_at(group), sorted(group), target, dest)
        for name, port, target, dest in layout.PORT_ROADS:
            if name in self.crossings:
                laid, kind = self.crossings[name]
                self.lay_road(f"{name} {port}", laid, self.port_cells(laid, kind, port),
                              target, dest)

    # --- lakes -------------------------------------------------------------------------------

    def lay_lake(self, k):
        x, y, rx, ry, owner = layout.LAKES[k]
        w = self.world
        blocked = grow(self.nonclear(), 2) | self.core_cells | self.outposts
        top = [IDS[n] for n in ("sh04", "sh05", "sh06", "sh07")]
        for attempt in range(40):
            snap = self.snapshot()
            srx, sry = rx + self.rng.uniform(-1.5, 1.0), ry + self.rng.uniform(-1.0, 1.0)
            start = (self.rng.choice(top), x - 1, round(y - sry) - 1)

            def polar(p):
                tm = self.tiles.templates[p[0]]
                a = (p[1] + tm.w / 2 - x) / srx
                b = (p[2] + tm.h / 2 - y) / sry
                # angle clockwise from straight up
                return math.hypot(a, b), math.atan2(a, -b) % (2 * math.pi)

            def fits(p, length):
                r, ang = polar(p)
                if not 0.6 <= r <= 1.5:
                    return False
                return not (length < 4 and ang > math.pi)

            def measure(p):
                r, ang = polar(p)
                return (2 * math.pi - ang) * (srx + sry) / 2 + 6 * abs(r - 1.0)

            path = Chain(w, [start], SHORES, (x, y), lambda p: True, self.rng, blocked=blocked,
                         joker=True, fresh=True, close=True, fits=fits, measure=measure,
                         limit=1500, max_len=40, noise=3.0, min_support=2).run()
            if path is None:
                continue
            loop = set(w.put([start] + path))
            todo, water = [cell(x, y)], set()
            leaked = w.types[cell(x, y)] != NO_TEMPLATE
            while todo and not leaked:
                c = todo.pop()
                if c in water or w.types[c] != NO_TEMPLATE:
                    continue
                water.add(c)
                if len(water) > 900:
                    leaked = True
                todo += [c + d for d in N4]
            if not leaked:
                for c in sorted(water):
                    quad = (c, c + 1, c + W, c + W + 1)
                    if c % 2 == 0 and c // W % 2 == 0 and all(q in water for q in quad):
                        for i, q in enumerate(quad):
                            w.types[q], w.icons[q] = IDS["w2"], i
                    elif w.types[c] == NO_TEMPLATE:
                        w.types[c], w.icons[c] = IDS["w1"], 0
                everything = loop | water
                if not any(a in everything or b in everything for _, a, b in w.errors()):
                    wet = {c for c in everything if self.land(c) == LAND_WATER}
                    self.lakes[k] = wet
                    self.log(f"  lake {k}: {len(path) + 1} shore links, {len(wet)} water cells")
                    return
            self.restore(snap)
        self.note(f"lake {k}: shoreline did not close, left as open ground")

    # --- cliffs and clutter ------------------------------------------------------------------

    def passable(self, bridges=True):
        blocked = {c for t, n in self.terrain.items() for c in [t] for c in occupied(n, t)}
        return {c for c in range(CELLS)
                if in_bounds(c % W, c // W) and self.land(c) in DRIVABLE
                and self.overlay[c] not in OVERLAY_WALLS and c not in blocked
                and (bridges or self.world.types[c] not in BRIDGES)}

    def component(self, origin, passable):
        seen = {origin} if origin in passable else set()
        todo = deque(seen)
        while todo:
            c = todo.popleft()
            for d in N4:
                if c + d in passable and c + d not in seen:
                    seen.add(c + d)
                    todo.append(c + d)
        return seen

    def lay_cliffs(self):
        home = cell(*layout.STARTS[0])
        made = tries = 0
        # a run may only start from a template that can stand with one open end
        caps = [IDS[n] for n in ("s07", "s08", "s14", "s15", "s16", "s17", "s18", "s22", "s28",
                                 "s20", "s23", "s30", "s31", "s01", "s06", "s27")]
        stale, base = True, set()
        used = grow({c for c in range(CELLS) if self.overlay[c] != NO_OVERLAY}
                    | {k for t, n in self.terrain.items() for k in occupied(n, t)}, 2)
        while made < layout.CLIFF_RUNS and tries < 2500:
            tries += 1
            if stale:
                base = (grow(self.nonclear(), 3) | grow(self.outposts, 2) | self.core_cells
                        | grow(self.reserved, 2) | used | (set(range(CELLS))
                                                    - rect_cells(4, 4, 120, 120)))
                stale = False
            blocked = base
            x, y = self.rng.randrange(6, 121), self.rng.randrange(6, 121)
            if cell(x, y) in blocked:
                continue
            ang, length = self.rng.uniform(0, 2 * math.pi), self.rng.uniform(7, 16)
            target = (x + math.cos(ang) * length, y + math.sin(ang) * length)
            start = (self.rng.choice(caps), x, y)
            path = Chain(self.world, [start], CLIFFS, target, self.near(target, 4), self.rng,
                         blocked=blocked, fresh=True, limit=250, max_len=14).run()
            if not path:
                continue
            snap = self.snapshot()
            before = len(self.component(home, self.passable()))
            cells = self.world.put([start] + path)
            after = len(self.component(home, self.passable()))
            bad = any(a in cells or b in cells for _, a, b in self.world.errors())
            if bad or before - after > len(cells) + 6:
                self.restore(snap)
                continue
            made += 1
            stale = True
        self.log(f"  cliffs: {made} runs")

    def stamp(self, name, x, y, avoid, gap=1):
        """Place a self-contained template on clear ground if every seam is legal."""
        p = (IDS[name], x, y)
        fp = self.world.footprint(*p)
        if len(fp) != len(self.tiles.templates[p[0]].icons) or any(
                c in avoid or self.world.types[c] != NO_TEMPLATE for c in grow(fp, gap)):
            return None
        if not all(in_bounds(c % W, c // W) for c in fp):
            return None
        self.world.put([p])
        if any(self.model.cell_errors(self.world.types, self.world.icons, c) for c in fp):
            self.world.erase(fp)
            return None
        return fp

    def free(self, c):
        return (in_bounds(c % W, c // W) and self.world.types[c] == NO_TEMPLATE
                and self.overlay[c] == NO_OVERLAY)

    def lay_mines(self):
        taken = set(self.reserved)

        def field(c, count, kinds, gap=True):
            x, y = c % W, c // W
            cells, edge = set(), [c]
            while edge and len(cells) < count:
                edge.sort(key=lambda k: dist(k, c) + self.rng.random() * 2.0)
                k = edge.pop(0)
                if k in cells or not self.free(k) or k in taken or k in self.blocked_cells:
                    continue
                cells.add(k)
                edge += [k + d for d in N4]
            for k in cells:
                if not (gap and k == c):
                    self.overlay[k] = self.rng.choice(kinds)
            return cells

        self.blocked_cells = {k for t, n in self.terrain.items() for k in occupied(n, t)}
        spots = [cell(*m) for m in layout.OUTPOST_MINES]
        wild = self.open_spots(radius=4, avoid=grow(self.outposts, 6) | self.lake_zones)
        chosen = list(spots) + [cell(64, 64)]
        for _ in range(layout.WILD_MINES):
            best = max(wild, key=lambda c: (min(dist(c, o) for o in chosen)
                                            + self.rng.random() * 4), default=None)
            if best is None:
                break
            chosen.append(best)
            spots.append(best)
        for c in spots:
            if not self.free(c) or c in taken:
                c = min((k for k in grow({c}, 4) if self.free(k) and k not in taken),
                        key=lambda k: dist(k, c), default=None)
                if c is None:
                    continue
            got = field(c, self.rng.randint(*layout.ORE_CELLS), (5, 6, 7, 8))
            if len(got) < 12:
                for k in got:
                    self.overlay[k] = NO_OVERLAY
                continue
            self.terrain[c] = "MINE"
            self.mines.append(c)
        gems = [k for k in wild if min(dist(k, m) for m in self.mines) > 12
                and 14 < dist(k, cell(64, 64)) < 50]
        for _ in range(3):
            if gems:
                c = gems[0]
                field(c, 10, (9, 10, 11, 12), gap=False)
                gems = [k for k in gems if dist(k, c) > 30]
        self.log(f"  mines: {len(self.mines)}, "
                 f"{sum(o in OVERLAY_ORE for o in self.overlay)} ore cells")

    def open_spots(self, radius, avoid, main=None):
        """Cells whose (2r+1)^2 surroundings are untouched clear ground, in shuffled order."""
        blocked = {k for t, n in self.terrain.items() for k in occupied(n, t)} | avoid
        bad = grow(self.nonclear() | {c for c in range(CELLS) if self.overlay[c] != NO_OVERLAY}
                   | blocked, radius)
        out = [c for c in range(CELLS) if c not in bad and radius < c % W < W - 1 - radius
               and radius < c // W < W - 1 - radius and (main is None or c in main)]
        self.rng.shuffle(out)
        return out

    def fortify(self):
        """Sandbag corners around each outpost: cover for the player, never a closed ring."""
        taken = {k for t, n in self.terrain.items() for k in occupied(n, t)}
        roads = grow({c for c in range(CELLS) if self.land(c) == ROAD}, 1)
        for x, y, w, h in layout.OUTPOSTS:
            x1, y1 = x + w - 1, y + h - 1
            for cx, cy, sx, sy in ((x, y, 1, 1), (x1, y, -1, 1), (x, y1, 1, -1), (x1, y1, -1, -1)):
                run = [(cx + sx * k, cy) for k in range(5)] + [(cx, cy + sy * k) for k in range(5)]
                for a, b in run:
                    c = cell(a, b)
                    if self.free(c) and c not in taken and c not in roads                             and c not in self.reserved:
                        self.overlay[c] = 0

    # --- waypoints ---------------------------------------------------------------------------

    def place_starts(self):
        for k, (x, y) in enumerate(layout.STARTS):
            self.waypoints[k] = cell(x, y)
            self.reserved |= rect_cells(*self.inner(k))
        self.main = self.component(self.waypoints[0], self.passable())

    def place_spawns(self):
        ring = [(x, 3) for x in range(3, 125)] + [(124, y) for y in range(3, 125)] \
            + [(x, 124) for x in range(124, 2, -1)] + [(3, y) for y in range(124, 2, -1)]
        ok = []
        for x, y in ring:
            c = cell(x, y)
            if c in self.main and all(k in self.main for k in grow({c}, 1)) and all(
                    rect_dist(c, r) >= layout.SPAWN_CLEARANCE for r in layout.OUTPOSTS):
                ok.append(c)
        if len(ok) < 16:
            raise Failed("not enough spawn room on the perimeter")
        picks = [ok[0]]
        while len(picks) < 16:
            picks.append(max(ok, key=lambda c: min(dist(c, p) for p in picks)))
        centre = cell(64, 64)
        picks.sort(key=lambda c: math.atan2(c % W - centre % W, -(c // W - centre // W)))
        for k, c in enumerate(picks):
            self.waypoints[26 + k] = c
            self.reserved |= grow({c}, 2)

    def place_breaches(self):
        wp = 58
        for k, r in enumerate(layout.OUTPOSTS):
            x, y, w, h = r
            for ix, iy in ((x + w // 2, y - 3), (x + w + 2, y + h // 2),
                           (x + w // 2, y + h + 2), (x - 3, y + h // 2)):
                ideal = cell(max(3, min(124, ix)), max(3, min(124, iy)))
                c = min((c for c in self.main if self.free(c) and rect_dist(c, r) >= 1
                         and all(q in self.main for q in grow({c}, 1))),
                        key=lambda c: (dist(c, ideal), c))
                self.waypoints[wp] = c
                self.reserved |= grow({c}, 2)
                wp += 1

    def place_sites(self):
        """42-45 have an ant hill beside them; 46-57 are open ground, 46 the old compound."""
        avoid = grow(self.outposts, 8)
        far = {c for c in range(CELLS)
               if any(dist(c, self.waypoints[k]) < 12 for k in range(26, 42))}
        spots = self.open_spots(3, avoid | far | self.reserved, self.main)
        picks = []
        hill = self.open_spots(5, avoid | far | self.reserved, self.main)
        centre = cell(64, 64)
        starts = [self.waypoints[0], self.waypoints[1]]
        while len(picks) < 4 and hill:
            c = max(hill, key=lambda c: (min([dist(c, p) for p in picks] or [0])
                                         + 0.5 * min(dist(c, s) for s in starts), -c))
            hill = [h for h in hill if dist(h, c) > 10]
            fp = self.stamp("hill01", c % W - 4, c // W - 3, set())
            if fp:
                picks.append(c)
                self.hives.append(c)
                self.reserved |= grow(fp, 1) | grow({c}, 2)
        while len(picks) < 4:
            self.note("ant hill art could not be placed; site left as open ground")
            picks.append(spots.pop())
        picks.append(centre)
        self.reserved |= grow({centre}, 3)
        spots = [c for c in spots if c not in self.reserved]
        while len(picks) < 16:
            c = max(spots, key=lambda c: (min(dist(c, p) for p in picks), -c))
            picks.append(c)
            self.reserved |= grow({c}, 2)
        for k, c in enumerate(picks):
            self.waypoints[42 + k] = c

    # --- decoration --------------------------------------------------------------------------

    def scatter(self):
        avoid = self.reserved | grow(self.outposts, 1) | {
            c for c in range(CELLS) if self.overlay[c] != NO_OVERLAY} | {
            k for t, n in self.terrain.items() for k in occupied(n, t)} | self.core_cells
        names = ["rf01", "rf02", "rf03", "rf04", "rf05", "rf06", "rf07", "rf08", "rf09", "rf10",
                 "rf11", "p01", "p02", "p03", "p07", "p08", "p13", "p14", "b1", "b2", "b3"]
        made = 0
        for _ in range(1500):
            if made >= 130:
                break
            if self.stamp(self.rng.choice(names), self.rng.randrange(2, 123),
                          self.rng.randrange(2, 123), avoid):
                made += 1
        self.log(f"  clutter: {made} pieces")

    def plant(self):
        home = self.waypoints[0]
        roads = {c for c in range(CELLS) if self.land(c) == ROAD}
        avoid = self.reserved | grow(roads, 1) | grow(
            {c for c in range(CELLS) if self.overlay[c] in OVERLAY_ORE}, 1)
        taken = {k for t, n in self.terrain.items() for k in occupied(n, t)}
        keep = {c for x, y in layout.STARTS for c in rect_cells(x - 9, y - 9, 19, 19)}
        made = 0
        budget = min(layout.TREE_TARGET, layout.MAX_TERRAIN - len(self.terrain))
        guard = 0
        while made < budget and guard < 600:
            guard += 1
            gx, gy = self.rng.randrange(3, 124), self.rng.randrange(3, 124)
            for _ in range(self.rng.randint(3, 8)):
                x = round(self.rng.gauss(gx, 2.4))
                y = round(self.rng.gauss(gy, 2.0))
                if not (2 <= x <= 122 and 2 <= y <= 121):
                    continue
                name = self.rng.choice(CLUMPS if self.rng.random() < 0.3 else TREES)
                c = cell(x, y)
                occ = occupied(name, c)
                if c in self.terrain or any(
                        k in avoid or k in taken or k in keep or not self.free(k)
                        or k in self.core_cells for k in occ):
                    continue
                self.terrain[c] = name
                taken |= set(occ)
                made += 1
                if made >= budget:
                    break
        # no tree may cut a waypoint off
        need = set(self.waypoints.values())
        for c in sorted((t for t, n in self.terrain.items() if n != "MINE"
                         and t not in self.core.terrain),
                        key=lambda t: min(dist(t, n) for n in need)):
            if need <= self.component(home, self.passable()):
                break
            del self.terrain[c]
        self.log(f"  trees: {made} (terrain objects in total: {len(self.terrain)})")

    # --- all together ------------------------------------------------------------------------

    def core_objects(self):
        for c, o in enumerate(self.core.overlay):
            if self.core.inside(c) and o != NO_OVERLAY and o not in OVERLAY_CRATES:
                self.overlay[c] = o
        for c, n in self.core.terrain.items():
            if self.core.inside(c) and c % W < 126:
                self.terrain[c] = n
        # the ore the original left in the compound's corners would block the centre site
        for c in rect_cells(61, 61, 7, 7):
            self.overlay[c] = NO_OVERLAY

    def build(self):
        self.log("core border")
        self.complete_core_edge()
        self.log("cliffs at the core border")
        self.close_cliffs()
        self.log("rivers")
        for name, stub, kind, pos, target, edge in layout.RIVERS:
            kinds = (kind,) + layout.ALTERNATIVES.get(kind, ())
            if not any(self.lay_river(name, stub, k, pos, target, edge) for k in kinds):
                self.note(f"river {name}: no legal course, left as open ground")
        self.log("roads")
        self.lay_roads()
        self.log("lakes")
        for k in range(len(layout.LAKES)):
            self.lay_lake(k)
        self.log("contents")
        self.core_objects()
        self.place_starts()
        self.place_spawns()
        self.place_breaches()
        self.place_sites()
        self.lay_mines()
        for c in self.mines:
            self.reserved |= grow({c}, 1)
        self.fortify()
        self.lay_cliffs()
        self.scatter()
        self.plant()
        return self
