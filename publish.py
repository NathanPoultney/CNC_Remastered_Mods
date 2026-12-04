"""Publish a new version of a mod in one go.

    python publish.py <mod> <version> "<what changed>" [--dry-run] [--skip-workshop]

    <mod>      antpocalypse or tiberium-bloom
    <version>  major.minor, such as 1.2

Steps: set the version in ccmod.json, build, run every test, pack the zip, commit and push dev,
create the GitHub release, upload the mod to the Steam Workshop, add the patch note and download
link to the website catalogue, commit and push the website, open the dev -> main pull requests,
then list the website files to upload by FTP.

--dry-run builds, tests and packs, then shows what it would publish without changing anything
outside this folder (ccmod.json is put back afterwards).

Run it again after a failure: finished steps are skipped (the commit, the release, the patch note).
Use --skip-workshop if the Workshop upload already went through.

Maps are not uploaded: if the map generator changed since the last release, the script reminds you
to republish the map from the map editor (File > Publish).

One-time setup: see PUBLISHING.md.
"""
import argparse, datetime, json, os, pathlib, re, shutil, subprocess, sys, urllib.parse, urllib.request

ROOT = pathlib.Path(__file__).resolve().parent
REPO = 'NathanPoultney/CNC_Remastered_Mods'
SITE_REPO = 'NathanPoultney/5yearsnow-site'
APPID = 1213210
GIT_ID = ['-c', 'user.name=Dr Sharkie', '-c', 'user.email=support@5yearsnow.com']
WORKSHOP = 'https://steamcommunity.com/sharedfiles/filedetails/?id='

MODS = {
    'antpocalypse': dict(
        name='Antpocalypse', folder='Antpocalypse', ccmod='mod/Antpocalypse/ccmod.json', item='3848962834', map_item='3848960047',
        title='Antpocalypse: Endless Survival', workshop_tag='RedAlertMod', tag='antpocalypse-v', zip='Antpocalypse-{}.zip', site_slug='antpocalypse'),
    'tiberium-bloom': dict(
        name='Tiberium Bloom', folder='TiberiumBloom', ccmod='mod/ccmod.json', item='3850480419', map_item='3850479632',
        title='Tiberium Bloom', workshop_tag='TiberianDawnMod', tag='tiberium-bloom-v', zip='TiberiumBloom-{}.zip', site_slug='tiberium-bloom'),
}

def say(text): print('\n== ' + text, flush=True)
def fail(text): sys.exit('\nSTOPPED: ' + text)

def run(cmd, cwd=ROOT, check=True, capture=False):
    r = subprocess.run([str(c) for c in cmd], cwd=cwd, text=True, capture_output=capture)
    if check and r.returncode: fail('%s exited with %d%s' % (cmd[0], r.returncode, ('\n' + r.stdout + r.stderr) if capture else ''))
    return r

def out(cmd, cwd=ROOT): return run(cmd, cwd, capture=True).stdout.strip()

def ps(script, *args):
    run(['pwsh', '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', script, *args])

def settings():
    """publish.local.json (not in git) or environment variables: steam_user, steamcmd, website."""
    s = {}
    f = ROOT / 'publish.local.json'
    if f.exists(): s = json.loads(f.read_text(encoding='utf-8'))
    s.setdefault('steam_user', os.environ.get('STEAM_USER', ''))
    s.setdefault('steamcmd', os.environ.get('STEAMCMD', shutil.which('steamcmd') or 'C:/steamcmd/steamcmd.exe'))
    s.setdefault('website', os.environ.get('MODS_WEBSITE', 'D:/Libraries/Documents/5 Years Now/public_html'))
    return s

def workshop_updated(item):
    """When Steam last changed the item (no API key needed)."""
    data = urllib.parse.urlencode({'itemcount': 1, 'publishedfileids[0]': item}).encode()
    with urllib.request.urlopen('https://api.steampowered.com/ISteamRemoteStorage/GetPublishedFileDetails/v1/', data, timeout=30) as r:
        d = json.load(r)['response']['publishedfiledetails'][0]
    return d.get('time_updated', 0), d.get('result')

def vdf(s): return s.replace('\\', '\\\\').replace('"', '\\"')

def main():
    a = argparse.ArgumentParser(description='Publish a new version of a mod.')
    a.add_argument('mod', choices=sorted(MODS))
    a.add_argument('version')
    a.add_argument('note', help='what changed, one or two sentences: goes on the website, the release and the Workshop change notes')
    a.add_argument('--dry-run', action='store_true')
    a.add_argument('--skip-workshop', action='store_true')
    args = a.parse_args()
    m = MODS[args.mod]
    dry = args.dry_run
    if not re.fullmatch(r'\d+\.\d+', args.version): fail('version must look like 1.2')
    high, low = map(int, args.version.split('.'))
    note = ' '.join(args.note.split())
    if not note: fail('give a note saying what changed')
    mod_dir = ROOT / m['folder']
    tag = m['tag'] + args.version
    zip_name = m['zip'].format(args.version)
    cfg = settings()
    site = pathlib.Path(cfg['website'])
    catalogue = site / 'includes/mods-catalogue.php'
    problems = []

    say('Checking')
    if out(['git', 'branch', '--show-current']) != 'dev': fail('switch the mods repo to the dev branch first')
    if out(['git', 'status', '--porcelain']): fail('the mods repo has uncommitted changes: commit or stash them first')
    run(['git', 'fetch', '-q', 'origin'])
    if out(['git', 'rev-list', '--count', 'HEAD..origin/dev']) != '0': fail('origin/dev has commits you do not have: pull first')
    ccmod = mod_dir / m['ccmod']
    info = json.loads(ccmod.read_text(encoding='utf-8'))
    current = (info['version_high'], info['version_low'])
    tags = out(['git', 'ls-remote', '--tags', 'origin']).split()
    released = sorted((tuple(map(int, t.rsplit('v', 1)[1].split('.'))), t.split('/')[-1]) for t in tags if t.startswith('refs/tags/' + m['tag']))
    if 'refs/tags/' + tag in tags: fail('%s is already released (tag %s)' % (args.version, tag))
    if released and (high, low) <= released[-1][0]: fail('%s is not newer than the last release, %d.%d' % (args.version, *released[-1][0]))
    if (high, low) < current: fail('ccmod.json is already at %d.%d' % current)
    if not catalogue.exists(): fail('no website at %s: set "website" in publish.local.json' % site)
    if out(['git', 'branch', '--show-current'], site) != 'dev': fail('switch the website repo to the dev branch first')
    if out(['git', 'status', '--porcelain', '--', 'includes/mods-catalogue.php'], site): fail('the website catalogue has uncommitted changes')
    if not shutil.which('gh'): problems.append('GitHub CLI (gh) is not installed')
    elif run(['gh', 'auth', 'status'], check=False, capture=True).returncode: problems.append('gh is not logged in: run gh auth login')
    if not args.skip_workshop:
        if not pathlib.Path(cfg['steamcmd']).exists(): problems.append('SteamCMD not found at %s' % cfg['steamcmd'])
        if not cfg['steam_user']: problems.append('no Steam user name: set "steam_user" in publish.local.json')
    if problems and not dry: fail('\n  ' + '\n  '.join(problems) + '\nSee PUBLISHING.md for the one-time setup.')
    for p in problems: print('  setup still needed: ' + p)
    if released:
        last = released[-1][1]
        if run(['git', 'diff', '--quiet', last, 'HEAD', '--', '%s/tools/mapgen' % m['folder']], check=False).returncode:
            print('  NOTE: the map generator changed since %s. Republish the map from the map editor (File > Publish) too.' % last)
    print('  %s %d.%d -> %s' % (m['name'], *current, args.version))

    say('Building and testing')
    original = ccmod.read_bytes()
    info['version_high'], info['version_low'] = high, low
    ccmod.write_text(json.dumps(info, indent=2, ensure_ascii=False) + '\n', encoding='utf-8', newline='\n')
    try:
        ps(mod_dir / 'scripts/build.ps1')
        ps(mod_dir / 'scripts/build_hud.ps1')
        ps(mod_dir / 'scripts/test.ps1')            # exits with the number of failed tests
        run([sys.executable, mod_dir / 'scripts/release.py'])
    except SystemExit:
        if dry: ccmod.write_bytes(original)
        raise
    zip_path = mod_dir / 'build/release' / zip_name
    if not zip_path.exists(): fail('release.py did not make ' + zip_name)

    say('Preparing')
    stage = mod_dir / 'build/publish'
    if stage.exists(): shutil.rmtree(stage)
    content = stage / 'content'
    shutil.copytree(mod_dir / 'build/mod' / m['folder'], content / m['folder'])
    text = (mod_dir / 'workshop/mod.txt').read_text(encoding='utf-8').replace('\r', '')
    text = text.replace('{MAP}\n', '\n[b]You also need the map: %s%s[/b]\n\n' % (WORKSHOP, m['map_item']))
    (content / (m['folder'] + '.workshop.json')).write_text(json.dumps({
        'publishedfileid': m['item'], 'contentfolder': m['folder'], 'previewfile': m['folder'] + 'Preview.png', 'visibility': 0,
        'title': m['title'], 'description': text, 'metadata': '', 'tags': [m['workshop_tag']]}, indent='\t'), encoding='utf-8')
    item_vdf = stage / 'item.vdf'
    item_vdf.write_text('"workshopitem"\n{\n' + ''.join('\t"%s"\t\t"%s"\n' % (k, vdf(str(v))) for k, v in [
        ('appid', APPID), ('publishedfileid', m['item']), ('contentfolder', content), ('previewfile', mod_dir / 'workshop/preview.png'),
        ('visibility', 0), ('title', m['title']), ('description', text), ('changenote', '%s: %s' % (args.version, note))]) + '}\n', encoding='utf-8')
    notes = stage / 'release.md'
    notes.write_text("## What's new in %s\n%s\n\n%s" % (args.version, note, (mod_dir / 'workshop/release.md').read_text(encoding='utf-8').replace('{VERSION}', args.version)), encoding='utf-8')

    php = catalogue.read_text(encoding='utf-8')
    start = php.index("'slug' => '%s'," % m['site_slug'])
    end = php.find("'slug' =>", start + 10)
    end = len(php) if end < 0 else end
    block = php[start:end]
    url = 'https://github.com/%s/releases/download/%s/%s' % (REPO, tag, zip_name)
    new = re.sub(r"('download_url' => ')[^']*'", lambda g: g.group(1) + url + "'", block, count=1)
    if "['%s', " % args.version not in new:
        esc = note.replace('\\', '\\\\').replace("'", "\\'")
        new, n = re.subn(r"('patch_notes' => \[\n)", lambda g: g.group(1) + "                    ['%s', '%s', '%s'],\n" % (args.version, datetime.date.today().isoformat(), esc), new, count=1)
        if not n: fail("the website catalogue has no 'patch_notes' list for " + m['site_slug'])
    php_new = php[:start] + new + php[end:]

    if dry:
        ccmod.write_bytes(original)
        say('Dry run: nothing published')
        print('  zip:           %s (%d KB)' % (zip_path, zip_path.stat().st_size // 1024))
        print('  Workshop item: %s (content in %s)' % (m['item'], content))
        print('  release:       %s, notes in %s' % (tag, notes))
        print('  website diff:')
        for a_, b_ in zip(php.splitlines(), php_new.splitlines()):
            if a_ != b_: print('    - ' + a_.strip() + '\n    + ' + b_.strip())
        for line in php_new.splitlines():
            if "['%s', " % args.version in line and line not in php: print('    + ' + line.strip())
        return

    say('Committing and pushing the mods repo')
    if out(['git', 'status', '--porcelain']):
        run(['git', 'add', ccmod])
        run(['git', *GIT_ID, 'commit', '-q', '-m', '%s %s\n\n%s' % (m['name'], args.version, note)])
    run(['git', 'push', '-q', 'origin', 'dev'])

    say('GitHub release')
    if run(['gh', 'release', 'view', tag, '--repo', REPO], check=False, capture=True).returncode == 0: print('  already there')
    else: run(['gh', 'release', 'create', tag, zip_path, '--repo', REPO, '--target', 'dev', '--title', '%s %s' % (m['name'], args.version), '--notes-file', notes])

    if not args.skip_workshop:
        say('Steam Workshop upload (SteamCMD may ask for a Steam Guard code)')
        before, _ = workshop_updated(m['item'])
        run([cfg['steamcmd'], '+login', cfg['steam_user'], '+workshop_build_item', item_vdf, '+quit'], check=False)
        after, result = workshop_updated(m['item'])
        if after <= before: fail('the Workshop item did not change. Fix the upload, then run again with the same arguments')
        print('  uploaded: %s%s%s' % (WORKSHOP, m['item'], '' if result == 1 else '  (not public: check its visibility on Steam)'))

    say('Website')
    if php_new != php:
        catalogue.write_text(php_new, encoding='utf-8', newline='\n')
        run(['git', *GIT_ID, 'commit', '-q', '-m', '%s %s: download link and patch notes' % (m['name'], args.version), '--', 'includes/mods-catalogue.php'], site)
    run(['git', 'push', '-q', 'origin', 'dev'], site)

    say('Pull requests into main')
    for repo, cwd in ((REPO, ROOT), (SITE_REPO, site)):
        if out(['gh', 'pr', 'list', '--repo', repo, '--head', 'dev', '--base', 'main', '--state', 'open', '--json', 'url', '--jq', '.[].url'], cwd):
            print('  %s: already open' % repo)
        elif out(['git', 'rev-list', '--count', 'origin/main..origin/dev'], cwd) != '0':
            run(['gh', 'pr', 'create', '--repo', repo, '--head', 'dev', '--base', 'main', '--title', '%s %s' % (m['name'], args.version), '--body', note], cwd)

    say('Done. Upload this file to the website by FTP:')
    print('  includes/mods-catalogue.php')

if __name__ == '__main__':
    main()
