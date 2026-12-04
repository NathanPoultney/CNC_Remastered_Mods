"""python scripts/make_testmap.py: build test maps from a stock Tiberian Dawn community map, turned on for Tiberium Bloom.

Heavy Metal: temperate (grassland), 62x62, 14 blossom trees. Nothing from the game is committed to the project.
  build/testmaps/TEST.INI, .BIN    for the headless harness. The game itself uses tools/mapgen/make_map.py.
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

print('wrote', out / 'TEST.INI')
