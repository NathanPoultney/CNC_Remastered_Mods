"""python tools/mapgen/make_war_map.py: generate the war map, "Mercenary: Playground of Tiberium".

128 by 128 cells (the mod's engine takes maps four times the stock size). GDI holds a base in the south-west, Nod one in
the north-east; between them are six civilian villages, eleven hamlets, two Tiberium fields, mission ruins, a Nod bio lab, an outpost
and a forward firebase for each side. The player picks a side at the start and arrives in that base. The DLL places
everything listed in [OpsObjects] once the match starts (the lobby's own houses are cleared first), and uses [OpsAreas]
for officers, patrols and contracts.
A river crosses the map west to east with a bridge at each of three crossings, and roads lead off the bridges. Those
come from war_terrain.json, laid by td_terrain.py (which learns how the game's road and river pieces fit together from
the maps in the player's install); only template numbers and positions are stored there.
Writes build/map/Mercenary.ini, .bin, .tga and .json.
"""
import json, pathlib, random, struct

ROOT = pathlib.Path(__file__).resolve().parents[2]
NAME = 'Mercenary'
G = 128								# cell numbers are y * 128 + x
X0, Y0, W, H = 1, 1, 126, 126
HOUSES = ['GoodGuy', 'BadGuy', 'Neutral', 'Special', 'Multi1', 'Multi2', 'Multi3', 'Multi4', 'Multi5', 'Multi6']

def cell(x, y): return y * G + x

def ground():
    """Road, river and bridge pieces: cell -> (template, icon). Empty if the layout file is missing."""
    path = pathlib.Path(__file__).with_name('war_terrain.json')
    if not path.exists(): return {}
    data = json.loads(path.read_text())
    if data.get('grid') != G: return {}
    return {c: (t, i) for c, t, i in data['cells']}

RIVER_FIRST, RIVER_LAST = 136, 172		# TEMPLATE_RIVER1 .. TEMPLATE_BRIDGE4D: water and bridges
CLIFF_FIRST, CLIFF_LAST = 13, 50			# TEMPLATE_SLOPE1 .. TEMPLATE_SLOPE38 (S01-S38): cliffs

# Each base and place is drawn round its own origin and moved into position.
GDI_AT, NOD_AT = (10, 60), (62, 4)
START_GDI = (17 + GDI_AT[0], 51 + GDI_AT[1])
START_NOD = (48 + NOD_AT[0], 10 + NOD_AT[1])

# name, x, y, kind, owner
AREAS = [
    ('GDI base', 15 + GDI_AT[0], 51 + GDI_AT[1], 'base', 'GoodGuy'),
    ('Nod base', 50 + NOD_AT[0], 10 + NOD_AT[1], 'base', 'BadGuy'),
    ('Fishing village', 13, 51, 'village', 'Neutral'),
    ('Farmstead', 64, 114, 'village', 'Neutral'),
    ('Oil town', 106, 71, 'village', 'Neutral'),
    ('Crossroads', 60, 66, 'village', 'Neutral'),
    ('Hilltop hamlet', 16, 14, 'village', 'Neutral'),
    ('River port', 104, 104, 'village', 'Neutral'),
    ('Tiberium field', 84, 92, 'field', 'Neutral'),
    ('North field', 56, 20, 'field', 'Neutral'),
    ('Mission ruins', 41, 24, 'ruins', 'Neutral'),
    ('Bio lab', 90, 42, 'lab', 'BadGuy'),
    ('GDI outpost', 46, 88, 'outpost', 'GoodGuy'),
    ('Nod outpost', 70, 37, 'outpost', 'BadGuy'),
    ('GDI firebase', 88, 112, 'outpost', 'GoodGuy'),
    ('Nod firebase', 26, 34, 'outpost', 'BadGuy'),
]

POST = (116, 116, 126, 126)		# the radar post's wall ring: x1, y1, x2, y2
RADAR_POST = (('HQ', 117, 117), ('NUK2', 120, 117), ('SAM', 123, 117), ('SAM', 123, 119), ('SAM', 117, 121),
              ('SAM', 120, 121))

# Hamlets out in the open country (centres), clear of roads, the river and the places
HAMLETS = [(40, 8), (72, 10), (112, 40), (116, 86), (66, 84), (8, 80), (8, 36), (50, 30), (36, 74), (84, 60), (30, 90)]

def objects():
    """House, type, x, y, role (G guard, S parked, I informant, C civilian, P the player's own)."""
    o = []
    shift = [0, 0]
    def at(dx, dy): shift[0], shift[1] = dx, dy
    def add(house, kind, x, y, role='G'): o.append((house, kind, x + shift[0], y + shift[1], role))
    g, n, c = 'GoodGuy', 'BadGuy', 'Neutral'
    # GDI base, south-west
    at(*GDI_AT)
    for kind, x, y in (('FACT', 9, 48), ('PYLE', 14, 47), ('WEAP', 9, 53), ('HPAD', 14, 54), ('HQ', 19, 48),
                       ('NUKE', 5, 48), ('NUKE', 5, 52), ('PROC', 19, 54), ('SILO', 23, 55),
                       ('GTWR', 24, 46), ('GTWR', 25, 52), ('GTWR', 8, 44), ('ATWR', 17, 44), ('GTWR', 12, 58),
                       ('SAM', 21, 45), ('SAM', 4, 56), ('SAM', 14, 51), ('SAM', 25, 58), ('FIX', 8, 59)):
        add(g, kind, x, y)
    for kind, x, y in (('E1', 16, 50), ('E1', 18, 51), ('E1', 22, 49), ('E2', 20, 52), ('E1', 12, 51), ('E3', 23, 50),
                       ('E1', 11, 46), ('E2', 7, 57)):
        add(g, kind, x, y)
    add(g, 'MTNK', 22, 58)
    add(g, 'JEEP', 13, 57, 'S')
    add(g, 'APC', 17, 57, 'S')
    add(g, 'ORCA', 17, 54, 'S')
    # Nod base, north-east
    at(*NOD_AT)
    for kind, x, y in (('FACT', 50, 5), ('HAND', 45, 9), ('AFLD', 51, 12), ('HPAD', 57, 12), ('HQ', 55, 6),
                       ('NUKE', 46, 4), ('NUKE', 59, 5), ('PROC', 55, 16), ('SILO', 59, 9),
                       ('GUN', 43, 8), ('GUN', 43, 15), ('OBLI', 48, 18), ('SAM', 52, 17), ('GUN', 58, 20), ('SAM', 59, 15),
                       ('SAM', 44, 6), ('SAM', 56, 3), ('FIX', 51, 19)):
        add(n, kind, x, y)
    for kind, x, y in (('E1', 47, 11), ('E1', 49, 13), ('E3', 44, 13), ('E4', 52, 9), ('E1', 54, 11), ('E3', 57, 8),
                       ('E1', 50, 16), ('E4', 46, 16)):
        add(n, kind, x, y)
    add(n, 'LTNK', 42, 19)
    add(n, 'BGGY', 48, 15, 'S')
    add(n, 'BIKE', 54, 14, 'S')
    add(n, 'HELI', 60, 12, 'S')
    # Villages
    at(6, 26)								# fishing village
    for kind, x, y in (('V01', 5, 22), ('V02', 9, 22), ('V03', 4, 27), ('V04', 9, 27), ('V05', 12, 24)):
        add(c, kind, x, y)
    for kind, x, y, role in (('C1', 7, 24, 'C'), ('C2', 8, 26, 'C'), ('C7', 6, 26, 'I'), ('C4', 11, 26, 'C')):
        add(c, kind, x, y, role)
    at(32, 58)								# farmstead
    for kind, x, y in (('V12', 29, 54), ('V14', 34, 54), ('V15', 29, 58), ('V16', 35, 58), ('V17', 38, 55)):
        add(c, kind, x, y)
    for kind, x, y, role in (('C3', 32, 56, 'C'), ('C5', 33, 57, 'I'), ('C6', 31, 58, 'C')):
        add(c, kind, x, y, role)
    at(52, 36)								# oil town
    for kind, x, y in (('V19', 51, 33), ('V19', 56, 32), ('V14', 52, 37), ('V15', 56, 37), ('V16', 59, 35)):
        add(c, kind, x, y)
    for kind, x, y, role in (('C8', 54, 34, 'C'), ('C9', 55, 36, 'I'), ('C10', 53, 35, 'C')):
        add(c, kind, x, y, role)
    add(c, 'BGGY', 52, 39, 'S')
    at(30, 36)								# crossroads, with the hospital
    for kind, x, y in (('HOSP', 30, 27), ('V06', 26, 31), ('V07', 34, 31), ('V08', 27, 34), ('V09', 33, 34)):
        add(c, kind, x, y)
    for kind, x, y, role in (('C1', 30, 30, 'C'), ('C2', 31, 31, 'I'), ('C3', 29, 32, 'C'), ('C4', 32, 29, 'C')):
        add(c, kind, x, y, role)
    add(c, 'JEEP', 28, 30, 'S')				# anyone's for the taking
    at(0, 0)
    for kind, x, y in (('V10', 12, 10), ('V11', 17, 10), ('V12', 13, 16), ('V08', 19, 15)):	# hilltop hamlet
        add(c, kind, x, y)
    for kind, x, y, role in (('C5', 16, 13, 'C'), ('C6', 15, 14, 'I'), ('C1', 18, 13, 'C')):
        add(c, kind, x, y, role)
    for kind, x, y in (('V02', 100, 100), ('V05', 105, 99), ('V07', 99, 106), ('V09', 106, 106), ('V03', 110, 102)):	# river port
        add(c, kind, x, y)
    for kind, x, y, role in (('C2', 103, 103, 'C'), ('C7', 104, 105, 'I'), ('C4', 102, 104, 'C')):
        add(c, kind, x, y, role)
    add(c, 'APC', 108, 109, 'S')
    # Hamlets: a few houses and their folk out in the open country between the places (scenery, not contract areas)
    at(0, 0)
    houses = ['V01', 'V02', 'V03', 'V04', 'V05', 'V06', 'V07', 'V08', 'V09', 'V10', 'V11', 'V12', 'V13', 'V14', 'V15',
              'V16', 'V17', 'V18']
    folk = ['C1', 'C2', 'C3', 'C4', 'C5', 'C6', 'C7', 'C8', 'C9', 'C10']
    for k, (hx, hy) in enumerate(HAMLETS):
        for j, (dx, dy) in enumerate(((-2, -1), (1, -2), (-1, 2), (2, 1))):
            add(c, houses[(k * 5 + j * 7) % len(houses)], hx + dx, hy + dy)
        add(c, folk[k % len(folk)], hx, hy, 'C')
        add(c, folk[(k + 3) % len(folk)], hx + 1, hy + 1, 'C')
    # Places of interest
    add(c, 'MISS', 40, 22)					# mission ruins
    at(45, 17)								# bio lab
    add(n, 'BIO', 44, 24)
    for kind, x, y in (('GUN', 42, 23), ('GUN', 48, 27), ('E1', 46, 27), ('E3', 43, 27)):
        add(n, kind, x, y)
    at(22, 48)								# GDI outpost
    for kind, x, y in (('GTWR', 23, 38), ('GTWR', 27, 41), ('E1', 24, 41), ('E1', 25, 39), ('E2', 22, 41)):
        add(g, kind, x, y)
    add(g, 'APC', 21, 39, 'S')
    at(36, 20)								# Nod outpost
    for kind, x, y in (('GUN', 33, 15), ('GUN', 37, 19), ('E1', 34, 18), ('E3', 35, 16), ('E1', 32, 18)):
        add(n, kind, x, y)
    add(n, 'BGGY', 36, 15, 'S')
    at(0, 0)
    for kind, x, y in (('GTWR', 85, 109), ('GTWR', 91, 110), ('E1', 87, 112), ('E2', 89, 113), ('E1', 86, 114)):	# GDI firebase
        add(g, kind, x, y)
    add(g, 'JEEP', 90, 115, 'S')
    for kind, x, y in (('GUN', 23, 31), ('GUN', 29, 32), ('E1', 25, 35), ('E3', 27, 36), ('E1', 24, 33)):		# Nod firebase
        add(n, kind, x, y)
    add(n, 'BIKE', 28, 37, 'S')
    # The radar post: the player's own communications centre, its power and SAM sites, walled into the south-east
    # corner where nobody can reach it. It only gives him the radar map.
    at(0, 0)
    for kind, x, y in RADAR_POST:
        add(c, kind, x, y, 'P')
    return o

def layout(objs, laid=None):
    rng = random.Random(1995)
    overlay, terrain = {}, {}
    taken = {cell(x, y) for _, _, x, y, _ in objs}
    px1, py1, px2, py2 = POST
    taken |= {cell(x, y) for x in range(px1 - 3, G) for y in range(py1 - 3, G)}	# no trees in or by the radar post
    laid = set(laid or ())
    def free(x, y, r=2):					# clear of things placed; trees may grow up to a road or river bank
        return (all(cell(x + dx, y + dy) not in taken for dx in range(-r, r + 1) for dy in range(-r, r + 1)) and
                all(cell(x + dx, y + dy) not in laid for dx in (0, 1) for dy in (0, 1)))
    def field(fx, fy, rx, ry):
        for dy in range(-ry, ry + 1):
            for dx in range(-rx, rx + 1):
                if dx * dx / (rx * rx) + dy * dy / (ry * ry) <= 1 and rng.random() < 0.85:
                    overlay[cell(fx + dx, fy + dy)] = 'TI%d' % rng.randint(3, 12)
    field(84, 92, 8, 5)
    terrain[cell(84, 92)] = 'SPLIT2'
    terrain[cell(79, 94)] = 'SPLIT3'
    field(56, 20, 5, 3)
    terrain[cell(56, 20)] = 'SPLIT3'
    # Sandbag lines at the bases, outposts and firebases (a gap to walk through), low walls round the mission ruins
    def sbag_row(x1, x2, y, gap=None):
        for x in range(x1, x2 + 1):
            if x != gap: overlay[cell(x, y)] = 'SBAG'
    gx, gy = GDI_AT
    sbag_row(20 + gx, 26 + gx, 44 + gy)
    for y in range(45, 50): overlay[cell(27 + gx, y + gy)] = 'SBAG'
    nx, ny = NOD_AT
    sbag_row(40 + nx, 46 + nx, 21 + ny)
    for y in range(13, 19): overlay[cell(40 + nx, y + ny)] = 'SBAG'
    for x in range(37, 45):
        if x not in (40, 41): overlay[cell(x, 20)] = 'BRIK'; overlay[cell(x, 27)] = 'BRIK'
    for y in range(20, 28):
        if y not in (23, 24): overlay[cell(37, y)] = 'BRIK'; overlay[cell(44, y)] = 'BRIK'
    sbag_row(43, 49, 85, 46)				# GDI outpost
    sbag_row(67, 73, 40, 70)				# Nod outpost
    sbag_row(84, 92, 107, 88)				# GDI firebase
    sbag_row(22, 30, 30, 26)				# Nod firebase
    for x in range(px1, px2 + 1):			# the radar post: concrete all round, no way in
        overlay[cell(x, py1)] = overlay[cell(x, py2)] = 'BRIK'
    for y in range(py1, py2 + 1):
        overlay[cell(px1, y)] = overlay[cell(px2, y)] = 'BRIK'
    # Woods: copses between the places, never on them
    kinds = ['T01', 'T02', 'T03', 'T05', 'T06', 'T07', 'T08', 'T10', 'T11', 'T12', 'T13', 'T14', 'T15', 'T16', 'T17',
             'TC01', 'TC02', 'TC03', 'TC04', 'TC05']
    places = [(x, y) for _, x, y, _, _ in AREAS] + [((px1 + px2) // 2, (py1 + py2) // 2)]
    copses = []
    while len(copses) < 34:
        cx, cy = rng.randint(X0 + 4, X0 + W - 5), rng.randint(Y0 + 4, Y0 + H - 5)
        if all(abs(cx - px) + abs(cy - py) > 9 for px, py in places): copses.append((cx, cy))
    for cx, cy in copses:
        for _ in range(9):
            x, y = cx + rng.randint(-3, 3), cy + rng.randint(-3, 3)
            if X0 + 1 <= x < X0 + W - 1 and Y0 + 1 <= y < Y0 + H - 1 and free(x, y) and cell(x, y) not in overlay:
                terrain[cell(x, y)] = rng.choice(kinds)
    for _ in range(160):					# lone trees
        x, y = rng.randint(X0 + 1, X0 + W - 3), rng.randint(Y0 + 1, Y0 + H - 3)
        if free(x, y, 3) and cell(x, y) not in overlay and cell(x, y) not in terrain:
            terrain[cell(x, y)] = rng.choice(kinds)
    return overlay, terrain

def write():
    objs = objects()
    laid = ground()
    overlay, terrain = layout(objs, laid)
    px1, py1, px2, py2 = POST
    clash = [c for c in laid if px1 - 1 <= c % G <= px2 + 1 and py1 - 1 <= c // G <= py2 + 1]
    if clash: raise SystemExit('roads or river run into the radar post: %s' % clash[:5])
    for c in laid: terrain.pop(c, None)
    for c, (t, _) in laid.items():
        if RIVER_FIRST <= t <= RIVER_LAST or CLIFF_FIRST <= t <= CLIFF_LAST: overlay.pop(c, None)
    starts = [cell(*START_GDI), cell(*START_NOD)]
    lines = ['[CommandoOps]', 'Version=1', 'Factions=1', 'StartGDI=%d' % cell(*START_GDI), 'StartNod=%d' % cell(*START_NOD),
             'Cash=2000', 'Officers=7', '',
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
    for y in range(G):
        for x in range(G): bin_data += bytes(laid.get(cell(x, y), (0, (x % 4) + (y % 4) * 4)))
    (out / (NAME + '.bin')).write_bytes(bytes(bin_data))
    # Preview: green ground, darker woods, Tiberium, blue GDI, red Nod, sand villages
    S = 512
    colour = {}
    for c, (t, _) in laid.items():
        colour[c] = (50, 90, 170) if RIVER_FIRST <= t <= RIVER_LAST else ((95, 85, 75) if CLIFF_FIRST <= t <= CLIFF_LAST else (150, 130, 100))
    for c, v in overlay.items(): colour[c] = (60, 200, 60) if v.startswith('TI') else (170, 160, 130)
    for c in terrain: colour[c] = (30, 64, 30)
    side = {'GoodGuy': (90, 130, 220), 'BadGuy': (210, 60, 50), 'Neutral': (200, 180, 120)}
    for house, kind, x, y, role in objs:
        for dx in range(2):
            for dy in range(2): colour[cell(x + dx, y + dy)] = (240, 240, 240) if role == 'P' else side[house]
    tga = bytearray(struct.pack('<BBBHHBHHHHBB', 0, 0, 2, 0, 0, 0, 0, 0, S, S, 32, 0x28))
    for py in range(S):
        cy = Y0 + py * H // S
        for px in range(S):
            r, g, b = colour.get(cy * G + X0 + px * W // S, (64, 92, 44))
            tga += bytes((b, g, r, 255))
    (out / (NAME + '.tga')).write_bytes(bytes(tga))
    (out / (NAME + '.json')).write_text(json.dumps({'MapTileX': X0, 'MapTileY': Y0, 'MapTileWidth': W, 'MapTileHeight': H, 'Theater': 'TEMPERATE', 'Waypoints': starts}, separators=(',', ':')))
    print('%d areas, %d objects, %d overlay, %d trees, %d road and river cells -> %s' % (len(AREAS), len(objs), len(overlay), len(terrain), len(laid), out / (NAME + '.ini')))

if __name__ == '__main__':
    write()
