"""python scripts/make_mod.py: assemble build/mod/TiberiumBloom (ccmod.json, the release DLLs, card pictures, license)."""
import pathlib, shutil, subprocess, sys

root = pathlib.Path(__file__).resolve().parents[1]

def main():
    for f in ('TiberianDawn.dll', 'BloomHud.dll'):
        if not (root / 'build/Release' / f).exists(): raise SystemExit('build %s first' % f)
    subprocess.run([sys.executable, root / 'scripts/make_icons.py'], check=True)
    out = root / 'build/mod/TiberiumBloom'
    if out.exists(): shutil.rmtree(out)
    (out / 'Data/HUD').mkdir(parents=True)
    shutil.copy(root / 'mod/ccmod.json', out)
    shutil.copy(root / 'LICENSE.md', out)
    for f in ('TiberianDawn.dll', 'BloomHud.dll'): shutil.copy(root / 'build/Release' / f, out / 'Data')
    for f in (root / 'build/mod/HUD').glob('*.BMP'): shutil.copy(f, out / 'Data/HUD')
    if list(out.rglob('*.pdb')): raise SystemExit('debug files in the package')
    print(sum(1 for _ in (out / 'Data/HUD').iterdir()), 'pictures ->', out)

if __name__ == '__main__':
    main()
