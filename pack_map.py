"""python pack_map.py <map file without extension> <output folder>: make the MAPDATA.PGM a Workshop map item holds.

The game's map editor publishes a map as one small archive with the map's own files in it. This writes the same archive,
so a map can be published with the Workshop uploader too, including the 128x128 Tiberian Dawn map the editor can't open.
"""
import pathlib, struct, sys, zlib

ORDER = {'.mpr': ('.mpr', '.tga', '.json'), '.ini': ('.ini', '.bin', '.tga', '.json')}

def pack(files):
    """files: [(name, bytes)] in the editor's order. Entries are listed by CRC and the data follows in that order."""
    names = b''.join(struct.pack('<H', len(n)) + n.encode('ascii') for n, _ in files)
    start = 24 + len(names) + 20 * len(files)
    table, body = b'', b''
    for k, (crc, ni) in enumerate(sorted((zlib.crc32(n.encode('ascii')), i) for i, (n, _) in enumerate(files))):
        data = files[ni][1]
        table += struct.pack('<HIiIIH', 0, crc, k, len(data), start + len(body), ni)
        body += data
    return struct.pack('<I', 0xFFFFFFFF) + b'\xa4\x70\x7d\x3f' + struct.pack('<IIII', start, len(files), len(files), len(names)) + names + table + body

def pack_map(source):
    source = pathlib.Path(source)
    kind = '.mpr' if source.with_suffix('.mpr').exists() else '.ini'
    return pack([('MAPDATA' + e.upper(), source.with_suffix(e).read_bytes()) for e in ORDER[kind]])

if __name__ == '__main__':
    if len(sys.argv) != 3: raise SystemExit(__doc__)
    out = pathlib.Path(sys.argv[2])
    out.mkdir(parents=True, exist_ok=True)
    data = pack_map(sys.argv[1])
    (out / 'MAPDATA.PGM').write_bytes(data)
    print(out / 'MAPDATA.PGM', len(data))
