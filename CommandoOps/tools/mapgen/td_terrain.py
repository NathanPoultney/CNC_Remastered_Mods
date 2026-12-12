"""python tools/mapgen/td_terrain.py: lay a river, two bridges and roads for the war map.

Tiberian Dawn draws roads and rivers from multi-cell template pieces whose edges only match certain other pieces. This
tool learns which pieces may sit next to which (cell by cell, and piece by piece) from the temperate maps in the
player's own install, then searches for chains of pieces that join up: a river from the north edge to the east edge
with a bridge at each crossing, and roads from the bases and villages to the bridges. Only template numbers and
positions are written out (tools/mapgen/war_terrain.json); make_war_map.py reads that file.

Run it again only to change the layout; the result is fixed by the seed.
"""
import heapq, json, pathlib, random, re, struct, sys
from collections import defaultdict

ROOT = pathlib.Path(__file__).resolve().parents[2]
SRC = ROOT / 'src' / 'TIBERIANDAWN'
INSTALL = pathlib.Path(r'D:\SteamLibrary\steamapps\common\CnCRemastered\Data\CNCDATA\TIBERIAN_DAWN')
OUT = pathlib.Path(__file__).with_name('war_terrain.json')
G = 128								# the war map's grid
LG = 64								# the shipped maps' grid

# ---------------------------------------------------------------- the game's template table
def templates():
    defs = (SRC / 'DEFINES.H').read_text('latin-1')
    body = defs[defs.index('TEMPLATE_CLEAR1,'):defs.index('TEMPLATE_COUNT')]
    index = {n: i for i, n in enumerate(re.findall(r'\b(TEMPLATE_\w+)', body))}
    cd = (SRC / 'CDATA.CPP').read_text('latin-1')
    out = {}
    for m in re.finditer(r'TemplateTypeClass const \w+\(\s*(TEMPLATE_\w+),\s*[^,]+,\s*"(\w+)",\s*\w+,\s*(\w+),\s*(\d+)\s*,\s*(\d+),', cd):
        enum, name, land, w, h = m.groups()
        out[index[enum]] = dict(name=name, land=land, w=int(w), h=int(h))
    return out

# ---------------------------------------------------------------- the install's maps (plain TD MIX files)
def mix_id(name):
    data = name.upper().encode('ascii')
    data += b'\0' * (-len(data) % 4)
    crc = 0
    for (word,) in struct.iter_unpack('<I', data):
        crc = (((crc << 1) | (crc >> 31)) + word) & 0xFFFFFFFF
    return crc

class Mix:
    def __init__(self, path):
        self.path = path
        with open(path, 'rb') as f:
            count, _ = struct.unpack('<HI', f.read(6))
            self.index = {i: (o, s) for i, o, s in struct.iter_unpack('<III', f.read(count * 12))}
        self.start = 6 + count * 12
    def read(self, name):
        hit = self.index.get(mix_id(name))
        if hit is None: return None
        with open(self.path, 'rb') as f:
            f.seek(self.start + hit[0])
            return f.read(hit[1])

def shipped_maps(tpl):
    mixes = [Mix(p) for p in sorted(INSTALL.glob('CD*/GENERAL.MIX'))]
    def find(name):
        for m in mixes:
            d = m.read(name)
            if d is not None: return d
    maps = []
    for side in 'GBM':
        for n in range(100):
            for v in ('EA', 'EB', 'EC', 'WA', 'WB', 'EW'):
                name = 'SC%s%02d%s' % (side, n, v)
                ini, bin_ = find(name + '.INI'), find(name + '.BIN')
                if ini is None or bin_ is None: continue
                text = ini.decode('latin-1')
                if 'TEMPERATE' not in text.upper(): continue
                b = {k: int(re.search(r'^%s=(\d+)' % k, text, re.M | re.I).group(1)) for k in ('X', 'Y', 'Width', 'Height')}
                cells = {}
                for c in range(LG * LG):
                    t, i = bin_[2 * c], bin_[2 * c + 1]
                    if t not in (0, 255) and t in tpl: cells[c] = (t, i)
                maps.append((name, b, cells))
    return maps

# ---------------------------------------------------------------- what may touch what
class Model:
    def __init__(self, tpl, maps):
        self.tpl = tpl
        self.icons = defaultdict(set)
        self.pairs = set()					# (dir, a, b): b right of (0) or below (1) a; None is clear ground
        self.rel = defaultdict(set)			# template -> {(other, dx, dy)}: the other's origin from this one's
        for name, b, cells in maps:
            for t, i in cells.values(): self.icons[t].add(i)
            origin = {c: (t, c % LG - i % tpl[t]['w'], c // LG - i // tpl[t]['w']) for c, (t, i) in cells.items()}
            for y in range(b['Y'], b['Y'] + b['Height']):
                for x in range(b['X'], b['X'] + b['Width']):
                    c = y * LG + x
                    for d, (dx, dy) in enumerate(((1, 0), (0, 1))):
                        if x + dx >= b['X'] + b['Width'] or y + dy >= b['Y'] + b['Height']: continue
                        c2 = c + dx + dy * LG
                        self.pairs.add((d, cells.get(c), cells.get(c2)))
                        if c in cells and c2 in cells and origin[c] != origin[c2]:
                            A, B = origin[c], origin[c2]
                            self.rel[A[0]].add((B[0], B[1] - A[1], B[2] - A[2]))
                            self.rel[B[0]].add((A[0], A[1] - B[1], A[2] - B[2]))

    def cells(self, t, ox, oy):
        w = self.tpl[t]['w']
        return [((ox + i % w), (oy + i // w), i) for i in sorted(self.icons[t])]

    def legal(self, d, a, b):
        return (d, a, b) in self.pairs

def family(tpl, *prefixes):
    return {t for t, v in tpl.items() if any(v['name'].startswith(p) for p in prefixes)}

NB = ((1, 0, 0, False), (0, 1, 1, False), (-1, 0, 0, True), (0, -1, 1, True))	# dx, dy, dir, this cell is the right/lower one

def pair_ok(model, here, there, d, flip):
    return model.legal(d, there, here) if flip else model.legal(d, here, there)

# ---------------------------------------------------------------- chains of pieces
PENDING = set()						# pieces left open for a later chain to finish (bridges: their roads)

class Node:
    __slots__ = ('inst', 'cells', 'parent', 'g', 'tags')
    def __init__(self, inst, cells, parent, g, tags):
        self.inst, self.cells, self.parent, self.g, self.tags = inst, cells, parent, g, tags

def chain(model, world, blocked, allowed, start_nodes, goal, heuristic, rng, edge_ok=False, max_nodes=120000, open_start=False, piece_ok=None):
    """Best-first search for a chain of pieces from one of start_nodes to a node where goal(node) holds.
    world: cell -> (t, i) already laid. blocked: cells no piece may cover. allowed: templates the chain may use.
    A piece is only left behind once every edge it has with clear ground is a seam seen in a shipped map."""
    def get(node, x, y):
        c = y * G + x
        v = node.cells.get(c) if node is not None else None
        return v if v is not None else world.get(c)
    def closed(node, t, inst_cells, extra):
        for x, y, i in inst_cells:
            here = (t, i)
            for dx, dy, d, flip in NB:
                nx, ny = x + dx, y + dy
                if not (0 <= nx < G and 0 <= ny < G):
                    if edge_ok: continue
                    return False
                c = ny * G + nx
                there = extra.get(c) if c in extra else get(node, nx, ny)
                if not pair_ok(model, here, there, d, flip): return False
        return True
    tie = [0]
    heap = []
    for n in start_nodes:
        tie[0] += 1
        heapq.heappush(heap, (heuristic(n), tie[0], n))
    seen = set()
    expanded = 0
    while heap and expanded < max_nodes:
        _, _, node = heapq.heappop(heap)
        if goal(node): return node
        key = (node.inst, node.tags, len(node.cells) // 8)
        if key in seen: continue
        seen.add(key)
        expanded += 1
        t, ox, oy = node.inst
        head_cells = model.cells(t, ox, oy)
        opts = list(model.rel.get(t, ()))
        rng.shuffle(opts)
        for tb, dx, dy in opts:
            if tb not in allowed: continue
            bx, by = ox + dx, oy + dy
            if piece_ok is not None and not piece_ok(node, tb, bx, by): continue
            bc = model.cells(tb, bx, by)
            ok = True
            extra = {}
            for x, y, i in bc:
                c = y * G + x
                if not (0 <= x < G and 0 <= y < G) or c in blocked or c in node.cells or c in world: ok = False; break
                extra[c] = (tb, i)
            if not ok: continue
            # every edge between the new piece and what is already there
            for x, y, i in bc:
                for ddx, ddy, d, flip in NB:
                    nx, ny = x + ddx, y + ddy
                    if not (0 <= nx < G and 0 <= ny < G): continue
                    c = ny * G + nx
                    if c in extra: continue
                    there = get(node, nx, ny)
                    if there is None: continue
                    if not pair_ok(model, (tb, i), there, d, flip): ok = False; break
                if not ok: break
            if not ok: continue
            # the piece left behind must now be finished
            if not (open_start and node.parent is None) and t not in PENDING and not closed(node, t, head_cells, extra):
                continue
            cells = dict(node.cells); cells.update(extra)
            tags = node.tags + (1 if model.tpl[tb]['name'].startswith('BRIDGE') else 0)
            child = Node((tb, bx, by), cells, node, node.g + 1, tags)
            tie[0] += 1
            heapq.heappush(heap, (child.g * 0.35 + heuristic(child), tie[0], child))
    return None

def head_closed(model, world, node, edge_ok):
    t, ox, oy = node.inst
    for x, y, i in model.cells(t, ox, oy):
        for dx, dy, d, flip in NB:
            nx, ny = x + dx, y + dy
            if not (0 <= nx < G and 0 <= ny < G):
                if edge_ok: continue
                return False
            c = ny * G + nx
            there = node.cells.get(c, world.get(c))
            if not pair_ok(model, (t, i), there, d, flip): return False
    return True

def centre(model, inst):
    t, ox, oy = inst
    cs = model.cells(t, ox, oy)
    return sum(x for x, _, _ in cs) / len(cs), sum(y for _, y, _ in cs) / len(cs)

def validate(model, world, x0=1, y0=1, w=G - 2, h=G - 2):
    bad = []
    for y in range(y0, y0 + h):
        for x in range(x0, x0 + w):
            a = world.get(y * G + x)
            for d, (dx, dy) in enumerate(((1, 0), (0, 1))):
                if x + dx >= x0 + w or y + dy >= y0 + h: continue
                b = world.get((y + dy) * G + x + dx)
                if (a or b) and not model.legal(d, a, b): bad.append((x, y, d, a, b))
    return bad

# ---------------------------------------------------------------- the war map's layout
def blocked_cells(roads=False):
    sys.path.insert(0, str(pathlib.Path(__file__).parent))
    import make_war_map as wm
    objs = wm.objects()
    overlay, _ = wm.layout(objs)
    big = {'FACT', 'PYLE', 'HAND', 'WEAP', 'AFLD', 'HPAD', 'HQ', 'NUKE', 'PROC', 'SILO', 'HOSP', 'MISS', 'BIO', 'ATWR', 'OBLI'}
    out = set()
    def mark(x, y, r):
        for dy in range(-r, r + 1):
            for dx in range(-r, r + 1):
                if 0 <= x + dx < G and 0 <= y + dy < G: out.add((y + dy) * G + x + dx)
    for house, kind, x, y, _ in objs:
        if kind in big or kind.startswith('V'):
            for dy in range(3):
                for dx in range(3): mark(x + dx, y + dy, 1)
        elif not roads:
            mark(x, y, 1)
        elif kind in ('GUN', 'GTWR', 'SAM'):		# soldiers and parked vehicles may stand on a road
            mark(x, y, 0)
    for c, v in overlay.items():
        if not (roads and v.startswith('TI')): mark(c % G, c // G, 0)
    return out, wm

def dist(a, b):
    return ((a[0] - b[0]) ** 2 + (a[1] - b[1]) ** 2) ** 0.5

def ascii(model, world, blocked):
    rows = []
    for y in range(G):
        r = ''
        for x in range(G):
            c = y * G + x
            v = world.get(c)
            if v:
                n = model.tpl[v[0]]['name']
                r += 'B' if n.startswith('BRIDGE') else ('~' if n.startswith('RV') else ('=' if n.startswith('D') else '?'))
            else:
                r += '#' if c in blocked else '.'
        rows.append(r)
    return chr(10).join(rows)

SITES = [(30, 60), (64, 52), (98, 56)]	# where the bridges go: roads cross the river there
EXIT = (G - 1, 58)						# the river leaves by the east edge, about here
START_ROWS = range(52, 72)				# and comes in by the west edge, about here
BRIDGE_REACH = 5

def lay_river(model, world, blocked, rng, max_nodes=200000):
    """West edge to east edge, through a bridge near each of SITES."""
    tpl = model.tpl
    river = {t for t in family(tpl, 'RV') if t in model.rel}
    bridges = {t for t in family(tpl, 'BRIDGE') if t in model.rel}
    allowed = river | bridges
    PENDING.clear(); PENDING.update(bridges)
    def h(node):
        here = centre(model, node.inst)
        k = node.tags
        if k >= len(SITES): return dist(here, EXIT)
        d = dist(here, SITES[k])
        for a, b in zip(SITES[k:], SITES[k + 1:]): d += dist(a, b)
        return d + dist(SITES[-1], EXIT)
    def piece_ok(node, tb, bx, by):
        if tb in bridges:
            if node.tags >= len(SITES): return False
            return dist(centre(model, (tb, bx, by)), SITES[node.tags]) <= BRIDGE_REACH
        return True
    def goal(node):
        if node.tags != len(SITES): return False
        t, ox, oy = node.inst
        if not any(x == G - 1 for x, _, _ in model.cells(t, ox, oy)): return False
        return head_closed(model, world, node, True)
    starts = []
    for t in river:
        for oy in START_ROWS:
            cs = model.cells(t, 0, oy)
            if not cs or not any(x == 0 for x, _, _ in cs): continue
            if any(y * G + x in blocked or not (0 <= y < G) for x, y, _ in cs): continue
            starts.append(Node((t, 0, oy), {y * G + x: (t, i) for x, y, i in cs}, None, 0, 0))
    rng.shuffle(starts)
    return chain(model, world, blocked, allowed, starts, goal, h, rng, edge_ok=True, max_nodes=max_nodes, piece_ok=piece_ok)

# Roads from each bridge end, to a place on each side.
ROADS = [(0, 'n', (26, 39)), (0, 's', (46, 82)), (1, 'n', (70, 44)), (1, 's', (62, 58)), (2, 'n', (92, 48)), (2, 's', (104, 66))]	# (bridge, which end, where the road goes)

def lay_road(model, world, blocked, rng, bridge, end, target, max_nodes=60000):
    tpl = model.tpl
    roads = {t for t in family(tpl, 'D') if t in model.rel}
    t, ox, oy = bridge
    cells = {}
    start = Node(bridge, cells, None, 0, 0)
    def h(node):
        return dist(centre(model, node.inst), target)
    def goal(node):
        if node.parent is None or dist(centre(model, node.inst), target) > 3: return False
        return head_closed(model, world, node, False)
    def piece_ok(node, tb, bx, by):
        if node.parent is None:					# leave the bridge by its north or south end
            here = centre(model, bridge)
            there = centre(model, (tb, bx, by))
            return (there[1] < here[1]) == (end == 'n')
        return True
    return chain(model, world, blocked, roads, [start], goal, h, rng, edge_ok=False, max_nodes=max_nodes, open_start=True, piece_ok=piece_ok)

def bridges_in(model, node):
    out = []
    while node is not None:
        if model.tpl[node.inst[0]]['name'].startswith('BRIDGE'): out.append(node.inst)
        node = node.parent
    return list(reversed(out))

# Cliff lines in open country: (from, to) cell pairs. Each is laid from a cliff end piece near the first point to a
# closed end near the second, every seam one seen in a shipped map; a line that cannot be laid is left out.
CLIFFS = [((34, 15), (47, 17)), ((76, 25), (89, 30)), ((114, 61), (123, 69)), ((4, 64), (14, 70)),
          ((68, 100), (80, 104)), ((86, 76), (96, 80)), ((52, 4), (63, 8))]

def lay_cliff(model, world, blocked, rng, a, b, max_nodes=40000):
    tpl = model.tpl
    rocks = {t for t in family(tpl, 'S') if tpl[t]['name'][1:].isdigit() and t in model.rel}
    starts = []
    for t in rocks:
        for ox in range(a[0] - 2, a[0] + 1):
            for oy in range(a[1] - 2, a[1] + 1):
                cs = model.cells(t, ox, oy)
                if not cs or any(not (0 <= x < G and 0 <= y < G) or y * G + x in blocked or y * G + x in world for x, y, _ in cs): continue
                starts.append(Node((t, ox, oy), {y * G + x: (t, i) for x, y, i in cs}, None, 0, 0))
    rng.shuffle(starts)
    def h(node): return dist(centre(model, node.inst), b)
    def goal(node):
        return node.g >= 3 and dist(centre(model, node.inst), b) <= 3 and head_closed(model, world, node, False)
    return chain(model, world, blocked, rocks, starts, goal, h, rng, edge_ok=False, max_nodes=max_nodes)

def add_cliffs(model, world, seed):
    """Cliff lines added to a laid river-and-roads world, clear of everything placed on the map."""
    rng = random.Random(seed)
    blocked, wm = blocked_cells()
    def ring(x, y, r):
        for dy in range(-r, r + 1):
            for dx in range(-r, r + 1):
                if 0 <= x + dx < G and 0 <= y + dy < G: blocked.add((y + dy) * G + x + dx)
    for c in list(world): ring(c % G, c // G, 2)				# keep off the river and roads
    for _, x, y, _, _ in wm.AREAS: ring(x, y, 7)				# and out of the places
    for x, y in wm.HAMLETS: ring(x, y, 4)
    laid = []
    for a, b in CLIFFS:
        node = lay_cliff(model, world, blocked, rng, a, b)
        if node is None: print('no cliff from', a, 'to', b); continue
        world.update(node.cells)
        for c in node.cells: ring(c % G, c // G, 2)			# lines keep apart
        laid.append((a, b, len(node.cells)))
    return laid

BRIDGES_LAID = []

def build(model, blocked, seed, road_blocked=None):
    rng = random.Random(seed)
    world = {}
    r = lay_river(model, world, blocked, rng)
    if r is None: return None, 'no river'
    world.update(r.cells)
    spans = bridges_in(model, r)
    BRIDGES_LAID[:] = spans
    for k, end, target in ROADS:
        road = lay_road(model, world, road_blocked if road_blocked is not None else blocked, rng, spans[k], end, target)
        if road is None: return world, 'no road from bridge %d to %s' % (k, target)
        world.update(road.cells)
    return world, None

if __name__ == '__main__' and sys.argv[1:2] == ['cliffs']:
    # python td_terrain.py cliffs: add the cliff lines to the river and roads already in war_terrain.json
    import time
    tpl = templates()
    model = Model(tpl, shipped_maps(tpl))
    data = json.loads(OUT.read_text())
    world = {c: (t, i) for c, t, i in data['cells']}
    rocks = {t for t in family(tpl, 'S') if tpl[t]['name'][1:].isdigit()}
    world = {c: v for c, v in world.items() if v[0] not in rocks}		# lay them afresh
    t0 = time.time()
    laid = add_cliffs(model, world, data.get('seed', 7))
    print('cliffs', laid, 'in %.1fs' % (time.time() - t0))
    bad = validate(model, world)
    print('seam errors', len(bad))
    if not bad:
        data['cells'] = sorted([c, t, i] for c, (t, i) in world.items())
        OUT.write_text(json.dumps(data, separators=(',', ':')))
        print('wrote', OUT)
    sys.exit(0)

if __name__ == '__main__':
    import time
    tpl = templates()
    model = Model(tpl, shipped_maps(tpl))
    blocked, wm = blocked_cells()
    seed = int(sys.argv[1]) if len(sys.argv) > 1 else 7
    t0 = time.time()
    world, err = build(model, blocked, seed, blocked_cells(True)[0])
    print('seed %d: %s in %.1fs' % (seed, err or 'done', time.time() - t0))
    if world:
        print(ascii(model, world, blocked))
        bad = validate(model, world)
        print('seam errors', len(bad), [(x, y, d, a and tpl[a[0]]['name'], b and tpl[b[0]]['name']) for x, y, d, a, b in bad[:12]])
        if not err and not bad:
            OUT.write_text(json.dumps({'grid': G, 'seed': seed, 'bridges': [list(b) for b in BRIDGES_LAID],
                                       'cells': sorted([c, t, i] for c, (t, i) in world.items())}, separators=(',', ':')))
            print('wrote', OUT)
