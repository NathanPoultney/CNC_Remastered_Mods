"""python scripts/make_icons.py: cut the card pictures out of the installed game into build/mod/HUD.

Each card shows a Tiberian Dawn build icon from the game's own icon sheet. Nothing from the game is committed to the
project: the pictures are made from your install when the mod is packaged or installed.
"""
import pathlib, re, shutil, struct, sys
from PIL import Image

root = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root / 'tools'))
from meg_extract import entries

GAME = pathlib.Path(r'D:\SteamLibrary\steamapps\common\CnCRemastered')
ICONS = {
	'B_CASH': 'HARVESTER', 'B_REPAIR': 'REPAIRFACILITY', 'B_FIRE': 'ROCKETLAUNCHER', 'B_ARMOR': 'MAMMOTHTANK',
	'B_SPEED': 'RECONBIKE', 'B_CHEAP': 'WEAPONSFACTORY', 'B_ROF': 'ADVGUARDTOWER', 'B_SCORCH': 'FLAMETANK',
	'B_WARN': 'COMMCENTER', 'B_THIN': 'CHEMWARRIOR', 'B_BOUNTY': 'ROCKETSOLDIER', 'B_RETURN': 'CHINOOK',
	'B_SURGE': 'ADVPOWERPLANT', 'B_PURGE': 'IONCANNON',
	'B_RECRUIT': 'MINIGUNNER', 'B_VETERAN': 'MEDIUMTANK', 'B_NIGHTMARE': 'OBELISK', 'B_DAILY': 'AIRSTRIKE',
	'B_ORIGINAL': 'REFINERY', 'B_COMPLEX': 'SILO',
	'B_ION': 'IONCANNON', 'B_NUKE': 'NUCLEARSTRIKE', 'B_AIR': 'A10', 'B_REINF': 'MINIGUNNER', 'B_TANKS': 'MAMMOTHTANK',
	'B_ENGINEERS': 'ENGINEER', 'B_ROCKETS': 'ROCKETSOLDIER', 'B_FLAMERS': 'FLAMETHROWER', 'B_INCOME': 'ADVCOMMCTR', 'B_OVERTIME': 'REFINERY',
	'B_MARKSMAN': 'COMMANDO', 'B_BODYARMOR': 'SANDBAGS', 'B_STIMS': 'COMMANDO', 'B_LASTSTAND': 'CONCRETEWALL', 'B_FORTRESS': 'GUARDTOWER',
	'B_WARMACHINE': 'REPAIRFACILITY', 'B_MEDICS': 'BARRACKS', 'B_CLEANSE': 'FLAMETANK', 'B_WILDFIRE': 'SSMLAUNCHER', 'B_PESTICIDE': 'CHEMWARRIOR',
	'B_ROOTKILL': 'WOODENFENCE',
	'B_FORECAST': 'COMMCENTER', 'B_SEEDVAULT': 'SILO', 'B_TAMING': 'GRENADIER', 'B_INSIDER': 'ADVCOMMCTR', 'B_DEFOLIANT': 'A10',
	'B_ENGCORPS': 'ENGINEER', 'B_RECYCLER': 'REFINERY', 'B_INSURANCE': 'CONCRETEWALL', 'B_RAPID': 'REPAIRFACILITY',
	'B_SECONDCMD': 'COMMANDO', 'B_TOXIC': 'CHEMWARRIOR', 'B_FIREBREAK': 'SANDBAGS', 'B_CHAIN': 'FLAMETANK',
	'B_NOCON': 'SANDBAGS', 'B_DELIVER': 'TRANSPORT', 'B_CLEAR': 'ENGINEER', 'B_HUNT': 'GRENADIER', 'B_KEEP': 'CONYARD',
}

def card_assets():
	src = (root / 'src/TIBERIANDAWN/BLOOM/bloom.cpp').read_text(encoding='latin-1')
	return sorted(set(re.findall(r'\{"(B_[A-Z]+)",', src)))

def main():
	missing = [a for a in card_assets() if a not in ICONS]
	if missing: raise SystemExit('cards without a picture: %s' % missing)
	tga = mtd = None
	for n, b in entries(GAME / 'Data/TEXTURES_SRGB.MEG'):
		u = n.upper()
		if u.endswith('MT_COMMANDBAR_COMMON.TGA'): tga = b
		elif u.endswith('MT_COMMANDBAR_COMMON.MTD'): mtd = b
	w, h = struct.unpack_from('<HH', tga, 12)
	if tga[2] != 2 or tga[16] != 32: raise SystemExit('unexpected icon sheet format')
	top_down = bool(tga[17] & 0x20)
	line = lambda y: y if top_down else h - 1 - y
	up = mtd.upper()
	out = root / 'build/mod/HUD'
	if out.exists(): shutil.rmtree(out)
	out.mkdir(parents=True)
	for asset, icon in ICONS.items():
		name = ('BuildIcon_TD_%s.TGA' % icon).upper().encode() + bytes(1)
		i = up.index(name)
		i += struct.unpack_from('<I', mtd, i - 4)[0]			# the padded name's length is stored just before it
		x, y, iw, ih = struct.unpack_from('<IIII', mtd, i)
		if not (0 < iw <= 512 and 0 < ih <= 512 and x + iw <= w and y + ih <= h): raise SystemExit('bad icon rect for ' + icon)
		rows = b''.join(tga[18 + 4 * (line(y + r) * w + x):18 + 4 * (line(y + r) * w + x + iw)] for r in range(ih))
		Image.frombytes('RGBA', (iw, ih), rows, 'raw', 'BGRA').convert('RGB').resize((iw // 2, ih // 2), Image.LANCZOS).save(out / (asset + '.BMP'))
	print('%d card pictures -> %s' % (len(ICONS), out))

if __name__ == '__main__':
	main()
