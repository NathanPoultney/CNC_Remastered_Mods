"""python tools/mapgen/fortress_terrain.py: lay the cliffs and roads of the Tiberium Bloom Fortress map.

One cliff line right across the map with a single gate in it, a few loose cliffs below it and roads to the gate. Uses the
piece-matching search from the Mercenary war map (CommandoOps/tools/mapgen/td_terrain.py), which learns the seams from
the player's own install. Only template numbers and positions are written (fortress_terrain.json); make_map.py reads it.
Run it again only to change the layout; the result is fixed by the seed.
"""
import json, pathlib, random, re, sys

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[2] / 'CommandoOps' / 'tools' / 'mapgen'))
import td_terrain as T

T.G = G = 64
OUT = HERE / 'fortress_terrain.json'
SEED = 4
GATE = (30, 33, 21)					# first and last open column, row
SWAY = 3							# how far the cliffs wander from that row
LOOSE = [((6, 36), (13, 41)), ((50, 34), (57, 38)), ((8, 56), (16, 54)), ((44, 55), (53, 57)), ((22, 46), (28, 49))]
ROADS = [((32, 25), (33, 42), None), ((30, 50), (26, 63), 's'), ((46, 46), (63, 48), 'e'), ((16, 32), (0, 29), 'w')]

def clear_icons():
    """template name -> icons that are open ground although the template is rock (CDATA.CPP)."""
    cd = (T.SRC / 'CDATA.CPP').read_text('latin-1')
    lists = {}
    for name, body in re.findall(r'static char const (\w+)\[\]\s*=\s*\{([^}]*)\}', cd):
        nums = [int(n) for n in re.findall(r'-?\d+', body)]
        lists[name] = nums[:nums.index(-1)] if -1 in nums else nums
    out = {}
    for m in re.finditer(r'"(S\d\d)",\s*\w+,\s*LAND_ROCK,\s*\d+\s*,\s*\d+,\s*(\w+),\s*(?:\(char const \*\)\s*)?(\w+)', cd):
        out[m.group(1)] = set(lists[m.group(3)]) if m.group(2) == 'LAND_CLEAR' and m.group(3) != 'NULL' else set()
    return out

def node(model, t, ox, oy):
    return T.Node((t, ox, oy), {y * G + x: (t, i) for x, y, i in model.cells(t, ox, oy)}, None, 0, 0)

def at_edge(model, inst, edge):
    cs = model.cells(*inst)
    return any({'w': x == 0, 'e': x == G - 1, 's': y == G - 1}[edge] for x, y, _ in cs)

def ring(cells, r):
    return {(c // G + dy) * G + c % G + dx for c in cells for dy in range(-r, r + 1) for dx in range(-r, r + 1)
            if 0 <= c % G + dx < G and 0 <= c // G + dy < G}

def lay(model, seed):
    rng = random.Random(seed)
    name = {v['name']: t for t, v in model.tpl.items()}
    rocks = {name['S%02d' % n] for n in range(1, 39)} & set(model.rel)
    world = {}
    left, right, row = GATE
    for start, edge in (((name['S07'], left - 2, row), 'w'), ((name['S01'], right + 1, row), 'e')):
        goal_x = 0 if edge == 'w' else G - 1
        def piece_ok(n, t, x, y): return abs(y - row) <= (SWAY if n.g >= 2 else 1)
        def h(n): return abs(T.centre(model, n.inst)[0] - goal_x) + rng.random() * 4
        n = T.chain(model, world, set(), rocks, [node(model, *start)], lambda n: at_edge(model, n.inst, edge) and T.head_closed(model, world, n, True),
                    h, rng, edge_ok=True, max_nodes=20000, piece_ok=piece_ok)
        if n is None: raise SystemExit('no cliff line to the %s edge' % edge)
        world.update(n.cells)
    north = {y * G + x for y in range(row + 4) for x in range(G)}
    keep = ring({y * G + x for y in range(row, row + 10) for x in range(left, right + 1)}, 2)
    roads = {t for t in T.family(model.tpl, 'D') if t in model.rel}
    laid = 0
    for a, b, edge in ROADS:
        blocked = ring(world, 1)
        starts = [node(model, t, a[0] + dx, a[1] + dy) for t in sorted(roads) for dx in range(-1, 2) for dy in range(-1, 1)]
        starts = [s for s in starts if not any(c in blocked or c in world for c in s.cells)]
        rng.shuffle(starts)
        n = T.chain(model, world, blocked, roads, starts,
                    lambda n: (at_edge(model, n.inst, edge) if edge else n.g > 2 and T.dist(T.centre(model, n.inst), b) < 4) and T.head_closed(model, world, n, True),
                    lambda n: T.dist(T.centre(model, n.inst), b), rng, edge_ok=True, max_nodes=30000)
        if n is None: print('no road', a, b); continue
        world.update(n.cells); laid += 1
    for a, b in LOOSE:
        blocked = north | keep | ring(world, 2)
        n = T.lay_cliff(model, world, blocked, rng, a, b, max_nodes=8000)
        if n is None: print('no cliff', a, b); continue
        world.update(n.cells); laid += 1
    print('%d roads and loose cliffs' % laid)
    return world

if __name__ == '__main__':
    seed = int(sys.argv[1]) if len(sys.argv) > 1 else SEED
    tpl = T.templates()
    model = T.Model(tpl, T.shipped_maps(tpl))
    world = lay(model, seed)
    bad = T.validate(model, world, 0, 0, G, G)
    print('seam errors', len(bad), [(x, y, d, a and tpl[a[0]]['name'], b and tpl[b[0]]['name']) for x, y, d, a, b in bad])
    if bad: raise SystemExit(1)
    soft = clear_icons()
    rock = sorted(c for c, (t, i) in world.items() if tpl[t]['name'][0] == 'S' and i not in soft[tpl[t]['name']])
    OUT.write_text(json.dumps({'seed': seed, 'gate': list(GATE), 'cells': sorted([c, t, i] for c, (t, i) in world.items()), 'rock': rock}, separators=(',', ':')))
    print('wrote', OUT)
