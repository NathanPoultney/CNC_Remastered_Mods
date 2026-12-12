"""python scripts/release.py: pack the mod and the war map into build/release/Mercenary-<version>.zip. Uploads nothing."""
import json, pathlib, subprocess, sys, zipfile

root = pathlib.Path(__file__).resolve().parents[1]
MAP_FILES = ['Mercenary' + e for e in ('.ini', '.bin', '.tga', '.json')]		# the controls test map stays at home

def main():
    subprocess.run([sys.executable, root / 'scripts/make_mod.py'], check=True)
    subprocess.run([sys.executable, root / 'tools/mapgen/make_war_map.py'], check=True)
    mod = root / 'build/mod/CommandoOps'
    info = json.loads((mod / 'ccmod.json').read_text(encoding='utf-8'))
    out = root / 'build/release'
    out.mkdir(parents=True, exist_ok=True)
    path = out / ('Mercenary-%d.%d.zip' % (info['version_high'], info['version_low']))
    with zipfile.ZipFile(path, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        z.writestr('INSTALL.txt', (root / 'workshop/install.txt').read_text(encoding='utf-8').replace('\n', '\r\n'))
        z.write(root / 'LICENSE.md', 'LICENSE.md')
        for f in sorted(mod.rglob('*')):
            if f.is_file(): z.write(f, 'Mods/Tiberian_Dawn/CommandoOps/' + f.relative_to(mod).as_posix())
        for name in MAP_FILES: z.write(root / 'build/map' / name, 'Local_Custom_Maps/Tiberian_Dawn/' + name)
    print(path, path.stat().st_size)

if __name__ == '__main__':
    main()
