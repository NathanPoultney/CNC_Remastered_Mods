"""python scripts/release.py: pack the mod and its maps into build/release/Antpocalypse-<version>.zip. Uploads nothing."""
import json, pathlib, subprocess, sys, zipfile

root = pathlib.Path(__file__).resolve().parents[1]
MAP_FILES = [m + e for m in ('Antpocalypse', 'AntpocalypseFortress') for e in ('.mpr', '.tga', '.json')]

def main():
    subprocess.run([sys.executable, root / 'scripts/make_mod.py'], check=True)
    mod = root / 'build/mod/Antpocalypse'
    info = json.loads((mod / 'ccmod.json').read_text(encoding='utf-8'))
    version = '%d.%d' % (info['version_high'], info['version_low'])
    out = root / 'build/release'
    out.mkdir(parents=True, exist_ok=True)
    path = out / ('Antpocalypse-%s.zip' % version)
    with zipfile.ZipFile(path, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        z.writestr('INSTALL.txt', (root / 'workshop/install.txt').read_text(encoding='utf-8').replace('\n', '\r\n'))
        z.write(root / 'LICENSE.md', 'LICENSE.md')
        for f in sorted(mod.rglob('*')):
            if f.suffix.lower() == '.pdb': raise SystemExit('debug files in the package')
            z.write(f, 'Mods/Red_Alert/Antpocalypse/' + f.relative_to(mod).as_posix())
        for name in MAP_FILES:
            z.write(root / 'build/map' / name, 'Local_Custom_Maps/Red_Alert/' + name)
    print(path, path.stat().st_size)

if __name__ == '__main__':
    main()
