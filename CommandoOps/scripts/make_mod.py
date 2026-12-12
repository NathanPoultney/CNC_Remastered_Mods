"""python scripts/make_mod.py: assemble build/mod/CommandoOps (ccmod.json, the release DLLs, license)."""
import pathlib, shutil

root = pathlib.Path(__file__).resolve().parents[1]

def main():
    out = root / 'build/mod/CommandoOps'
    if out.exists(): shutil.rmtree(out)
    (out / 'Data').mkdir(parents=True)
    shutil.copy(root / 'mod/ccmod.json', out)
    shutil.copy(root / 'LICENSE.md', out)
    for f in ('TiberianDawn.dll', 'OpsHud.dll'):
        if not (root / 'build/Release' / f).exists(): raise SystemExit('build %s first' % f)
        shutil.copy(root / 'build/Release' / f, out / 'Data')
    print('mod ->', out)

if __name__ == '__main__':
    main()
