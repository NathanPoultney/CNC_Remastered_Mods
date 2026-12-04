"""python tools/mapgen/make_map.py: generate the Commando Ops controls test map.

A temperate arena on a 62 by 62 map: the Commando starts on the west side. East of him is a sandbag line with two soldiers behind it,
a walled compound with a gap in its west wall, a barracks and three guards inside, a few soldiers in the open to the
south, and trees to the north for cover. Writes build/map/CommandoOps.ini, .bin, .tga and .json. Nothing is copied
from the game: every value is generated here.
"""
import json, pathlib, struct

ROOT = pathlib.Path(__file__).resolve().parents[2]
NAME = 'CommandoOps'
G = 128							# the mod's engine takes maps up to 128 by 128; cell numbers are y * 128 + x
X0, Y0, W, H = 1, 1, 62, 62		# a 62 by 62 arena in the top-left of the grid
HOUSES = ['GoodGuy', 'BadGuy', 'Neutral', 'Special', 'Multi1', 'Multi2', 'Multi3', 'Multi4', 'Multi5', 'Multi6']

def cell(x, y): return y * G + x

START = (16, 30)
COMPOUND = (34, 22, 45, 35)		# x1, y1, x2, y2 of the concrete wall ring
GAP = (27, 29)					# rows left open in its west wall

def layout():
    overlay, terrain = {}, {}
    x1, y1, x2, y2 = COMPOUND
    for x in range(x1, x2 + 1):
        overlay[cell(x, y1)] = 'brik'
        overlay[cell(x, y2)] = 'brik'
    for y in range(y1, y2 + 1):
        overlay[cell(x2, y)] = 'brik'
        if not GAP[0] <= y <= GAP[1]: overlay[cell(x1, y)] = 'brik'
    for y in range(25, 33): overlay[cell(25, y)] = 'sbag'			# low cover in the open
    for x in range(18, 23): overlay[cell(x, 36)] = 'sbag'
    for x, y, t in ((14, 16, 'tc01'), (20, 15, 'tc02'), (27, 17, 'tc03'), (31, 14, 't01'), (12, 22, 't02'), (22, 21, 't05'),
                    (29, 20, 't06'), (40, 16, 'tc04'), (47, 18, 't07'), (17, 41, 't08'), (30, 44, 'tc05'), (48, 40, 't10')):
        terrain[cell(x, y)] = t
    # The open ground around the arena, out to the map's edge: scattered trees and a few copses.
    for x, y, t in ((4, 5, 't01'), (9, 9, 'tc01'), (5, 18, 't02'), (3, 30, 'tc02'), (6, 44, 't05'), (4, 56, 'tc03'),
                    (14, 58, 't06'), (26, 54, 't07'), (38, 57, 'tc04'), (50, 55, 't08'), (58, 50, 'tc05'), (56, 36, 't10'),
                    (59, 24, 't01'), (55, 10, 'tc01'), (44, 5, 't02'), (32, 4, 'tc02'), (20, 6, 't05'), (52, 28, 't06')):
        terrain[cell(x, y)] = t
    enemies = [('E1', 27, 27), ('E1', 27, 31),							# behind the sandbags
               ('E1', 38, 30), ('E1', 41, 25), ('E3', 42, 32),			# inside the compound
               ('E1', 30, 40), ('E1', 36, 42), ('E1', 44, 39)]			# in the open
    buildings = [('PYLE', 39, 25)]
    return overlay, terrain, enemies, buildings

def write():
    overlay, terrain, enemies, buildings = layout()
    starts = [cell(*START), cell(50, 46)]
    lines = ['[CommandoOps]', 'Version=1', 'Start=%d' % cell(*START),
             'Enemies=' + ','.join('%s:%d' % (n, cell(x, y)) for n, x, y in enemies),
             'Buildings=' + ','.join('%s:%d' % (n, cell(x, y)) for n, x, y in buildings), '',
             '[Basic]', 'Name=Mercenary: Playground of Tiberium - Controls Test', 'Author=Dr Sharkie', 'CarryOverCap=-1', 'CarryOverMoney=0',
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
    bin_data = bytearray()				# clear grass everywhere, as the game's own maps store it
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
