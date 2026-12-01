"""Build build/testmaps/TEST.mpr: a local-only survival map for the harness, from an installed map's terrain."""
import pathlib
root = pathlib.Path(__file__).resolve().parents[2] / 'build' / 'testmaps'
drop = {'ant1','ant2','ant3','mandible','teslazap','super','e2','e3','celltriggers','teamtypes','infantry','structures',
        'base','units','aircraft','ships','trigs','waypoints','digest','antpocalypse'}
out, keep, starts = [], True, []
section = ''
for line in (root / 'MAPDATA.MPR').read_text('latin-1').splitlines():
    if line.startswith('['):
        section = line.strip('[] \r').lower()
        keep = section not in drop
    if section == 'waypoints' and '=' in line and not line.startswith('['):
        k, v = line.split('=')
        if int(k) < 2: starts.append((int(k), int(v)))
    if keep: out.append(line)
cell = lambda x, y: y * 128 + x
wp = ['[Waypoints]'] + ['%d=%d' % s for s in starts]
ring = [(44 + 5*i, 43) for i in range(8)] + [(44 + 5*i, 86) for i in range(8)]
wp += ['%d=%d' % (26 + i, cell(*c)) for i, c in enumerate(ring)]
wp += ['%d=%d' % (42 + i, cell(46 + 5*(i % 8), 60 + 8*(i // 8))) for i in range(16)]
wp += ['%d=%d' % (58 + i, cell(46 + 5*i, 70)) for i in range(8)]
(root / 'TEST.mpr').write_text('[Antpocalypse]\nVersion=1\n\n' + '\n'.join(wp) + '\n\n' + '\n'.join(out) + '\n', 'latin-1', newline='\r\n')
print('starts', starts)
