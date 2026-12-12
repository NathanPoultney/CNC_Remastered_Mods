"""python tools/mapgen/make_map.py [--seed N] [--fortress]: generate a Tiberium Bloom map.

62x62 (the largest Tiberian Dawn allows), temperate grassland. The middle is kept clear for the player's base; blossom
trees stand in a ring around it, each with a Tiberium field; ordinary trees are scattered between. Writes
build/map/TiberiumBloom.ini, .bin, .tga and .json, the files the game reads for a custom map. Nothing from the game
is copied: every value is generated here.

--fortress makes the second map, build/map/TiberiumBloomFortress.*: a cliff line across the map with one gate in it, the
base above and every blossom tree below. Its cliffs and roads come from fortress_terrain.json (see fortress_terrain.py).
"""
import argparse, json, math, pathlib, random, struct

ROOT = pathlib.Path(__file__).resolve().parents[2]
NAME = 'TiberiumBloom'
X0, Y0, W, H = 1, 1, 62, 62
CX, CY = X0 + W // 2 - 1, Y0 + H // 2 - 1			# the middle of the playable area
BASE_CLEAR = 11										# cells around the middle kept free for the base
TREE_SINGLE = ['t01', 't02', 't03', 't05', 't06', 't07', 't08', 't10', 't11', 't12', 't13', 't14', 't15', 't16', 't17']
TREE_CLUMP = ['tc01', 'tc02', 'tc03', 'tc04', 'tc05']
HOUSES = ['GoodGuy', 'BadGuy', 'Neutral', 'Special', 'Multi1', 'Multi2', 'Multi3', 'Multi4', 'Multi5', 'Multi6']

def cell(x, y): return y * 64 + x

def generate(seed):
    rnd = random.Random(seed)
    used = set()										# cells that hold something, with a margin
    def free(x, y, w, h, margin=1):
        if x - margin < X0 or y - margin < Y0 or x + w + margin > X0 + W or y + h + margin > Y0 + H: return False
        return all(cell(i, j) not in used for i in range(x - margin, x + w + margin) for j in range(y - margin, y + h + margin))
    def take(x, y, w, h):
        for i in range(x, x + w):
            for j in range(y, y + h): used.add(cell(i, j))
    def near_middle(x, y, r): return math.hypot(x - CX, y - CY) < r

    terrain, overlay = {}, {}
    # Blossom trees in a ring, evenly spaced with a little wobble.
    blossoms = []
    count = 12
    for k in range(count):
        a = 2 * math.pi * k / count + rnd.uniform(-0.18, 0.18)
        r = rnd.uniform(21, 27)
        x, y = int(round(CX + r * math.cos(a))), int(round(CY + r * math.sin(a)))
        for dx, dy in ((0, 0), (1, 0), (0, 1), (-1, 0), (0, -1), (1, 1), (-1, -1)):
            if free(x + dx, y + dy, 1, 1, 2):
                x, y = x + dx, y + dy
                terrain[cell(x, y)] = rnd.choice(['split2', 'split3'])
                take(x, y, 1, 1)
                blossoms.append((x, y))
                break
    # One plain field just outside the base for the first harvests. It has no tree, so it never blooms.
    a = rnd.uniform(0, 2 * math.pi)
    hx, hy = int(round(CX + 14 * math.cos(a))), int(round(CY + 14 * math.sin(a)))
    home = []
    for j in range(hy - 3, hy + 4):
        for i in range(hx - 3, hx + 4):
            if math.hypot(i - hx, j - hy) <= 2.8 and X0 <= i < X0 + W and Y0 <= j < Y0 + H and cell(i, j) not in used:
                overlay[cell(i, j)] = 'ti%d' % rnd.randint(1, 12)
                home.append(cell(i, j))
    for j in range(hy - 4, hy + 5):
        for i in range(hx - 4, hx + 5): used.add(cell(i, j))
    # A field of Tiberium around each blossom tree, thicker near the tree.
    for bx, by in blossoms:
        reach = rnd.uniform(2.6, 3.8)
        for j in range(by - 4, by + 5):
            for i in range(bx - 4, bx + 5):
                d = math.hypot(i - bx, j - by)
                if d > reach or (i, j) == (bx, by) or not (X0 <= i < X0 + W and Y0 <= j < Y0 + H): continue
                if near_middle(i, j, BASE_CLEAR) or cell(i, j) in used: continue
                if d > reach - 1 and rnd.random() < 0.35: continue
                overlay[cell(i, j)] = 'ti%d' % rnd.randint(1, 12)
        for j in range(by - 4, by + 5):
            for i in range(bx - 4, bx + 5): used.add(cell(i, j))
    # Ordinary trees: a few clumps and scattered singles, never in the middle.
    placed = 0
    for _ in range(600):
        if placed >= 70: break
        clump = placed < 16
        w, h = (3, 2) if clump else (1, 1)
        x, y = rnd.randint(X0, X0 + W - w), rnd.randint(Y0, Y0 + H - h)
        if near_middle(x, y, BASE_CLEAR + 2) or not free(x, y, w, h, 1): continue
        terrain[cell(x, y)] = rnd.choice(TREE_CLUMP if clump else TREE_SINGLE)
        take(x, y, w, h)
        placed += 1
    return blossoms, terrain, overlay, home

class Fortress:
    """Waypoints 24 and 25 are the gate's end cells: the mod knows the map by them."""
    def __init__(self):
        data = json.loads(pathlib.Path(__file__).with_name('fortress_terrain.json').read_text())
        self.left, self.right, self.row = data['gate']
        self.tiles = {c: (t, i) for c, t, i in data['cells']}
        self.rock = set(data['rock'])
        self.start = ((self.left + self.right) // 2 + 1, 10)
        self.fields = [(13, 8), (51, 8)]			# more than INVADE steps from the gate, where the mod leaves Tiberium alone
        self.gate = [cell(x, self.row) for x in range(self.left, self.right + 1)]

    def open(self, x, y): return X0 <= x < X0 + W and Y0 <= y < Y0 + H and cell(x, y) not in self.rock

    def steps(self, behind, closed=()):
        """Steps from the gate on one side of it, as the mod counts them: no cutting corners."""
        dy = -1 if behind else 1
        seen = {c: 0 for c in self.gate}
        todo = []
        for c in self.gate:
            if c not in closed and self.open(c % 64, c // 64 + dy): seen[c + 64 * dy] = 1; todo.append(c + 64 * dy)
        for c in todo:
            x, y = c % 64, c // 64
            for i in (-1, 0, 1):
                for j in (-1, 0, 1):
                    q = cell(x + i, y + j)
                    if not self.open(x + i, y + j) or q in seen: continue
                    if i and j and not (self.open(x + i, y) and self.open(x, y + j)): continue
                    seen[q] = seen[c] + 1; todo.append(q)
        return seen

INVADE = 14											# INVADE_STEPS in bloom.cpp

def generate_fortress(seed):
    f = Fortress()
    rnd = random.Random(seed)
    inside, outside = f.steps(True), f.steps(False)
    used = set(f.tiles)
    for c in f.tiles: used |= {c + i + 64 * j for i in (-1, 0, 1) for j in (-1, 0, 1)}
    lane = {cell(x, y) for x in range(f.left - 5, f.right + 6) for y in range(f.row - 10, f.row + 8)}
    base = {cell(x, y) for x in range(f.start[0] - 11, f.start[0] + 13) for y in range(Y0, f.row - 4)}
    terrain, overlay, blossoms, home = {}, {}, [], []
    def field(bx, by, reach):
        out = []
        for j in range(by - 4, by + 5):
            for i in range(bx - 4, bx + 5):
                d = math.hypot(i - bx, j - by)
                if d > reach or not f.open(i, j) or cell(i, j) in used or cell(i, j) in f.tiles: continue
                if d > reach - 1 and rnd.random() < 0.35: continue
                overlay[cell(i, j)] = 'ti%d' % rnd.randint(1, 12)
                out.append(cell(i, j))
        for j in range(by - 4, by + 5):
            for i in range(bx - 4, bx + 5): used.add(cell(i, j))
        return out
    for x, y in f.fields: home += field(x, y, 3.6)
    # The blossom trees: a few within a short march of the gate, the rest spread over the open country.
    for want, lo, hi in ((4, 10, 17), (8, 18, 45)):
        got = 0
        for gap in (10, 9, 8, 7, 6):
            for _ in range(400):
                if got == want: break
                x, y = rnd.randint(X0 + 3, X0 + W - 4), rnd.randint(f.row + 8, Y0 + H - 4)
                c = cell(x, y)
                if not lo <= outside.get(c, 0) <= hi or c in used or c in lane: continue
                if any(math.hypot(x - a, y - b) < gap for a, b in blossoms): continue
                blossoms.append((x, y)); got += 1
    for x, y in blossoms:
        terrain[cell(x, y)] = rnd.choice(['split2', 'split3'])
        used.add(cell(x, y))
    for x, y in blossoms: field(x, y, rnd.uniform(2.6, 3.8))
    placed = 0
    for _ in range(900):
        if placed >= 80: break
        clump = placed < 20
        w, h = (3, 2) if clump else (1, 1)
        x, y = rnd.randint(X0, X0 + W - w), rnd.randint(Y0, Y0 + H - h)
        spot = {cell(i, j) for i in range(x, x + w) for j in range(y, y + h)}
        if spot & (used | lane | base) or not all(f.open(c % 64, c // 64) for c in spot): continue
        terrain[cell(x, y)] = rnd.choice(TREE_CLUMP if clump else TREE_SINGLE)
        used |= {c + i + 64 * j for c in spot for i in (-1, 0, 1) for j in (-1, 0, 1)}
        placed += 1

    # What has to hold for the map to play as meant.
    def check(ok, text):
        print(('PASS  ' if ok else 'FAIL  ') + text)
        checks.append(ok)
    checks = []
    check(len(f.gate) == 4 and all(f.open(c % 64, c // 64) for c in f.gate), 'the gate is four open cells')
    check(not (set(inside) & set(outside)) - set(f.gate), 'the cliffs are sealed except for the gate')
    ground = sum(f.open(x, y) for x in range(X0, X0 + W) for y in range(Y0, Y0 + H))
    check(len(inside) / W / H <= 0.36, 'the fortress is %d%% of the map' % round(100 * len(inside) / W / H))
    check(len(set(inside) | set(outside)) >= ground - 6, 'all open ground can be reached (%d of %d cells)' % (len(set(inside) | set(outside)), ground))
    check(all(cell(x, y) in outside for x, y in blossoms) and len(blossoms) == 12, '%d blossom trees, all outside the gate' % len(blossoms))
    check(len(home) >= 40 and all(inside.get(c, 0) > INVADE for c in home), 'home fields: %d cells, all over %d steps from the gate' % (len(home), INVADE))
    check(all(c in outside for c in overlay if c not in home), 'no other Tiberium behind the cliffs')
    check(not base & (set(terrain) | set(overlay) | f.rock), "the base's ground is clear")
    if not all(checks): raise SystemExit(1)
    return f, blossoms, terrain, overlay, home

def write(seed, fortress=False):
    f, NAME, title, extra = None, globals()['NAME'], 'Tiberium Bloom', []
    if fortress:
        f, blossoms, terrain, overlay, home = generate_fortress(seed)
        NAME, title, extra = NAME + 'Fortress', 'Tiberium Bloom Fortress', ['Layout=Fortress']
        starts = [cell(*f.start), cell(f.start[0] + 2, f.start[1] + 2)]
    else:
        blossoms, terrain, overlay, home = generate(seed)
        starts = [cell(CX, CY), cell(CX + 2, CY + 2)]		# the mod builds the base in the middle whichever is used
    lines = ['[TiberiumBloom]', 'Version=1'] + extra + ['', '[Basic]', 'Name=' + title, 'Author=Dr Sharkie', 'CarryOverCap=-1', 'CarryOverMoney=0',
             'Theme=No Theme', 'Percent=100', 'Player=GoodGuy', 'BuildLevel=1', 'SoloMission=False', '',
             '[Map]', 'X=%d' % X0, 'Y=%d' % Y0, 'Width=%d' % W, 'Height=%d' % H, 'Theater=temperate', '',
             '[Waypoints]'] + ['%d=%d' % (i, c) for i, c in enumerate(starts)] + (['24=%d' % f.gate[0], '25=%d' % f.gate[-1]] if f else []) + ['', '[Base]', 'Count=0', '']
    for hname in HOUSES:
        lines += ['[%s]' % hname, 'Allies=%s' % hname, 'MaxBuilding=150', 'MaxUnit=150', 'Edge=north', 'Credits=0', '']
    lines += ['[Overlay]'] + ['%d=%s' % (c, v) for c, v in sorted(overlay.items())] + ['', '[Smudge]', '', '[Terrain]']
    lines += ['%d=%s,None' % (c, v) for c, v in sorted(terrain.items())] + ['']
    out = ROOT / 'build' / 'map'
    out.mkdir(parents=True, exist_ok=True)
    (out / (NAME + '.ini')).write_bytes('\r\n'.join(lines).encode('latin-1'))
    # Clear grass everywhere: template 0, icon from a 4x4 repeating pattern, as the game's own maps store it.
    bin_data = bytearray()
    for y in range(64):
        for x in range(64): bin_data += bytes(f.tiles[cell(x, y)] if f and cell(x, y) in f.tiles else (0, (x % 4) + (y % 4) * 4))
    (out / (NAME + '.bin')).write_bytes(bytes(bin_data))
    # Preview for the map list.
    S = 512
    colour = {c: (128, 112, 92) if c in f.rock else (110, 100, 62) for c in f.tiles} if f else {}
    for c in overlay: colour[c] = (150, 210, 60)
    for c, v in terrain.items(): colour[c] = (180, 120, 60) if v.startswith('split') else (30, 64, 30)
    for c in starts[:1]: colour[c] = (230, 200, 80)
    tga = bytearray(struct.pack('<BBBHHBHHHHBB', 0, 0, 2, 0, 0, 0, 0, 0, S, S, 32, 0x28))
    for py in range(S):
        cy = Y0 + py * H // S
        for px in range(S):
            r, g, b = colour.get(cy * 64 + X0 + px * W // S, (64, 92, 44))
            tga += bytes((b, g, r, 255))
    (out / (NAME + '.tga')).write_bytes(bytes(tga))
    (out / (NAME + '.json')).write_text(json.dumps({'MapTileX': X0, 'MapTileY': Y0, 'MapTileWidth': W, 'MapTileHeight': H, 'Theater': 'TEMPERATE', 'Waypoints': starts}, separators=(',', ':')))
    print('%d blossom trees, %d Tiberium cells (%d in the home field), %d trees -> %s' % (len(blossoms), len(overlay), len(home), len(terrain) - len(blossoms), out / (NAME + '.ini')))
    return len(blossoms)

if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--seed', type=int, default=2026)
    ap.add_argument('--fortress', action='store_true')
    args = ap.parse_args()
    n = write(args.seed, args.fortress)
    raise SystemExit(0 if n >= 10 else 1)
