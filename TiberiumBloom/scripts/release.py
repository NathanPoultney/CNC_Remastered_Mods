"""python scripts/release.py: pack the mod and its maps into build/release/TiberiumBloom-<version>.zip. Uploads nothing."""
import json, pathlib, subprocess, sys, zipfile

root = pathlib.Path(__file__).resolve().parents[1]
MAP_FILES = [m + e for m in ('TiberiumBloom', 'TiberiumBloomFortress') for e in ('.ini', '.bin', '.tga', '.json')]

def main():
    subprocess.run([sys.executable, root / 'scripts/make_mod.py'], check=True)
    for layout in ([], ['--fortress']): subprocess.run([sys.executable, root / 'tools/mapgen/make_map.py', *layout], check=True)
    mod = root / 'build/mod/TiberiumBloom'
    info = json.loads((mod / 'ccmod.json').read_text(encoding='utf-8'))
    version = '%d.%d' % (info['version_high'], info['version_low'])
    out = root / 'build/release'
    out.mkdir(parents=True, exist_ok=True)
    path = out / ('TiberiumBloom-%s.zip' % version)
    with zipfile.ZipFile(path, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        z.writestr('INSTALL.txt', (root / 'workshop/install.txt').read_text(encoding='utf-8').replace('\n', '\r\n'))
        z.write(root / 'LICENSE.md', 'LICENSE.md')
        for f in sorted(mod.rglob('*')):
            if f.is_file(): z.write(f, 'Mods/Tiberian_Dawn/TiberiumBloom/' + f.relative_to(mod).as_posix())
        for name in MAP_FILES:
            z.write(root / 'build/map' / name, 'Local_Custom_Maps/Tiberian_Dawn/' + name)
    print(path, path.stat().st_size)

if __name__ == '__main__':
    main()
