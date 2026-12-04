"""python tools/mapgen/make_mega_test.py: a 128 by 128 test map, for the -Mega build only.

Checks whether the game takes a Tiberian Dawn map four times the usual size. The Commando starts in the middle. Each
corner has a wall square with a soldier in it, so the far reaches can be told apart; there is a barracks in a compound
in the south-east and trees all over. Cell numbers are 128 wide (y * 128 + x), so stock builds can't read this map.
Writes build/map/MegaTest.ini, .bin, .tga and .json.
"""
import json, pathlib, random, struct

ROOT = pathlib.Path(__file__).resolve().parents[2]
NAME = 'MegaTest'
G = 128
X0, Y0, W, H = 1, 1, 126, 126
HOUSES = ['GoodGuy', 'BadGuy', 'Neutral', 'Special', 'Multi1', 'Multi2', 'Multi3', 'Multi4', 'Multi5', 'Multi6']

def cell(x, y): return y * G + x

START = (64, 64)
CORNERS = [(8, 8), (112, 8), (8, 112), (112, 112)]

def layout():
    rng = random.Random(128)
    overlay, terrain = {}, {}
    def ring(x1, y1, x2, y2, kind, gap=None):
        for x in range(x1, x2 + 1):
            for y in (y1, y2):
                if gap is None or not gap[0] <= x <= gap[1]: overlay[cell(x, y)] = kind
        for y in range(y1, y2 + 1):
            for x in (x1, x2): overlay[cell(x, y)] = kind
    for cx, cy in CORNERS: ring(cx, cy, cx + 7, cy + 7, 'brik', (cx + 3, cx + 4))
    ring(90, 88, 104, 100, 'brik', (95, 98))
    for x in range(56, 73):
        overlay[cell(x, 56)] = 'sbag'
    enemies = [('E1', cx + 4, cy + 4) for cx, cy in CORNERS]
    enemies += [('E1', 96, 92), ('E3', 100, 95), ('E1', 70, 50), ('E1', 40, 80), ('E1', 100, 30), ('E1', 25, 100)]
    buildings = [('PYLE', 99, 91)]
    taken = set(overlay) | {cell(x, y) for _, x, y in enemies}
    kinds = ['t01', 't02', 't05', 't06', 't07', 't08', 't10', 'tc01', 'tc02', 'tc03', 'tc04', 'tc05']
    for _ in range(160):
        x, y = rng.randint(X0 + 2, X0 + W - 4), rng.randint(Y0 + 2, Y0 + H - 4)
        if abs(x - START[0]) < 5 and abs(y - START[1]) < 5: continue
        if any(cell(x + dx, y + dy) in taken for dx in range(-1, 3) for dy in range(-1, 3)): continue
        terrain[cell(x, y)] = rng.choice(kinds)
        for dx in range(2):
            for dy in range(2): taken.add(cell(x + dx, y + dy))
    return overlay, terrain, enemies, buildings

def write():
    overlay, terrain, enemies, buildings = layout()
    starts = [cell(*START), cell(100, 100)]
    lines = ['[CommandoOps]', 'Version=1', 'Start=%d' % cell(*START),
             'Enemies=' + ','.join('%s:%d' % (n, cell(x, y)) for n, x, y in enemies),
             'Buildings=' + ','.join('%s:%d' % (n, cell(x, y)) for n, x, y in buildings), '',
             '[Basic]', 'Name=Mercenary: Megamap Test (128x128)', 'Author=Dr Sharkie', 'CarryOverCap=-1', 'CarryOverMoney=0',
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
    bin_data = bytearray()
    for y in range(G):
        for x in range(G): bin_data += bytes((0, (x % 4) + (y % 4) * 4))
    (out / (NAME + '.bin')).write_bytes(bytes(bin_data))
    S = 512
    colour = {}
    for c, v in overlay.items(): colour[c] = (150, 150, 150) if v == 'brik' else (190, 170, 110)
    for c in terrain: colour[c] = (30, 64, 30)
    colour[cell(*START)] = (230, 200, 80)
    tga = bytearray(struct.pack('<BBBHHBHHHHBB', 0, 0, 2, 0, 0, 0, 0, 0, S, S, 32, 0x28))
    for py in range(S):
        cy = Y0 + py * H // S
        for px in range(S):
            r, g, b = colour.get(cy * G + X0 + px * W // S, (64, 92, 44))
            tga += bytes((b, g, r, 255))
    (out / (NAME + '.tga')).write_bytes(bytes(tga))
    (out / (NAME + '.json')).write_text(json.dumps({'MapTileX': X0, 'MapTileY': Y0, 'MapTileWidth': W, 'MapTileHeight': H, 'Theater': 'TEMPERATE', 'Waypoints': starts}, separators=(',', ':')))
    print('%d walls, %d trees, %d soldiers -> %s' % (len(overlay), len(terrain), len(enemies), out / (NAME + '.ini')))

if __name__ == '__main__':
    write()
