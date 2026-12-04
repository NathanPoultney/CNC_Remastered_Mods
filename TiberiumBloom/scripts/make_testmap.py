"""python scripts/make_testmap.py: copy a stock Tiberian Dawn community map to build/testmaps/TEST, turned on for Tiberium Bloom.
Heavy Metal: temperate, 62x62, 14 blossom trees. Nothing from the game is committed to the project."""
import pathlib, shutil
GAME = pathlib.Path(r'D:\SteamLibrary\steamapps\common\CnCRemastered\Data\CNCDATA\TIBERIAN_DAWN\COMMUNITY')
out = pathlib.Path(__file__).resolve().parents[1] / 'build' / 'testmaps'
out.mkdir(parents=True, exist_ok=True)
ini = (GAME / 'SCMC3EA.INI').read_bytes().replace(b'\r\n', b'\n')
(out / 'TEST.INI').write_bytes((b'[TiberiumBloom]\nVersion=1\n\n' + ini).replace(b'\n', b'\r\n'))
shutil.copyfile(GAME / 'SCMC3EA.BIN', out / 'TEST.BIN')
print('wrote', out / 'TEST.INI')
