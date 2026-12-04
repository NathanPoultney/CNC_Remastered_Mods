"""python tools/mapgen/make_map.py [--seed N]: generate the Tiberium Bloom map.

62x62 (the largest Tiberian Dawn allows), temperate grassland. The middle is kept clear for the player's base; blossom
trees stand in a ring around it, each with a Tiberium field; ordinary trees are scattered between. Writes
build/map/TiberiumBloom.ini, .bin, .tga and .json, the files the game reads for a custom map. Nothing from the game
is copied: every value is generated here.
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

def write(seed):
    blossoms, terrain, overlay, home = generate(seed)
    starts = [cell(CX, CY), cell(CX + 2, CY + 2)]		# the mod builds the base in the middle whichever is used
    lines = ['[TiberiumBloom]', 'Version=1', '', '[Basic]', 'Name=Tiberium Bloom', 'Author=Dr Sharkie', 'CarryOverCap=-1', 'CarryOverMoney=0',
             'Theme=No Theme', 'Percent=100', 'Player=GoodGuy', 'BuildLevel=1', 'SoloMission=False', '',
             '[Map]', 'X=%d' % X0, 'Y=%d' % Y0, 'Width=%d' % W, 'Height=%d' % H, 'Theater=temperate', '',
             '[Waypoints]'] + ['%d=%d' % (i, c) for i, c in enumerate(starts)] + ['', '[Base]', 'Count=0', '']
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
        for x in range(64): bin_data += bytes((0, (x % 4) + (y % 4) * 4))
    (out / (NAME + '.bin')).write_bytes(bytes(bin_data))
    # Preview for the map list.
    S = 512
    colour = {}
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
    n = write(ap.parse_args().seed)
    raise SystemExit(0 if n >= 10 else 1)
