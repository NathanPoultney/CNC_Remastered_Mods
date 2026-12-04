"""python scripts/make_testmap.py: build test maps from a stock Tiberian Dawn community map, turned on for Tiberium Bloom.

Heavy Metal: temperate (grassland), 62x62, 14 blossom trees. Nothing from the game is committed to the project.
  build/testmaps/TEST.INI, .BIN                      for the headless harness
  build/map/TiberiumBloomTest.ini, .bin, .tga, .json for the game's custom map list, with a simple drawn preview
"""
import json, pathlib, re, shutil, struct

GAME = pathlib.Path(r'D:\SteamLibrary\steamapps\common\CnCRemastered\Data\CNCDATA\TIBERIAN_DAWN\COMMUNITY')
ROOT = pathlib.Path(__file__).resolve().parents[1]
NAME = 'TiberiumBloomTest'

ini = (GAME / 'SCMC3EA.INI').read_bytes().replace(b'\r\n', b'\n')
ini = b'[TiberiumBloom]\nVersion=1\n\n' + re.sub(rb'(?m)^Name=.*$', b'Name=Tiberium Bloom Test (Heavy Metal)', ini, count=1)
bin_data = (GAME / 'SCMC3EA.BIN').read_bytes()

out = ROOT / 'build' / 'testmaps'
out.mkdir(parents=True, exist_ok=True)
(out / 'TEST.INI').write_bytes(ini.replace(b'\n', b'\r\n'))
(out / 'TEST.BIN').write_bytes(bin_data)

text = ini.decode('latin-1')
def section(name):
    m = re.search(r'(?msi)^\[%s\]\n(.*?)(?=^\[|\Z)' % re.escape(name), text)
    return dict(l.split('=', 1) for l in (m.group(1).splitlines() if m else []) if '=' in l)
mp = section('Map')
x0, y0, w, h = (int(mp[k]) for k in ('X', 'Y', 'Width', 'Height'))
waypoints = section('Waypoints')
starts = [int(waypoints[str(i)]) for i in range(8) if str(i) in waypoints and int(waypoints[str(i)]) >= 0]

# Preview: 512x512, drawn from the template, overlay and terrain data. Grass, water, Tiberium, trees, starts.
S = 512
img = [[(64, 92, 44)] * S for _ in range(S)]
colour = {}
for cell in range(64 * 64):
    t = bin_data[cell * 2]
    if t in (1, 2): colour[cell] = (40, 70, 120)						# open water
    elif 3 <= t <= 55: colour[cell] = (78, 96, 70)					# shores and cliffs
for k, v in section('OVERLAY').items():
    if v.upper().startswith('TI'): colour[int(k)] = (150, 210, 60)
for k, v in section('TERRAIN').items():
    colour[int(k)] = (180, 120, 60) if v.upper().startswith('SPLIT') else (30, 60, 30)
for c in starts: colour[c] = (230, 200, 80)
for py in range(S):
    cy = y0 + py * h // S
    for px in range(S):
        cell = cy * 64 + x0 + px * w // S
        if cell in colour: img[py][px] = colour[cell]
tga = bytearray(struct.pack('<BBBHHBHHHHBB', 0, 0, 2, 0, 0, 0, 0, 0, S, S, 32, 0x28))
for row in img:
    for r, g, b in row: tga += bytes((b, g, r, 255))

maps = ROOT / 'build' / 'map'
maps.mkdir(parents=True, exist_ok=True)
(maps / (NAME + '.ini')).write_bytes(ini.replace(b'\n', b'\r\n'))
(maps / (NAME + '.bin')).write_bytes(bin_data)
(maps / (NAME + '.tga')).write_bytes(bytes(tga))
(maps / (NAME + '.json')).write_text(json.dumps({'MapTileX': x0, 'MapTileY': y0, 'MapTileWidth': w, 'MapTileHeight': h, 'Theater': 'TEMPERATE', 'Waypoints': starts}, separators=(',', ':')))
print('wrote', out / 'TEST.INI', 'and', maps / (NAME + '.ini'))
