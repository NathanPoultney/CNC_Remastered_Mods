"""Assemble build/mod/Antpocalypse from mod/, the release DLL and a patched copy of the game's RABUILDABLES.XML.

The sidebar card entries reuse stock cameo names. The HUD needs the pictures themselves, so small copies are cut from the
installed game. Both the XML and the pictures are read at build time and never committed to the project.
"""
import pathlib, re, shutil, struct, sys
from PIL import Image
from xml.sax.saxutils import escape
import xml.dom.minidom

root = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root / 'tools'))
from meg_extract import entries

GAME = pathlib.Path(r'D:\SteamLibrary\steamapps\common\CnCRemastered')
ICONS = {
    'AP_CASH': 'Silo', 'AP_TANKS': 'HeavyTank', 'AP_ROCKETS': 'RocketSoldier', 'AP_REPAIR': 'ServiceDepot', 'AP_NUKE': 'AtomBomb',
    'AP_IRON': 'Invulnerability', 'AP_AIR': 'Parabombs', 'AP_CHRONO': 'Chronoshift', 'AP_FIRE': 'Turret', 'AP_ARMOR': 'ConcreteWall',
    'AP_SPEED': 'Ranger', 'AP_INCOME': 'Refinery', 'AP_CHEAP': 'WarFactory', 'AP_BUILD': 'ConYard', 'AP_ROF': 'V2Rocket',
    'AP_GEN': 'AdvPower', 'AP_HROCKET': 'Grenadier', 'AP_HAURA': 'Mechanic', 'AP_HSPRINT': 'AttackDog', 'AP_HPLATE': 'Pillbox',
    'AP_HRESP': 'Chinook', 'AP_HREGEN': 'Medic', 'AP_HPOWER': 'Tanya', 'AP_CONVOY': 'SupplyTruck', 'AP_SWAP': 'ChronoTank',
    'AP_JOINT': 'AlliedTechCenter', 'AP_GRID': 'PowerPlant', 'AP_SCONVOY': 'SupplyTruck', 'AP_SRECALL': 'ChronoTank',
    'AP_SMARKET': 'Thief', 'AP_SGRID': 'PowerPlant', 'AP_CACID': 'Flamethrower', 'AP_CNIGHT': 'GapGenerator',
    'AP_CFRENZY': 'MadTank', 'AP_CNONE': 'Sandbags', 'AP_ELITE': 'ShockTrooper', 'AP_MAMMOTH': 'MammothTank', 'AP_COOLDOWN': 'RadarDome',
    'AP_PROFITS': 'OreTruck', 'AP_CHAIN': 'TeslaCoil', 'AP_BURN': 'FlameTower', 'AP_WARMACH': 'HeavyTank', 'AP_BOUNTY': 'Spy',
    'AP_LASTST': 'IronCurtain', 'AP_FORTRESS': 'ConcreteWall', 'AP_DEASY': 'RifleInfantry', 'AP_DNORM': 'MediumTank', 'AP_DHARD': 'TeslaTank',
    'AP_DDAILY': 'GpsSatellite', 'AP_CTANYA': 'Tanya', 'AP_CVOLKOV': 'Grenadier', 'AP_CMECH': 'Mechanic', 'AP_REROLL': 'Chronosphere',
    'AP_ABILITY': 'AtomBomb', 'AP_PARA': 'Paratroopers', 'AP_DROP': 'Chinook', 'AP_BRIEF': 'RadarDome', 'AP_DEFLVL': 'Pillbox',
    'AP_DECOY': 'RadarJammer', 'AP_SALVAGE': 'OreTruck', 'AP_MINES': 'MineLayer', 'AP_BANE': 'Longbow', 'AP_COLLAPSE': 'BarbedWire',
    'AP_JAMMER': 'MobilieGapGen', 'AP_SAT': 'SpyPlane', 'AP_DEMO': 'DemoTruck', 'AP_ADREN': 'Medic', 'AP_COILS': 'TeslaCoil',
    'AP_WALLS': 'ConcreteWall', 'AP_INTEREST': 'Silo', 'AP_VETS': 'SovietBarracks', 'AP_DOUBLE': 'MissileSilo', 'AP_LASTLINE': 'CamoPillbox',
    'AP_NAPALM': 'FlameTower',
}

def cards():
    src = (root / 'src/REDALERT/ANTPOC/antpoc.cpp').read_text()
    return re.findall(r'\{"(AP_\w+)",\s*"([^"]+)",\s*"([^"]+)"', src)

def extract_icons(out):
    """Cut the cameos the HUD shows out of the game's texture atlas (341x256 each, stored at half size)."""
    tga = mtd = None
    for n, b in entries(GAME / 'Data/TEXTURES_SRGB.MEG'):
        u = n.upper()
        if u.endswith('MT_COMMANDBAR_COMMON.TGA'): tga = b
        elif u.endswith('MT_COMMANDBAR_COMMON.MTD'): mtd = b
    w, h = struct.unpack_from('<HH', tga, 12)
    if tga[2] != 2 or tga[16] != 32: raise SystemExit('unexpected atlas format')
    top_down = bool(tga[17] & 0x20)
    line = lambda y: y if top_down else h - 1 - y          # the stock atlas is stored bottom-up
    up = mtd.upper()
    out.mkdir(parents=True)
    for asset, icon in ICONS.items():
        name = ('BuildIcon_RA_%s.TGA' % icon).upper().encode() + bytes(1)
        i = up.index(name)
        i += struct.unpack_from('<I', mtd, i - 4)[0]            # length of the padded name, stored just before it
        x, y, iw, ih = struct.unpack_from('<IIII', mtd, i)
        if not (0 < iw <= 512 and 0 < ih <= 512 and x + iw <= w and y + ih <= h): raise SystemExit('bad icon rect for ' + icon)
        rows = b''.join(tga[18 + 4 * (line(y + r) * w + x):18 + 4 * (line(y + r) * w + x + iw)] for r in range(ih))
        Image.frombytes('RGBA', (iw, ih), rows, 'raw', 'BGRA').convert('RGB').resize((iw // 2, ih // 2), Image.LANCZOS).save(out / (asset + '.BMP'))

def main():
    out = root / 'build/mod/Antpocalypse'
    if out.exists(): shutil.rmtree(out)
    shutil.copytree(root / 'mod/Antpocalypse', out)
    (out / 'Data/XML/OBJECTS/UNITS').mkdir(parents=True, exist_ok=True)
    shutil.copy2(root / 'build/Release/RedAlert.dll', out / 'Data/RedAlert.dll')

    shutil.copy2(root / 'build/Release/AntpocHud.dll', out / 'Data/AntpocHud.dll')
    for dll in (out / 'Data').glob('*.dll'):                # no build-machine paths in what ships
        if str(root.parent).encode().lower() in dll.read_bytes().lower(): raise SystemExit('build path embedded in ' + dll.name)
    shutil.copy2(root / 'LICENSE.md', out / 'LICENSE.md')
    extract_icons(out / 'Data/HUD')

    stock = next(b for n, b in entries(GAME / 'Data/CONFIG.MEG') if n.upper().endswith('RABUILDABLES.XML')).decode('utf-8-sig')
    found = cards()
    missing = [a for a, *_ in found if a not in ICONS]
    if missing: raise SystemExit('cards without an icon: %s' % missing)
    add = ''
    for asset, name, effect in found:
        icon = 'BuildIcon_RA_' + ICONS[asset]
        if icon not in stock: raise SystemExit('unknown icon ' + icon)
        if len(asset) > 15: raise SystemExit('asset name too long: ' + asset)
        add += ('\t<ObjectTypeClass Name="RA_%s" Classification="CNCBuildableObject" CanInstantiate="False">\n\t\t<CNCEncyclopediaComponent>\n'
                '\t\t\t<ObjectNameTextID>%s</ObjectNameTextID>\n\t\t\t<ObjectDescriptionTextID>%s</ObjectDescriptionTextID>\n'
                '\t\t\t<BuildIcon>%s</BuildIcon>\n\t\t</CNCEncyclopediaComponent>\n\t</ObjectTypeClass>\n') % (asset, escape(name), escape(effect), icon)
    patched = stock.replace('</ObjectTypeList>', add + '</ObjectTypeList>')
    xml.dom.minidom.parseString(patched.encode())        # must stay well formed
    (out / 'Data/XML/OBJECTS/UNITS/RABUILDABLES.XML').write_bytes(patched.encode())
    print('%d cards -> %s' % (len(found), out))

if __name__ == '__main__':
    main()
