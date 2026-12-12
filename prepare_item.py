"""Get a Workshop item ready for the uploader. Uploads nothing.

    python prepare_item.py <item> [--mod-url LINK] [--map-url LINK]

Items: AntpocalypseFortress, TiberiumBloomFortress, MercenaryMap, Mercenary.

First press Create Item in the uploader with exactly that name and close the uploader. This then fills in the item's
files, picture, title, description and tags. Open the uploader again, pick the item and press Submit.
Without the item it only builds the files into build/upload, to look at.
"""
import argparse, json, pathlib, shutil, subprocess, sys

from pack_map import pack_map

ROOT = pathlib.Path(__file__).resolve().parent
UPLOADER = pathlib.Path('D:/WorkshopUploader/WorkshopContent')
ITEMS = {
    'AntpocalypseFortress': dict(map='Antpocalypse/build/map/AntpocalypseFortress', title='Antpocalypse: Fortress (Map)', tags=['RA', 'Multiplayer'],
                                 text='Antpocalypse/workshop/map_fortress.txt', preview='Antpocalypse/workshop/preview_fortress.png'),
    'TiberiumBloomFortress': dict(map='TiberiumBloom/build/map/TiberiumBloomFortress', title='Tiberium Bloom: Fortress (Map)', tags=['TD', 'Multiplayer'],
                                  text='TiberiumBloom/workshop/map_fortress.txt', preview='TiberiumBloom/workshop/preview_fortress.png'),
    'MercenaryMap': dict(map='CommandoOps/build/map/Mercenary', title='Mercenary: Playground of Tiberium (Map)', tags=['TD', 'Multiplayer'],
                         text='CommandoOps/workshop/map.txt', preview='CommandoOps/workshop/preview_map.png'),
    'Mercenary': dict(mod='CommandoOps/build/mod/CommandoOps', title='Mercenary: Playground of Tiberium', tags=['TiberianDawnMod'],
                      text='CommandoOps/workshop/mod.txt', preview='CommandoOps/workshop/preview.png'),
}

def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument('item', choices=ITEMS)
    a.add_argument('--mod-url', default='')
    a.add_argument('--map-url', default='')
    args = a.parse_args()
    name, it = args.item, ITEMS[args.item]
    file = UPLOADER / (name + '.workshop.json')
    live = file.exists()
    out = UPLOADER if live else ROOT / 'build/upload'
    old = json.loads(file.read_text(encoding='utf-8-sig')) if live else {}
    if live and not str(old.get('publishedfileid', '')).strip('0'): sys.exit('%s has no ID yet: Create Item did not finish.' % name)
    if live and 'uploader.exe' in subprocess.run(['tasklist'], capture_output=True, text=True).stdout:
        sys.exit('Close the uploader first: it overwrites the item when it exits.')

    text = (ROOT / it['text']).read_text(encoding='utf-8').replace('\r', '')
    for tag, label, url in (('{MAP}', 'You also need the map', args.map_url), ('{MOD}', 'Get the mod', args.mod_url)):
        if tag in text and not url: print('NOTE: no link for "%s" yet. Run this again with it once that item has an address.' % label)
        text = text.replace(tag + '\n', '\n[b]%s: %s[/b]\n\n' % (label, url) if url else '\n')
    folder = out / name
    if folder.exists(): shutil.rmtree(folder)
    folder.mkdir(parents=True)
    if 'map' in it: (folder / 'MAPDATA.PGM').write_bytes(pack_map(ROOT / it['map']))
    else: shutil.copytree(ROOT / it['mod'], folder / pathlib.Path(it['mod']).name)
    shutil.copy(ROOT / it['preview'], out / (name + 'Preview.png'))
    (out / file.name).write_text(json.dumps({
        'publishedfileid': str(old.get('publishedfileid', '')), 'contentfolder': name, 'previewfile': name + 'Preview.png', 'visibility': old.get('visibility', 2),
        'title': it['title'], 'description': text, 'metadata': '', 'tags': it['tags']}, indent='\t'), encoding='utf-8')
    size = sum(f.stat().st_size for f in folder.rglob('*') if f.is_file())
    print('%s: %d KB in %s%s' % (it['title'], size // 1024, folder, '' if live else '\nNo such item in the uploader yet: press Create Item there with the name %s, close it, and run this again.' % name))

if __name__ == '__main__':
    main()
