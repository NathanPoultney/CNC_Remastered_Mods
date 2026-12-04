"""python tools/mapgen/make_war_map.py: generate the war map, "Mercenary: Playground of Tiberium".

The largest map the game allows. GDI holds a base in the south-west, Nod one in the north-east; between them are four
civilian villages, a Tiberium field, mission ruins, a Nod bio lab and an outpost for each side. The player picks a side
at the start and arrives in that base. The DLL places everything listed in [OpsObjects] once the match starts (the
lobby's own houses are cleared first), and uses [OpsAreas] for officers, patrols and contracts.
A river crosses the map west to east with a bridge at each of two crossings, and roads lead off both bridges. Those
come from war_terrain.json, laid by td_terrain.py (which learns how the game's road and river pieces fit together from
the maps in the player's install); only template numbers and positions are stored there.
Writes build/map/Mercenary.ini, .bin, .tga and .json.
"""
import json, pathlib, random, struct

ROOT = pathlib.Path(__file__).resolve().parents[2]
NAME = 'Mercenary'
X0, Y0, W, H = 1, 1, 62, 62
HOUSES = ['GoodGuy', 'BadGuy', 'Neutral', 'Special', 'Multi1', 'Multi2', 'Multi3', 'Multi4', 'Multi5', 'Multi6']

def cell(x, y): return y * 64 + x

def ground():
    """Road, river and bridge pieces: cell -> (template, icon). Empty if the layout file is missing."""
    path = pathlib.Path(__file__).with_name('war_terrain.json')
    if not path.exists(): return {}
    return {c: (t, i) for c, t, i in json.loads(path.read_text())['cells']}

RIVER_FIRST, RIVER_LAST = 136, 172		# TEMPLATE_RIVER1 .. TEMPLATE_BRIDGE4D: water and bridges

START_GDI = (17, 51)
START_NOD = (48, 10)

# name, x, y, kind, owner
AREAS = [
    ('GDI base', 15, 51, 'base', 'GoodGuy'),
    ('Nod base', 50, 10, 'base', 'BadGuy'),
    ('Fishing village', 7, 25, 'village', 'Neutral'),
    ('Farmstead', 32, 56, 'village', 'Neutral'),
    ('Oil town', 54, 35, 'village', 'Neutral'),
    ('Crossroads', 30, 30, 'village', 'Neutral'),
    ('Tiberium field', 41, 46, 'field', 'Neutral'),
    ('Mission ruins', 19, 12, 'ruins', 'Neutral'),
    ('Bio lab', 45, 25, 'lab', 'BadGuy'),
    ('GDI outpost', 24, 40, 'outpost', 'GoodGuy'),
    ('Nod outpost', 34, 17, 'outpost', 'BadGuy'),
]

def objects():
    """House, type, x, y, role (G guard, S parked, I informant, C civilian)."""
    o = []
    def add(house, kind, x, y, role='G'): o.append((house, kind, x, y, role))
    g, n, c = 'GoodGuy', 'BadGuy', 'Neutral'
    # GDI base, south-west
    for kind, x, y in (('FACT', 9, 48), ('PYLE', 14, 47), ('WEAP', 9, 53), ('HPAD', 14, 54), ('HQ', 19, 48),
                       ('NUKE', 5, 48), ('NUKE', 5, 52), ('PROC', 19, 54), ('SILO', 23, 55),
                       ('GTWR', 24, 46), ('GTWR', 25, 52), ('GTWR', 8, 44), ('ATWR', 17, 44), ('GTWR', 12, 58)):
        add(g, kind, x, y)
    for kind, x, y in (('E1', 16, 50), ('E1', 18, 51), ('E1', 22, 49), ('E2', 20, 52), ('E1', 12, 51), ('E3', 23, 50),
                       ('E1', 11, 46), ('E2', 7, 57)):
        add(g, kind, x, y)
    add(g, 'MTNK', 22, 58)
    add(g, 'JEEP', 13, 57, 'S')
    add(g, 'APC', 17, 57, 'S')
    add(g, 'ORCA', 17, 54, 'S')
    # Nod base, north-east
    for kind, x, y in (('FACT', 50, 5), ('HAND', 45, 9), ('AFLD', 51, 12), ('HPAD', 57, 12), ('HQ', 55, 6),
                       ('NUKE', 46, 4), ('NUKE', 59, 5), ('PROC', 55, 16), ('SILO', 59, 9),
                       ('GUN', 43, 8), ('GUN', 43, 15), ('OBLI', 48, 18), ('SAM', 52, 17), ('GUN', 58, 20), ('SAM', 59, 15)):
        add(n, kind, x, y)
    for kind, x, y in (('E1', 47, 11), ('E1', 49, 13), ('E3', 44, 13), ('E4', 52, 9), ('E1', 54, 11), ('E3', 57, 8),
                       ('E1', 50, 16), ('E4', 46, 16)):
        add(n, kind, x, y)
    add(n, 'LTNK', 42, 19)
    add(n, 'BGGY', 48, 15, 'S')
    add(n, 'BIKE', 54, 14, 'S')
    add(n, 'HELI', 60, 12, 'S')
    # Villages
    for kind, x, y in (('V01', 5, 22), ('V02', 9, 22), ('V03', 4, 27), ('V04', 9, 27), ('V05', 12, 24)):
        add(c, kind, x, y)
    for kind, x, y, role in (('C1', 7, 24, 'C'), ('C2', 8, 26, 'C'), ('C7', 6, 26, 'I'), ('C4', 11, 26, 'C')):
        add(c, kind, x, y, role)
    for kind, x, y in (('V20', 29, 54), ('V21', 34, 54), ('V22', 29, 58), ('V23', 35, 58), ('V24', 38, 55)):
        add(c, kind, x, y)
    for kind, x, y, role in (('C3', 32, 56, 'C'), ('C5', 33, 57, 'I'), ('C6', 31, 58, 'C')):
        add(c, kind, x, y, role)
    for kind, x, y in (('V19', 51, 33), ('V19', 56, 32), ('V14', 52, 37), ('V15', 56, 37), ('V16', 59, 35)):
        add(c, kind, x, y)
    for kind, x, y, role in (('C8', 54, 34, 'C'), ('C9', 55, 36, 'I'), ('C10', 53, 35, 'C')):
        add(c, kind, x, y, role)
    for kind, x, y in (('HOSP', 30, 27), ('V06', 26, 31), ('V07', 34, 31), ('V08', 27, 34), ('V09', 33, 34)):
        add(c, kind, x, y)
    for kind, x, y, role in (('C1', 30, 30, 'C'), ('C2', 31, 31, 'I'), ('C3', 29, 32, 'C'), ('C4', 32, 29, 'C')):
        add(c, kind, x, y, role)
    add(c, 'JEEP', 28, 30, 'S')			# anyone's for the taking
    add(c, 'BGGY', 52, 39, 'S')
    # Places of interest
    add(c, 'MISS', 18, 10)
    add(n, 'BIO', 44, 24)
    for kind, x, y in (('GUN', 42, 23), ('GUN', 48, 27), ('E1', 46, 27), ('E3', 43, 27)):
        add(n, kind, x, y)
    for kind, x, y in (('GTWR', 23, 38), ('GTWR', 27, 41), ('E1', 24, 41), ('E1', 25, 39), ('E2', 22, 41)):
        add(g, kind, x, y)
    add(g, 'APC', 21, 39, 'S')
    for kind, x, y in (('GUN', 33, 15), ('GUN', 37, 19), ('E1', 34, 18), ('E3', 35, 16), ('E1', 32, 18)):
        add(n, kind, x, y)
    add(n, 'BGGY', 36, 15, 'S')
    return o

def layout(objs, laid=None):
    rng = random.Random(1995)
    overlay, terrain = {}, {}
    taken = {cell(x, y) for _, _, x, y, _ in objs}
    laid = set(laid or ())
    def free(x, y, r=2):					# clear of things placed; trees may grow up to a road or river bank
        return (all(cell(x + dx, y + dy) not in taken for dx in range(-r, r + 1) for dy in range(-r, r + 1)) and
                all(cell(x + dx, y + dy) not in laid for dx in (0, 1) for dy in (0, 1)))
    # Tiberium field
    fx, fy = 41, 46
    for dy in range(-4, 5):
        for dx in range(-6, 7):
            if dx * dx / 36 + dy * dy / 16 <= 1 and rng.random() < 0.85:
                overlay[cell(fx + dx, fy + dy)] = 'TI%d' % rng.randint(3, 12)
    terrain[cell(fx, fy)] = 'SPLIT2'
    terrain[cell(fx - 4, fy + 2)] = 'SPLIT3'
    # Sandbag rings round the bases and outposts, low walls round the mission ruins
    for x in range(20, 27): overlay[cell(x, 44)] = 'SBAG'
    for y in range(45, 50): overlay[cell(27, y)] = 'SBAG'
    for x in range(40, 47): overlay[cell(x, 21)] = 'SBAG'
    for y in range(13, 19): overlay[cell(40, y)] = 'SBAG'
    for x in range(15, 23):
        if x not in (18, 19): overlay[cell(x, 8)] = 'BRIK'; overlay[cell(x, 15)] = 'BRIK'
    for y in range(8, 16):
        if y not in (11, 12): overlay[cell(15, y)] = 'BRIK'; overlay[cell(22, y)] = 'BRIK'
    for x in range(21, 28):
        if x != 24: overlay[cell(x, 37)] = 'SBAG'
    for x in range(31, 38):
        if x != 34: overlay[cell(x, 20)] = 'SBAG'
    # Woods: copses between the places, never on them
    kinds = ['T01', 'T02', 'T03', 'T05', 'T06', 'T07', 'T08', 'T10', 'T11', 'T12', 'T13', 'T14', 'T15', 'T16', 'T17',
             'TC01', 'TC02', 'TC03', 'TC04', 'TC05']
    copses = [(4, 36), (12, 16), (28, 6), (39, 33), (47, 52), (58, 46), (17, 32), (36, 8), (58, 26), (5, 60), (25, 24), (49, 41)]
    for cx, cy in copses:
        for _ in range(9):
            x, y = cx + rng.randint(-3, 3), cy + rng.randint(-3, 3)
            if X0 + 1 <= x < X0 + W - 1 and Y0 + 1 <= y < Y0 + H - 1 and free(x, y) and cell(x, y) not in overlay:
                terrain[cell(x, y)] = rng.choice(kinds)
    for _ in range(40):						# lone trees
        x, y = rng.randint(X0 + 1, X0 + W - 3), rng.randint(Y0 + 1, Y0 + H - 3)
        if free(x, y, 3) and cell(x, y) not in overlay and cell(x, y) not in terrain:
            terrain[cell(x, y)] = rng.choice(kinds)
    return overlay, terrain

def write():
    objs = objects()
    laid = ground()
    overlay, terrain = layout(objs, laid)
    for c in laid: terrain.pop(c, None)
    for c, (t, _) in laid.items():
        if RIVER_FIRST <= t <= RIVER_LAST: overlay.pop(c, None)
    starts = [cell(*START_GDI), cell(*START_NOD)]
    lines = ['[CommandoOps]', 'Version=1', 'Factions=1', 'StartGDI=%d' % cell(*START_GDI), 'StartNod=%d' % cell(*START_NOD),
             'Cash=2000', 'Officers=5', '',
             '[OpsAreas]'] + ['%d=%s,%d,%d,%s,%s' % (i + 1, *a) for i, a in enumerate(AREAS)] + ['',
             '[OpsObjects]'] + ['%d=%s,%s,%d,%d,%s' % (i + 1, *o) for i, o in enumerate(objs)] + ['',
             '[Basic]', 'Name=Mercenary: Playground of Tiberium', 'Author=Dr Sharkie', 'CarryOverCap=-1', 'CarryOverMoney=0',
             'Theme=No Theme', 'Percent=100', 'Player=GoodGuy', 'BuildLevel=7', 'SoloMission=False', '',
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
    for y in range(64):
        for x in range(64): bin_data += bytes(laid.get(cell(x, y), (0, (x % 4) + (y % 4) * 4)))
    (out / (NAME + '.bin')).write_bytes(bytes(bin_data))
    # Preview: green ground, darker woods, Tiberium, blue GDI, red Nod, sand villages
    S = 512
    colour = {}
    for c, (t, _) in laid.items(): colour[c] = (50, 90, 170) if RIVER_FIRST <= t <= RIVER_LAST else (150, 130, 100)
    for c, v in overlay.items(): colour[c] = (60, 200, 60) if v.startswith('TI') else (170, 160, 130)
    for c in terrain: colour[c] = (30, 64, 30)
    side = {'GoodGuy': (90, 130, 220), 'BadGuy': (210, 60, 50), 'Neutral': (200, 180, 120)}
    for house, kind, x, y, _ in objs:
        for dx in range(2):
            for dy in range(2): colour[cell(x + dx, y + dy)] = side[house]
    tga = bytearray(struct.pack('<BBBHHBHHHHBB', 0, 0, 2, 0, 0, 0, 0, 0, S, S, 32, 0x28))
    for py in range(S):
        cy = Y0 + py * H // S
        for px in range(S):
            r, g, b = colour.get(cy * 64 + X0 + px * W // S, (64, 92, 44))
            tga += bytes((b, g, r, 255))
    (out / (NAME + '.tga')).write_bytes(bytes(tga))
    (out / (NAME + '.json')).write_text(json.dumps({'MapTileX': X0, 'MapTileY': Y0, 'MapTileWidth': W, 'MapTileHeight': H, 'Theater': 'TEMPERATE', 'Waypoints': starts}, separators=(',', ':')))
    print('%d areas, %d objects, %d overlay, %d trees, %d road and river cells -> %s' % (len(AREAS), len(objs), len(overlay), len(terrain), len(laid), out / (NAME + '.ini')))

if __name__ == '__main__':
    write()
